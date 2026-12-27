#include <stdio.h>
#include <string.h>

#include "velocity9x/ga102_files.h"

/*
 * The check of the files a GA102's owner supplies
 * (src\chipsets\nvidia\ga102\ga102_files.c): SHA-256 against FIPS 180-4's
 * published examples, and the table's own sums.
 */

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

static int digest_is(const char *text, v9x_u32 repeat, v9x_u32 step,
                     const v9x_u32 *expected)
{
    struct v9x_ga102_sha256 sha;
    v9x_u32 digest[8];
    v9x_u32 length = (v9x_u32)strlen(text);
    v9x_u32 at;
    v9x_u32 part;

    v9x_ga102_sha256_init(&sha);
    for (; repeat != 0ul; --repeat) {
        for (at = 0ul; at < length; at += part) {
            part = length - at < step ? length - at : step;
            v9x_ga102_sha256_add(&sha, (const v9x_u8 *)text + at, part);
        }
    }
    v9x_ga102_sha256_end(&sha, digest);
    return memcmp(digest, expected, sizeof digest) == 0;
}

static void test_sha256(void)
{
    static const v9x_u32 empty[8] = {
        0xe3b0c442ul, 0x98fc1c14ul, 0x9afbf4c8ul, 0x996fb924ul,
        0x27ae41e4ul, 0x649b934cul, 0xa495991bul, 0x7852b855ul
    };
    static const v9x_u32 abc[8] = {
        0xba7816bful, 0x8f01cfeaul, 0x414140deul, 0x5dae2223ul,
        0xb00361a3ul, 0x96177a9cul, 0xb410ff61ul, 0xf20015adul
    };
    static const v9x_u32 two_blocks[8] = {
        0x248d6a61ul, 0xd20638b8ul, 0xe5c02693ul, 0x0c3e6039ul,
        0xa33ce459ul, 0x64ff2167ul, 0xf6ecedd4ul, 0x19db06c1ul
    };
    static const v9x_u32 million[8] = {
        0xcdc76e5cul, 0x9914fb92ul, 0x81a1c7e2ul, 0x84d73e67ul,
        0xf1809a48ul, 0xa497200eul, 0x046d39ccul, 0xc7112cd0ul
    };
    static const char *const long_text =
        "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";

    CHECK(digest_is("", 1ul, 1ul, empty));
    CHECK(digest_is("abc", 1ul, 3ul, abc));
    CHECK(digest_is(long_text, 1ul, 56ul, two_blocks));
    CHECK(digest_is(long_text, 1ul, 5ul, two_blocks));
    CHECK(digest_is("aaaaaaaaaa", 100000ul, 7ul, million));
}

static void test_table(void)
{
    const struct v9x_ga102_file *file;
    v9x_u32 total = 0ul;
    v9x_u32 largest = 0ul;
    v9x_u32 index;
    v9x_u32 other;

    for (index = 0ul; index < V9X_GA102_FILE_COUNT; ++index) {
        file = v9x_ga102_file(index);
        CHECK(file != 0);
        if (file == 0) {
            return;
        }
        total += file->bytes;
        largest = file->bytes > largest ? file->bytes : largest;
        for (other = 0ul; other < index; ++other) {
            CHECK(strcmp(file->name, v9x_ga102_file(other)->name) != 0);
        }
    }
    CHECK(total == 349396ul);
    CHECK(largest == V9X_GA102_FILE_MAX_BYTES);
    CHECK(v9x_ga102_file(V9X_GA102_FILE_COUNT) == 0);
}

static void test_check(void)
{
    static const struct v9x_ga102_file abc = {
        "x", "abc.bin", 3ul,
        { 0xba7816bful, 0x8f01cfeaul, 0x414140deul, 0x5dae2223ul,
          0xb00361a3ul, 0x96177a9cul, 0xb410ff61ul, 0xf20015adul }
    };

    CHECK(v9x_ga102_file_check(&abc, (const v9x_u8 *)"abc", 3ul) ==
          V9X_GA102_FILE_GOOD);
    CHECK(v9x_ga102_file_check(&abc, (const v9x_u8 *)"abd", 3ul) ==
          V9X_GA102_FILE_WRONG_CONTENT);
    CHECK(v9x_ga102_file_check(&abc, (const v9x_u8 *)"abc", 2ul) ==
          V9X_GA102_FILE_WRONG_SIZE);
    CHECK(v9x_ga102_file_check(&abc, (const v9x_u8 *)"abcd", 4ul) ==
          V9X_GA102_FILE_WRONG_SIZE);
}

unsigned int v9x_run_ga102_files_tests(void)
{
    failures = 0u;
    test_sha256();
    test_table();
    test_check();
    return failures;
}
