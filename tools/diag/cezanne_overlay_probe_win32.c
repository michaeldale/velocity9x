/*
 * V9XOVL.EXE: a test pattern on the Cezanne's display pipe 1, above the
 * desktop (DCN 2.1), outside DirectDraw's overlay calls.
 *
 * Phase 2 of docs\plans\ati-cezanne-dcn21-overlay.md. The sequence is
 * docs\decisions\2026-12-20-cezanne-dcn21-overlay-sequence.md (Linux
 * v6.12 display core) cut down by what Phase 0 measured on M-VEYK4N: every
 * pipe is powered, the DPP clock DTOs are off for both pipes (so DPP1 runs
 * on the same undivided clock as DPP0 once its DPP_TOP gate opens), and
 * pipe 0 scales the desktop to the panel. So pipe 1 is made a copy of pipe
 * 0, register by register, with only the surface address and pitch its
 * own: same format, viewport, scaler, request timing (DLG/TTU/RQ, which
 * Linux computes from the DML and which for an identical plane are pipe
 * 0's values), the same RECOUT. The pattern covers the whole screen; a
 * smaller rectangle is the next step, once this one is seen.
 *
 *   V9XOVL state          read only: pipe 1, MPC and lock state
 *   V9XOVL show [seconds [x y width height [source-w source-h]]]
 *                         the pattern for that long (default 8, max 60),
 *                         then removed; in that rectangle of the desktop
 *                         (desktop pixels), the whole desktop if left out;
 *                         drawn at the source size and stretched to fit
 *   V9XOVL blank | gate   the last two steps of removal, one at a time
 *   V9XOVL dd [same as show]
 *                         the pattern through DirectDraw's UpdateOverlay
 *                         and SetOverlayPosition: the driver's own path
 *
 * The surface is an off-screen DirectDraw surface in video memory, the
 * desktop's size and format, filled with colour bars, a white frame and a
 * black diagonal (a wrong pitch shears it). Its GPU address is pipe 0's
 * address plus the distance between the two surfaces' locked pointers.
 *
 * Order, and why:
 *   up A  (OTG 0 locked) HUBP1's clock, then DPP1's (no DPP1 register is
 *         touched before: Linux dccg21_update_dpp_dto warns of a hang),
 *         the copies, address and pitch, HUBP1 to OTG 0 still blanked,
 *         MPCC1 above MPCC0 in OPP 0's tree. Unlocked, and the update
 *         taken at the next vertical update.
 *   up B  (locked) HUBP1 unblanked, OPP 0's output mux to MPCC1. Split
 *         from A so the mux never names an MPCC whose pending selects
 *         have not been taken (MPCC1's reset ones point at itself).
 *   down  (locked) mux back to MPCC0, MPCC1's selects none (0Fh, as
 *         Linux leaves an unused MPCC); ten seconds; HUBP1 blanked, its
 *         requests drained, VTG_SEL and both clock gates as found.
 *
 * Every write goes through OVL.VXD, which refuses any write outside pipe
 * 1, MPCC1, OPP 0's mux and OTG 0's lock. Results go to
 * C:\V9XDIAG\V9XOVL.INI, every operation with its value before and after.
 */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <ddraw.h>
#include <stddef.h>

#include "velocity9x/diagpaths.h"
#include "velocity9x/dcn21_overlay.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_OVL_PATH         V9X_DIAG_PATH("V9XOVL.INI")
#define V9X_OVL_VXD          "\\\\.\\OVL.VXD"
#define V9X_OVL_MAGIC        0x4c56454ful
#define V9X_OVL_RUN          1u
#define V9X_OVL_OP_MAX       192u
#define V9X_OVL_HEADER       8u
#define V9X_PCI_ADDRESS      ((WORD)0x0cf8u)
#define V9X_PCI_DATA         ((WORD)0x0cfcu)
#define V9X_PCI_ENABLE       0x80000000ul
#define V9X_PCI_BUSES        16ul
#define V9X_PCI_DEVICES      32ul
#define V9X_VENDOR_ATI       0x1002ul
#define V9X_DEVICE_CEZANNE   0x1638ul

#define V9X_ST_OPS_RUN        0x00000020ul
#define V9X_ST_WAIT_TIMED_OUT 0x00000200ul

/* Operation kinds, as OVL.VXD. */
#define V9X_OP_READ  0ul
#define V9X_OP_RMW   1ul
#define V9X_OP_COPY  2ul
#define V9X_OP_WAIT  3ul

/* Pipe strides (dcn_2_1_0_offset.h, HUBP1 - HUBP0 and so on). */
#define V9X_HUBP_STRIDE      0x370ul
#define V9X_DPP_STRIDE       0x5acul
#define V9X_MPCC_STRIDE      0x6cul

/* Registers, pipe 1's where a pipe is meant (Linux v6.12
 * dcn_2_1_0_offset.h plus renoir_ip_offset.h DCN_BASE, times four). */
#define V9X_DPPCLK0_DTO_PARAM          0x00564ul
#define V9X_DPPCLK1_DTO_PARAM          0x00568ul
#define V9X_DPPCLK_DTO_CTRL            0x005d8ul
#define V9X_DOMAIN2_PG_STATUS          0x0d514ul
#define V9X_DOMAIN3_PG_STATUS          0x0d51cul
#define V9X_HUBP1_SURFACE_CONFIG       0x0ee04ul
#define V9X_HUBP1_PRI_VIEWPORT_DIM     0x0ee18ul
#define V9X_HUBP1_DCHUBP_CNTL          0x0ee3cul
#define V9X_HUBP1_CLK_CNTL             0x0ee40ul
#define V9X_HUBPREQ1_PITCH             0x0ee8cul
#define V9X_HUBPREQ1_ADDRESS           0x0ee98ul
#define V9X_HUBPREQ1_ADDRESS_HIGH      0x0ee9cul
#define V9X_HUBPREQ1_FLIP_CONTROL      0x0eedcul
#define V9X_HUBPREQ1_INUSE             0x0eef4ul
#define V9X_HUBPREQ1_INUSE_HIGH        0x0eef8ul
#define V9X_HUBPREQ1_EARLIEST          0x0ef04ul
#define V9X_HUBPREQ1_EARLIEST_HIGH     0x0ef08ul
#define V9X_DPP_TOP1_DPP_CONTROL       0x10bc0ul
#define V9X_DSCL1_AUTOCAL              0x10ca0ul
#define V9X_DSCL1_H_RATIO              0x10c70ul
#define V9X_DSCL1_H_INIT               0x10c74ul
#define V9X_DSCL1_H_RATIO_C            0x10c78ul
#define V9X_DSCL1_H_INIT_C             0x10c7cul
#define V9X_DSCL1_V_RATIO              0x10c80ul
#define V9X_DSCL1_V_INIT               0x10c84ul
#define V9X_DSCL1_V_INIT_BOT           0x10c88ul
#define V9X_DSCL1_V_RATIO_C            0x10c8cul
#define V9X_DSCL1_V_INIT_C             0x10c90ul
#define V9X_DSCL1_V_INIT_BOT_C         0x10c94ul
#define V9X_DSCL1_RECOUT_START         0x10cb4ul
#define V9X_DSCL1_RECOUT_SIZE          0x10cb8ul
#define V9X_HUBP1_SEC_VIEWPORT_DIM     0x0ee28ul
#define V9X_MPCC1_TOP_SEL              0x11d30ul
#define V9X_MPCC1_BOT_SEL              0x11d34ul
#define V9X_MPCC1_OPP_ID               0x11d38ul
#define V9X_MPCC1_CONTROL              0x11d3cul
#define V9X_MPCC1_UPDATE_LOCK_SEL      0x11d44ul
#define V9X_MPCC1_STATUS               0x11d68ul
#define V9X_MPC_OUT0_MUX               0x12114ul
#define V9X_OTG0_MASTER_UPDATE_LOCK    0x1412cul
#define V9X_OTG0_GLOBAL_CONTROL0       0x14140ul

#define V9X_PIPE0(offset)  ((offset) - V9X_HUBP_STRIDE)
#define V9X_DPP0(offset)   ((offset) - V9X_DPP_STRIDE)
#define V9X_MPCC0(offset)  ((offset) - V9X_MPCC_STRIDE)

/* Fields (dcn_2_1_0_sh_mask.h). */
#define V9X_HUBP_BLANK_EN             0x00000001ul
#define V9X_HUBP_NO_OUTSTANDING_REQ   0x00000002ul
#define V9X_HUBP_VTG_SEL              0x000000f0ul
#define V9X_HUBP_TTU_DISABLE          0x00001000ul
#define V9X_HUBP_UNDERFLOW_CLEAR      0x80000000ul
#define V9X_HUBP_CLOCK_ENABLE         0x00000001ul
#define V9X_DPP_CLOCK_ENABLE          0x00000010ul
#define V9X_PITCH                     0x00003ffful
#define V9X_FLIP_PENDING              0x00000100ul
#define V9X_MPCC_MODE                 0x00000003ul
#define V9X_MPCC_MODE_TOP_BOT_BLEND   0x00000003ul  /* inc/hw/mpc.h enum */
#define V9X_MPCC_IDLE                 0x00000001ul
#define V9X_MPC_OUT_MUX               0x0000000ful
#define V9X_MPCC_SEL_MASK             0x0000000ful
#define V9X_OTG_LOCK                  0x00000001ul
#define V9X_OTG_LOCK_STATUS           0x00000100ul
#define V9X_OTG_LOCK_SEL              0x00000007ul
#define V9X_PG_STATUS                 0xc0000000ul
#define V9X_AUTOCAL_MODE              0x00000003ul
#define V9X_AUTOCAL_AUTOSCALE         0x00000001ul  /* dcn10_dpp.c enum */
/* RECOUT_START X 12:0, Y 28:16; RECOUT_SIZE and the viewport dimension
 * width 13:0, height 29:16. */
#define V9X_FIELD_LOW                 0x00003ffful

/* The polls OVL.VXD allows; a lock status takes microseconds. */
#define V9X_WAIT_POLLS                50000ul

/* The scanout's measured rule (2026-12-18-cezanne-scanout-pitch-256.md):
 * rows a multiple of 256 bytes, PITCH in pixels. Addresses 256-aligned
 * (dcn21_scanout.h). */
#define V9X_ROW_ALIGN                 256ul

#define V9X_DOWN_PAUSE_MS             10000ul
#define V9X_SHOW_SECONDS              8ul
#define V9X_SHOW_MAX                  60ul

static DWORD v9x_inpd(WORD port);
#pragma aux v9x_inpd = "in eax,dx" parm [dx] value [eax] modify exact [eax]
static void v9x_outpd(WORD port, DWORD value);
#pragma aux v9x_outpd = "out dx,eax" parm [dx] [eax] modify exact []

struct v9x_ovl_op {
    DWORD kind;
    DWORD offset;
    DWORD index;
    DWORD keep;
    DWORD set;
};

struct v9x_ovl_request {
    DWORD config;
    DWORD count;
    struct v9x_ovl_op ops[V9X_OVL_OP_MAX];
};

struct v9x_ovl_result {
    DWORD magic;
    DWORD status;
    DWORD id;
    DWORD bar5;
    DWORD run;
    DWORD codec_id;
    DWORD cf8;
    DWORD refused;
    DWORD before[V9X_OVL_OP_MAX];
    DWORD after[V9X_OVL_OP_MAX];
};

typedef char v9x_ovl_header_matches[
    offsetof(struct v9x_ovl_result, before) ==
    sizeof(DWORD) * V9X_OVL_HEADER ? 1 : -1];

/*
 * Pipe 0 registers copied to pipe 1, by pipe 1's offset: start, limit
 * (exclusive). Left out on purpose: status and pending bits, the address
 * (computed), DCHUBP_CNTL (VTG_SEL and blanking set apart), the debug
 * double buffer, measurement windows, the scaler's coefficient RAM port
 * (pipe 0 uses the hard-coded 2-tap filter: DSCL_2TAP_CONTROL 01110111h,
 * boot 239), LB_V_COUNTER and DSCL_UPDATE, the cursor's CNVC registers,
 * and the colour management beyond its controls (CM_CONTROL reads 1,
 * bypass, on pipe 0).
 */
struct v9x_ovl_range {
    DWORD start;
    DWORD limit;
};

static const struct v9x_ovl_range v9x_hubp_copies[] = {
    { 0x0ee04ul, 0x0ee10ul },   /* SURFACE_CONFIG, ADDR_CONFIG, TILING */
    { 0x0ee14ul, 0x0ee3cul },   /* viewports, REQ_SIZE_CONFIG(_C) */
    { 0x0ee44ul, 0x0ee48ul },   /* DCHUBP_VMPG_CONFIG */
    { 0x0ee4cul, 0x0ee50ul },   /* HUBPREQ_DEBUG (DEDCN21-133, 1 << 26) */
    { 0x0ee8cul, 0x0ee98ul },   /* PITCH, PITCH_C, VMID_SETTINGS_0 */
    { 0x0eed8ul, 0x0eedcul },   /* SURFACE_CONTROL */
    { 0x0eee0ul, 0x0eee4ul },   /* FLIP_CONTROL2 */
    { 0x0ef20ul, 0x0ef54ul },   /* EXPANSION_MODE .. SYSTEM_APERTURE */
    { 0x0ef84ul, 0x0eff8ul },   /* MX_L1_TLB .. HUBPREQ_MEM_PWR_CTRL */
    { 0x0f004ul, 0x0f01cul },   /* VBLANK_5/6, FLIP_3..6 */
    { 0x0f020ul, 0x0f024ul }    /* HUBPRET_CONTROL */
};

static const struct v9x_ovl_range v9x_dpp_copies[] = {
    { 0x10be8ul, 0x10c1cul },   /* CNVC format, FCNV, colour keyer */
    { 0x10c20ul, 0x10c24ul },   /* ALPHA_2BIT_LUT */
    { 0x10c5cul, 0x10c9cul },   /* SCL_MODE .. SCL_BLACK_OFFSET */
    { 0x10ca0ul, 0x10cc8ul },   /* AUTOCAL .. LB_MEMORY_CTRL */
    { 0x10cccul, 0x10cd0ul },   /* DSCL_MEM_PWR_CTRL */
    { 0x10cd4ul, 0x10cdcul },   /* OBUF_CONTROL, OBUF_MEM_PWR_CTRL */
    { 0x10d14ul, 0x10d34ul },   /* CM_CONTROL, ICSC control and C11-C34 */
    { 0x10d88ul, 0x10d8cul },   /* CM_DGAM_CONTROL */
    { 0x10e38ul, 0x10e3cul },   /* CM_BLNDGAM_CONTROL */
    { 0x10f30ul, 0x10f38ul }    /* CM_HDR_MULT_COEF, CM_MEM_PWR_CTRL */
};

static const struct v9x_ovl_range v9x_mpcc_copies[] = {
    { 0x11d40ul, 0x11d44ul },   /* MPCC_SM_CONTROL */
    { 0x11d48ul, 0x11d64ul }    /* gains, background, MPCC_MEM_PWR_CTRL */
};

#define V9X_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

static struct v9x_ovl_request v9x_request;
static struct v9x_ovl_result v9x_result;
static const char *v9x_labels[V9X_OVL_OP_MAX];
static DWORD v9x_batch;
static DWORD v9x_config;

/* What "pre" found; "down" puts it back. */
static DWORD v9x_found_cntl;
static DWORD v9x_found_clk;
static DWORD v9x_found_control;
static DWORD v9x_pipe0_low;
static DWORD v9x_pipe0_high;
static DWORD v9x_pipe0_viewport;
static DWORD v9x_pipe0_recout;

/* The overlay's rectangle in desktop pixels; width 0 means the whole
 * desktop. */
static DWORD v9x_rect_x;
static DWORD v9x_rect_y;
static DWORD v9x_rect_w;
static DWORD v9x_rect_h;

/* The surface's size, the source the scaler stretches into the
 * rectangle; 0 means the rectangle's own size (no stretch beyond pipe
 * 0's). */
static DWORD v9x_src_w;
static DWORD v9x_src_h;

static DWORD v9x_config_read(DWORD device, DWORD offset)
{
    DWORD saved;
    DWORD value;

    saved = v9x_inpd(V9X_PCI_ADDRESS);
    v9x_outpd(V9X_PCI_ADDRESS, device | (offset & 0xfcul));
    value = v9x_inpd(V9X_PCI_DATA);
    v9x_outpd(V9X_PCI_ADDRESS, saved);
    return value;
}

static void v9x_hex(char *text, DWORD value, int digits)
{
    static const char hex[] = "0123456789ABCDEF";
    int index;

    for (index = 0; index < digits; ++index) {
        text[index] = hex[(value >> ((digits - 1 - index) * 4)) & 15ul];
    }
    text[digits] = '\0';
}

static void v9x_decimal(char *text, DWORD value)
{
    char digits[11];
    int count;
    int at;

    count = 0;
    do {
        digits[count++] = (char)('0' + (int)(value % 10ul));
        value /= 10ul;
    } while (value != 0ul);
    at = 0;
    while (count != 0) {
        text[at++] = digits[--count];
    }
    text[at] = '\0';
}

static void v9x_text(const char *section, const char *key, const char *value)
{
    WritePrivateProfileStringA(section, key, value, V9X_OVL_PATH);
}

static void v9x_key(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_hex(text, value, 8);
    v9x_text(section, key, text);
}

static void v9x_finish(UINT code)
{
    WritePrivateProfileStringA(0, 0, 0, V9X_OVL_PATH);
    ExitProcess(code);
}

static void v9x_begin(void)
{
    v9x_request.count = 0ul;
}

static void v9x_op(DWORD kind, DWORD offset, DWORD index, DWORD keep,
                   DWORD set, const char *label)
{
    struct v9x_ovl_op *op;

    if (v9x_request.count >= V9X_OVL_OP_MAX) {
        v9x_text("Report", "Result", "BATCH-TOO-LONG");
        v9x_finish(9u);
    }
    op = &v9x_request.ops[v9x_request.count];
    op->kind = kind;
    op->offset = offset;
    op->index = index;
    op->keep = keep;
    op->set = set;
    v9x_labels[v9x_request.count] = label;
    ++v9x_request.count;
}

static void v9x_read(DWORD offset, const char *label)
{
    v9x_op(V9X_OP_READ, offset, 0ul, 0xfffffffful, 0ul, label);
}

static void v9x_rmw(DWORD offset, DWORD keep, DWORD set, const char *label)
{
    v9x_op(V9X_OP_RMW, offset, 0ul, keep, set, label);
}

static void v9x_copy(DWORD to, DWORD from, DWORD keep, DWORD set,
                     const char *label)
{
    v9x_op(V9X_OP_COPY, to, from, keep, set, label);
}

static void v9x_wait(DWORD offset, DWORD mask, DWORD value, const char *label)
{
    v9x_op(V9X_OP_WAIT, offset, V9X_WAIT_POLLS, mask, value, label);
}

static void v9x_copy_ranges(const struct v9x_ovl_range *ranges, DWORD count,
                            DWORD stride, const char *label)
{
    DWORD range;
    DWORD offset;

    for (range = 0ul; range < count; ++range) {
        for (offset = ranges[range].start; offset < ranges[range].limit;
             offset += 4ul) {
            v9x_copy(offset, offset - stride, 0xfffffffful, 0ul, label);
        }
    }
}

static void v9x_lock(void)
{
    v9x_rmw(V9X_OTG0_MASTER_UPDATE_LOCK, ~V9X_OTG_LOCK, V9X_OTG_LOCK,
            "OTG0 lock");
    v9x_wait(V9X_OTG0_MASTER_UPDATE_LOCK, V9X_OTG_LOCK_STATUS,
             V9X_OTG_LOCK_STATUS, "OTG0 lock status");
}

static void v9x_unlock(void)
{
    v9x_rmw(V9X_OTG0_MASTER_UPDATE_LOCK, ~V9X_OTG_LOCK, 0ul, "OTG0 unlock");
}

/* Runs the batch and writes it to [Batch<n>]: Op<i>=label, Reg<i>,
 * Before<i>, After<i>. Returns nonzero if every operation ran and no
 * wait ran out. */
static int v9x_run(const char *name)
{
    HANDLE device;
    DWORD returned;
    DWORD index;
    BOOL ok;
    char section[16];
    char key[16];

    lstrcpyA(section, "Batch");
    v9x_decimal(section + 5, v9x_batch++);
    v9x_text(section, "Name", name);
    v9x_request.config = v9x_config;

    device = CreateFileA(V9X_OVL_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        v9x_text(section, "Result", "VXD-LOAD-FAILED");
        v9x_key(section, "LoadError", GetLastError());
        return 0;
    }
    returned = 0ul;
    ok = DeviceIoControl(device, V9X_OVL_RUN, &v9x_request,
                         sizeof(v9x_request), &v9x_result,
                         sizeof(v9x_result), &returned, 0);
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_result) ||
        v9x_result.magic != V9X_OVL_MAGIC) {
        v9x_text(section, "Result", "DIOC-FAILED");
        v9x_key(section, "Returned", returned);
        return 0;
    }
    v9x_key(section, "Status", v9x_result.status);
    v9x_key(section, "Refused", v9x_result.refused);
    for (index = 0ul; index < v9x_result.run; ++index) {
        lstrcpyA(key, "Op");
        v9x_decimal(key + 2, index);
        v9x_text(section, key, v9x_labels[index]);
        lstrcpyA(key, "Reg");
        v9x_decimal(key + 3, index);
        v9x_key(section, key, v9x_request.ops[index].offset);
        lstrcpyA(key, "Before");
        v9x_decimal(key + 6, index);
        v9x_key(section, key, v9x_result.before[index]);
        lstrcpyA(key, "After");
        v9x_decimal(key + 5, index);
        v9x_key(section, key, v9x_result.after[index]);
    }
    if ((v9x_result.status & V9X_ST_OPS_RUN) == 0ul ||
        v9x_result.run != v9x_request.count) {
        v9x_text(section, "Result", "NOT-RUN");
        return 0;
    }
    if ((v9x_result.status & V9X_ST_WAIT_TIMED_OUT) != 0ul) {
        v9x_text(section, "Result", "WAIT-TIMED-OUT");
        return 0;
    }
    v9x_text(section, "Result", "RUN");
    return 1;
}

/* The first 1002:1638 on buses 0-15; 0 if none. */
static DWORD v9x_find_cezanne(void)
{
    DWORD bus;
    DWORD slot;
    DWORD config;
    DWORD id;

    for (bus = 0ul; bus < V9X_PCI_BUSES; ++bus) {
        for (slot = 0ul; slot < V9X_PCI_DEVICES; ++slot) {
            config = V9X_PCI_ENABLE | (bus << 16) | (slot << 11);
            id = v9x_config_read(config, 0ul);
            if ((id & 0xfffful) == V9X_VENDOR_ATI &&
                (id >> 16) == V9X_DEVICE_CEZANNE) {
                return config;
            }
        }
    }
    return 0ul;
}

/*
 * Read only. Records the state "down" restores and returns nonzero when
 * it is the one Phase 0 found and this sequence assumes: OTG 0's lock
 * free and selecting itself, pipe 1's power domains on, HUBP1 blanked,
 * MPCC1 idle and out of OPP 0's tree (the mux at MPCC0).
 */
static int v9x_pre(void)
{
    v9x_begin();
    v9x_read(V9X_OTG0_GLOBAL_CONTROL0, "OTG0 global control 0");     /* 0 */
    v9x_read(V9X_OTG0_MASTER_UPDATE_LOCK, "OTG0 lock");              /* 1 */
    v9x_read(V9X_DOMAIN2_PG_STATUS, "HUBP1 power status");           /* 2 */
    v9x_read(V9X_DOMAIN3_PG_STATUS, "DPP1 power status");            /* 3 */
    v9x_read(V9X_HUBP1_DCHUBP_CNTL, "HUBP1 DCHUBP_CNTL");            /* 4 */
    v9x_read(V9X_HUBP1_CLK_CNTL, "HUBP1 clock");                     /* 5 */
    v9x_read(V9X_MPCC1_TOP_SEL, "MPCC1 top");                        /* 6 */
    v9x_read(V9X_MPCC1_BOT_SEL, "MPCC1 bottom");                     /* 7 */
    v9x_read(V9X_MPCC1_OPP_ID, "MPCC1 OPP");                         /* 8 */
    v9x_read(V9X_MPCC1_CONTROL, "MPCC1 control");                    /* 9 */
    v9x_read(V9X_MPCC1_UPDATE_LOCK_SEL, "MPCC1 lock select");        /* 10 */
    v9x_read(V9X_MPCC1_STATUS, "MPCC1 status");                      /* 11 */
    v9x_read(V9X_MPC_OUT0_MUX, "OPP0 mux");                          /* 12 */
    v9x_read(V9X_PIPE0(V9X_HUBPREQ1_ADDRESS), "HUBP0 address");      /* 13 */
    v9x_read(V9X_PIPE0(V9X_HUBPREQ1_ADDRESS_HIGH), "HUBP0 high");    /* 14 */
    v9x_read(V9X_PIPE0(V9X_HUBP1_PRI_VIEWPORT_DIM), "HUBP0 view");   /* 15 */
    v9x_read(V9X_PIPE0(V9X_HUBP1_SURFACE_CONFIG), "HUBP0 format");   /* 16 */
    v9x_read(V9X_PIPE0(V9X_HUBPREQ1_PITCH), "HUBP0 pitch");          /* 17 */
    v9x_read(V9X_DPPCLK0_DTO_PARAM, "DPPCLK0 DTO");                  /* 18 */
    v9x_read(V9X_DPPCLK1_DTO_PARAM, "DPPCLK1 DTO");                  /* 19 */
    v9x_read(V9X_DPPCLK_DTO_CTRL, "DPPCLK DTO control");             /* 20 */
    v9x_read(V9X_DPP0(V9X_DPP_TOP1_DPP_CONTROL), "DPP_TOP0");        /* 21 */
    v9x_read(V9X_DPP0(V9X_DSCL1_RECOUT_SIZE), "DSCL0 RECOUT size");  /* 22 */
    v9x_read(V9X_DPP0(V9X_DSCL1_AUTOCAL), "DSCL0 autocal");          /* 23 */
    if (!v9x_run("pre")) {
        return 0;
    }

    v9x_found_cntl = v9x_result.after[4];
    v9x_found_clk = v9x_result.after[5];
    v9x_found_control = v9x_result.after[9];
    v9x_pipe0_low = v9x_result.after[13];
    v9x_pipe0_high = v9x_result.after[14];
    v9x_pipe0_viewport = v9x_result.after[15];
    v9x_pipe0_recout = v9x_result.after[22];

    /* The rectangle maps through pipe 0's scaling, which the hardware
     * works out itself (AUTOCAL_MODE_AUTOSCALE, boot 239): without it
     * the copied ratio registers (0) would mean nothing. */
    if ((v9x_result.after[23] & V9X_AUTOCAL_MODE) != V9X_AUTOCAL_AUTOSCALE) {
        v9x_text("Report", "Refused", "pipe 0 scaler not in autoscale");
        return 0;
    }

    if ((v9x_result.after[0] & V9X_OTG_LOCK_SEL) != 0ul ||
        (v9x_result.after[1] & V9X_OTG_LOCK) != 0ul) {
        v9x_text("Report", "Refused", "OTG0 lock held or selects another");
        return 0;
    }
    if ((v9x_result.after[2] & V9X_PG_STATUS) != 0ul ||
        (v9x_result.after[3] & V9X_PG_STATUS) != 0ul) {
        v9x_text("Report", "Refused", "pipe 1 power-gated");
        return 0;
    }
    if ((v9x_found_cntl & V9X_HUBP_BLANK_EN) == 0ul) {
        v9x_text("Report", "Refused", "HUBP1 already unblanked");
        return 0;
    }
    /* MPCC1 free: idle as the video BIOS leaves it, or with its top
     * select 0Fh as a removal leaves it (its status then stays 0, never
     * idle again, boots 240 and 242). */
    if (((v9x_result.after[11] & V9X_MPCC_IDLE) == 0ul &&
         (v9x_result.after[6] & V9X_MPCC_SEL_MASK) != V9X_MPCC_SEL_MASK) ||
        (v9x_result.after[12] & V9X_MPC_OUT_MUX) != 0ul) {
        v9x_text("Report", "Refused", "MPCC1 busy or OPP0 mux not MPCC0");
        return 0;
    }
    if (v9x_result.after[20] != 0ul) {
        v9x_text("Report", "Refused", "DPP clock DTOs in use");
        return 0;
    }
    return 1;
}

/* The pattern: eight vertical bars, a 16-pixel white frame, a black
 * diagonal from the top left. 16 or 32 bits a pixel. */
static void v9x_pattern(BYTE *bits, DWORD pitch, DWORD width, DWORD height,
                        DWORD bpp)
{
    static const DWORD bars32[8] = {
        0xffffff, 0xffff00, 0x00ffff, 0x00ff00,
        0xff00ff, 0xff0000, 0x0000ff, 0x404040
    };
    DWORD x;
    DWORD y;
    DWORD colour;

    for (y = 0ul; y < height; ++y) {
        for (x = 0ul; x < width; ++x) {
            colour = bars32[(x * 8ul) / width];
            if (x < 16ul || y < 16ul || x >= width - 16ul ||
                y >= height - 16ul) {
                colour = 0xffffff;
            }
            if (x * height / width == y || x * height / width == y + 1ul) {
                colour = 0x000000;
            }
            if (bpp == 16ul) {
                ((WORD *)(bits + y * pitch))[x] =
                    (WORD)(((colour >> 8) & 0xf800ul) |
                           ((colour >> 5) & 0x07e0ul) |
                           ((colour >> 3) & 0x001ful));
            } else {
                ((DWORD *)(bits + y * pitch))[x] = colour;
            }
        }
    }
}

/* Where the surface lands, by the driver's own placement (dcn21_overlay.c,
 * host-tested): the whole surface into the rectangle. Returns nonzero when
 * the hardware can show it. */
static int v9x_place(DWORD pitch_bytes, DWORD bytes_per_pixel,
                     struct v9x_dcn21_overlay_place *place)
{
    struct v9x_dcn21_overlay_request request;

    request.desktop_w = v9x_pipe0_viewport & V9X_FIELD_LOW;
    request.desktop_h = (v9x_pipe0_viewport >> 16) & V9X_FIELD_LOW;
    request.panel_w = v9x_pipe0_recout & V9X_FIELD_LOW;
    request.panel_h = (v9x_pipe0_recout >> 16) & V9X_FIELD_LOW;
    request.surface_w = v9x_src_w;
    request.surface_h = v9x_src_h;
    request.pitch_bytes = pitch_bytes;
    request.bytes_per_pixel = bytes_per_pixel;
    request.src.left = 0l;
    request.src.top = 0l;
    request.src.right = (long)v9x_src_w;
    request.src.bottom = (long)v9x_src_h;
    request.dst.left = (long)v9x_rect_x;
    request.dst.top = (long)v9x_rect_y;
    request.dst.right = (long)(v9x_rect_x + v9x_rect_w);
    request.dst.bottom = (long)(v9x_rect_y + v9x_rect_h);
    return v9x_dcn21_overlay_place(&request, place) ==
           V9X_DCN21_OVERLAY_SHOW;
}

/* up A, under OTG 0's lock. */
static void v9x_build_up_a(DWORD low, DWORD high,
                           const struct v9x_dcn21_overlay_place *place)
{
    v9x_begin();
    v9x_lock();

    /* Clocks first: no DPP1 register before its gate is open. */
    v9x_copy(V9X_HUBP1_CLK_CNTL, V9X_PIPE0(V9X_HUBP1_CLK_CNTL),
             0xfffffffful, 0ul, "HUBP1 clock as HUBP0's");
    v9x_copy(V9X_DPP_TOP1_DPP_CONTROL, V9X_DPP0(V9X_DPP_TOP1_DPP_CONTROL),
             0xfffffffful, 0ul, "DPP_TOP1 as DPP_TOP0 (clock on)");

    v9x_copy_ranges(v9x_hubp_copies, V9X_COUNT_OF(v9x_hubp_copies),
                    V9X_HUBP_STRIDE, "copy HUBP");
    v9x_copy(V9X_HUBPREQ1_FLIP_CONTROL, V9X_PIPE0(V9X_HUBPREQ1_FLIP_CONTROL),
             ~V9X_FLIP_PENDING, 0ul, "copy FLIP_CONTROL");
    v9x_rmw(V9X_HUBPREQ1_PITCH, ~V9X_PITCH, place->pitch_pixels, "pitch");
    v9x_rmw(V9X_HUBPREQ1_ADDRESS_HIGH, 0ul, high, "address high");
    v9x_rmw(V9X_HUBPREQ1_ADDRESS, 0ul, low, "address");
    v9x_rmw(V9X_HUBP1_DCHUBP_CNTL, ~V9X_HUBP_VTG_SEL, 0ul, "VTG_SEL OTG0");

    v9x_copy_ranges(v9x_dpp_copies, V9X_COUNT_OF(v9x_dpp_copies),
                    V9X_DPP_STRIDE, "copy DPP");

    /* The rectangle: the source is the whole surface (the viewport, PRI
     * and SEC alike), its place on the panel DPP1's RECOUT. MPC_SIZE stays
     * pipe 0's (the stream's size): outside RECOUT, MPCC1 passes MPCC0
     * through. The scaler is set by hand with its autocal off: copied in
     * autoscale from pipe 0 it did not stretch to RECOUT (boot 242's
     * photos; dcn21_overlay.h). */
    v9x_rmw(V9X_HUBP1_PRI_VIEWPORT_DIM, 0ul,
            (place->view_h << 16) | place->view_w, "viewport size");
    v9x_rmw(V9X_HUBP1_SEC_VIEWPORT_DIM, 0ul,
            (place->view_h << 16) | place->view_w, "secondary viewport size");
    v9x_rmw(V9X_DSCL1_RECOUT_START, 0ul,
            (place->out_y << 16) | place->out_x, "RECOUT start");
    v9x_rmw(V9X_DSCL1_RECOUT_SIZE, 0ul,
            (place->out_h << 16) | place->out_w, "RECOUT size");
    v9x_rmw(V9X_DSCL1_AUTOCAL, ~V9X_AUTOCAL_MODE, 0ul, "autocal off");
    v9x_rmw(V9X_DSCL1_H_RATIO, 0ul, place->h_ratio, "H ratio");
    v9x_rmw(V9X_DSCL1_H_RATIO_C, 0ul, place->h_ratio, "H ratio C");
    v9x_rmw(V9X_DSCL1_V_RATIO, 0ul, place->v_ratio, "V ratio");
    v9x_rmw(V9X_DSCL1_V_RATIO_C, 0ul, place->v_ratio, "V ratio C");
    v9x_rmw(V9X_DSCL1_H_INIT, 0ul, place->h_init, "H init");
    v9x_rmw(V9X_DSCL1_H_INIT_C, 0ul, place->h_init, "H init C");
    v9x_rmw(V9X_DSCL1_V_INIT, 0ul, place->v_init, "V init");
    v9x_rmw(V9X_DSCL1_V_INIT_BOT, 0ul, place->v_init_bot, "V init bottom");
    v9x_rmw(V9X_DSCL1_V_INIT_C, 0ul, place->v_init, "V init C");
    v9x_rmw(V9X_DSCL1_V_INIT_BOT_C, 0ul, place->v_init_bot,
            "V init bottom C");

    /* MPCC1 above MPCC0 (mpc1_insert_plane, insert above): DPP1 on top,
     * MPCC0 below, OPP 0, blending with MPCC0's alpha settings (global
     * alpha FFh: opaque), on OTG 0's lock. */
    v9x_copy_ranges(v9x_mpcc_copies, V9X_COUNT_OF(v9x_mpcc_copies),
                    V9X_MPCC_STRIDE, "copy MPCC");
    v9x_copy(V9X_MPCC1_CONTROL, V9X_MPCC0(V9X_MPCC1_CONTROL), ~V9X_MPCC_MODE,
             V9X_MPCC_MODE_TOP_BOT_BLEND, "MPCC1 control, blend");
    v9x_rmw(V9X_MPCC1_UPDATE_LOCK_SEL, 0ul, 0ul, "MPCC1 lock select OTG0");
    v9x_rmw(V9X_MPCC1_TOP_SEL, 0ul, 1ul, "MPCC1 top DPP1");
    v9x_rmw(V9X_MPCC1_BOT_SEL, 0ul, 0ul, "MPCC1 bottom MPCC0");
    v9x_rmw(V9X_MPCC1_OPP_ID, 0ul, 0ul, "MPCC1 OPP0");

    v9x_unlock();
}

/* up B, under OTG 0's lock. */
static void v9x_build_up_b(void)
{
    v9x_begin();
    v9x_lock();
    v9x_rmw(V9X_HUBP1_DCHUBP_CNTL,
            ~(V9X_HUBP_BLANK_EN | V9X_HUBP_TTU_DISABLE |
              V9X_HUBP_UNDERFLOW_CLEAR),
            V9X_HUBP_UNDERFLOW_CLEAR, "HUBP1 unblank");
    v9x_rmw(V9X_MPC_OUT0_MUX, ~V9X_MPC_OUT_MUX, 1ul, "OPP0 mux MPCC1");
    v9x_unlock();
}

static void v9x_build_status(void)
{
    v9x_begin();
    v9x_read(V9X_HUBP1_DCHUBP_CNTL, "HUBP1 DCHUBP_CNTL");
    v9x_read(V9X_PIPE0(V9X_HUBP1_DCHUBP_CNTL), "HUBP0 DCHUBP_CNTL");
    v9x_read(V9X_HUBPREQ1_FLIP_CONTROL, "HUBP1 FLIP_CONTROL");
    v9x_read(V9X_HUBPREQ1_INUSE, "HUBP1 INUSE");
    v9x_read(V9X_HUBPREQ1_INUSE_HIGH, "HUBP1 INUSE_HIGH");
    v9x_read(V9X_HUBPREQ1_EARLIEST, "HUBP1 EARLIEST_INUSE");
    v9x_read(V9X_HUBPREQ1_EARLIEST_HIGH, "HUBP1 EARLIEST_INUSE_HIGH");
    v9x_read(V9X_MPCC1_STATUS, "MPCC1 status");
    v9x_read(V9X_MPCC0(V9X_MPCC1_STATUS), "MPCC0 status");
    v9x_read(V9X_MPC_OUT0_MUX, "OPP0 mux");
    v9x_read(V9X_OTG0_MASTER_UPDATE_LOCK, "OTG0 lock");
}

/*
 * down 1, under OTG 0's lock: out of the tree as mpc1_remove_mpcc and
 * mpc1_mpc_init leave an unused MPCC, every select 0Fh (none). The first
 * run (boot 239) put back the selects it found instead (top DPP1, bottom
 * and OPP 1, the video BIOS's reset values), then gated DPP1's clock:
 * MPCC1 read neither idle nor busy afterwards and the panel stayed black
 * until a restart.
 */
static void v9x_build_down_1(void)
{
    v9x_begin();
    v9x_lock();
    v9x_rmw(V9X_MPC_OUT0_MUX, ~V9X_MPC_OUT_MUX, 0ul, "OPP0 mux MPCC0");
    v9x_rmw(V9X_MPCC1_TOP_SEL, 0ul, V9X_MPCC_SEL_MASK, "MPCC1 top none");
    v9x_rmw(V9X_MPCC1_BOT_SEL, 0ul, V9X_MPCC_SEL_MASK, "MPCC1 bottom none");
    v9x_rmw(V9X_MPCC1_OPP_ID, 0ul, V9X_MPCC_SEL_MASK, "MPCC1 OPP none");
    v9x_rmw(V9X_MPCC1_CONTROL, 0ul, v9x_found_control,
            "MPCC1 control as found");
    v9x_unlock();
}

/* down 2, after the update: MPCC1 idle (mpc1_assert_idle_mpcc), then
 * HUBP1 blanked and drained, clocks gated, MPCC1's lock select none. */
static void v9x_build_down_2(void)
{
    v9x_begin();
    v9x_rmw(V9X_MPCC1_UPDATE_LOCK_SEL, 0ul, V9X_MPCC_SEL_MASK,
            "MPCC1 lock select none");
    v9x_rmw(V9X_HUBP1_DCHUBP_CNTL, ~V9X_HUBP_BLANK_EN, V9X_HUBP_BLANK_EN,
            "HUBP1 blank");
    v9x_wait(V9X_HUBP1_DCHUBP_CNTL, V9X_HUBP_NO_OUTSTANDING_REQ,
             V9X_HUBP_NO_OUTSTANDING_REQ, "HUBP1 drained");
    v9x_rmw(V9X_HUBP1_DCHUBP_CNTL, ~(V9X_HUBP_VTG_SEL | V9X_HUBP_TTU_DISABLE),
            v9x_found_cntl & (V9X_HUBP_VTG_SEL | V9X_HUBP_TTU_DISABLE),
            "HUBP1 VTG_SEL as found");
    v9x_rmw(V9X_DPP_TOP1_DPP_CONTROL, ~V9X_DPP_CLOCK_ENABLE, 0ul,
            "DPP_TOP1 clock off");
    v9x_rmw(V9X_HUBP1_CLK_CNTL, 0ul, v9x_found_clk, "HUBP1 clock as found");
}

/* A frame or two for a vertical update to take what an unlock released. */
static void v9x_settle(void)
{
    Sleep(100ul);
}

/* Skips the program name; returns the first argument, the rest after it
 * through *rest. */
static const char *v9x_args(const char **rest)
{
    const char *at;
    int quoted;

    at = GetCommandLineA();
    quoted = 0;
    while (*at != '\0' && (quoted || (*at != ' ' && *at != '\t'))) {
        if (*at == '"') {
            quoted = !quoted;
        }
        ++at;
    }
    while (*at == ' ' || *at == '\t') {
        ++at;
    }
    *rest = at;
    while (**rest != '\0' && **rest != ' ' && **rest != '\t') {
        ++*rest;
    }
    while (**rest == ' ' || **rest == '\t') {
        ++*rest;
    }
    return at;
}

static int v9x_word_is(const char *at, const char *word)
{
    while (*word != '\0') {
        if ((*at | 0x20) != *word) {
            return 0;
        }
        ++at;
        ++word;
    }
    return *at == '\0' || *at == ' ' || *at == '\t';
}

static DWORD v9x_seconds(const char *at)
{
    DWORD value = 0ul;

    while (*at >= '0' && *at <= '9' && value <= V9X_SHOW_MAX) {
        value = value * 10ul + (DWORD)(*at - '0');
        ++at;
    }
    if (value == 0ul || value > V9X_SHOW_MAX) {
        return V9X_SHOW_SECONDS;
    }
    return value;
}

/* Reads a decimal number at *at and moves past it and any spaces after;
 * 0 when there is none. */
static DWORD v9x_number(const char **at)
{
    DWORD value = 0ul;

    while (**at >= '0' && **at <= '9' && value < 100000ul) {
        value = value * 10ul + (DWORD)(**at - '0');
        ++*at;
    }
    while (**at == ' ' || **at == '\t') {
        ++*at;
    }
    return value;
}

/* show [seconds [x y width height]]: the rectangle in desktop pixels,
 * the whole desktop when left out. Returns the seconds. */
static DWORD v9x_show_args(const char *rest)
{
    DWORD seconds = v9x_seconds(rest);

    (void)v9x_number(&rest);
    v9x_rect_x = v9x_number(&rest);
    v9x_rect_y = v9x_number(&rest);
    v9x_rect_w = v9x_number(&rest);
    v9x_rect_h = v9x_number(&rest);
    v9x_src_w = v9x_number(&rest);
    v9x_src_h = v9x_number(&rest);
    return seconds;
}

/* No C runtime is linked: ZeroMemory would pull in memset. */
static void v9x_zero(void *at, DWORD bytes)
{
    BYTE *byte = (BYTE *)at;

    while (bytes != 0ul) {
        *byte++ = 0;
        --bytes;
    }
}

typedef HRESULT (WINAPI *V9X_DD_CREATE)(GUID *guid, LPDIRECTDRAW *object,
                                        IUnknown *outer);

/*
 * show: the surface, the pre-check, up, status, the wait, down, status.
 * Returns the exit code.
 */
static UINT v9x_show(DWORD seconds)
{
    HMODULE module;
    V9X_DD_CREATE create;
    LPDIRECTDRAW dd = 0;
    LPDIRECTDRAWSURFACE primary = 0;
    LPDIRECTDRAWSURFACE surface = 0;
    DDSURFACEDESC desc;
    HRESULT hr;
    DWORD width;
    DWORD height;
    DWORD bpp;
    DWORD pitch;
    DWORD primary_at;
    DWORD surface_at;
    DWORD delta;
    DWORD low;
    DWORD high;
    UINT code = 0u;
    int up_a;
    struct v9x_dcn21_overlay_place place;

    if (!v9x_pre()) {
        v9x_text("Report", "Result", "PRE-CHECK-FAILED");
        return 3u;
    }
    width = v9x_pipe0_viewport & V9X_FIELD_LOW;
    height = (v9x_pipe0_viewport >> 16) & V9X_FIELD_LOW;
    if (v9x_rect_w == 0ul) {
        v9x_rect_x = 0ul;
        v9x_rect_y = 0ul;
        v9x_rect_w = width;
        v9x_rect_h = height;
    }
    if (v9x_rect_h == 0ul || v9x_rect_x + v9x_rect_w > width ||
        v9x_rect_y + v9x_rect_h > height) {
        v9x_text("Report", "Result", "RECT-OUTSIDE-DESKTOP");
        return 2u;
    }
    if (v9x_src_w == 0ul || v9x_src_h == 0ul) {
        v9x_src_w = v9x_rect_w;
        v9x_src_h = v9x_rect_h;
    }

    module = LoadLibraryA("DDRAW.DLL");
    create = module ? (V9X_DD_CREATE)GetProcAddress(module,
                                                     "DirectDrawCreate") : 0;
    if (create == 0 || create(0, &dd, 0) != DD_OK) {
        v9x_text("Report", "Result", "NO-DIRECTDRAW");
        return 4u;
    }
    IDirectDraw_SetCooperativeLevel(dd, 0, DDSCL_NORMAL);

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS;
    desc.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    hr = IDirectDraw_CreateSurface(dd, &desc, &primary, 0);
    if (hr != DD_OK) {
        v9x_key("Report", "PrimaryHr", (DWORD)hr);
        code = 5u;
        goto release;
    }
    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface_Lock(primary, 0, &desc, DDLOCK_WAIT, 0);
    if (hr != DD_OK) {
        v9x_key("Report", "PrimaryLockHr", (DWORD)hr);
        code = 5u;
        goto release;
    }
    primary_at = (DWORD)desc.lpSurface;
    bpp = desc.ddpfPixelFormat.dwRGBBitCount;
    IDirectDrawSurface_Unlock(primary, 0);
    if (desc.dwWidth != width || desc.dwHeight != height ||
        (bpp != 16ul && bpp != 32ul)) {
        v9x_text("Report", "Result", "DESKTOP-NOT-PIPE0-VIEWPORT");
        code = 6u;
        goto release;
    }

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    desc.dwWidth = v9x_src_w;
    desc.dwHeight = v9x_src_h;
    desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
    hr = IDirectDraw_CreateSurface(dd, &desc, &surface, 0);
    if (hr != DD_OK) {
        v9x_key("Report", "SurfaceHr", (DWORD)hr);
        code = 7u;
        goto release;
    }
    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface_Lock(surface, 0, &desc, DDLOCK_WAIT, 0);
    if (hr != DD_OK) {
        v9x_key("Report", "SurfaceLockHr", (DWORD)hr);
        code = 7u;
        goto release;
    }
    surface_at = (DWORD)desc.lpSurface;
    pitch = (DWORD)desc.lPitch;
    v9x_pattern((BYTE *)desc.lpSurface, pitch, v9x_src_w, v9x_src_h, bpp);
    IDirectDrawSurface_Unlock(surface, 0);

    /* The surface's GPU address: pipe 0's, moved by the distance between
     * the locked pointers (both in the one linear frame buffer mapping). */
    delta = surface_at - primary_at;
    low = v9x_pipe0_low + delta;
    high = v9x_pipe0_high;
    if (surface_at > primary_at && low < v9x_pipe0_low) {
        ++high;
    }
    if (surface_at < primary_at && low > v9x_pipe0_low) {
        --high;
    }
    v9x_key("Report", "PrimaryPointer", primary_at);
    v9x_key("Report", "SurfacePointer", surface_at);
    v9x_key("Report", "SurfacePitch", pitch);
    v9x_key("Report", "OverlayAddress", low);
    v9x_key("Report", "OverlayAddressHigh", high);
    if ((low & (V9X_ROW_ALIGN - 1ul)) != 0ul ||
        (pitch & (V9X_ROW_ALIGN - 1ul)) != 0ul) {
        v9x_text("Report", "Result", "SURFACE-NOT-256-ALIGNED");
        code = 8u;
        goto release;
    }

    if (!v9x_place(pitch, bpp / 8ul, &place)) {
        v9x_text("Report", "Result", "PLACEMENT-REFUSED");
        code = 8u;
        goto release;
    }
    v9x_key("Report", "HRatio", place.h_ratio);
    v9x_key("Report", "VRatio", place.v_ratio);
    v9x_key("Report", "HInit", place.h_init);
    v9x_key("Report", "VInit", place.v_init);
    v9x_build_up_a(low, high, &place);
    up_a = v9x_run("up A");
    if ((v9x_result.status & V9X_ST_OPS_RUN) == 0ul) {
        /* OVL.VXD runs a list whole or not at all: nothing was written,
         * and "down" must not touch DPP1, whose clock is still off. */
        v9x_text("Report", "Result", "UP-NOT-RUN");
        code = 10u;
        goto release;
    }
    v9x_settle();
    if (up_a) {
        v9x_build_up_b();
        if (v9x_run("up B")) {
            v9x_settle();
            v9x_build_status();
            v9x_run("status up");
            Sleep(seconds * 1000ul);
            v9x_build_status();
            v9x_run("status before down");
        } else {
            code = 11u;
        }
    } else {
        code = 10u;
    }

    /* Down whatever happened above: its writes are the found state. */
    v9x_build_down_1();
    if (!v9x_run("down 1")) {
        code = 12u;
    }
    v9x_settle();
    v9x_build_status();
    v9x_run("status after down 1");

    /* Ten seconds with pipe 1 out of the tree but still clocked: if the
     * panel goes black, it does so here or after down 2, and the owner
     * can say which. */
    Sleep(V9X_DOWN_PAUSE_MS);

    /* No wait for MPCC_IDLE (mpc1_assert_idle_mpcc): on boot 240 MPCC1
     * read 0 for over 30 s with every select 0Fh, and blanking HUBP1 and
     * gating both clocks then, one step at a time, kept the desktop. The
     * first run's black screen came from putting back the selects found
     * (top DPP1, bottom itself, OPP 1), not from the gating. */
    v9x_build_down_2();
    if (!v9x_run("down 2")) {
        code = 13u;
    }
    v9x_build_status();
    v9x_run("status down");
    if (code == 0u) {
        v9x_text("Report", "Result", "SHOWN-AND-REMOVED");
    } else {
        v9x_text("Report", "Result", "SEQUENCE-FAILED");
    }

release:
    if (surface != 0) {
        IDirectDrawSurface_Release(surface);
    }
    if (primary != 0) {
        IDirectDrawSurface_Release(primary);
    }
    IDirectDraw_Release(dd);
    return code;
}

/*
 * dd: the same pattern through DirectDraw's own overlay calls, so through
 * the driver (ddhal_overlay.c), with no register written here. Reports
 * the caps the driver claims, the overlay surface's pitch, and every
 * result. The rectangle and source size are show's.
 */
static UINT v9x_dd_overlay(DWORD seconds)
{
    HMODULE module;
    V9X_DD_CREATE create;
    LPDIRECTDRAW dd = 0;
    LPDIRECTDRAWSURFACE primary = 0;
    LPDIRECTDRAWSURFACE overlay = 0;
    DDSURFACEDESC desc;
    DDCAPS caps;
    RECT src;
    RECT dst;
    HRESULT hr;
    UINT code = 0u;

    module = LoadLibraryA("DDRAW.DLL");
    create = module ? (V9X_DD_CREATE)GetProcAddress(module,
                                                     "DirectDrawCreate") : 0;
    if (create == 0 || create(0, &dd, 0) != DD_OK) {
        v9x_text("Report", "Result", "NO-DIRECTDRAW");
        return 4u;
    }
    IDirectDraw_SetCooperativeLevel(dd, 0, DDSCL_NORMAL);

    v9x_zero(&caps, sizeof(caps));
    caps.dwSize = sizeof(caps);
    hr = IDirectDraw_GetCaps(dd, &caps, 0);
    v9x_key("DirectDraw", "GetCapsHr", (DWORD)hr);
    v9x_key("DirectDraw", "Caps", caps.dwCaps);
    v9x_key("DirectDraw", "SurfaceCaps", caps.ddsCaps.dwCaps);
    v9x_key("DirectDraw", "MaxVisibleOverlays", caps.dwMaxVisibleOverlays);
    v9x_key("DirectDraw", "MinOverlayStretch", caps.dwMinOverlayStretch);
    v9x_key("DirectDraw", "MaxOverlayStretch", caps.dwMaxOverlayStretch);
    v9x_key("DirectDraw", "AlignStrideAlign", caps.dwAlignStrideAlign);
    if ((caps.dwCaps & DDCAPS_OVERLAY) == 0ul) {
        v9x_text("Report", "Result", "NO-OVERLAY-CAP");
        code = 20u;
        goto release;
    }

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS;
    desc.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    hr = IDirectDraw_CreateSurface(dd, &desc, &primary, 0);
    v9x_key("DirectDraw", "PrimaryHr", (DWORD)hr);
    if (hr != DD_OK) {
        code = 5u;
        goto release;
    }

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    desc.dwWidth = v9x_src_w;
    desc.dwHeight = v9x_src_h;
    desc.ddsCaps.dwCaps = DDSCAPS_OVERLAY | DDSCAPS_VIDEOMEMORY;
    hr = IDirectDraw_CreateSurface(dd, &desc, &overlay, 0);
    v9x_key("DirectDraw", "OverlayHr", (DWORD)hr);
    if (hr != DD_OK) {
        v9x_text("Report", "Result", "OVERLAY-NOT-CREATED");
        code = 21u;
        goto release;
    }
    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface_Lock(overlay, 0, &desc, DDLOCK_WAIT, 0);
    v9x_key("DirectDraw", "LockHr", (DWORD)hr);
    if (hr != DD_OK) {
        code = 22u;
        goto release;
    }
    v9x_key("DirectDraw", "OverlayPitch", (DWORD)desc.lPitch);
    v9x_pattern((BYTE *)desc.lpSurface, (DWORD)desc.lPitch, v9x_src_w,
                v9x_src_h, desc.ddpfPixelFormat.dwRGBBitCount);
    IDirectDrawSurface_Unlock(overlay, 0);

    src.left = 0;
    src.top = 0;
    src.right = (LONG)v9x_src_w;
    src.bottom = (LONG)v9x_src_h;
    dst.left = (LONG)v9x_rect_x;
    dst.top = (LONG)v9x_rect_y;
    dst.right = (LONG)(v9x_rect_x + v9x_rect_w);
    dst.bottom = (LONG)(v9x_rect_y + v9x_rect_h);
    hr = IDirectDrawSurface_UpdateOverlay(overlay, &src, primary, &dst,
                                          DDOVER_SHOW, 0);
    v9x_key("DirectDraw", "ShowHr", (DWORD)hr);
    if (hr != DD_OK) {
        v9x_text("Report", "Result", "SHOW-REFUSED");
        code = 23u;
        goto release;
    }
    Sleep(seconds * 500ul);

    /* Half way, a move: the box a quarter of its size left and up. */
    hr = IDirectDrawSurface_SetOverlayPosition(
        overlay, (LONG)(v9x_rect_x - v9x_rect_w / 4ul),
        (LONG)(v9x_rect_y - v9x_rect_h / 4ul));
    v9x_key("DirectDraw", "MoveHr", (DWORD)hr);
    Sleep(seconds * 500ul);

    hr = IDirectDrawSurface_UpdateOverlay(overlay, 0, primary, 0,
                                          DDOVER_HIDE, 0);
    v9x_key("DirectDraw", "HideHr", (DWORD)hr);
    v9x_text("Report", "Result", hr == DD_OK ? "SHOWN-MOVED-HIDDEN"
                                             : "HIDE-REFUSED");
    code = hr == DD_OK ? 0u : 24u;

release:
    if (overlay != 0) {
        IDirectDrawSurface_Release(overlay);
    }
    if (primary != 0) {
        IDirectDrawSurface_Release(primary);
    }
    IDirectDraw_Release(dd);
    return code;
}

void __stdcall V9xCezanneOverlayEntry(void)
{
    const char *verb;
    const char *rest;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_OVL_PATH);
    v9x_text("Report", "Tool", "V9XOVL");
    v9x_text("Report", "Build", V9X_BUILD_ID);

    v9x_config = v9x_find_cezanne();
    if (v9x_config == 0ul) {
        v9x_text("Report", "Result", "NO-CEZANNE");
        v9x_finish(1u);
    }
    v9x_key("Report", "Config", v9x_config);

    verb = v9x_args(&rest);
    if (v9x_word_is(verb, "state")) {
        v9x_text("Report", "Verb", "state");
        if (!v9x_pre()) {
            v9x_text("Report", "Result", "PRE-CHECK-FAILED");
            v9x_finish(3u);
        }
        v9x_build_status();
        v9x_run("status");
        v9x_text("Report", "Result", "STATE");
        v9x_finish(0u);
    }
    if (v9x_word_is(verb, "show")) {
        v9x_text("Report", "Verb", "show");
        v9x_finish(v9x_show(v9x_show_args(rest)));
    }
    if (v9x_word_is(verb, "dd")) {
        DWORD seconds;

        v9x_text("Report", "Verb", "dd");
        seconds = v9x_show_args(rest);
        if (v9x_rect_w == 0ul || v9x_rect_h == 0ul) {
            v9x_rect_x = 256ul;
            v9x_rect_y = 192ul;
            v9x_rect_w = 512ul;
            v9x_rect_h = 384ul;
        }
        if (v9x_src_w == 0ul || v9x_src_h == 0ul) {
            v9x_src_w = v9x_rect_w;
            v9x_src_h = v9x_rect_h;
        }
        v9x_finish(v9x_dd_overlay(seconds));
    }
    /* The rest of "down", a step at a time, for a pipe "show" left out of
     * the tree but not yet blanked or gated (MPCC1 never read idle on
     * boot 240): blank, then gate, each watched on the panel. */
    if (v9x_word_is(verb, "blank")) {
        v9x_text("Report", "Verb", "blank");
        v9x_begin();
        v9x_rmw(V9X_MPCC1_UPDATE_LOCK_SEL, 0ul, V9X_MPCC_SEL_MASK,
                "MPCC1 lock select none");
        v9x_rmw(V9X_HUBP1_DCHUBP_CNTL, ~V9X_HUBP_BLANK_EN, V9X_HUBP_BLANK_EN,
                "HUBP1 blank");
        v9x_wait(V9X_HUBP1_DCHUBP_CNTL, V9X_HUBP_NO_OUTSTANDING_REQ,
                 V9X_HUBP_NO_OUTSTANDING_REQ, "HUBP1 drained");
        v9x_run("blank");
        v9x_build_status();
        v9x_run("status");
        v9x_text("Report", "Result", "BLANK-DONE");
        v9x_finish(0u);
    }
    if (v9x_word_is(verb, "gate")) {
        v9x_text("Report", "Verb", "gate");
        v9x_begin();
        v9x_read(V9X_HUBP1_DCHUBP_CNTL, "HUBP1 DCHUBP_CNTL");
        v9x_run("check");
        if ((v9x_result.after[0] & V9X_HUBP_BLANK_EN) == 0ul) {
            v9x_text("Report", "Result", "REFUSED-NOT-BLANKED");
            v9x_finish(3u);
        }
        v9x_begin();
        v9x_rmw(V9X_HUBP1_DCHUBP_CNTL, ~V9X_HUBP_VTG_SEL, 0x10ul,
                "HUBP1 VTG_SEL 1 as the BIOS left it");
        v9x_rmw(V9X_DPP_TOP1_DPP_CONTROL, ~V9X_DPP_CLOCK_ENABLE, 0ul,
                "DPP_TOP1 clock off");
        v9x_rmw(V9X_HUBP1_CLK_CNTL, 0ul, 0x00500000ul,
                "HUBP1 clock as the BIOS left it");
        v9x_run("gate");
        v9x_build_status();
        v9x_run("status");
        v9x_text("Report", "Result", "GATE-DONE");
        v9x_finish(0u);
    }
    v9x_text("Report", "Result",
             "USAGE: V9XOVL state | show [seconds] | blank | gate");
    v9x_finish(2u);
}
