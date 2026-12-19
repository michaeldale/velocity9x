/*
 * The Cezanne's PSP (MP0 12.0.1) as the driver speaks to it: the
 * kernel-mode (GPCOM) ring, the command buffer and the engine firmware
 * it loads (src\chipsets\ati\soc15\psp12.c, pure).
 *
 * Every layout here is Linux v6.12's (psp_v12_0.c, amdgpu_psp.c,
 * psp_gfx_if.h) as V9XRNPS used it on M-VEYK4N: ring create and destroy
 * (boot 60), SETUP_TMR and all ten LOAD_IP_FW at status 0 (boots 62-64)
 * (docs\decisions\2026-12-06-cezanne-psp-ring.md).
 */
#ifndef VELOCITY9X_PSP12_H
#define VELOCITY9X_PSP12_H

#include "velocity9x/types.h"

/* A 64-bit GPU (MC) or system physical address. */
struct v9x_soc15_addr {
    v9x_u32 lo;
    v9x_u32 hi;
};

/* MP0 mailboxes, BAR5 offsets (mp_12_0_0_offset.h indices in MP0_BASE
 * segment 16000h, times four). 81 is the secure OS's sign of life. */
#define V9X_PSP12_C2PMSG_64         0x58200ul
#define V9X_PSP12_C2PMSG_67         0x5820cul   /* ring write pointer, dwords */
#define V9X_PSP12_C2PMSG_69         0x58214ul   /* ring address low */
#define V9X_PSP12_C2PMSG_70         0x58218ul   /* ring address high */
#define V9X_PSP12_C2PMSG_71         0x5821cul   /* ring size */
#define V9X_PSP12_C2PMSG_81         0x58244ul

/* C2PMSG_64 commands and the answer: bit 31 done, bits 15:0 status. */
#define V9X_PSP12_CTRL_INIT_GPCOM_RING 0x00020000ul  /* PSP_RING_TYPE__KM << 16 */
#define V9X_PSP12_CTRL_DESTROY_RINGS   0x00030000ul
#define V9X_PSP12_CTRL_RESPONSE        0x80000000ul
#define V9X_PSP12_CTRL_RESPONSE_MASK   0x8000fffful

/* The ring: 4 KiB of 64-byte frames. */
#define V9X_PSP12_RING_BYTES        0x1000ul
#define V9X_PSP12_RING_DWORDS       0x400ul
#define V9X_PSP12_FRAME_DWORDS      16u

/* psp_gfx_rb_frame, in dwords. */
#define V9X_PSP12_FRAME_CMD_LO      0u
#define V9X_PSP12_FRAME_CMD_HI      1u
#define V9X_PSP12_FRAME_FENCE_LO    3u
#define V9X_PSP12_FRAME_FENCE_HI    4u
#define V9X_PSP12_FRAME_FENCE_VALUE 5u

/* psp_gfx_cmd_resp: 1 KiB, 4 KiB aligned. Dword indices: cmd_id at +8,
 * the command's fields from +28, the response's status at +864 and the
 * firmware address it reports at +872. */
#define V9X_PSP12_CMD_DWORDS        256u
#define V9X_PSP12_CMD_ID            2u
#define V9X_PSP12_CMD_FIELDS        7u
#define V9X_PSP12_RESP_STATUS       216u
#define V9X_PSP12_RESP_FW_LO        218u
#define V9X_PSP12_RESP_FW_HI        219u

#define V9X_PSP12_GFX_SETUP_TMR     5ul
#define V9X_PSP12_GFX_LOAD_IP_FW    6ul

/* The Trusted Memory Region: PSP_TMR_SIZE, PSP_TMR_ALIGNMENT. In
 * setup_tmr's flags, virt_phy_addr is bit 1: the system address follows. */
#define V9X_PSP12_TMR_BYTES         0x00400000ul
#define V9X_PSP12_TMR_ALIGN         0x00100000ul
#define V9X_PSP12_TMR_VIRT_PHY_ADDR 0x00000002ul
/* Where eng_soc15.c puts the TMR in the carve-out: right below the CP's
 * window (vi_sdma.h's V9X_VI_RING_WINDOW_OFFSET, 240 MiB), so the
 * DirectDraw heap runs from the framebuffer up to here, 236 MiB, inside
 * BAR0's 256 MiB (cezanne_engine16.c's map_bytes). It was at 64 MiB,
 * which kept the heap to VBE's 48 MiB mapped as 16. */
#define V9X_PSP12_TMR_CARVEOUT_OFFSET 0x0ec00000ul

/* psp_gfx_fw_type, the ones GC 9.3 and SDMA 4.1 load. */
#define V9X_PSP12_FW_CP_ME          1ul
#define V9X_PSP12_FW_CP_PFP         2ul
#define V9X_PSP12_FW_CP_CE          3ul
#define V9X_PSP12_FW_CP_MEC         4ul
#define V9X_PSP12_FW_CP_MEC_ME1     5ul   /* the MEC's jump table */
#define V9X_PSP12_FW_RLC_G          8ul
#define V9X_PSP12_FW_SDMA0          9ul
#define V9X_PSP12_FW_RLC_GPM_MEM    20ul
#define V9X_PSP12_FW_RLC_SRM_MEM    21ul
#define V9X_PSP12_FW_RLC_SRM_CNTL   22ul

/* The six images, in this order, whole linux-firmware files with their
 * headers (cezanne_microcode.h). */
#define V9X_PSP12_IMAGE_SDMA        0u
#define V9X_PSP12_IMAGE_CE          1u
#define V9X_PSP12_IMAGE_PFP         2u
#define V9X_PSP12_IMAGE_ME          3u
#define V9X_PSP12_IMAGE_MEC         4u
#define V9X_PSP12_IMAGE_RLC         5u
#define V9X_PSP12_IMAGE_COUNT       6u

struct v9x_psp12_image {
    const v9x_u32 *dwords;
    v9x_u32 count;
};

/* One LOAD_IP_FW: a payload inside an image. */
struct v9x_psp12_fw {
    v9x_u32 type;
    const v9x_u32 *payload;
    v9x_u32 bytes;
};

#define V9X_PSP12_LOAD_COUNT        10u

/* Cuts the ten payloads psp_load_non_psp_fw loads for GC 9.3, in its
 * order. Returns V9X_PSP12_LOAD_COUNT, or 0 if a header is inconsistent
 * (nothing is then to be loaded). */
unsigned int v9x_psp12_load_list(const struct v9x_psp12_image *images,
                                 struct v9x_psp12_fw *entries);

/* Nonzero when a C2PMSG_64 value is a finished command with status 0. */
int v9x_psp12_ctrl_ok(v9x_u32 value);

/* The ring write pointer after one frame at WPTR (dwords). */
v9x_u32 v9x_psp12_next_wptr(v9x_u32 wptr);

/* Fills one ring frame (zeroing the rest of it). */
void v9x_psp12_frame(v9x_u32 *frame, const struct v9x_soc15_addr *cmd,
                     const struct v9x_soc15_addr *fence,
                     v9x_u32 fence_value);

/* Zeroes the command buffer and builds SETUP_TMR or LOAD_IP_FW. */
void v9x_psp12_cmd_setup_tmr(v9x_u32 *cmd, const struct v9x_soc15_addr *tmr,
                             const struct v9x_soc15_addr *tmr_system);
void v9x_psp12_cmd_load_ip_fw(v9x_u32 *cmd, const struct v9x_soc15_addr *fw,
                              v9x_u32 bytes, v9x_u32 type);

/* GPU (MC) and system physical addresses of a carve-out offset, from
 * MC_VM_FB_LOCATION_BASE and MC_VM_FB_OFFSET (both in 16 MiB units). */
void v9x_soc15_vram_mc(v9x_u32 fb_location_base, v9x_u32 offset,
                       struct v9x_soc15_addr *out);
void v9x_soc15_vram_pa(v9x_u32 fb_offset, v9x_u32 offset,
                       struct v9x_soc15_addr *out);

#endif
