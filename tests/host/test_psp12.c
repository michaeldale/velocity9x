/*
 * The Cezanne's PSP: payload cuts, frames, commands and addresses
 * (psp12.c), against what V9XRNPS loaded on M-VEYK4N
 * (docs\decisions\2026-12-06-cezanne-psp-ring.md).
 *
 * Measured: each entry's type and size, in order, are boot 63's Fw<n>Type
 * and Fw<n>Bytes (V9XRNPS-b63-gfx.INI), all ten answered status 0; the
 * SDMA payload's offset and the RLC restore lists' offsets are the
 * record's. The other payload offsets (100h, the array offset every
 * green_sardine header carries) are from the headers themselves. The TMR
 * addresses and the write pointer after SETUP_TMR are boot 63's
 * TmrLow/High, TmrSystemLow/High and Msg67AfterTmr.
 */
#include <stdio.h>

#include "velocity9x/cezanne_microcode.h"
#include "velocity9x/psp12.h"
#include "velocity9x/vi_sdma.h"

static unsigned int psp12_failures = 0u;

#define PSPCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #expression); \
        ++psp12_failures; \
    } \
} while (0)

/* Per entry: type, bytes (boot 63), image, byte offset into the image. */
static const v9x_u32 measured[V9X_PSP12_LOAD_COUNT][4] = {
    { 9ul,  0x04300ul, V9X_PSP12_IMAGE_SDMA, 0x00100ul },
    { 3ul,  0x08e00ul, V9X_PSP12_IMAGE_CE,   0x00100ul },
    { 2ul,  0x14e00ul, V9X_PSP12_IMAGE_PFP,  0x00100ul },
    { 1ul,  0x10e00ul, V9X_PSP12_IMAGE_ME,   0x00100ul },
    { 4ul,  0x41340ul, V9X_PSP12_IMAGE_MEC,  0x00100ul },
    { 5ul,  0x00380ul, V9X_PSP12_IMAGE_MEC,  0x41440ul },
    { 22ul, 0x00250ul, V9X_PSP12_IMAGE_RLC,  0x068d0ul },
    { 20ul, 0x00a00ul, V9X_PSP12_IMAGE_RLC,  0x06b20ul },
    { 21ul, 0x026d8ul, V9X_PSP12_IMAGE_RLC,  0x07520ul },
    { 8ul,  0x04200ul, V9X_PSP12_IMAGE_RLC,  0x00100ul }
};

static void psp12_images(struct v9x_psp12_image *images)
{
    images[V9X_PSP12_IMAGE_SDMA].dwords = v9x_cezanne_sdma_image;
    images[V9X_PSP12_IMAGE_SDMA].count = V9X_CEZANNE_SDMA_IMAGE_DWORDS;
    images[V9X_PSP12_IMAGE_CE].dwords = v9x_cezanne_ce_image;
    images[V9X_PSP12_IMAGE_CE].count = V9X_CEZANNE_CE_IMAGE_DWORDS;
    images[V9X_PSP12_IMAGE_PFP].dwords = v9x_cezanne_pfp_image;
    images[V9X_PSP12_IMAGE_PFP].count = V9X_CEZANNE_PFP_IMAGE_DWORDS;
    images[V9X_PSP12_IMAGE_ME].dwords = v9x_cezanne_me_image;
    images[V9X_PSP12_IMAGE_ME].count = V9X_CEZANNE_ME_IMAGE_DWORDS;
    images[V9X_PSP12_IMAGE_MEC].dwords = v9x_cezanne_mec_image;
    images[V9X_PSP12_IMAGE_MEC].count = V9X_CEZANNE_MEC_IMAGE_DWORDS;
    images[V9X_PSP12_IMAGE_RLC].dwords = v9x_cezanne_rlc_image;
    images[V9X_PSP12_IMAGE_RLC].count = V9X_CEZANNE_RLC_IMAGE_DWORDS;
}

static void test_psp12_load_list(void)
{
    struct v9x_psp12_image images[V9X_PSP12_IMAGE_COUNT];
    struct v9x_psp12_fw entries[V9X_PSP12_LOAD_COUNT];
    v9x_u32 total;
    unsigned int index;

    psp12_images(images);
    PSPCHECK(v9x_psp12_load_list(images, entries) == V9X_PSP12_LOAD_COUNT);

    total = 0ul;
    for (index = 0u; index < V9X_PSP12_LOAD_COUNT; ++index) {
        const struct v9x_psp12_image *image = &images[measured[index][2]];

        PSPCHECK(entries[index].type == measured[index][0]);
        PSPCHECK(entries[index].bytes == measured[index][1]);
        PSPCHECK(entries[index].payload ==
                 image->dwords + measured[index][3] / 4ul);
        total += entries[index].bytes;
    }

    /* Boot 63's GfxBytes less its 100-byte table: the payloads alone. */
    PSPCHECK(total == 0x7b94cul - 100ul);
}

/* A header that lies is refused, and nothing is loaded. */
static void test_psp12_bad_headers(void)
{
    static v9x_u32 copy[V9X_CEZANNE_RLC_IMAGE_DWORDS];
    struct v9x_psp12_image images[V9X_PSP12_IMAGE_COUNT];
    struct v9x_psp12_fw entries[V9X_PSP12_LOAD_COUNT];
    v9x_u32 index;

    psp12_images(images);
    for (index = 0ul; index < V9X_CEZANNE_RLC_IMAGE_DWORDS; ++index) {
        copy[index] = v9x_cezanne_rlc_image[index];
    }
    images[V9X_PSP12_IMAGE_RLC].dwords = copy;

    /* An SRM list running past the end of the file. */
    copy[0x94ul / 4ul] = 0x10000ul;
    PSPCHECK(v9x_psp12_load_list(images, entries) == 0u);
    copy[0x94ul / 4ul] = v9x_cezanne_rlc_image[0x94ul / 4ul];

    /* A v2.0 RLC header carries no restore lists. */
    copy[0x08ul / 4ul] = 0x00000002ul;
    PSPCHECK(v9x_psp12_load_list(images, entries) == 0u);
    copy[0x08ul / 4ul] = v9x_cezanne_rlc_image[0x08ul / 4ul];

    /* A truncated array: size_bytes no longer matches. */
    images[V9X_PSP12_IMAGE_RLC].count -= 1ul;
    PSPCHECK(v9x_psp12_load_list(images, entries) == 0u);
    images[V9X_PSP12_IMAGE_RLC].count += 1ul;

    /* An empty MEC image. */
    images[V9X_PSP12_IMAGE_RLC].dwords = v9x_cezanne_rlc_image;
    images[V9X_PSP12_IMAGE_MEC].count = 0ul;
    PSPCHECK(v9x_psp12_load_list(images, entries) == 0u);

    /* The untouched set still cuts. */
    psp12_images(images);
    PSPCHECK(v9x_psp12_load_list(images, entries) == V9X_PSP12_LOAD_COUNT);
}

static void test_psp12_addresses(void)
{
    struct v9x_soc15_addr address;

    /* Boot 63: the TMR at carve-out 64 MiB. */
    v9x_soc15_vram_mc(0x0000f400ul, 0x04000000ul, &address);
    PSPCHECK(address.lo == 0x04000000ul && address.hi == 0x000000f4ul);
    v9x_soc15_vram_pa(0x000007f0ul, 0x04000000ul, &address);
    PSPCHECK(address.lo == 0xf4000000ul && address.hi == 0x00000007ul);

    /* Boot 86's page-table base: carve-out 76 MiB + 16 KiB. */
    v9x_soc15_vram_pa(0x000007f0ul, 0x04c04000ul, &address);
    PSPCHECK(address.lo == 0xf4c04000ul && address.hi == 0x00000007ul);

    /* The carry into the high half. */
    v9x_soc15_vram_pa(0x000007fful, 0x01000000ul, &address);
    PSPCHECK(address.lo == 0x00000000ul && address.hi == 0x00000008ul);

    /* Bits above the 24-bit field are not the address's. */
    v9x_soc15_vram_mc(0xff00f400ul, 0ul, &address);
    PSPCHECK(address.lo == 0ul && address.hi == 0x000000f4ul);
}

static void test_psp12_ring(void)
{
    struct v9x_soc15_addr cmd;
    struct v9x_soc15_addr fence;
    v9x_u32 frame[V9X_PSP12_FRAME_DWORDS];
    unsigned int index;

    /* Boot 63: C2PMSG_67 read 10h after SETUP_TMR, the first frame. */
    PSPCHECK(v9x_psp12_next_wptr(0ul) == 0x10ul);
    PSPCHECK(v9x_psp12_next_wptr(0x3f0ul) == 0ul);

    PSPCHECK(v9x_psp12_ctrl_ok(0x80000000ul));
    PSPCHECK(!v9x_psp12_ctrl_ok(0x00000000ul));
    PSPCHECK(!v9x_psp12_ctrl_ok(0x80000001ul));
    /* Bits 30:16 echo the command and do not make it fail. */
    PSPCHECK(v9x_psp12_ctrl_ok(0x80020000ul));

    for (index = 0u; index < V9X_PSP12_FRAME_DWORDS; ++index) {
        frame[index] = 0xccccccccul;
    }
    cmd.lo = 0x04801000ul;
    cmd.hi = 0xf4ul;
    fence.lo = 0x04802000ul;
    fence.hi = 0xf4ul;
    v9x_psp12_frame(frame, &cmd, &fence, 3ul);
    PSPCHECK(frame[0] == 0x04801000ul && frame[1] == 0xf4ul);
    PSPCHECK(frame[2] == 0ul);
    PSPCHECK(frame[3] == 0x04802000ul && frame[4] == 0xf4ul);
    PSPCHECK(frame[5] == 3ul);
    for (index = 6u; index < V9X_PSP12_FRAME_DWORDS; ++index) {
        PSPCHECK(frame[index] == 0ul);
    }
}

static void test_psp12_commands(void)
{
    struct v9x_soc15_addr tmr;
    struct v9x_soc15_addr tmr_system;
    struct v9x_soc15_addr fw;
    v9x_u32 cmd[V9X_PSP12_CMD_DWORDS];
    unsigned int index;
    unsigned int nonzero;

    for (index = 0u; index < V9X_PSP12_CMD_DWORDS; ++index) {
        cmd[index] = 0xccccccccul;
    }
    v9x_soc15_vram_mc(0xf400ul, 0x04000000ul, &tmr);
    v9x_soc15_vram_pa(0x7f0ul, 0x04000000ul, &tmr_system);
    v9x_psp12_cmd_setup_tmr(cmd, &tmr, &tmr_system);

    /* The probe's PS_Setup_Tmr: cmd_id at +8, the fields from +28. */
    PSPCHECK(cmd[2] == 5ul);
    PSPCHECK(cmd[7] == 0x04000000ul && cmd[8] == 0xf4ul);
    PSPCHECK(cmd[9] == 0x00400000ul);
    PSPCHECK(cmd[10] == 2ul);
    PSPCHECK(cmd[11] == 0xf4000000ul && cmd[12] == 7ul);
    nonzero = 0u;
    for (index = 0u; index < V9X_PSP12_CMD_DWORDS; ++index) {
        if (cmd[index] != 0ul) {
            ++nonzero;
        }
    }
    PSPCHECK(nonzero == 7u);

    fw.lo = 0x04900000ul;
    fw.hi = 0xf4ul;
    v9x_psp12_cmd_load_ip_fw(cmd, &fw, 0x4300ul, V9X_PSP12_FW_SDMA0);
    PSPCHECK(cmd[2] == 6ul);
    PSPCHECK(cmd[7] == 0x04900000ul && cmd[8] == 0xf4ul);
    PSPCHECK(cmd[9] == 0x4300ul && cmd[10] == 9ul);
    PSPCHECK(cmd[11] == 0ul && cmd[12] == 0ul);
    PSPCHECK(cmd[V9X_PSP12_RESP_STATUS] == 0ul);
}

/*
 * The TMR's place in the carve-out: right below the CP's window
 * (vi_sdma.h, 240 MiB), on the PSP's alignment, so the DirectDraw heap
 * can run from the framebuffer up to it (cezanne_engine16.c's map_bytes)
 * rather than stop at 64 MiB. GTA San Andreas quit with VBE's 48 MiB
 * mapped as 16 (docs\issues\2026-12-19-cezanne-gta-sa-quits-before-
 * menu.md).
 */
static void test_psp12_tmr_place(void)
{
    /* Through a volatile: an all-constant check is unreachable code to
     * Watcom. */
    volatile v9x_u32 tmr = V9X_PSP12_TMR_CARVEOUT_OFFSET;

    PSPCHECK(tmr + V9X_PSP12_TMR_BYTES == V9X_VI_RING_WINDOW_OFFSET);
    PSPCHECK((tmr % V9X_PSP12_TMR_ALIGN) == 0ul);
    PSPCHECK(tmr > 0x04000000ul);
}

unsigned int v9x_run_psp12_tests(void)
{
    test_psp12_tmr_place();
    test_psp12_load_list();
    test_psp12_bad_headers();
    test_psp12_addresses();
    test_psp12_ring();
    test_psp12_commands();
    if (psp12_failures == 0u) {
        printf("psp12: ok\n");
    }
    return psp12_failures;
}
