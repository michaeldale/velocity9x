/*
 * The names, sizes and SHA-256 of the files GA102's 3D needs from its
 * owner; see include\velocity9x\ga102_files.h. Pure arithmetic, no I/O.
 */
#include "velocity9x/ga102_files.h"

static const struct v9x_ga102_file v9x_ga102_files[V9X_GA102_FILE_COUNT] = {
    { "nvdec", "scrubber.bin", 8704ul,
      { 0xabb38039ul, 0xf8195852ul, 0xa912fca6ul, 0x4b2e2c97ul,
        0xc17fa711ul, 0x97d57166ul, 0x190f0081ul, 0xd717afbdul } },
    { "acr", "ucode_ahesasc.bin", 57088ul,
      { 0xca69d947ul, 0xccfa5d29ul, 0xe45e5482ul, 0x5d0b6e9aul,
        0x41c591adul, 0x83784519ul, 0x568eb2edul, 0xa94daa0eul } },
    { "acr", "ucode_asb.bin", 28672ul,
      { 0x27ee1438ul, 0xff9eb11bul, 0x8ade47aful, 0xdebcecaaul,
        0x135c3e52ul, 0xe98e164bul, 0x3820d7deul, 0x0ecc2666ul } },
    { "gr", "fecs_bl.bin", 288ul,
      { 0xb1153ed2ul, 0xbb2c7b3bul, 0x19a2299dul, 0x6f9fda57ul,
        0x15b8b283ul, 0x3389ef07ul, 0xf8f268c4ul, 0x1f904233ul } },
    { "gr", "fecs_sig.bin", 2248ul,
      { 0xecb36698ul, 0x6095eeb5ul, 0xf7326bfaul, 0x21397b40ul,
        0x991d0615ul, 0xe80cdbeful, 0x7bb63691ul, 0xda93bcfcul } },
    { "gr", "gpccs_bl.bin", 288ul,
      { 0xaa2ad555ul, 0xbc8c8839ul, 0x6b3bcc6cul, 0xec9644ecul,
        0xd5b114c4ul, 0xb974b8f8ul, 0x87f572daul, 0x3287b22ful } },
    { "gr", "gpccs_sig.bin", 2248ul,
      { 0xc298ede1ul, 0xd14a589eul, 0x64760e67ul, 0x23bf826eul,
        0x00592a6dul, 0x235b4842ul, 0x2dc45f45ul, 0xcac390c8ul } },
    { "gr", "NET_img.bin", 146088ul,
      { 0x56b3b302ul, 0x589b9e3bul, 0xbb7d6ac8ul, 0xf5e36840ul,
        0xe4297773ul, 0xc3900779ul, 0xc27c0505ul, 0xc1e605d5ul } },
    { "sec2", "image.bin", 99584ul,
      { 0xe103b573ul, 0x12fdfc9aul, 0x8b6a9f67ul, 0xf8389b7dul,
        0xa0f214a5ul, 0xc478c289ul, 0x8e3fb434ul, 0xbde54dceul } },
    { "sec2", "desc.bin", 660ul,
      { 0x1fd6fd67ul, 0xdc81d975ul, 0xcb7b129eul, 0x2a405f61ul,
        0x009a6665ul, 0xb8faf747ul, 0xaeb1bfc5ul, 0xc1223701ul } },
    { "sec2", "sig.bin", 2248ul,
      { 0xd2485ddbul, 0xdaeca1f9ul, 0xa4cd4a49ul, 0xfc2bf19ful,
        0x4331f47aul, 0x1f86d1b9ul, 0x7cb9cf18ul, 0xc6407fe6ul } },
    { "sec2", "hs_bl_sig.bin", 1280ul,
      { 0x1e24000cul, 0x438e12a8ul, 0x5558aaabul, 0x86e514f8ul,
        0x14bdd89aul, 0x4ee294ddul, 0x3425eb27ul, 0xa32ab436ul } }
};

/* FIPS 180-4, 4.2.2. */
static const v9x_u32 v9x_ga102_sha256_k[64] = {
    0x428a2f98ul, 0x71374491ul, 0xb5c0fbcful, 0xe9b5dba5ul,
    0x3956c25bul, 0x59f111f1ul, 0x923f82a4ul, 0xab1c5ed5ul,
    0xd807aa98ul, 0x12835b01ul, 0x243185beul, 0x550c7dc3ul,
    0x72be5d74ul, 0x80deb1feul, 0x9bdc06a7ul, 0xc19bf174ul,
    0xe49b69c1ul, 0xefbe4786ul, 0x0fc19dc6ul, 0x240ca1ccul,
    0x2de92c6ful, 0x4a7484aaul, 0x5cb0a9dcul, 0x76f988daul,
    0x983e5152ul, 0xa831c66dul, 0xb00327c8ul, 0xbf597fc7ul,
    0xc6e00bf3ul, 0xd5a79147ul, 0x06ca6351ul, 0x14292967ul,
    0x27b70a85ul, 0x2e1b2138ul, 0x4d2c6dfcul, 0x53380d13ul,
    0x650a7354ul, 0x766a0abbul, 0x81c2c92eul, 0x92722c85ul,
    0xa2bfe8a1ul, 0xa81a664bul, 0xc24b8b70ul, 0xc76c51a3ul,
    0xd192e819ul, 0xd6990624ul, 0xf40e3585ul, 0x106aa070ul,
    0x19a4c116ul, 0x1e376c08ul, 0x2748774cul, 0x34b0bcb5ul,
    0x391c0cb3ul, 0x4ed8aa4aul, 0x5b9cca4ful, 0x682e6ff3ul,
    0x748f82eeul, 0x78a5636ful, 0x84c87814ul, 0x8cc70208ul,
    0x90befffaul, 0xa4506cebul, 0xbef9a3f7ul, 0xc67178f2ul
};

const struct v9x_ga102_file *v9x_ga102_file(v9x_u32 index)
{
    if (index >= V9X_GA102_FILE_COUNT) {
        return 0;
    }
    return &v9x_ga102_files[index];
}

static v9x_u32 v9x_ga102_ror(v9x_u32 value, unsigned int count)
{
    return (value >> count) | (value << (32u - count));
}

/* FIPS 180-4, 6.2.2, on sha->block. */
static void v9x_ga102_sha256_block(struct v9x_ga102_sha256 *sha)
{
    v9x_u32 w[64];
    v9x_u32 v[8];
    v9x_u32 first;
    v9x_u32 second;
    v9x_u32 index;
    v9x_u32 step;

    for (index = 0ul; index < 16ul; ++index) {
        w[index] = ((v9x_u32)sha->block[index * 4ul] << 24) |
                   ((v9x_u32)sha->block[index * 4ul + 1ul] << 16) |
                   ((v9x_u32)sha->block[index * 4ul + 2ul] << 8) |
                   (v9x_u32)sha->block[index * 4ul + 3ul];
    }
    for (index = 16ul; index < 64ul; ++index) {
        first = w[index - 15ul];
        second = w[index - 2ul];
        w[index] = w[index - 16ul] + w[index - 7ul] +
                   (v9x_ga102_ror(first, 7u) ^ v9x_ga102_ror(first, 18u) ^
                    (first >> 3)) +
                   (v9x_ga102_ror(second, 17u) ^
                    v9x_ga102_ror(second, 19u) ^ (second >> 10));
    }
    for (index = 0ul; index < 8ul; ++index) {
        v[index] = sha->state[index];
    }
    for (index = 0ul; index < 64ul; ++index) {
        first = v[7] +
                (v9x_ga102_ror(v[4], 6u) ^ v9x_ga102_ror(v[4], 11u) ^
                 v9x_ga102_ror(v[4], 25u)) +
                ((v[4] & v[5]) ^ (~v[4] & v[6])) +
                v9x_ga102_sha256_k[index] + w[index];
        second = (v9x_ga102_ror(v[0], 2u) ^ v9x_ga102_ror(v[0], 13u) ^
                  v9x_ga102_ror(v[0], 22u)) +
                 ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
        for (step = 7ul; step != 0ul; --step) {
            v[step] = v[step - 1ul];
        }
        v[4] += first;
        v[0] = first + second;
    }
    for (index = 0ul; index < 8ul; ++index) {
        sha->state[index] += v[index];
    }
}

void v9x_ga102_sha256_init(struct v9x_ga102_sha256 *sha)
{
    /* FIPS 180-4, 5.3.3. */
    static const v9x_u32 start[8] = {
        0x6a09e667ul, 0xbb67ae85ul, 0x3c6ef372ul, 0xa54ff53aul,
        0x510e527ful, 0x9b05688cul, 0x1f83d9abul, 0x5be0cd19ul
    };
    v9x_u32 index;

    for (index = 0ul; index < 8ul; ++index) {
        sha->state[index] = start[index];
    }
    sha->bytes = 0ul;
}

void v9x_ga102_sha256_add(struct v9x_ga102_sha256 *sha, const v9x_u8 *data,
                          v9x_u32 bytes)
{
    v9x_u32 index;

    for (index = 0ul; index < bytes; ++index) {
        sha->block[sha->bytes & 63ul] = data[index];
        ++sha->bytes;
        if ((sha->bytes & 63ul) == 0ul) {
            v9x_ga102_sha256_block(sha);
        }
    }
}

void v9x_ga102_sha256_end(struct v9x_ga102_sha256 *sha, v9x_u32 digest[8])
{
    /* The length is in bits, in eight bytes; ours fits four and a bit. */
    v9x_u32 high = sha->bytes >> 29;
    v9x_u32 low = sha->bytes << 3;
    v9x_u8 pad = 0x80u;
    v9x_u8 length[8];
    v9x_u32 index;

    for (index = 0ul; index < 4ul; ++index) {
        length[index] = (v9x_u8)((high >> (24ul - index * 8ul)) & 0xfful);
        length[index + 4ul] =
            (v9x_u8)((low >> (24ul - index * 8ul)) & 0xfful);
    }
    v9x_ga102_sha256_add(sha, &pad, 1ul);
    pad = 0u;
    while ((sha->bytes & 63ul) != 56ul) {
        v9x_ga102_sha256_add(sha, &pad, 1ul);
    }
    v9x_ga102_sha256_add(sha, length, 8ul);
    for (index = 0ul; index < 8ul; ++index) {
        digest[index] = sha->state[index];
    }
}

v9x_u16 v9x_ga102_file_check(const struct v9x_ga102_file *file,
                             const v9x_u8 *data, v9x_u32 bytes)
{
    struct v9x_ga102_sha256 sha;
    v9x_u32 digest[8];
    v9x_u32 index;

    if (bytes != file->bytes) {
        return V9X_GA102_FILE_WRONG_SIZE;
    }
    v9x_ga102_sha256_init(&sha);
    v9x_ga102_sha256_add(&sha, data, bytes);
    v9x_ga102_sha256_end(&sha, digest);
    for (index = 0ul; index < 8ul; ++index) {
        if (digest[index] != file->sha256[index]) {
            return V9X_GA102_FILE_WRONG_CONTENT;
        }
    }
    return V9X_GA102_FILE_GOOD;
}
