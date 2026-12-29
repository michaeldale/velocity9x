/*
 * The ATI Mach64 / Rage pure-policy backend.
 *
 * Two chips, one family, dispatched at run time by PCI id - the shape the S3
 * family proved at phase 8. They are three years apart deliberately: the
 * Mach64 VT2 is what 86Box can emulate, and the Rage Mobility-M is the
 * physical target. One binary serves both because the Mach64 GUI register set
 * is common across GX, CT, VT and Rage, so what the emulated part validates
 * about the command stream is true of the real one.
 *
 * What it does NOT validate is anything timing- or panel-related; see
 * docs\decisions\2026-08-16-ati-mach64-hardware-audit.md.
 *
 * The hardware-facing half lives in src\chipsets\ati\. This half is I/O-free
 * and host-tested, as backend.h requires.
 */
#ifndef VELOCITY9X_ATI_MACH64_H
#define VELOCITY9X_ATI_MACH64_H

#include "velocity9x/backend.h"

#define V9X_PCI_VENDOR_ATI ((v9x_u16)0x1002u)

/*
 * Device ids are an ASCII pair, which is also what CONFIG_CHIP_ID's low word
 * returns - 'VT', 'LM' and 'GW'. That makes the chip id register a free cross-check
 * that the driver is talking to the register window it thinks it is.
 *
 * The three chips this family has run on. The aliases bound to them - the
 * VT3/VT4, the Rage II class and the Rage Pro class, none run anywhere - are
 * listed in ati_backend.c's probe table and in the manifest.
 */
#define V9X_PCI_DEVICE_MACH64_VT2       ((v9x_u16)0x5654u)
#define V9X_PCI_DEVICE_RAGE_MOBILITY_M  ((v9x_u16)0x4c4du)
/* 'GW', a Rage II-class 264GT2C: the Mobility's register window and 2D
 * engine, no triangle setup engine; see rage_iic_hw16.c. */
#define V9X_PCI_DEVICE_RAGE_IIC         ((v9x_u16)0x4757u)
/* 'PF', a Rage 128 Pro: not a Mach64 at all, tier-0 with no engine; see
 * rage128_hw16.c. */
#define V9X_PCI_DEVICE_RAGE128_PF       ((v9x_u16)0x5046u)
/* A Radeon HD 5450 (Evergreen "Cedar"): no 2D engine, tier-0 with no hook;
 * see cedar_hw16.c. */
#define V9X_PCI_DEVICE_CEDAR_68F9       ((v9x_u16)0x68F9u)
/* The same Cedar as the HD 7350; not run (docs\decisions\
 * 2026-12-15-eleven-sibling-ids-claimed-unrun.md). */
#define V9X_PCI_DEVICE_CEDAR_68FA       ((v9x_u16)0x68FAu)
/* A Radeon HD 7470 (Caicos): Cedar's DMA engine and display, a row in
 * cedar_hw16.c. */
#define V9X_PCI_DEVICE_CAICOS_6778      ((v9x_u16)0x6778u)
/* The same Caicos as the HD 6450; not run (the same record). */
#define V9X_PCI_DEVICE_CAICOS_6779      ((v9x_u16)0x6779u)
/* A Radeon HD 5770 (Juniper): another row in cedar_hw16.c. */
#define V9X_PCI_DEVICE_JUNIPER_68B8     ((v9x_u16)0x68B8u)
/* A Radeon HD 5570 (Redwood PRO): another row in cedar_hw16.c. */
#define V9X_PCI_DEVICE_REDWOOD_68D9     ((v9x_u16)0x68D9u)
/* A Radeon HD 7570 (Turks PRO, BTC): another row in cedar_hw16.c, which
 * the HAL tells apart by this id (V9X_DD_ENGINE.pci_device). */
#define V9X_PCI_DEVICE_TURKS_675D       ((v9x_u16)0x675Du)
/* The AMD C-50's Radeon HD 6250 (Wrestler, Linux's CHIP_PALM): Cedar's row
 * and numbers in cedar_hw16.c, which the HAL tells apart by this id for its
 * microcode and memory registers; surveyed, not run (docs\decisions\
 * 2026-12-28-hd6250-palm-from-a-survey.md). */
#define V9X_PCI_DEVICE_PALM_9804        ((v9x_u16)0x9804u)
/* The A10-5700's Radeon HD 7660D (Trinity, Linux's CHIP_ARUBA): Evergreen's
 * DMA engine and display controller, a row in cedar_hw16.c. */
#define V9X_PCI_DEVICE_TRINITY_9901     ((v9x_u16)0x9901u)
/* AMD Carrizo (Radeon R7E, GCN 3), the GX-420GI's GPU: tier-0 with no
 * hook; see carrizo_hw16.c. */
#define V9X_PCI_DEVICE_CARRIZO_9874     ((v9x_u16)0x9874u)
/* AMD Mullins (Radeon R3E, GCN 2), the GX-412HC's GPU: Carrizo's SDMA
 * engine with its own microcode; see mullins_hw16.c. */
#define V9X_PCI_DEVICE_MULLINS_9854     ((v9x_u16)0x9854u)
/* The same Mullins as the A4-6210's Radeon R3; surveyed, not run (docs\
 * decisions\2026-12-24-mullins-9850-a4-6210.md). */
#define V9X_PCI_DEVICE_MULLINS_9850     ((v9x_u16)0x9850u)
/* AMD Oland XT (GCN 1): SI's DMA engine through Carrizo's engine type; see
 * oland_hw16.c. Read from W9QI0DAD's Dell board (subsystem 1028:2120). */
#define V9X_PCI_DEVICE_OLAND_6610       ((v9x_u16)0x6610u)
/* Its alias, Oland 6611 (HD 8570 / R7 240): the full six-CU die, two RBs
 * and the 6610's 4 KiB row, read from M-BXMFA8's Dell board by V9XSIMM
 * (docs\decisions\2026-11-20-oland-6611-survey.md). */
#define V9X_PCI_DEVICE_OLAND_6611       ((v9x_u16)0x6611u)
/* Three more GCN 1 chips on the Oland's row and identity, claimed unrun
 * from DOS surveys (GitHub issue 15): FirePro W4100 (Cape Verde), W7000
 * (Pitcairn) and W9000 (Tahiti). The HAL tells them apart by device id
 * (docs\decisions\
 * 2026-11-28-si-cape-verde-pitcairn-tahiti-from-surveys.md). */
#define V9X_PCI_DEVICE_VERDE_682C       ((v9x_u16)0x682Cu)
#define V9X_PCI_DEVICE_PITCAIRN_6808    ((v9x_u16)0x6808u)
#define V9X_PCI_DEVICE_TAHITI_6780      ((v9x_u16)0x6780u)
/* The Radeon X1200 IGP (RS690): the Radeon 2D engine behind DirectDraw;
 * see rs690_hw16.c. */
#define V9X_PCI_DEVICE_RS690_791F       ((v9x_u16)0x791Fu)
/* The Radeon HD 2600 XT (RV630, R6xx): the DMA engine behind DirectDraw;
 * see cedar_hw16.c's R6xx row. */
#define V9X_PCI_DEVICE_RV630_9588       ((v9x_u16)0x9588u)
#define V9X_PCI_DEVICE_RV610_94C3       ((v9x_u16)0x94C3u)
/* The Mobility Radeon HD 4200 (RS880M IGP): the same R6xx row. */
#define V9X_PCI_DEVICE_RS880M_9712      ((v9x_u16)0x9712u)
/* The Radeon HD 4670 (RV730 XT, R7xx): the R6xx row's DMA engine and flips,
 * with the three register differences in r6_dma.h. */
#define V9X_PCI_DEVICE_RV730_9490       ((v9x_u16)0x9490u)
/* The Mobility Radeon HD 4570 (M92, an RV710): R7xx as the RV730. */
#define V9X_PCI_DEVICE_M92_9553         ((v9x_u16)0x9553u)
/* The Radeon 9250 (RV280, R200 class): VBE modes and the screen shadow;
 * see rv280_hw16.c. The 9200SE (5964) is its alias. */
#define V9X_PCI_DEVICE_RV280_5960       ((v9x_u16)0x5960u)
/* The Radeon X1300 (RV515, R500 class): VBE modes and the screen shadow,
 * no engine yet; see rv515_hw16.c. */
#define V9X_PCI_DEVICE_RV515_7146       ((v9x_u16)0x7146u)
/* AMD Cezanne (Vega iGPU, GFX9 + DCN 2.1), the Ryzen 9 5900HX's GPU:
 * tier-0 with no hook; see cezanne_hw16.c. */
#define V9X_PCI_DEVICE_CEZANNE_1638     ((v9x_u16)0x1638u)
/* The Radeon X600 (RV380, R300 class): VBE modes and the screen shadow,
 * DirectDraw fill and copy on the RV280's 2D engine; see rv380_hw16.c. */
#define V9X_PCI_DEVICE_RV380_5B62       ((v9x_u16)0x5B62u)

v9x_status v9x_ati_mach64_probe(
    struct v9x_backend_state *state,
    const struct v9x_pci_identity *pci);
v9x_status v9x_ati_mach64_bind_framebuffer(
    struct v9x_backend_state *state,
    const struct v9x_pci_bar_resource *bar,
    v9x_u32 detected_vram_bytes,
    v9x_u32 override_vram_bytes);
v9x_status v9x_ati_mach64_validate_mode(
    struct v9x_backend_state *state,
    const struct v9x_mode_request *request,
    struct v9x_mode_layout *layout);
const struct v9x_backend_ops *v9x_ati_mach64_backend(void);

#endif
