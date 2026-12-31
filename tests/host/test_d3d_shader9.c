/*
 * The shader token parser (include\velocity9x\shader9.h), held to
 * hand-assembled token streams. There is no shader compiler on the host
 * or in Windows 98, so each stream is written token by token from the
 * layout in docs\specifications\ddi9-on-win9x.md section 6, its assembly
 * in the comment beside it.
 */
#include <stdio.h>
#include <string.h>
#include "velocity9x/shader9.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { ++failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

/* Token builders. A parameter token has bit 31 set, the register type in
 * 30:28 and 12:11, the number in 10:0. */
#define PS(major, minor) (0xffff0000ul | ((major) << 8) | (minor))
#define VS(major, minor) (0xfffe0000ul | ((major) << 8) | (minor))
#define OP(op, length) ((v9x_u32)(op) | ((v9x_u32)(length) << 24))
#define END 0x0000fffful
#define FILEBITS(f) ((((v9x_u32)(f) & 7ul) << 28) | \
                     ((((v9x_u32)(f) >> 3) & 3ul) << 11))
#define DST(f, n, mask) (0x80000000ul | FILEBITS(f) | (n) | \
                         ((v9x_u32)(mask) << 16))
#define SRC(f, n, swz) (0x80000000ul | FILEBITS(f) | (n) | \
                        ((v9x_u32)(swz) << 16))
#define XYZW 0xe4ul
#define XXXX 0x00ul
#define REL 0x00002000ul
#define SAT (1ul << 20)
#define NEGATE (1ul << 24)
#define PREDICATED 0x10000000ul
#define COISSUE 0x40000000ul

static V9X_SM_INST room[64];

static v9x_u32 parse(const v9x_u32 *tokens, v9x_u32 count,
                     V9X_SM_PROGRAM *program, v9x_u32 *where)
{
    memset(room, 0xcc, sizeof(room));
    memset(program, 0, sizeof(*program));
    program->inst = room;
    program->room = 64ul;
    *where = 0xfffffffful;
    return v9x_sm_parse(tokens, count, program, where);
}

#define PARSE(t) parse((t), (v9x_u32)(sizeof(t) / sizeof((t)[0])), \
                       &program, &where)

static void ps20_tests(void)
{
    static const v9x_u32 tokens[] = {
        PS(2, 0),
        /* dcl t0.xy */
        OP(31, 2), 0x80000000ul, DST(3, 0, 0x3),
        /* dcl_2d s0 */
        OP(31, 2), 0x90000000ul, DST(10, 0, 0xf),
        /* def c0, 1.0, 0.5, 0.0, 1.0 */
        OP(81, 5), DST(2, 0, 0xf), 0x3f800000ul, 0x3f000000ul, 0ul,
        0x3f800000ul,
        /* texld r0, t0, s0 */
        OP(66, 3), DST(0, 0, 0xf), SRC(3, 0, XYZW), SRC(10, 0, XYZW),
        /* mad r1, r0, -c0, c0 */
        OP(4, 4), DST(0, 1, 0xf), SRC(0, 0, XYZW),
        SRC(2, 0, XYZW) | NEGATE, SRC(2, 0, XYZW),
        /* mov_sat oC0, r1 */
        OP(1, 2), DST(8, 0, 0xf) | SAT, SRC(0, 1, XYZW),
        END
    };
    V9X_SM_PROGRAM program;
    v9x_u32 where;

    CHECK(PARSE(tokens) == V9X_SM_OK);
    CHECK(program.pixel == 1ul && program.major == 2ul &&
          program.minor == 0ul && program.count == 6ul);
    CHECK(room[0].op == V9X_SM_OP_DCL);
    CHECK(room[0].dst.file == V9X_SM_FILE_TEXTURE &&
          room[0].dst.index == 0u && room[0].dst.mask == 0x3u);
    CHECK(room[1].op == V9X_SM_OP_DCL && room[1].imm[2] == 2ul &&
          room[1].dst.file == V9X_SM_FILE_SAMPLER);
    CHECK(room[2].op == V9X_SM_OP_DEF && room[2].dst.file ==
          V9X_SM_FILE_CONST && room[2].imm[0] == 0x3f800000ul &&
          room[2].imm[1] == 0x3f000000ul && room[2].imm[3] ==
          0x3f800000ul);
    CHECK(room[3].op == V9X_SM_OP_TEX && room[3].sources == 2u &&
          room[3].control == 0u);
    CHECK(room[3].src[0].file == V9X_SM_FILE_TEXTURE &&
          room[3].src[1].file == V9X_SM_FILE_SAMPLER);
    CHECK(room[4].op == V9X_SM_OP_MAD && room[4].sources == 3u &&
          room[4].dst.index == 1u && room[4].src[1].mod == V9X_SM_SRC_NEG &&
          room[4].src[0].swizzle == 0xe4u);
    CHECK(room[5].dst.file == V9X_SM_FILE_COLOROUT &&
          room[5].dst.mod == V9X_SM_DST_SAT &&
          (room[5].flags & V9X_SM_INST_HAS_DST) != 0u);
}

static void ps30_tests(void)
{
    static const v9x_u32 tokens[] = {
        PS(3, 0),
        /* dcl_texcoord0 v0 */
        OP(31, 2), 0x80000005ul, DST(1, 0, 0xf),
        /* defi i0, 4, 0, 1, 0 */
        OP(48, 5), DST(7, 0, 0xf), 4ul, 0ul, 1ul, 0ul,
        /* loop aL, i0 */
        OP(27, 2), SRC(15, 0, XYZW), SRC(7, 0, XYZW),
        /* add r0, r0, c0[aL] */
        OP(2, 4), DST(0, 0, 0xf), SRC(0, 0, XYZW),
        SRC(2, 0, XYZW) | REL, SRC(15, 0, XXXX),
        /* if_gt r0.x, c1.x */
        OP(41, 2) | (1ul << 16), SRC(0, 0, XXXX), SRC(2, 1, XXXX),
        /* break */
        OP(44, 0),
        /* endif */
        OP(43, 0),
        /* endloop */
        OP(29, 0),
        /* setp_lt p0, r0, c2 */
        OP(94, 3) | (4ul << 16), DST(19, 0, 0xf), SRC(0, 0, XYZW),
        SRC(2, 2, XYZW),
        /* (p0) mov oC0, r0 */
        OP(1, 3) | PREDICATED, DST(8, 0, 0xf), SRC(19, 0, XYZW),
        SRC(0, 0, XYZW),
        END
    };
    V9X_SM_PROGRAM program;
    v9x_u32 where;

    CHECK(PARSE(tokens) == V9X_SM_OK);
    CHECK(program.major == 3ul && program.count == 10ul);
    CHECK(room[0].imm[0] == 5ul && room[0].imm[1] == 0ul &&
          room[0].dst.file == V9X_SM_FILE_INPUT);
    CHECK(room[1].op == V9X_SM_OP_DEFI && room[1].imm[0] == 4ul &&
          room[1].imm[2] == 1ul && room[1].dst.file == V9X_SM_FILE_CONSTINT);
    CHECK(room[2].op == V9X_SM_OP_LOOP && room[2].sources == 2u &&
          room[2].src[0].file == V9X_SM_FILE_LOOP &&
          (room[2].flags & V9X_SM_INST_HAS_DST) == 0u);
    CHECK(room[3].src[1].rel == 1u &&
          room[3].src[1].rel_file == V9X_SM_FILE_LOOP &&
          room[3].src[1].rel_component == 0u &&
          room[3].src[1].file == V9X_SM_FILE_CONST);
    CHECK(room[4].op == V9X_SM_OP_IFC &&
          room[4].control == V9X_SM_CMP_GT);
    CHECK(room[7].op == V9X_SM_OP_ENDLOOP);
    CHECK(room[8].op == V9X_SM_OP_SETP && room[8].control == V9X_SM_CMP_LT &&
          room[8].dst.file == V9X_SM_FILE_PREDICATE);
    CHECK((room[9].flags & V9X_SM_INST_PREDICATED) != 0u &&
          room[9].pred.file == V9X_SM_FILE_PREDICATE &&
          room[9].sources == 1u && room[9].src[0].file == V9X_SM_FILE_TEMP);
}

static void vs11_tests(void)
{
    static const v9x_u32 tokens[] = {
        VS(1, 1),
        /* dcl_position v0: no length field before 2.0 */
        OP(31, 0), 0x80000000ul, DST(1, 0, 0xf),
        /* mov a0.x, c0.x */
        OP(1, 0), DST(3, 0, 0x1), SRC(2, 0, XXXX),
        /* mov r0, c[a0.x + 5]: the address is implicit, no extra token */
        OP(1, 0), DST(0, 0, 0xf), SRC(2, 5, XYZW) | REL,
        /* m4x4 oPos, v0, c0 */
        OP(20, 0), DST(4, 0, 0xf), SRC(1, 0, XYZW), SRC(2, 0, XYZW),
        END
    };
    V9X_SM_PROGRAM program;
    v9x_u32 where;

    CHECK(PARSE(tokens) == V9X_SM_OK);
    CHECK(program.pixel == 0ul && program.count == 4ul);
    CHECK(room[1].dst.file == V9X_SM_FILE_ADDR && room[1].dst.mask == 1u);
    CHECK(room[2].src[0].rel == 1u &&
          room[2].src[0].rel_file == V9X_SM_FILE_ADDR &&
          room[2].src[0].rel_component == 0u &&
          room[2].src[0].index == 5u);
    CHECK(room[3].op == V9X_SM_OP_M4X4 && room[3].sources == 2u &&
          room[3].dst.file == V9X_SM_FILE_RASTOUT);
}

static void ps1x_tests(void)
{
    static const v9x_u32 ps14[] = {
        PS(1, 4),
        /* texld r0, t0: one source in 1.4 */
        OP(66, 0), DST(0, 0, 0xf), SRC(3, 0, XYZW),
        /* phase */
        0x0000fffdul,
        /* mov r0, r0 */
        OP(1, 0), DST(0, 0, 0xf), SRC(0, 0, XYZW),
        END
    };
    static const v9x_u32 ps11[] = {
        PS(1, 1),
        /* tex t0: no source before 1.4 */
        OP(66, 0), DST(3, 0, 0xf),
        /* mul r0.rgb, t0, v0 */
        OP(5, 0), DST(0, 0, 0x7), SRC(3, 0, XYZW), SRC(1, 0, XYZW),
        /* + mov r0.a, v0 */
        OP(1, 0) | COISSUE, DST(0, 0, 0x8), SRC(1, 0, XYZW),
        END
    };
    V9X_SM_PROGRAM program;
    v9x_u32 where;

    CHECK(PARSE(ps14) == V9X_SM_OK);
    CHECK(program.count == 3ul && room[0].sources == 1u &&
          room[1].op == V9X_SM_OP_PHASE);
    CHECK(PARSE(ps11) == V9X_SM_OK);
    CHECK(program.count == 3ul && room[0].sources == 0u &&
          room[0].dst.file == V9X_SM_FILE_TEXTURE);
    CHECK((room[2].flags & V9X_SM_INST_COISSUE) != 0u &&
          room[2].dst.mask == 0x8u);
}

static void malformed_tests(void)
{
    /* mov r0, r0 written with length 3: one token short */
    static const v9x_u32 long_mov[] = {
        PS(2, 0), OP(1, 3), DST(0, 0, 0xf), SRC(0, 0, XYZW), END
    };
    static const v9x_u32 no_end[] = {
        PS(2, 0), OP(1, 2), DST(0, 0, 0xf), SRC(0, 0, XYZW)
    };
    /* a comment of 2 DWORDs, skipped, then one claiming 9 */
    static const v9x_u32 comment[] = {
        PS(2, 0), 0x0002fffeul, 0x41414141ul, 0x42424242ul,
        OP(1, 2), DST(0, 0, 0xf), SRC(0, 0, XYZW), END
    };
    static const v9x_u32 long_comment[] = {
        PS(2, 0), 0x0009fffeul, 0ul, END
    };
    /* a parameter without bit 31 */
    static const v9x_u32 bare[] = {
        PS(2, 0), OP(1, 2), 0x000f0000ul, SRC(0, 0, XYZW), END
    };
    V9X_SM_PROGRAM program;
    v9x_u32 where;

    CHECK(PARSE(long_mov) == V9X_SM_MALFORMED);
    CHECK(PARSE(no_end) == V9X_SM_MALFORMED);
    CHECK(PARSE(comment) == V9X_SM_OK && program.count == 1ul);
    CHECK(PARSE(long_comment) == V9X_SM_MALFORMED && where == 1ul);
    CHECK(PARSE(bare) == V9X_SM_MALFORMED);
}

static void version_tests(void)
{
    static const v9x_u32 ps15[] = { PS(1, 5), END };
    static const v9x_u32 ps40[] = { PS(4, 0), END };
    static const v9x_u32 vs12[] = { VS(1, 2), END };
    static const v9x_u32 junk[] = { 0x12345678ul, END };
    static const v9x_u32 vs10[] = { VS(1, 0), END };
    static const v9x_u32 ps2x[] = { PS(2, 1), END };
    V9X_SM_PROGRAM program;
    v9x_u32 where;

    CHECK(PARSE(ps15) == V9X_SM_VERSION && where == 0ul);
    CHECK(PARSE(ps40) == V9X_SM_VERSION);
    CHECK(PARSE(vs12) == V9X_SM_VERSION);
    CHECK(PARSE(junk) == V9X_SM_VERSION);
    CHECK(PARSE(vs10) == V9X_SM_OK && program.count == 0ul);
    CHECK(PARSE(ps2x) == V9X_SM_OK && program.minor == 1ul);
}

static void refusal_tests(void)
{
    /* dsx r0, r1: from 2.x (Wine's table) */
    static const v9x_u32 dsx20[] = {
        PS(2, 0), OP(91, 2), DST(0, 0, 0xf), SRC(0, 1, XYZW), END
    };
    static const v9x_u32 dsx2x[] = {
        PS(2, 1), OP(91, 2), DST(0, 0, 0xf), SRC(0, 1, XYZW), END
    };
    /* mov r12, r0: 12 temps at 2.0 and 32 at 2.x (um\d3dhal.h 2440-2441),
     * but the runtime lets shaders marked 2.0 have what the caps offer:
     * Portal's name r15. r32 is none. */
    static const v9x_u32 r12_20[] = {
        PS(2, 0), OP(1, 2), DST(0, 12, 0xf), SRC(0, 0, XYZW), END
    };
    static const v9x_u32 r32_20[] = {
        PS(2, 0), OP(1, 2), DST(0, 32, 0xf), SRC(0, 0, XYZW), END
    };
    static const v9x_u32 r12_2x[] = {
        PS(2, 1), OP(1, 2), DST(0, 12, 0xf), SRC(0, 0, XYZW), END
    };
    /* opcode 49 is no instruction */
    static const v9x_u32 op49[] = { PS(2, 0), OP(49, 0), END };
    /* mov c0, r0: a constant is not written */
    static const v9x_u32 to_const[] = {
        PS(2, 0), OP(1, 2), DST(2, 0, 0xf), SRC(0, 0, XYZW), END
    };
    /* c0[aL] in a 2.0 pixel shader: no aL before 3.0 */
    static const v9x_u32 rel20[] = {
        PS(2, 0), OP(1, 3), DST(0, 0, 0xf), SRC(2, 0, XYZW) | REL,
        SRC(15, 0, XXXX), END
    };
    /* relative addressing in a 1.x pixel shader */
    static const v9x_u32 rel11[] = {
        PS(1, 1), OP(1, 0), DST(0, 0, 0xf), SRC(2, 0, XYZW) | REL, END
    };
    V9X_SM_PROGRAM program;
    v9x_u32 where;

    CHECK(PARSE(dsx20) == V9X_SM_UNSUPPORTED && where == 1ul);
    CHECK(PARSE(dsx2x) == V9X_SM_OK);
    CHECK(PARSE(r12_20) == V9X_SM_OK);
    CHECK(PARSE(r32_20) == V9X_SM_INVALID);
    CHECK(PARSE(r12_2x) == V9X_SM_OK);
    CHECK(PARSE(op49) == V9X_SM_UNSUPPORTED);
    CHECK(PARSE(to_const) == V9X_SM_INVALID);
    CHECK(PARSE(rel20) == V9X_SM_INVALID);
    CHECK(PARSE(rel11) == V9X_SM_INVALID);
}

static void nesting_tests(void)
{
    static const v9x_u32 lone_endif[] = { PS(2, 1), OP(43, 0), END };
    static const v9x_u32 open_rep[] = {
        PS(2, 1), OP(38, 1), SRC(7, 0, XXXX), END
    };
    static const v9x_u32 lone_break[] = { PS(2, 1), OP(44, 0), END };
    /* rep i0 / if b0 / else / endif / endrep */
    static const v9x_u32 nested[] = {
        PS(2, 1), OP(38, 1), SRC(7, 0, XXXX),
        OP(40, 1), SRC(14, 0, XXXX),
        OP(42, 0), OP(43, 0), OP(39, 0), END
    };
    /* if b0 / endrep: the wrong closer */
    static const v9x_u32 crossed[] = {
        PS(2, 1), OP(40, 1), SRC(14, 0, XXXX), OP(39, 0), END
    };
    V9X_SM_PROGRAM program;
    v9x_u32 where;

    CHECK(PARSE(lone_endif) == V9X_SM_INVALID);
    CHECK(PARSE(open_rep) == V9X_SM_INVALID);
    CHECK(PARSE(lone_break) == V9X_SM_INVALID);
    CHECK(PARSE(nested) == V9X_SM_OK && program.count == 5ul);
    CHECK(PARSE(crossed) == V9X_SM_INVALID);
}

static void edge_tests(void)
{
    /* vs_3_0: mov o[aL].xy, r0 - an output may be relative at 3.0 */
    static const v9x_u32 vs30_out[] = {
        VS(3, 0), OP(1, 3), DST(6, 0, 0x3) | REL, SRC(15, 0, XXXX),
        SRC(0, 0, XYZW), END
    };
    /* vs_2_0: mov r0, c2049 written as CONST2 register 1 */
    static const v9x_u32 vs20_bank[] = {
        VS(2, 0), OP(1, 2), DST(0, 0, 0xf), SRC(11, 1, XYZW), END
    };
    /* ps_2_0: (p0) mov - no predicate before 2.x */
    static const v9x_u32 pred20[] = {
        PS(2, 0), OP(1, 3) | PREDICATED, DST(0, 0, 0xf),
        SRC(19, 0, XYZW), SRC(0, 0, XYZW), END
    };
    /* ps_2_0: a co-issued instruction */
    static const v9x_u32 coissue20[] = {
        PS(2, 0), OP(1, 2) | COISSUE, DST(0, 0, 0x8), SRC(0, 0, XYZW), END
    };
    /* ps_2_0: mov_x2 r0, r0 - no result shift from 2.0 */
    static const v9x_u32 shift20[] = {
        PS(2, 0), OP(1, 2), DST(0, 0, 0xf) | (1ul << 24), SRC(0, 0, XYZW),
        END
    };
    /* ps_2_0: texkill t0 - read, though written as a destination */
    static const v9x_u32 kill20[] = {
        PS(2, 0), OP(65, 1), DST(3, 0, 0xf), END
    };
    /* ps_2_0: mov t0, r0 - texture registers are inputs from 2.0 */
    static const v9x_u32 write_t20[] = {
        PS(2, 0), OP(1, 2), DST(3, 0, 0xf), SRC(0, 0, XYZW), END
    };
    V9X_SM_PROGRAM program;
    v9x_u32 where;

    CHECK(PARSE(vs30_out) == V9X_SM_OK);
    CHECK(room[0].dst.rel == 1u && room[0].dst.file == V9X_SM_FILE_OUTPUT &&
          room[0].dst.rel_file == V9X_SM_FILE_LOOP);
    CHECK(PARSE(vs20_bank) == V9X_SM_OK);
    CHECK(room[0].src[0].file == V9X_SM_FILE_CONST &&
          room[0].src[0].index == 2049u);
    CHECK(PARSE(pred20) == V9X_SM_INVALID);
    CHECK(PARSE(coissue20) == V9X_SM_INVALID);
    CHECK(PARSE(shift20) == V9X_SM_INVALID);
    CHECK(PARSE(kill20) == V9X_SM_OK && room[0].op == V9X_SM_OP_TEXKILL);
    CHECK(PARSE(write_t20) == V9X_SM_INVALID);
}

static void room_tests(void)
{
    static const v9x_u32 two[] = {
        PS(2, 0), OP(1, 2), DST(0, 0, 0xf), SRC(0, 0, XYZW),
        OP(1, 2), DST(0, 1, 0xf), SRC(0, 0, XYZW), END
    };
    V9X_SM_PROGRAM program;
    v9x_u32 where;

    memset(&program, 0, sizeof(program));
    program.inst = room;
    program.room = 1ul;
    CHECK(v9x_sm_parse(two, (v9x_u32)(sizeof(two) / sizeof(two[0])),
                       &program, &where) == V9X_SM_FULL);
}

unsigned int v9x_run_d3d_shader9_tests(void)
{
    failures = 0u;
    ps20_tests();
    ps30_tests();
    vs11_tests();
    ps1x_tests();
    malformed_tests();
    version_tests();
    refusal_tests();
    nesting_tests();
    edge_tests();
    room_tests();
    return failures;
}
