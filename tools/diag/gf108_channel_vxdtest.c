/*
 * Runs GFCH.VXD's own op executor on the build machine, assembled with
 * GF_HOST, against plain memory in place of the card: BAR0 as 16 MiB, the
 * window as 8 MiB with a guard on each side. It shows which offsets the
 * object code accepts, that refused ops touch nothing, and that a wait that
 * runs out ends its list. Finding and mapping the card are not covered.
 *
 * scripts\build-gf108-channel-probe.ps1 -VxdTest builds and runs it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gf108_channel_probe.h"

extern void __cdecl GfHostRun(void *mmio, void *window, void *request);
extern struct v9x_gfch_result __cdecl GfHostResult;
extern v9x_u32 __cdecl GfHostEnable;

#define MMIO_BYTES  0x01000000ul
#define GUARD_BYTES 0x00010000ul
#define SWEEP_BYTES 0x00200000ul

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL line %u: %s\n", (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

static struct v9x_gfch_request request;
static v9x_u32 *mmio;
static unsigned char *guarded;
static v9x_u32 *window;

static void run(void)
{
    GfHostRun(mmio, window, &request);
}

static void op(v9x_u32 at, v9x_u32 code, v9x_u32 a, v9x_u32 b, v9x_u32 c)
{
    request.ops[at][0] = code;
    request.ops[at][1] = a;
    request.ops[at][2] = b;
    request.ops[at][3] = c;
    request.count = at + 1ul;
}

static int one(v9x_u32 code, v9x_u32 a, v9x_u32 b, v9x_u32 c)
{
    op(0ul, code, a, b, c);
    run();
    CHECK(((GfHostResult.status & V9X_ST_COMPLETE) != 0ul) !=
          ((GfHostResult.status & V9X_ST_REFUSED) != 0ul));
    return (GfHostResult.status & V9X_ST_COMPLETE) != 0ul;
}

/* The ranges of register offsets an op accepts, from the code itself. */
static v9x_u32 sweep(const char *name, v9x_u32 code)
{
    v9x_u32 at;
    v9x_u32 start = 0xfffffffful;
    v9x_u32 total = 0ul;
    int yes;

    printf("%s:", name);
    for (at = 0ul; at <= SWEEP_BYTES; at += 4ul) {
        yes = at < SWEEP_BYTES ? one(code, at, 0x5aul, 0ul) : 0;
        if (yes) {
            ++total;
            if (start == 0xfffffffful) {
                start = at;
            }
        } else if (start != 0xfffffffful) {
            printf(" %06lX-%06lX", start, at);
            start = 0xfffffffful;
        }
    }
    printf("\n");
    return total;
}

static void test_registers(void)
{
    static const v9x_u32 never[] = {
        0x000140ul, 0x000200ul, 0x001704ul, 0x001714ul, 0x002140ul,
        0x002628ul, 0x04010cul, 0x100c80ul, 0x104010ul, 0x104184ul,
        0x1041c4ul, 0x132000ul, 0x137100ul, 0x1373f0ul, 0x610024ul,
        0x610200ul, 0x614004ul, 0x6194e8ul, 0x6ffffcul, 0x800000ul,
        0xfffffcul, 0x01000000ul, 0xfffffffcul, 0x000205ul,
        0x000264ul, 0x022430ul, 0x100800ul, 0x121c74ul, 0x17e8d8ul,
        0x3ffffcul, 0x420000ul, 0x4ffffcul, 0x508000ul
    };
    v9x_u32 at;
    v9x_u32 index;
    v9x_u32 changed = 0ul;

    sweep("Reads", V9X_OP_MMIO_READ);
    index = sweep("Writes", V9X_OP_MMIO_WRITE);
    for (at = 0ul; at < SWEEP_BYTES / 4ul; ++at) {
        if (mmio[at] == 0x5aul) {
            ++changed;
        }
    }
    CHECK(changed == index);
    for (index = 0ul; index < sizeof(never) / sizeof(never[0]); ++index) {
        CHECK(!one(V9X_OP_MMIO_WRITE, never[index], 1ul, 0ul));
    }
    for (at = SWEEP_BYTES; at < MMIO_BYTES; at += 0x1000ul) {
        index = (at >= 0x700000ul && at < 0x800000ul) ||
                (at >= 0x400000ul && at < 0x420000ul) ||
                (at >= 0x500000ul && at < 0x508000ul);
        CHECK(one(V9X_OP_MMIO_WRITE, at, 1ul, 0ul) == (int)index);
        CHECK(one(V9X_OP_MMIO_READ, at, 0ul, 0ul) == (int)index);
    }
    CHECK(one(V9X_OP_MMIO_WRITE, 0x7ffffcul, 1ul, 0ul));
    CHECK(one(V9X_OP_MMIO_WRITE, 0x409504ul, 1ul, 0ul));
    CHECK(!one(V9X_OP_MMIO_READ, 0x409504ul, 0ul, 0ul));
    CHECK(one(V9X_OP_MMIO_READ, 0x409508ul, 0ul, 0ul));
}

static void test_enable(void)
{
    mmio[0x200u / 4u] = 0xe011213dul;
    CHECK(one(V9X_OP_ENABLE, 0x40ul, 0xfffffffful, 0ul));
    CHECK(mmio[0x200u / 4u] == 0xe011217dul);
    CHECK(GfHostResult.results[0] == 0xe011217dul);
    CHECK(one(V9X_OP_ENABLE, 0x100ul, 0ul, 0ul));
    CHECK(mmio[0x200u / 4u] == 0xe011207dul);
    CHECK(one(V9X_OP_ENABLE, 0x140ul, 0x100ul, 0ul));
    CHECK(mmio[0x200u / 4u] == 0xe011213dul);
    CHECK(!one(V9X_OP_ENABLE, 0ul, 0ul, 0ul));
    CHECK(!one(V9X_OP_ENABLE, 0x2000ul, 0x2000ul, 0ul));
    CHECK(!one(V9X_OP_ENABLE, 0x40000040ul, 0ul, 0ul));
    CHECK(mmio[0x200u / 4u] == 0xe011213dul);
    /* What was off at first may be switched on and off again; what was
     * on, never. */
    GfHostEnable = 0xe011213dul;
    CHECK(one(V9X_OP_ENABLE, ~0xe011213dul, 0xfffffffful, 0ul));
    CHECK(mmio[0x200u / 4u] == 0xfffffffful);
    CHECK(!one(V9X_OP_ENABLE, 0x40000000ul, 0ul, 0ul));
    CHECK(!one(V9X_OP_ENABLE, 0x00000001ul, 0ul, 0ul));
    CHECK(one(V9X_OP_ENABLE, ~0xe011213dul, 0ul, 0ul));
    CHECK(mmio[0x200u / 4u] == 0xe011213dul);
    GfHostEnable = 0xfffffffful;
}

static void test_table(void)
{
    CHECK(one(V9X_OP_BAR1_TABLE, 1ul, 0x100000ul, 0ul));
    CHECK(mmio[0x1704u / 4u] == 0x80006100ul);
    CHECK(!one(V9X_OP_BAR1_TABLE, 1ul, V9X_WINDOW_BYTES, 0ul));
    CHECK(!one(V9X_OP_BAR1_TABLE, 1ul, 0x100004ul, 0ul));
    CHECK(!one(V9X_OP_BAR1_TABLE, 2ul, 0x100000ul, 0ul));
    CHECK(mmio[0x1704u / 4u] == 0x80006100ul);
    CHECK(one(V9X_OP_BAR1_TABLE, 0ul, 0xfffffffful, 0ul));
    CHECK(mmio[0x1704u / 4u] == 0ul);
}

static void test_window(void)
{
    v9x_u32 last = V9X_WINDOW_BYTES - 4ul;
    v9x_u32 index;

    for (index = 0ul; index < 8ul; ++index) {
        request.data[index] = 0x1000ul + index;
    }
    request.data_count = 8ul;
    CHECK(one(V9X_OP_VRAM_DATA, last - 4ul, 6ul, 2ul));
    CHECK(window[last / 4ul - 1ul] == 0x1006ul);
    CHECK(window[last / 4ul] == 0x1007ul);
    CHECK(!one(V9X_OP_VRAM_DATA, last, 0ul, 2ul));
    CHECK(!one(V9X_OP_VRAM_DATA, 0ul, 6ul, 3ul));
    CHECK(!one(V9X_OP_VRAM_DATA, 0ul, 0ul, 0ul));
    CHECK(!one(V9X_OP_VRAM_DATA, 2ul, 0ul, 1ul));
    CHECK(window[0] == 0ul);
    CHECK(one(V9X_OP_VRAM_FILL, 0ul, V9X_WINDOW_BYTES / 4ul, 0x77ul));
    CHECK(window[0] == 0x77ul && window[last / 4ul] == 0x77ul);
    CHECK(!one(V9X_OP_VRAM_FILL, 4ul, V9X_WINDOW_BYTES / 4ul, 0x78ul));
    CHECK(!one(V9X_OP_VRAM_FILL, 0xfffffffcul, 1ul, 0x78ul));
    CHECK(!one(V9X_OP_VRAM_READ, V9X_WINDOW_BYTES, 0ul, 0ul));
    window[5] = 0xabcdul;
    CHECK(one(V9X_OP_VRAM_READ, 20ul, 0ul, 0ul));
    CHECK(GfHostResult.results[0] == 0xabcdul);
    /* Two blocks land one after the other; a third has no room. */
    op(0ul, V9X_OP_VRAM_BLOCK, 0ul, 8ul, 0ul);
    op(1ul, V9X_OP_VRAM_BLOCK, 16ul, V9X_GFCH_BLOCK - 8ul, 0ul);
    op(2ul, V9X_OP_VRAM_BLOCK, 0ul, 1ul, 0ul);
    run();
    CHECK((GfHostResult.status & V9X_ST_REFUSED) != 0ul);
    CHECK(GfHostResult.refused_at == 2ul && GfHostResult.done == 2ul);
    CHECK(GfHostResult.results[1] == 8ul);
    CHECK(GfHostResult.block[5] == 0xabcdul);
    CHECK(GfHostResult.block[9] == 0xabcdul);
}

static void test_streams(void)
{
    request.data[0] = 1ul;
    request.data[1] = 2ul;
    request.data[2] = 3ul;
    request.data_count = 3ul;
    CHECK(one(V9X_OP_STREAM_WRITE, 0x104184ul, 0ul, 3ul));
    CHECK(mmio[0x104184ul / 4ul] == 3ul && mmio[0x104188ul / 4ul] != 2ul);
    CHECK(!one(V9X_OP_STREAM_WRITE, 0x104184ul, 1ul, 3ul));
    CHECK(!one(V9X_OP_STREAM_WRITE, 0x104184ul, 0ul, 0ul));
    CHECK(!one(V9X_OP_STREAM_WRITE, 0x104180ul, 0ul, 1ul));
    CHECK(one(V9X_OP_STREAM_READ, 0x104184ul, 4ul, 0ul));
    CHECK(GfHostResult.block_used == 4ul && GfHostResult.block[3] == 3ul);
    CHECK(GfHostResult.block[4] == 0ul);
    CHECK(!one(V9X_OP_STREAM_READ, 0x104184ul, V9X_GFCH_BLOCK + 1ul, 0ul));
    CHECK(!one(V9X_OP_STREAM_READ, 0x700000ul, 4ul, 0ul));
}

static void test_waits(void)
{
    window[0] = 5ul;
    op(0ul, V9X_OP_WAIT_VRAM, 0ul, 5ul, 1000ul);
    op(1ul, V9X_OP_WAIT_VRAM, 0ul, 6ul, 1000ul);
    op(2ul, V9X_OP_VRAM_FILL, 0ul, 1ul, 9ul);
    run();
    CHECK((GfHostResult.status & V9X_ST_TIMEOUT) != 0ul);
    CHECK((GfHostResult.status & V9X_ST_REFUSED) == 0ul);
    CHECK(GfHostResult.results[0] == 0ul);
    CHECK(GfHostResult.results[1] == V9X_OP_TIMEOUT);
    CHECK(GfHostResult.done == 2ul && window[0] == 5ul);
    /* The next list starts afresh. */
    CHECK(one(V9X_OP_VRAM_FILL, 0ul, 1ul, 9ul));
    CHECK((GfHostResult.status & V9X_ST_TIMEOUT) == 0ul && window[0] == 9ul);
    mmio[0x227cul / 4ul] = 0x00100003ul;
    CHECK(one(V9X_OP_WAIT_MMIO, 0x227cul, 3ul, 3ul));
    CHECK(GfHostResult.results[0] == 0ul);
    CHECK(one(V9X_OP_WAIT_MMIO, 0x227cul, 0x100000ul, 0ul));
    CHECK(GfHostResult.results[0] == V9X_OP_TIMEOUT);
    CHECK(!one(V9X_OP_WAIT_MMIO, 0x610024ul, 1ul, 1ul));
    CHECK(one(V9X_OP_DELAY, 100ul, 0ul, 0ul));
    CHECK(!one(V9X_OP_DELAY, 0ul, 0ul, 0ul));
    CHECK(!one(0ul, 0ul, 0ul, 0ul));
    CHECK(!one(14ul, 0ul, 0ul, 0ul));
}

int main(void)
{
    v9x_u32 index;

    mmio = (v9x_u32 *)calloc(MMIO_BYTES, 1u);
    guarded = (unsigned char *)calloc(V9X_WINDOW_BYTES + 2ul * GUARD_BYTES,
                                      1u);
    if (mmio == NULL || guarded == NULL) {
        printf("FAIL no memory\n");
        return 2;
    }
    memset(guarded, 0xe7, GUARD_BYTES);
    memset(guarded + GUARD_BYTES + V9X_WINDOW_BYTES, 0xe7, GUARD_BYTES);
    window = (v9x_u32 *)(guarded + GUARD_BYTES);

    test_registers();
    test_enable();
    test_table();
    test_window();
    test_streams();
    test_waits();
    for (index = 0ul; index < GUARD_BYTES; ++index) {
        if (guarded[index] != 0xe7u ||
            guarded[GUARD_BYTES + V9X_WINDOW_BYTES + index] != 0xe7u) {
            printf("FAIL guard at %lX\n", index);
            ++failures;
            break;
        }
    }
    printf("%s: %u failures\n", failures == 0u ? "PASS" : "FAIL", failures);
    return failures == 0u ? 0 : 1;
}
