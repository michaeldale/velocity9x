/*
 * Direct3D 9's queries (src\display32\d3d\d3d_query.h): who waits, in what
 * order they are answered, and the bytes of an answer.
 */
#include <stdio.h>
#include <string.h>

#include "../../src/display32/d3d/d3d_query.h"

static unsigned int failures;

#define CHECK(condition)                                                   \
    do {                                                                   \
        if (!(condition)) {                                                \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);    \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

static V9X_D3D_QUERY_TABLE table;
static v9x_u8 out[256];
/* The engine: done up to here, and a slot's count is 100 and its number. */
static v9x_u32 done;
static unsigned int asked;

static int read_count(v9x_u32 slot, v9x_u32 number, v9x_u32 *pixels)
{
    (void)slot;
    ++asked;
    if (number > done) {
        return 0;
    }
    *pixels = 100ul + number;
    return 1;
}

static v9x_u32 word(v9x_u32 at)
{
    return (v9x_u32)out[at] | ((v9x_u32)out[at + 1ul] << 8) |
           ((v9x_u32)out[at + 2ul] << 16) | ((v9x_u32)out[at + 3ul] << 24);
}

static v9x_u32 respond(const void *owner, v9x_u32 room)
{
    memset(out, 0xee, sizeof(out));
    return v9x_d3d_query_respond(&table, owner, read_count, out, room);
}

static void order_test(void)
{
    int a;
    int b;
    v9x_u32 first;
    v9x_u32 second;
    v9x_u32 event;

    memset(&table, 0, sizeof(table));
    first = v9x_d3d_query_create(&table, &a, 1ul, V9X_D3D_QUERY_OCCLUSION);
    second = v9x_d3d_query_create(&table, &a, 2ul, V9X_D3D_QUERY_OCCLUSION);
    event = v9x_d3d_query_create(&table, &a, 3ul, V9X_D3D_QUERY_EVENT);
    CHECK(first != second && second != event && event != V9X_D3D_QUERY_NONE);
    CHECK(v9x_d3d_query_find(&table, &a, 2ul) == second &&
          v9x_d3d_query_find(&table, &b, 2ul) == V9X_D3D_QUERY_NONE);

    /* Nothing asked: nothing answered, and the engine not bothered. */
    asked = 0u;
    CHECK(respond(&a, sizeof(out)) == 0ul && asked == 0u);

    /* The second ends inside the first; then the event. */
    v9x_d3d_query_begin(&table, first);
    v9x_d3d_query_begin(&table, second);
    CHECK(table.begun == 2ul);
    v9x_d3d_query_end(&table, second, 11ul);
    v9x_d3d_query_end(&table, first, 12ul);
    v9x_d3d_query_end(&table, event, 13ul);
    CHECK(table.begun == 0ul && table.waiting == 3ul);
    done = 10ul;
    CHECK(respond(&a, sizeof(out)) == 0ul && table.waiting == 3ul);
    /* Another context's call answers none of them. */
    done = 12ul;
    CHECK(respond(&b, sizeof(out)) == 0ul);
    CHECK(respond(&a, sizeof(out)) == 40ul && table.waiting == 1ul);
    CHECK(word(0ul) == 0x00010058ul && word(4ul) == 20ul &&
          word(8ul) == 2ul && word(12ul) == 4ul && word(16ul) == 111ul);
    CHECK(word(28ul) == 1ul && word(36ul) == 112ul && out[40] == 0xeeu);
    done = 13ul;
    CHECK(respond(&a, 19ul) == 0ul);
    CHECK(respond(&a, 39ul) == 20ul && word(8ul) == 3ul && word(16ul) == 1ul);
    CHECK(respond(&a, sizeof(out)) == 0ul);
}

static void again_test(void)
{
    int a;
    v9x_u32 slot;
    v9x_u32 n;

    memset(&table, 0, sizeof(table));
    done = 0ul;
    slot = v9x_d3d_query_create(&table, &a, 7ul, V9X_D3D_QUERY_OCCLUSION);
    v9x_d3d_query_begin(&table, slot);
    v9x_d3d_query_begin(&table, slot);
    CHECK(table.begun == 1ul);
    v9x_d3d_query_end(&table, slot, 21ul);
    v9x_d3d_query_begin(&table, slot);
    CHECK(table.waiting == 0ul);
    v9x_d3d_query_end(&table, slot, 22ul);
    v9x_d3d_query_end(&table, slot, 23ul);
    done = 23ul;
    CHECK(respond(&a, sizeof(out)) == 20ul && word(16ul) == 123ul);

    /* One the engine took nothing for is answered 0, unasked. */
    v9x_d3d_query_end(&table, slot, 0ul);
    asked = 0u;
    CHECK(respond(&a, sizeof(out)) == 20ul && word(16ul) == 0ul &&
          asked == 0u);

    /* Deleted, and made again, while it waits or is begun. */
    v9x_d3d_query_end(&table, slot, 24ul);
    v9x_d3d_query_delete(&table, &a, 7ul);
    v9x_d3d_query_delete(&table, &a, 7ul);
    CHECK(table.waiting == 0ul &&
          v9x_d3d_query_find(&table, &a, 7ul) == V9X_D3D_QUERY_NONE);
    slot = v9x_d3d_query_create(&table, &a, 7ul, V9X_D3D_QUERY_OCCLUSION);
    v9x_d3d_query_begin(&table, slot);
    CHECK(v9x_d3d_query_create(&table, &a, 7ul, V9X_D3D_QUERY_EVENT) == slot &&
          table.begun == 0ul);

    /* As many as there is room for, two with one home; then all gone. */
    for (n = 0ul; n + 1ul < V9X_D3D_QUERIES; ++n) {
        CHECK(v9x_d3d_query_create(&table, &a, 7ul + V9X_D3D_QUERIES + n,
                                   V9X_D3D_QUERY_OCCLUSION) !=
              V9X_D3D_QUERY_NONE);
    }
    CHECK(v9x_d3d_query_create(&table, &a, 5000ul, V9X_D3D_QUERY_EVENT) ==
          V9X_D3D_QUERY_NONE);
    v9x_d3d_query_end(&table, slot, 25ul);
    v9x_d3d_query_forget(&table, &a);
    CHECK(table.waiting == 0ul &&
          v9x_d3d_query_create(&table, &a, 5000ul, V9X_D3D_QUERY_EVENT) !=
              V9X_D3D_QUERY_NONE);
}

unsigned int v9x_run_d3d_query_tests(void)
{
    failures = 0u;
    order_test();
    again_test();
    if (failures == 0u) {
        puts("PASS: Direct3D 9's queries answered in order, with their counts");
    }
    return failures;
}
