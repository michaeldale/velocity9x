/* The software renderer's batch counts; see velocity9x\soft_census.h. */
#include "velocity9x/soft_census.h"

#define V9X_SOFT_CENSUS_KEY 32ul

void v9x_soft_census_clear(V9X_SOFT_CENSUS *census)
{
    v9x_u8 *bytes = (v9x_u8 *)census;
    v9x_u32 index;

    for (index = 0ul; index < sizeof(*census); ++index) {
        bytes[index] = 0u;
    }
}

void v9x_soft_census_call_begin(V9X_SOFT_CENSUS *census)
{
    census->in_call = 1ul;
    census->call_batches = 0ul;
}

void v9x_soft_census_call_end(V9X_SOFT_CENSUS *census)
{
    static const v9x_u32 most[V9X_SOFT_CENSUS_CALLS - 1ul] = {
        0ul, 1ul, 2ul, 4ul, 8ul, 16ul, 64ul
    };
    v9x_u32 at = 0ul;

    if (census->in_call == 0ul) {
        return;
    }
    while (at < V9X_SOFT_CENSUS_CALLS - 1ul &&
           census->call_batches > most[at]) {
        ++at;
    }
    ++census->calls[at];
    census->in_call = 0ul;
}

static void v9x_soft_census_time(V9X_SOFT_CENSUS_TIME *time, v9x_u32 cycles)
{
    time->thousands += cycles / 1000ul;
    time->rest += cycles % 1000ul;
    if (time->rest >= 1000ul) {
        time->rest -= 1000ul;
        ++time->thousands;
    }
}

static void v9x_soft_census_sum(V9X_SOFT_CENSUS_SUM *sum,
                                const V9X_SOFT_CENSUS_BATCH *batch)
{
    ++sum->batches;
    sum->triangles += batch->triangles;
    sum->pixels_k += batch->pixels / 1000ul;
    sum->pixels_rest += batch->pixels % 1000ul;
    if (sum->pixels_rest >= 1000ul) {
        sum->pixels_rest -= 1000ul;
        ++sum->pixels_k;
    }
    v9x_soft_census_time(&sum->whole, batch->whole);
    v9x_soft_census_time(&sum->convert, batch->convert);
}

void v9x_soft_census_add(V9X_SOFT_CENSUS *census,
                         const V9X_SOFT_CENSUS_BATCH *batch)
{
    static const v9x_u32 most[V9X_SOFT_CENSUS_SIZES - 1ul] = {
        8ul, 16ul, 32ul, 64ul, 128ul, 256ul, 1024ul
    };
    v9x_u32 average;
    v9x_u32 at = 0ul;

    if (batch->triangles == 0ul) {
        return;
    }
    average = batch->pixels / batch->triangles;
    while (at < V9X_SOFT_CENSUS_SIZES - 1ul && average > most[at]) {
        ++at;
    }
    v9x_soft_census_sum(&census->size[at], batch);
    if (batch->pixels < V9X_SOFT_CENSUS_SHARE_PIXELS ||
        average < V9X_SOFT_CENSUS_SHARE_TRIANGLE) {
        v9x_soft_census_sum(&census->alone, batch);
    }
    if (batch->reached == 0ul) {
        v9x_soft_census_sum(&census->unreached, batch);
    }
    if (census->in_call != 0ul) {
        ++census->call_batches;
    } else {
        v9x_soft_census_sum(&census->outside, batch);
    }
}

v9x_u32 v9x_soft_census_line(char *text, v9x_u32 length, v9x_u32 room,
                             const char *key, v9x_u32 value)
{
    char digits[10];
    v9x_u32 count = 0ul;
    v9x_u32 name = 0ul;
    v9x_u32 index;

    do {
        digits[count++] = (char)('0' + (char)(value % 10ul));
        value /= 10ul;
    } while (value != 0ul);
    while (key[name] != '\0') {
        ++name;
    }
    /* The key, "=", the digits, CR and LF. */
    if (length > room || room - length < name + count + 3ul) {
        return length;
    }
    for (index = 0ul; index < name; ++index) {
        text[length++] = key[index];
    }
    text[length++] = '=';
    while (count != 0ul) {
        text[length++] = digits[--count];
    }
    text[length++] = '\r';
    text[length++] = '\n';
    return length;
}

/* `name`, a digit when `index` is one, and `part`, as a key. */
static void v9x_soft_census_key(char *key, const char *name, v9x_u32 index,
                                const char *part)
{
    v9x_u32 length = 0ul;

    while (*name != '\0' && length < V9X_SOFT_CENSUS_KEY - 2ul) {
        key[length++] = *name++;
    }
    if (index < 10ul) {
        key[length++] = (char)('0' + (char)index);
    }
    while (*part != '\0' && length < V9X_SOFT_CENSUS_KEY - 1ul) {
        key[length++] = *part++;
    }
    key[length] = '\0';
}

static v9x_u32 v9x_soft_census_sum_text(const V9X_SOFT_CENSUS_SUM *sum,
                                        const char *name, v9x_u32 index,
                                        char *text, v9x_u32 length,
                                        v9x_u32 room)
{
    char key[V9X_SOFT_CENSUS_KEY];

    v9x_soft_census_key(key, name, index, "Batches");
    length = v9x_soft_census_line(text, length, room, key, sum->batches);
    v9x_soft_census_key(key, name, index, "Triangles");
    length = v9x_soft_census_line(text, length, room, key, sum->triangles);
    v9x_soft_census_key(key, name, index, "KPixels");
    length = v9x_soft_census_line(text, length, room, key, sum->pixels_k);
    v9x_soft_census_key(key, name, index, "KCycles");
    length = v9x_soft_census_line(text, length, room, key,
                                  sum->whole.thousands);
    v9x_soft_census_key(key, name, index, "ConvertKCycles");
    return v9x_soft_census_line(text, length, room, key,
                                sum->convert.thousands);
}

v9x_u32 v9x_soft_census_text(const V9X_SOFT_CENSUS *census, char *text,
                             v9x_u32 length, v9x_u32 room)
{
    const v9x_u32 none = 10ul; /* no digit in the key */
    char key[V9X_SOFT_CENSUS_KEY];
    v9x_u32 index;

    for (index = 0ul; index < V9X_SOFT_CENSUS_SIZES; ++index) {
        length = v9x_soft_census_sum_text(&census->size[index], "Size", index,
                                          text, length, room);
    }
    length = v9x_soft_census_sum_text(&census->alone, "Alone", none, text,
                                      length, room);
    length = v9x_soft_census_sum_text(&census->unreached, "Unreached", none,
                                      text, length, room);
    length = v9x_soft_census_sum_text(&census->outside, "Outside", none, text,
                                      length, room);
    for (index = 0ul; index < V9X_SOFT_CENSUS_CALLS; ++index) {
        v9x_soft_census_key(key, "Calls", index, "");
        length = v9x_soft_census_line(text, length, room, key,
                                      census->calls[index]);
    }
    return length;
}
