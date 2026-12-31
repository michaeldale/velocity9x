/*
 * The register window of the Radeons with a DCE 4 to 11 display engine, for
 * the palette of a carried 256-colour row (ati_gamma16.c), in LEAFCODE.
 * A palette fade loads the table many times a second, so the mapping, which
 * the mini-VDD makes once and keeps, is asked for once; the selector is
 * described on every call because the gamma ramp and the GDI engine share
 * it. As v9x_avivo_register_window (rv515_engine16.c).
 */
#include "velocity9x/hw16.h"
#include "velocity9x/leaf16.h"

/* runtime.asm, ati family only. */
extern unsigned short __far __pascal V9xPciReadEgBars(
    unsigned long __far *bar0, unsigned long __far *bar2);
extern unsigned short __far __pascal V9xPciReadSiBars(
    unsigned long __far *bar0, unsigned long __far *bar2);
extern unsigned short __far __pascal V9xPciReadViBars(
    unsigned long __far *bar0, unsigned long __far *bar5);
extern unsigned short __far __pascal V9xMiniEgMap(
    unsigned long bar2, unsigned long bar0, unsigned long __far *mmio,
    unsigned long __far *ring, unsigned long __far *ring_bytes);
extern unsigned short __far __pascal V9xMiniViMap(
    unsigned long bar5, unsigned long bar0, unsigned long __far *mmio,
    unsigned long __far *ring, unsigned long __far *ring_bytes);
extern unsigned short __far __pascal V9xEngineSelector(
    unsigned long linear_base, unsigned short limit);

extern const V9X_HW16_DEVICE v9x_si_oland_device;
extern const V9X_HW16_DEVICE v9x_cik_mullins_device;
extern const V9X_HW16_DEVICE v9x_vi_carrizo_device;

unsigned short V9X_LEAF_FAR v9x_dce_register_window(
    const V9X_HW16_DEVICE *device)
{
    static unsigned long linear = 0ul;
    unsigned long bar0 = 0ul;
    unsigned long registers = 0ul;
    unsigned long ring = 0ul;
    unsigned long bytes = 0ul;
    unsigned short mapped;

    if (device == 0) {
        return 0u;
    }
    if (linear == 0ul) {
        if (device->fill_engine_descriptor ==
                v9x_vi_carrizo_device.fill_engine_descriptor ||
            device->fill_engine_descriptor ==
                v9x_cik_mullins_device.fill_engine_descriptor) {
            mapped = V9xPciReadViBars(&bar0, &registers);
            if (mapped != 0u) {
                mapped = V9xMiniViMap(registers, bar0, &linear, &ring, &bytes);
            }
        } else if (device->fill_engine_descriptor ==
                   v9x_si_oland_device.fill_engine_descriptor) {
            mapped = V9xPciReadSiBars(&bar0, &registers);
            if (mapped != 0u) {
                mapped = V9xMiniViMap(registers, bar0, &linear, &ring, &bytes);
            }
        } else {
            mapped = V9xPciReadEgBars(&bar0, &registers);
            if (mapped != 0u) {
                mapped = V9xMiniEgMap(registers, bar0, &linear, &ring, &bytes);
            }
        }
        if (mapped == 0u) {
            linear = 0ul;
            return 0u;
        }
    }
    return V9xEngineSelector(linear, 0xffffu) != 0u ? 1u : 0u;
}
