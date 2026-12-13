/*
 * Carrizo (GCN 3): sclk DPM on and the engine clock pinned at the level
 * carrizo_sclk.c's policy picks, at engine validation
 * (docs\plans\ati-carrizo-sclk-dpm.md).
 *
 * The SMU leaves the engine at level 0, 200 MHz, when no driver enables its
 * power management. This sends the messages V9XCZMM /pin:4 sent on
 * M-XP7053, in Linux smu8's order (smu8_hwmgr.c): GetFeatureStatus and
 * GetMaxSclkLevel; only if sclk DPM is off, the voting clients and
 * EnableAllSmuFeatures(SCLK_DPM), because re-enabling hangs the SMU
 * (cz_dpm.c); then SetSclkSoftMin and SetSclkSoftMax to the level. The
 * SMU's own clock table is used: amdgpu patches it from the VBIOS and
 * uploads it, but on M-XP7053 it already holds the VBIOS's eight levels
 * (GetMaxSclkLevel 7, level 4 ran at the VBIOS's VID 74).
 *
 * Messages go through SMU_MP1_SRBM2P_MSG_0 / RESP_0 / ARG_0 as
 * smu8_send_msg_to_smc does: wait for RESP to be non-zero, clear it, write
 * ARG then MSG, wait for RESP. The probe's answers came within 12 reads;
 * the bound only tells slow from stuck. A refusal or a timeout stops the
 * sequence and leaves the engine to start as before: the clock is a
 * speed-up, never a reason to decline DirectDraw.
 *
 * The voting clients and the read-back go through the SMC's indirect
 * window (MP0PUB_IND_INDEX / DATA), whose index is put back afterwards.
 * Nothing else on Windows 98 uses it; the HAL holds the Win16 lock.
 *
 * A mode change revalidates and runs this again: DPM is then on, so only
 * the two level messages go, with the same level. The level shows in
 * TARGET_AND_CURRENT_PROFILE_INDEX once the SMU has moved, which was not
 * at once in the probe; the record reads it as it stands.
 *
 * The outcome goes to C:\V9XDIAG\V9XCZCLK.TXT whenever this runs.
 */
#include "ddhal_internal.h"
#include "velocity9x/carrizo_sclk.h"
#include "velocity9x/diagpaths.h"

#define V9X_CZ_CLK_LOG_PATH V9X_DIAG_PATH("V9XCZCLK.TXT")

/* Linux smu_8_0_d.h, dword indices times four. */
#define V9X_CZ_CLK_SMU_MSG        0x00000700ul
#define V9X_CZ_CLK_SMU_RESP       0x00000740ul
#define V9X_CZ_CLK_SMU_ARG        0x00000780ul
#define V9X_CZ_CLK_IND_INDEX      0x00000600ul
#define V9X_CZ_CLK_IND_DATA       0x00000604ul

/* SMC addresses: CG_FREQ_TRAN_VOTING_0, TARGET_AND_CURRENT_PROFILE_INDEX
 * (current sclk level at 20:16) and SMUSVI_GFX_CURRENTVID (VID at 31:24). */
#define V9X_CZ_CLK_SMC_VOTING     0xd02001a8ul
#define V9X_CZ_CLK_SMC_PROFILE    0xd0200014ul
#define V9X_CZ_CLK_SMC_GFX_VID    0xd8230048ul

#define V9X_CZ_CLK_POLLS          1000000ul

struct v9x_cz_clk_report {
    const char *outcome;
    DWORD features;
    DWORD max_level;
    DWORD enabled;
    DWORD level;
    DWORD voting_before;
    DWORD last_message;
    DWORD last_response;
    DWORD profile_index;
    DWORD gfx_vid;
};

static DWORD v9x_cz_clk_read(DWORD offset)
{
    return *(volatile DWORD *)(v9x_hal->engine.control_linear_base +
                               offset);
}

static void v9x_cz_clk_write(DWORD offset, DWORD value)
{
    *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset) =
        value;
}

static DWORD v9x_cz_clk_smc_read(DWORD address)
{
    DWORD index;
    DWORD value;

    index = v9x_cz_clk_read(V9X_CZ_CLK_IND_INDEX);
    v9x_cz_clk_write(V9X_CZ_CLK_IND_INDEX, address);
    value = v9x_cz_clk_read(V9X_CZ_CLK_IND_DATA);
    v9x_cz_clk_write(V9X_CZ_CLK_IND_INDEX, index);
    return value;
}

static DWORD v9x_cz_clk_smc_swap(DWORD address, DWORD value)
{
    DWORD index;
    DWORD before;

    index = v9x_cz_clk_read(V9X_CZ_CLK_IND_INDEX);
    v9x_cz_clk_write(V9X_CZ_CLK_IND_INDEX, address);
    before = v9x_cz_clk_read(V9X_CZ_CLK_IND_DATA);
    v9x_cz_clk_write(V9X_CZ_CLK_IND_DATA, value);
    v9x_cz_clk_write(V9X_CZ_CLK_IND_INDEX, index);
    return before;
}

/* RESP non-zero within the bound: the SMU has answered its last message. */
static DWORD v9x_cz_clk_wait(void)
{
    DWORD polls;
    DWORD response;

    for (polls = 0ul; polls < V9X_CZ_CLK_POLLS; ++polls) {
        response = v9x_cz_clk_read(V9X_CZ_CLK_SMU_RESP);
        if (response != 0ul) {
            return response;
        }
    }
    return 0ul;
}

/* One message. 1 with *argument the SMU's answer when it answered OK. */
static int v9x_cz_clk_message(struct v9x_cz_clk_report *report,
                              DWORD message, DWORD *argument)
{
    report->last_message = message;
    report->last_response = 0ul;
    if (v9x_cz_clk_wait() == 0ul) {
        return 0;
    }
    v9x_cz_clk_write(V9X_CZ_CLK_SMU_RESP, 0ul);
    v9x_cz_clk_write(V9X_CZ_CLK_SMU_ARG, *argument);
    v9x_cz_clk_write(V9X_CZ_CLK_SMU_MSG, message);
    report->last_response = v9x_cz_clk_wait();
    if (report->last_response != V9X_ATI_CARRIZO_SMU_RESULT_OK) {
        return 0;
    }
    *argument = v9x_cz_clk_read(V9X_CZ_CLK_SMU_ARG);
    return 1;
}

static void v9x_cz_clk_text(HANDLE file, const char *text)
{
    DWORD written;
    DWORD length = 0ul;

    while (text[length] != '\0') {
        ++length;
    }
    (void)WriteFile(file, text, length, &written, 0);
}

static void v9x_cz_clk_hex(HANDLE file, const char *key, DWORD value)
{
    static const char digits[] = "0123456789ABCDEF";
    char text[11];
    DWORD index;

    v9x_cz_clk_text(file, key);
    for (index = 0ul; index < 8ul; ++index) {
        text[index] = digits[(value >> ((7ul - index) * 4ul)) & 0xful];
    }
    text[8] = '\r';
    text[9] = '\n';
    text[10] = '\0';
    v9x_cz_clk_text(file, text);
}

static void v9x_cz_clk_record(const struct v9x_cz_clk_report *report)
{
    HANDLE file;

    file = CreateFileA(V9X_CZ_CLK_LOG_PATH, GENERIC_WRITE, FILE_SHARE_READ,
                       0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    v9x_cz_clk_text(file, "[CarrizoSclk]\r\nOutcome=");
    v9x_cz_clk_text(file, report->outcome);
    v9x_cz_clk_text(file, "\r\n");
    v9x_cz_clk_hex(file, "Features=", report->features);
    v9x_cz_clk_hex(file, "MaxLevel=", report->max_level);
    v9x_cz_clk_hex(file, "Enabled=", report->enabled);
    v9x_cz_clk_hex(file, "Level=", report->level);
    v9x_cz_clk_hex(file, "VotingBefore=", report->voting_before);
    v9x_cz_clk_hex(file, "LastMessage=", report->last_message);
    v9x_cz_clk_hex(file, "LastResponse=", report->last_response);
    v9x_cz_clk_hex(file, "ProfileIndex=", report->profile_index);
    v9x_cz_clk_hex(file, "GfxCurrentVid=", report->gfx_vid);
    CloseHandle(file);
}

static const char *v9x_cz_clk_run(struct v9x_cz_clk_report *report)
{
    struct v9x_ati_carrizo_sclk_plan plan;
    DWORD argument;

    argument = 0ul;
    if (!v9x_cz_clk_message(report, V9X_ATI_CARRIZO_SMU_GET_FEATURE_STATUS,
                            &argument)) {
        return "feature-status-refused";
    }
    report->features = argument;
    argument = 0ul;
    if (!v9x_cz_clk_message(report, V9X_ATI_CARRIZO_SMU_GET_MAX_SCLK_LEVEL,
                            &argument)) {
        return "max-level-refused";
    }
    report->max_level = argument;
    if (v9x_ati_carrizo_sclk_plan(report->features, report->max_level,
                                  &plan) != V9X_STATUS_OK) {
        return "max-level-not-understood";
    }
    report->level = plan.level;

    if (plan.enable) {
        report->voting_before =
            v9x_cz_clk_smc_swap(V9X_CZ_CLK_SMC_VOTING,
                                V9X_ATI_CARRIZO_VOTING_DFLT0);
        argument = V9X_ATI_CARRIZO_SCLK_DPM_MASK;
        if (!v9x_cz_clk_message(report, V9X_ATI_CARRIZO_SMU_ENABLE_FEATURES,
                                &argument)) {
            return "enable-refused";
        }
        report->enabled = 1ul;
    }

    argument = plan.level;
    if (!v9x_cz_clk_message(report, V9X_ATI_CARRIZO_SMU_SCLK_SOFT_MIN,
                            &argument)) {
        return "soft-min-refused";
    }
    argument = plan.level;
    if (!v9x_cz_clk_message(report, V9X_ATI_CARRIZO_SMU_SCLK_SOFT_MAX,
                            &argument)) {
        return "soft-max-refused";
    }
    return "pinned";
}

void v9x_cz_sclk_apply(void)
{
    struct v9x_cz_clk_report report;

    report.outcome = "not-run";
    report.features = 0ul;
    report.max_level = 0ul;
    report.enabled = 0ul;
    report.level = 0ul;
    report.voting_before = 0ul;
    report.last_message = 0ul;
    report.last_response = 0ul;
    report.outcome = v9x_cz_clk_run(&report);
    report.profile_index = v9x_cz_clk_smc_read(V9X_CZ_CLK_SMC_PROFILE);
    report.gfx_vid = v9x_cz_clk_smc_read(V9X_CZ_CLK_SMC_GFX_VID);
    v9x_cz_clk_record(&report);
}
