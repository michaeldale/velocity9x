/*
 * The nvidia family's gamma hook bodies, in LEAFCODE (leaf16.h): _TEXT has
 * no room for them, so nvidia_hw16.c keeps near stubs, as ati_gamma16.c's
 * family does. This module calls nothing.
 *
 * The GeForce 9500 GT (G96) only, through the VGA DAC's ports. In the modes
 * its BIOS sets, the head scans out through the VGA emulation
 * (include\velocity9x\nv50_crtc.h), and on M-AM8SGR's card the DAC read
 * back as a ramp from 0 to 255 under a 1280x1024x32 desktop, took what was
 * written and gave it back (docs\issues\
 * 2026-12-03-github-39-nvidia-no-gamma-ramp.md). A ramp there is what the
 * BIOS loads for a table the pixels go through; under a table they do not go
 * through, the HP t630's held an old 256-colour palette.
 *
 * Every other row claims no gamma until its own DAC has been read so: the
 * GeForce 210 has the same emulation and was not measured, the RIVA 128 and
 * the FX 5200 have a RAMDAC with a bypass, and the GT 630 and the RTX 3080
 * another display engine.
 */
#include "velocity9x/hw16.h"
#include "velocity9x/leaf16.h"

/* The DAC's ports: an index to write or to read from, and the data, red,
 * green and blue in turn, the index stepping after each three. */
#define V9X_NVIDIA_DAC_READ     0x03c7u
#define V9X_NVIDIA_DAC_WRITE    0x03c8u
#define V9X_NVIDIA_DAC_DATA     0x03c9u
#define V9X_NVIDIA_DAC_LAST     255u
#define V9X_NVIDIA_DAC_FULL     0xffu

/* The host test (test_hw16_modes.c) builds this module flat, with a DAC of
 * its own behind these two. */
#if defined(__WATCOMC__) && defined(_M_I86)
static void v9x_nvidia_port_out(unsigned short port, unsigned char value);
#pragma aux v9x_nvidia_port_out = "out dx,al" parm [dx] [al] modify exact []
static unsigned char v9x_nvidia_port_in(unsigned short port);
#pragma aux v9x_nvidia_port_in = "in al,dx" parm [dx] value [al] \
    modify exact [al]
#else
extern void v9x_nvidia_port_out(unsigned short port, unsigned char value);
extern unsigned char v9x_nvidia_port_in(unsigned short port);
#endif

extern const V9X_HW16_DEVICE v9x_g96_device;

unsigned short V9X_LEAF_FAR v9x_nvidia_gamma_device_leaf(
    const V9X_HW16_DEVICE *device)
{
    return device == &v9x_g96_device;
}

/*
 * Whether an entry holds eight bits or six: the last one is set to all ones
 * and read back, 3Fh from a DAC of six. It ends up as the ramp's own last
 * entry a moment later. The BIOS picks the width with the mode, and the one
 * card measured had eight.
 */
static unsigned short v9x_nvidia_dac_shift(void)
{
    unsigned char red;

    v9x_nvidia_port_out(V9X_NVIDIA_DAC_WRITE, V9X_NVIDIA_DAC_LAST);
    v9x_nvidia_port_out(V9X_NVIDIA_DAC_DATA, V9X_NVIDIA_DAC_FULL);
    v9x_nvidia_port_out(V9X_NVIDIA_DAC_DATA, V9X_NVIDIA_DAC_FULL);
    v9x_nvidia_port_out(V9X_NVIDIA_DAC_DATA, V9X_NVIDIA_DAC_FULL);
    v9x_nvidia_port_out(V9X_NVIDIA_DAC_READ, V9X_NVIDIA_DAC_LAST);
    red = v9x_nvidia_port_in(V9X_NVIDIA_DAC_DATA);
    (void)v9x_nvidia_port_in(V9X_NVIDIA_DAC_DATA);
    (void)v9x_nvidia_port_in(V9X_NVIDIA_DAC_DATA);
    return red == V9X_NVIDIA_DAC_FULL ? 0u : 2u;
}

unsigned short V9X_LEAF_FAR v9x_nvidia_load_gamma_leaf(
    const unsigned char *table)
{
    unsigned short shift;
    unsigned short index;

    if (table == 0) {
        return 0u;
    }
    shift = v9x_nvidia_dac_shift();
    v9x_nvidia_port_out(V9X_NVIDIA_DAC_WRITE, 0u);
    for (index = 0u; index < 256u; ++index) {
        v9x_nvidia_port_out(V9X_NVIDIA_DAC_DATA,
                            (unsigned char)(table[index] >> shift));
        v9x_nvidia_port_out(V9X_NVIDIA_DAC_DATA,
                            (unsigned char)(table[256u + index] >> shift));
        v9x_nvidia_port_out(V9X_NVIDIA_DAC_DATA,
                            (unsigned char)(table[512u + index] >> shift));
    }
    return 1u;
}
