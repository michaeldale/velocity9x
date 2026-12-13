/*
 * Carrizo (Radeon R7E, GCN 3): the engine-clock level to ask the SMU for
 * (docs\plans\ati-carrizo-sclk-dpm.md).
 *
 * Without a driver that enables dynamic power management, the SMU leaves
 * the engine at level 0, 200 MHz: a third of its top level. Enabling sclk
 * DPM and pinning level 4 (480 MHz, 1087 mV) made DB3D's fill rows up to
 * 23 % faster on M-XP7053
 * (docs\decisions\2026-12-13-carrizo-sclk-dpm-phase2.md).
 *
 * Pure: it decides from the SMU's own answers to GetFeatureStatus and
 * GetMaxSclkLevel; engines\cz_sclk_apply.c sends the messages. Level 4,
 * not the top: level 7 (626 MHz, 1.2 V) was pinned once and the machine,
 * a small passively cooled box, reset under DB3D
 * (docs\decisions\2026-12-13-carrizo-nb-pstate.md); level 4 held through
 * two DB3D runs. That machine also resets with no SMU write, so neither is
 * proof.
 */
#ifndef VELOCITY9X_CARRIZO_SCLK_H
#define VELOCITY9X_CARRIZO_SCLK_H

#include "velocity9x/status.h"
#include "velocity9x/types.h"

/* smu8 (Linux cz_ppsmc.h, smu8.h, smu8_hwmgr.h): the message numbers, the
 * feature mask EnableAllSmuFeatures takes, the scoreboard bit
 * GetFeatureStatus answers, and the voting value smu8 writes first. */
#define V9X_ATI_CARRIZO_SMU_GET_FEATURE_STATUS 0x002ul
#define V9X_ATI_CARRIZO_SMU_ENABLE_FEATURES    0x003ul
#define V9X_ATI_CARRIZO_SMU_SCLK_SOFT_MIN      0x012ul
#define V9X_ATI_CARRIZO_SMU_SCLK_SOFT_MAX      0x013ul
#define V9X_ATI_CARRIZO_SMU_GET_MAX_SCLK_LEVEL 0x03bul
#define V9X_ATI_CARRIZO_SMU_RESULT_OK          1ul
#define V9X_ATI_CARRIZO_SCLK_DPM_MASK          0x00080000ul
#define V9X_ATI_CARRIZO_SCLK_DPM_ON            0x00200000ul
#define V9X_ATI_CARRIZO_VOTING_DFLT0           0x3fffc102ul

/* smu8 has eight sclk levels (smu8_fusion.h NUM_SCLK_LEVELS). */
#define V9X_ATI_CARRIZO_SCLK_LEVELS            8ul
#define V9X_ATI_CARRIZO_SCLK_TARGET_LEVEL      4ul

struct v9x_ati_carrizo_sclk_plan {
    /* V9X_TRUE: sclk DPM is off, so write the voting clients and send
     * EnableAllSmuFeatures first. Never when it is on: cz_dpm.c says
     * re-enabling hangs the SMU. */
    v9x_u32 enable;
    /* The level SetSclkSoftMin and SetSclkSoftMax both take. */
    v9x_u32 level;
};

/*
 * feature_status is GetFeatureStatus's answer, max_level
 * GetMaxSclkLevel's. A max_level past the eight levels is not understood:
 * V9X_STATUS_UNSUPPORTED, with a plan that enables nothing.
 */
v9x_status v9x_ati_carrizo_sclk_plan(v9x_u32 feature_status,
                                     v9x_u32 max_level,
                                     struct v9x_ati_carrizo_sclk_plan *plan);

#endif
