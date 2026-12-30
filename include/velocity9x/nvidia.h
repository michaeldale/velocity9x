/*
 * The NVIDIA family pure-policy backend.
 *
 * One chip so far: the RIVA 128ZX (NV3T), PCI 12D2:0018, measured as an STB
 * Velocity 128 ZXV (subsystem 10B4:222A, revision 22, 8 MiB, AGP) on
 * M-7V636C on 2026-11-02 (docs\decisions\2026-11-02-m-7v636c-riva128-first-
 * look.md). 12D2 is the NVIDIA/SGS-Thomson joint vendor id the RIVA 128
 * carries; the TNT and later use 10DE and are a different generation.
 *
 * The family starts tier-0: the VBE BIOS sets modes and the CPU draws. The
 * hardware-facing half lives in src\chipsets\nvidia\. This half is I/O-free
 * and host-tested, as backend.h requires.
 */
#ifndef VELOCITY9X_NVIDIA_H
#define VELOCITY9X_NVIDIA_H

#include "velocity9x/backend.h"

#define V9X_PCI_VENDOR_NVIDIA_SGS   ((v9x_u16)0x12d2u)
#define V9X_PCI_DEVICE_RIVA128      ((v9x_u16)0x0018u)
/* GeForce 210, a GT218, seen on M-BXMFA8 (docs\decisions\
 * 2026-11-11-m-bxmfa8-gt218-first-look.md). */
#define V9X_PCI_VENDOR_NVIDIA       ((v9x_u16)0x10deu)
#define V9X_PCI_DEVICE_GT218_GEFORCE210 ((v9x_u16)0x0a65u)
/* GeForce G210, the same GT218 under its OEM id (GitHub 44). */
#define V9X_PCI_DEVICE_GT218_GEFORCEG210 ((v9x_u16)0x0a60u)
/* The GT218's other desktop ids, by pci.ids; not run (docs\decisions\
 * 2026-12-15-eleven-sibling-ids-claimed-unrun.md). */
#define V9X_PCI_DEVICE_GT218_GEFORCE205  ((v9x_u16)0x0a62u)
#define V9X_PCI_DEVICE_GT218_GEFORCE310_0A63 ((v9x_u16)0x0a63u)
#define V9X_PCI_DEVICE_GT218_GEFORCE310_0A66 ((v9x_u16)0x0a66u)
#define V9X_PCI_DEVICE_GT218_GEFORCE315  ((v9x_u16)0x0a67u)
#define V9X_PCI_DEVICE_GT218_GEFORCE505  ((v9x_u16)0x0a7bu)
#define V9X_PCI_DEVICE_GT218_GEFORCE8400GS3 ((v9x_u16)0x10c3u)
#define V9X_PCI_DEVICE_GT218_GEFORCE405  ((v9x_u16)0x10c5u)
/* GeForce 9500 GT, a G96, on M-Z2T02D (docs\decisions\
 * 2026-11-28-g96-register-probe.md). */
#define V9X_PCI_DEVICE_G96_GEFORCE9500GT ((v9x_u16)0x0640u)
/* GeForce 9800 GT, a G92, under the four ids pci.ids gives that name; not
 * run (docs\issues\2026-12-25-9800-gt-installed-as-9500-gt.md). */
#define V9X_PCI_DEVICE_G92_GEFORCE9800GT ((v9x_u16)0x0605u)
#define V9X_PCI_DEVICE_G92_GEFORCE9800GT_0601 ((v9x_u16)0x0601u)
#define V9X_PCI_DEVICE_G92_GEFORCE9800GT_0614 ((v9x_u16)0x0614u)
#define V9X_PCI_DEVICE_G92_GEFORCE9800GT_0414 ((v9x_u16)0x0414u)
/* GeForce GTS 250, the same chip, from an owner's survey, not run
 * (docs\decisions\2026-12-30-gts250-g92-from-a-survey.md). */
#define V9X_PCI_DEVICE_G92_GEFORCEGTS250 ((v9x_u16)0x0615u)
#define V9X_NVIDIA_IS_G92(device) \
    ((device) == V9X_PCI_DEVICE_G92_GEFORCE9800GT || \
     (device) == V9X_PCI_DEVICE_G92_GEFORCE9800GT_0601 || \
     (device) == V9X_PCI_DEVICE_G92_GEFORCE9800GT_0614 || \
     (device) == V9X_PCI_DEVICE_G92_GEFORCE9800GT_0414 || \
     (device) == V9X_PCI_DEVICE_G92_GEFORCEGTS250)
/* GeForce FX 5200, an NV34, on M-28DFMK (docs\decisions\
 * 2026-12-06-m-28dfmk-nv34-fx5200-first-look.md). */
#define V9X_PCI_DEVICE_NV34_GEFORCEFX5200 ((v9x_u16)0x0322u)
/* GeForce GT 630, a GF108, on M-WR8B90 (docs\decisions\
 * 2026-12-27-gf108-register-probe.md). */
#define V9X_PCI_DEVICE_GF108_GEFORCEGT630 ((v9x_u16)0x0f00u)
/* GeForce RTX 3080, a GA102, on M-Y594FB (docs\decisions\
 * 2026-12-27-ga102-register-probe.md). */
#define V9X_PCI_DEVICE_GA102_GEFORCERTX3080 ((v9x_u16)0x2216u)

v9x_status v9x_nvidia_probe(
    struct v9x_backend_state *state,
    const struct v9x_pci_identity *pci);
v9x_status v9x_nvidia_bind_framebuffer(
    struct v9x_backend_state *state,
    const struct v9x_pci_bar_resource *bar,
    v9x_u32 detected_vram_bytes,
    v9x_u32 override_vram_bytes);
v9x_status v9x_nvidia_validate_mode(
    struct v9x_backend_state *state,
    const struct v9x_mode_request *request,
    struct v9x_mode_layout *layout);
const struct v9x_backend_ops *v9x_nvidia_backend(void);

#endif
