/*
 * V9XNVG.EXE: read-only register snapshot of a GeForce GT 630 (GF108) or a
 * GeForce RTX 3080 (GA102). Phase 1 of docs\plans\nvidia-gf108-gt630.md and
 * docs\plans\nvidia-ga102-rtx3080.md.
 *
 * Finds PCI 10DE:0F00 or 10DE:2216 by a PCI scan (configuration mechanism
 * #1, CF8h restored after each read), dumps its configuration space, loads
 * NVGMM.VXD and asks it for register offsets through BAR0, each read twice.
 * Writes C:\V9XDIAG\V9XNVG.INI:
 *
 *   [Report]    build, the device found, its BARs, each stage's outcome;
 *   [Config]    configuration space, C<offset>=dword, all 256 bytes;
 *   [Mmio]      every register read, as R<offset>=first[,second if it
 *               moved], with Name.<offset> on the first of a run;
 *   [PriErrors] the offsets that answered BADFxxxx, the chip's own word for
 *               a register it would not read;
 *   [Pramin]    the BAR1 and BAR3 instance blocks and page directories, if
 *               the PRAMIN window happens to cover them; it is never moved;
 *   [Decode]    the answers the two plans ask Phase 1 for.
 *
 * The capture runs in stages, always-present units first; an engine's
 * registers are read only if PMC_ENABLE has it on. Before each stage the
 * report, naming that stage, is committed to disk, so a machine that stops
 * leaves the stage it stopped in.
 *
 *   /bar1      also reads video memory through BAR1, and on a GF108 the
 *              same offsets through the BIOS framebuffer, to see how far
 *              BAR1 reaches. Asked for separately because an address BAR1
 *              does not map may raise a fault on the card.
 *   /bios      also copies the card's whole BIOS image, as it keeps it in
 *              video memory, to C:\V9XDIAG\V9XNVG.ROM. The copy at C0000h
 *              has lost its tables after start-up, the clock levels among
 *              them. GF108 only, and only where the PRAMIN window already
 *              shows it: the window is not moved.
 *   /selftest  loads the VxD and checks it refuses a bad address and the
 *              host bridge. Touches no display card; for any machine.
 *
 * Nothing is ever written to the card. Offsets and fields are nouveau's
 * (nvkm, Linux master, read 2026-12-27), not measured; the record of the
 * first run says which held.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>

#include "velocity9x/diagpaths.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_NVG_PATH         V9X_DIAG_PATH("V9XNVG.INI")
#define V9X_NVG_ROM_PATH     V9X_DIAG_PATH("V9XNVG.ROM")
#define V9X_NVG_VXD          "\\\\.\\NVGMM.VXD"
#define V9X_NVG_MAGIC        0x3147564eul
#define V9X_NVG_CAPTURE      1u
#define V9X_NVG_OFFSET_MAX   256u
#define V9X_NVG_HEADER       16u
#define V9X_NVG_VALUE_MAX    1024u
#define V9X_PCI_ADDRESS      ((WORD)0x0cf8u)
#define V9X_PCI_DATA         ((WORD)0x0cfcu)
#define V9X_PCI_ENABLE       0x80000000ul
#define V9X_PCI_BUSES        8ul
#define V9X_PCI_DEVICES      32ul
#define V9X_PCI_CONFIG_BYTES 256ul
#define V9X_PCI_COMMAND      0x04ul
#define V9X_PCI_MEMORY_ON    0x00000002ul
#define V9X_GF108_ID         0x0f0010deul
#define V9X_GA102_ID         0x221610deul

#define V9X_ST_MMIO_MAPPED     0x00000004ul
#define V9X_ST_SNAPSHOT_TAKEN  0x00000020ul
#define V9X_ST_NOT_OURS        0x00000080ul
#define V9X_ST_ADDRESS_INVALID 0x00000100ul

/* A register the chip refuses reads back as BADFxxxx. */
#define V9X_PRI_ERROR_MASK   0xffff0000ul
#define V9X_PRI_ERROR        0xbadf0000ul

/* NVGMM.VXD's video memory requests: bit 31, bit 30 for BAR1. */
#define V9X_NVG_VRAM_LFB     0x80000000ul
#define V9X_NVG_VRAM_BAR1    0xc0000000ul
#define V9X_NVG_VRAM_MASK    0x3ffffffful
#define V9X_NVG_LFB_BYTES    0x00e00000ul
#define V9X_NVG_BAR1_BYTES   0x04000000ul
#define V9X_NVG_VRAM_SAMPLES 128ul

/* PRAMIN: BAR0 + 700000h, 1 MiB at the video memory address 1700h holds
 * >> 16 (subdev/instmem/nv50.c). Instance and directory addresses are kept
 * as 4 KiB page numbers, because the RTX 3080's pass 32 bits. */
#define V9X_NVG_PRAMIN       0x700000ul
#define V9X_NVG_PRAMIN_PAGES 256ul
#define V9X_NVG_WINDOW_MASK  0x00fffffful
#define V9X_NVG_WINDOW_SHIFT 4u
#define V9X_NVG_PAGE_SHIFT   12u
#define V9X_NVG_INST_PAGE    0x0ffffffful
#define V9X_NVG_INST_PD      0x200ul
#define V9X_NVG_PD_DWORDS    64ul

/* The BIOS image: 619F04h bit 3 on, bits 1:0 1 for video memory, 31:8 its
 * address >> 8, or none for the last 64 KiB of the window
 * (subdev/bios/shadowramin.c). */
#define V9X_GF108_ROM_PLACE    0x619f04ul
#define V9X_GF108_ROM_ON       0x00000008ul
#define V9X_GF108_ROM_WHERE    0x00000003ul
#define V9X_GF108_ROM_VRAM     0x00000001ul
#define V9X_GF108_ROM_AT_PAGE  4u
#define V9X_GF108_ROM_LAST     0xf0ul
#define V9X_NVG_ROM_BYTES      0x10000ul
#define V9X_NVG_ROM_SIGNATURE  0x0000aa55ul

/* Registers read back for a decision or the decode. */
#define V9X_NVG_PMC_BOOT_0     0x000000ul
#define V9X_NVG_PMC_ENABLE     0x000200ul
#define V9X_NVG_PRAMIN_WINDOW  0x001700ul
#define V9X_GF108_BAR1_TABLE   0x001704ul
#define V9X_GF108_BAR3_TABLE   0x001714ul
#define V9X_GF108_TEMP         0x020400ul
#define V9X_GF108_FBPAS        0x02243cul
#define V9X_GF108_FBPA_OFF     0x022554ul
#define V9X_GF108_FBPA_SIZE    0x11020cul
#define V9X_GF108_FBPA_STEP    0x1000ul
#define V9X_GF108_FBPA_MAX     8ul
#define V9X_GF108_GR_UNITS     0x409604ul
#define V9X_GF108_GPC_TPCS     0x502608ul
#define V9X_GF108_GPC_STEP     0x8000ul
#define V9X_GF108_GPC_MAX      4ul
#define V9X_GF108_DISP_OWNER   0x610024ul
#define V9X_GA102_TEMP         0x020460ul
#define V9X_GA102_TOP_SIZE     0x0224fcul
#define V9X_GA102_TOP_TABLE    0x022800ul
#define V9X_GA102_TOP_MAX      64ul
#define V9X_GA102_BOOT_DONE    0x118128ul
#define V9X_GA102_BOOT_STAGE   0x118234ul
#define V9X_GA102_MEM_MIB      0x1183a4ul
#define V9X_GA102_MEM_LOCK     0x1fa80cul
#define V9X_GA102_DISP_UNITS   0x610060ul
#define V9X_GA102_DISP_OWNER   0x6254e8ul
#define V9X_GA102_BAR1_TABLE   0xb80f40ul
#define V9X_GA102_BAR3_TABLE   0xb80f48ul

/*
 * Field layouts, all nouveau's. PMC_BOOT_0 chipset 28:20, revision 7:0.
 * PMC_ENABLE on GF108: copy engine 0 00000040h, PFIFO 00000100h, PGRAPH
 * 00001000h (subdev/mc/gf100.c). BAR table registers: bit 31 set, a page
 * table is in use, clear, none; 27:0 the instance address >> 12
 * (subdev/bar/gf100.c, tu102.c). GF108 GR units: GPCs 4:0, ROPs 20:16
 * (engine/gr/gf100.c). GF108 display ownership 100h: still the BIOS's
 * (engine/disp/nv50.c); GA102's is 6254E8h bit 1 (disp/tu102.c). GA102
 * boot: 118128h bit 0 and 118234h low byte FFh (devinit/tu102.c). GA102
 * temperature: bit 29 valid, 16:3 in 1/256 degree (therm/gp100.c).
 */
#define V9X_NVG_CHIPSET_SHIFT  20u
#define V9X_NVG_CHIPSET_MASK   0x1fful
#define V9X_NVG_REVISION_MASK  0xfful
#define V9X_GF108_ENABLE_CE0   0x00000040ul
#define V9X_GF108_ENABLE_FIFO  0x00000100ul
#define V9X_GF108_ENABLE_GR    0x00001000ul
#define V9X_NVG_TABLE_VALID    0x80000000ul
#define V9X_GF108_GPC_MASK     0x1ful
#define V9X_GF108_DISP_VBIOS   0x00000100ul
#define V9X_GA102_DISP_VBIOS   0x00000002ul
#define V9X_GA102_BOOT_BIT     0x00000001ul
#define V9X_GA102_BOOT_MASK    0x000000fful
#define V9X_GA102_LOCKED       0x00000010ul
#define V9X_GA102_TEMP_VALID   0x20000000ul
#define V9X_GA102_TEMP_MASK    0x0001fff8ul
#define V9X_GA102_TEMP_SHIFT   8u

/* The GA102 device table, as nouveau's ga100_top_parse reads it. */
#define V9X_TOP_SIZE_SHIFT     20u
#define V9X_TOP_MORE           0x80000000ul
#define V9X_TOP_RUNLIST_MASK   0x00fffc00ul
#define V9X_TOP_TYPE_SHIFT     24u
#define V9X_TOP_TYPE_MASK      0x3ful
#define V9X_TOP_INST_SHIFT     16u
#define V9X_TOP_INST_MASK      0xful
#define V9X_TOP_TYPE_COPY      0x13ul
#define V9X_RUNLIST_MAX        32u

static DWORD v9x_inpd(WORD port);
#pragma aux v9x_inpd = "in eax,dx" parm [dx] value [eax] modify exact [eax]
static void v9x_outpd(WORD port, DWORD value);
#pragma aux v9x_outpd = "out dx,eax" parm [dx] [eax] modify exact []

/* count consecutive dwords from offset. */
struct v9x_nvg_run {
    DWORD offset;
    DWORD count;
    const char *name;
};

static const struct v9x_nvg_run v9x_gf108_global[] = {
    { 0x000000ul, 2ul, "PMC_BOOT_0" },
    { 0x000100ul, 1ul, "PMC_INTR" },
    { 0x000140ul, 1ul, "PMC_INTR_EN" },
    { 0x000200ul, 2ul, "PMC_ENABLE" },
    { 0x001700ul, 1ul, "PBUS_PRAMIN_WINDOW" },
    { 0x001704ul, 1ul, "PBUS_BAR1_TABLE" },
    { 0x001714ul, 1ul, "PBUS_BAR3_TABLE" },
    { 0x001718ul, 1ul, "PBUS_1718" },
    { 0x009400ul, 1ul, "PTIMER_TIME_0" },
    { 0x009410ul, 1ul, "PTIMER_TIME_1" },
    { 0x00e104ul, 2ul, "PGPIO_LINES_0_15" },
    { 0x00e280ul, 2ul, "PGPIO_LINES_16_31" },
    { 0x020400ul, 1ul, "PTHERM_TEMP" },
    { 0x022438ul, 1ul, "PTOP_FBPS" },
    { 0x02243cul, 1ul, "PTOP_FBPAS" },
    { 0x022554ul, 1ul, "PTOP_FBPAS_OFF" },
    { 0x100800ul, 1ul, "PFB_800" },
    { 0x100c80ul, 1ul, "PFB_MMU_CTRL" },
    { 0x101000ul, 1ul, "PSTRAPS" },
    { 0x121c58ul, 2ul, "PRING_INTR" },
    { 0x121c70ul, 3ul, "PRING_HUBS_ROPS_GPCS" },
    { 0x17e8dcul, 1ul, "PLTC_SLICES" }
};

static const struct v9x_nvg_run v9x_gf108_display[] = {
    { 0x610010ul, 1ul, "PDISP_INSTANCE" },
    { 0x610020ul, 5ul, "PDISP_INTR_0" },
    { 0x610184ul, 1ul, "PDISP_CAPS" },
    { 0x610200ul, 1ul, "PDISP_CORE_CTRL" },
    { 0x610a18ul, 0x4ful, "PDISP_HEAD0_STATE" },
    { 0x610b70ul, 0x14ul, "PDISP_SOR_STATE" },
    { 0x610f58ul, 0x4ful, "PDISP_HEAD1_STATE" },
    { 0x614004ul, 1ul, "PDISP_614004" },
    { 0x6194e8ul, 1ul, "PDISP_VGA_OWNER" }
};

/* Clocks: every register gf100_clk_read reads (subdev/clk/gf100.c). */
static const struct v9x_nvg_run v9x_gf108_clock[] = {
    { 0x00e800ul, 2ul, "PCLOCK_REF0_PLL" },
    { 0x00e820ul, 2ul, "PCLOCK_REF1_PLL" },
    { 0x132000ul, 2ul, "PCLOCK_MEM_PLL" },
    { 0x132020ul, 2ul, "PCLOCK_MEM_REF_PLL" },
    { 0x137000ul, 2ul, "PCLOCK_PLL_0" },
    { 0x137020ul, 2ul, "PCLOCK_PLL_1" },
    { 0x137040ul, 2ul, "PCLOCK_PLL_2" },
    { 0x1370e0ul, 2ul, "PCLOCK_PLL_7" },
    { 0x137100ul, 1ul, "PCLOCK_PLL_SELECT" },
    { 0x137120ul, 24ul, "PCLOCK_SOURCES" },
    { 0x137180ul, 6ul, "PCLOCK_SOURCES_HUB" },
    { 0x1371d0ul, 16ul, "PCLOCK_DIVIDERS" },
    { 0x137250ul, 16ul, "PCLOCK_OUTPUTS" },
    { 0x137300ul, 1ul, "PCLOCK_MEM_SOURCE" },
    { 0x137310ul, 1ul, "PCLOCK_MEM_DIVIDER" },
    { 0x137320ul, 1ul, "PCLOCK_MEM_REF_SOURCE" },
    { 0x137330ul, 1ul, "PCLOCK_MEM_REF_DIVIDER" },
    { 0x1373f0ul, 1ul, "PCLOCK_MEM_SELECT" }
};

static const struct v9x_nvg_run v9x_gf108_fifo[] = {
    { 0x002100ul, 1ul, "PFIFO_INTR" },
    { 0x002140ul, 1ul, "PFIFO_INTR_EN" },
    { 0x002200ul, 4ul, "PFIFO_2200" },
    { 0x002254ul, 1ul, "PFIFO_USERD_BAR1" },
    { 0x002270ul, 4ul, "PFIFO_RUNLIST" },
    { 0x00252cul, 1ul, "PFIFO_252C" },
    { 0x00254cul, 1ul, "PFIFO_254C" },
    { 0x00256cul, 1ul, "PFIFO_256C" },
    { 0x00258cul, 1ul, "PFIFO_258C" },
    { 0x00259cul, 3ul, "PFIFO_FAULT_UNITS" },
    { 0x002628ul, 4ul, "PFIFO_BLOCK_PREEMPT" },
    { 0x002640ul, 6ul, "PFIFO_ENGINE_STATUS" },
    { 0x003000ul, 16ul, "PFIFO_CHANNELS_0_7" }
};

static const struct v9x_nvg_run v9x_gf108_copy[] = {
    { 0x104040ul, 2ul, "PCE0_MAILBOX" },
    { 0x104100ul, 4ul, "PCE0_CPUCTL" },
    { 0x10412cul, 1ul, "PCE0_VERSION" }
};

static const struct v9x_nvg_run v9x_gf108_graph[] = {
    { 0x400100ul, 1ul, "PGRAPH_INTR" },
    { 0x400108ul, 1ul, "PGRAPH_TRAP" },
    { 0x400110ul, 1ul, "PGRAPH_110" },
    { 0x400118ul, 1ul, "PGRAPH_118" },
    { 0x40060cul, 1ul, "PGRAPH_BUSY" },
    { 0x400700ul, 3ul, "PGRAPH_STATUS" },
    { 0x409100ul, 4ul, "FECS_CPUCTL" },
    { 0x40912cul, 1ul, "FECS_VERSION" },
    { 0x409604ul, 1ul, "FECS_GPCS_ROPS" },
    { 0x409614ul, 1ul, "FECS_RESET" },
    { 0x409800ul, 8ul, "FECS_SCRATCH" },
    { 0x409b00ul, 1ul, "FECS_CHANNEL" },
    { 0x409c18ul, 1ul, "FECS_ERRORS" },
    { 0x41a100ul, 4ul, "GPCCS_CPUCTL" },
    { 0x41a12cul, 1ul, "GPCCS_VERSION" }
};

static const struct v9x_nvg_run v9x_ga102_global[] = {
    { 0x000000ul, 2ul, "PMC_BOOT_0" },
    { 0x000200ul, 1ul, "PMC_ENABLE" },
    { 0x000600ul, 1ul, "PMC_ENGINES" },
    { 0x001700ul, 1ul, "PBUS_PRAMIN_WINDOW" },
    { 0x009400ul, 1ul, "PTIMER_TIME_0" },
    { 0x009410ul, 1ul, "PTIMER_TIME_1" },
    { 0x020460ul, 1ul, "PTHERM_TEMP" },
    { 0x0224fcul, 1ul, "PTOP_TABLE_SIZE" },
    { 0x100c80ul, 1ul, "PFB_MMU_CTRL" },
    { 0x100cc4ul, 3ul, "PFB_CC4" },
    { 0x118128ul, 1ul, "BOOT_DONE" },
    { 0x118234ul, 1ul, "BOOT_STAGE" },
    { 0x1183a4ul, 1ul, "PFB_MEMORY_MIB" },
    { 0x1fa80cul, 1ul, "PFB_MEMORY_LOCK" },
    { 0x1fa828ul, 3ul, "PFB_PROTECTED_RANGES" },
    { 0x820c04ul, 1ul, "FUSE_DISPLAY_OFF" },
    { 0xb80f40ul, 1ul, "BAR1_TABLE" },
    { 0xb80f48ul, 1ul, "BAR3_TABLE" },
    { 0xb80f50ul, 1ul, "BAR_PENDING" },
    { 0xb830b0ul, 1ul, "TLB_FLUSH" }
};

static const struct v9x_nvg_run v9x_ga102_copy[] = {
    { 0x104028ul, 1ul, "PCE_MAP" },
    { 0x104424ul, 1ul, "PCE0_NONSTALL" },
    { 0x10442cul, 1ul, "PCE0_STALL" },
    { 0x1044a4ul, 1ul, "PCE1_NONSTALL" },
    { 0x1044acul, 1ul, "PCE1_STALL" },
    { 0x104524ul, 1ul, "PCE2_NONSTALL" },
    { 0x10452cul, 1ul, "PCE2_STALL" },
    { 0x1045a4ul, 1ul, "PCE3_NONSTALL" },
    { 0x1045acul, 1ul, "PCE3_STALL" },
    { 0x104624ul, 1ul, "PCE4_NONSTALL" },
    { 0x10462cul, 1ul, "PCE4_STALL" }
};

/* The display: what is present and who owns it, then the core channel's,
 * the heads' and window 0's state, assembled and armed copies. */
static const struct v9x_nvg_run v9x_ga102_display[] = {
    { 0x610010ul, 2ul, "PDISP_INSTANCE" },
    { 0x610060ul, 1ul, "PDISP_UNITS" },
    { 0x610074ul, 2ul, "PDISP_COUNTS" },
    { 0x6254e8ul, 1ul, "PDISP_OWNER" }
};

static const struct v9x_nvg_run v9x_ga102_display_state[] = {
    { 0x680200ul, 8ul, "CORE_ASSEMBLED" },
    { 0x680300ul, 32ul, "OUTPUTS_ASSEMBLED" },
    { 0x681000ul, 64ul, "WINDOWS_ASSEMBLED" },
    { 0x682000ul, 44ul, "HEAD0_ASSEMBLED" },
    { 0x688200ul, 8ul, "CORE_ARMED" },
    { 0x688300ul, 32ul, "OUTPUTS_ARMED" },
    { 0x689000ul, 64ul, "WINDOWS_ARMED" },
    { 0x68a000ul, 44ul, "HEAD0_ARMED" },
    { 0x68a400ul, 44ul, "HEAD1_ARMED" },
    { 0x68a800ul, 44ul, "HEAD2_ARMED" },
    { 0x68ac00ul, 44ul, "HEAD3_ARMED" },
    { 0x690200ul, 56ul, "WINDOW0_ASSEMBLED" },
    { 0x690a00ul, 56ul, "WINDOW0_ARMED" }
};

/* Under each runlist base (engine/fifo/ga100.c). */
static const struct v9x_nvg_run v9x_ga102_runlist[] = {
    { 0x004ul, 2ul, "RUNLIST_CHANNELS" },
    { 0x010ul, 2ul, "RUNLIST_PBDMAS" },
    { 0x080ul, 4ul, "RUNLIST_SUBMIT" },
    { 0x094ul, 2ul, "RUNLIST_BLOCK" },
    { 0x100ul, 1ul, "RUNLIST_INTR" },
    { 0x120ul, 1ul, "RUNLIST_INTR_EN" },
    { 0x160ul, 1ul, "RUNLIST_VECTOR" },
    { 0x200ul, 1ul, "RUNLIST_ENGINE0" },
    { 0x240ul, 1ul, "RUNLIST_ENGINE1" },
    { 0x300ul, 1ul, "RUNLIST_DOORBELL_EN" }
};

#define V9X_RUNS(table) (table), (sizeof(table) / sizeof((table)[0]))

struct v9x_nvg_request {
    DWORD config;
    DWORD count;
    DWORD offsets[V9X_NVG_OFFSET_MAX];
};

struct v9x_nvg_result {
    DWORD magic;
    DWORD status;
    DWORD id;
    DWORD bar0;
    DWORD accepted;
    DWORD boot0;
    DWORD cf8;
    DWORD refused_offset;
    DWORD config;
    DWORD bar1;
    DWORD class_revision;
    DWORD bar3;
    DWORD runlists;
    DWORD reserved[3];
    DWORD offsets[V9X_NVG_OFFSET_MAX];
    DWORD first[V9X_NVG_OFFSET_MAX];
    DWORD second[V9X_NVG_OFFSET_MAX];
};

/* The header must be the VxD's NVG_HEADER_DWORDS long. */
typedef char v9x_nvg_header_matches[
    offsetof(struct v9x_nvg_result, offsets) ==
    sizeof(DWORD) * V9X_NVG_HEADER ? 1 : -1];

struct v9x_nvg_value {
    DWORD offset;
    DWORD value;
};

static struct v9x_nvg_request v9x_request;
static struct v9x_nvg_result v9x_result;
static struct v9x_nvg_value v9x_values[V9X_NVG_VALUE_MAX];
static DWORD v9x_value_count;
static DWORD v9x_values_lost;
static DWORD v9x_pri_errors;
static DWORD v9x_lfb[V9X_NVG_VRAM_SAMPLES];
static HANDLE v9x_device = INVALID_HANDLE_VALUE;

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

static void v9x_text(const char *section, const char *key, const char *value)
{
    WritePrivateProfileStringA(section, key, value, V9X_NVG_PATH);
}

static void v9x_key(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_hex(text, value, 8);
    v9x_text(section, key, text);
}

static void v9x_number(const char *section, const char *key, DWORD value)
{
    char digits[11];
    char text[12];
    int count = 0;
    int at = 0;

    do {
        digits[count++] = (char)('0' + (int)(value % 10ul));
        value /= 10ul;
    } while (value != 0ul);
    while (count != 0) {
        text[at++] = digits[--count];
    }
    text[at] = '\0';
    v9x_text(section, key, text);
}

static void v9x_offset_key(char *key, const char *prefix, DWORD offset)
{
    lstrcpyA(key, prefix);
    v9x_hex(key + lstrlenA(prefix), offset, 6);
}

static int v9x_is_pri_error(DWORD value)
{
    return (value & V9X_PRI_ERROR_MASK) == V9X_PRI_ERROR;
}

/* Puts the report on the disk itself, not only in the profile cache. */
static void v9x_commit(void)
{
    HANDLE file;

    WritePrivateProfileStringA(0, 0, 0, V9X_NVG_PATH);
    file = CreateFileA(V9X_NVG_PATH, GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, 0);
    if (file != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(file);
        CloseHandle(file);
    }
}

static void v9x_finish(const char *result, UINT code)
{
    if (v9x_device != INVALID_HANDLE_VALUE) {
        CloseHandle(v9x_device);
    }
    v9x_number("Report", "PriErrors", v9x_pri_errors);
    v9x_number("Report", "ValuesNotKept", v9x_values_lost);
    v9x_text("Report", "Result", result);
    v9x_commit();
    ExitProcess(code);
}

/* Names the stage about to run, on disk before it touches the card. */
static void v9x_begin_stage(const char *stage)
{
    v9x_text("Report", "Stage", stage);
    v9x_commit();
}

static int v9x_switch_given(const char *switch_text)
{
    const char *line;
    int length;

    line = GetCommandLineA();
    length = lstrlenA(switch_text);
    while (*line != '\0') {
        if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, line,
                           length, switch_text, length) == CSTR_EQUAL) {
            return 1;
        }
        ++line;
    }
    return 0;
}

/* The VxD stays loaded for the whole run, so BAR0 is mapped once. */
static void v9x_open_vxd(void)
{
    v9x_device = CreateFileA(V9X_NVG_VXD, 0, 0, 0, CREATE_NEW,
                             FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (v9x_device == INVALID_HANDLE_VALUE) {
        v9x_key("Report", "LoadError", GetLastError());
        v9x_finish("VXD-LOAD-FAILED", 2u);
    }
}

/* One DIOC call of v9x_request; the status is the caller's to judge. */
static void v9x_call(void)
{
    DWORD returned = 0ul;

    if (!DeviceIoControl(v9x_device, V9X_NVG_CAPTURE, &v9x_request,
                         sizeof(v9x_request), &v9x_result,
                         sizeof(v9x_result), &returned, 0) ||
        returned != sizeof(v9x_result) ||
        v9x_result.magic != V9X_NVG_MAGIC) {
        v9x_key("Report", "Returned", returned);
        v9x_finish("DIOC-FAILED", 3u);
    }
}

/* Reads v9x_request, or ends the run saying why the VxD would not. */
static void v9x_capture(void)
{
    v9x_call();
    if ((v9x_result.status & V9X_ST_SNAPSHOT_TAKEN) == 0ul) {
        v9x_key("Report", "Status", v9x_result.status);
        v9x_key("Report", "Boot0", v9x_result.boot0);
        v9x_key("Report", "RefusedOffset", v9x_result.refused_offset);
        v9x_finish("CAPTURE-REFUSED", 4u);
    }
}

static void v9x_pair_text(char *text, DWORD index)
{
    v9x_hex(text, v9x_result.first[index], 8);
    if (v9x_result.second[index] != v9x_result.first[index]) {
        text[8] = ',';
        v9x_hex(text + 9, v9x_result.second[index], 8);
    }
}

/* Reads and publishes what v9x_request holds, then empties it. */
static void v9x_flush_registers(void)
{
    char key[24];
    char text[24];
    DWORD index;
    DWORD offset;

    if (v9x_request.count == 0ul) {
        return;
    }
    v9x_capture();
    for (index = 0ul; index < v9x_result.accepted; ++index) {
        offset = v9x_result.offsets[index];
        v9x_pair_text(text, index);
        v9x_offset_key(key, "R", offset);
        v9x_text("Mmio", key, text);
        if (v9x_is_pri_error(v9x_result.first[index])) {
            v9x_text("PriErrors", key, text);
            ++v9x_pri_errors;
        }
        if (v9x_value_count < V9X_NVG_VALUE_MAX) {
            v9x_values[v9x_value_count].offset = offset;
            v9x_values[v9x_value_count].value = v9x_result.first[index];
            ++v9x_value_count;
        } else {
            ++v9x_values_lost;
        }
    }
    v9x_request.count = 0ul;
}

/* Asks for every run in a table, moved up by base, in as many calls as it
 * takes. */
static void v9x_read_runs(DWORD base, const struct v9x_nvg_run *runs,
                          DWORD count)
{
    char key[24];
    DWORD run;
    DWORD dword;

    for (run = 0ul; run < count; ++run) {
        v9x_offset_key(key, "Name.", base + runs[run].offset);
        v9x_text("Mmio", key, runs[run].name);
        for (dword = 0ul; dword < runs[run].count; ++dword) {
            if (v9x_request.count == V9X_NVG_OFFSET_MAX) {
                v9x_flush_registers();
            }
            v9x_request.offsets[v9x_request.count++] =
                base + runs[run].offset + dword * 4ul;
        }
    }
    v9x_flush_registers();
}

static void v9x_stage(const char *stage, const struct v9x_nvg_run *runs,
                      DWORD count)
{
    v9x_begin_stage(stage);
    v9x_read_runs(0ul, runs, count);
    v9x_text("Stages", stage, "taken");
}

/* A value read earlier in the run, or 0. */
static DWORD v9x_value(DWORD offset)
{
    DWORD index;

    for (index = 0ul; index < v9x_value_count; ++index) {
        if (v9x_values[index].offset == offset) {
            return v9x_values[index].value;
        }
    }
    return 0ul;
}

/* A decoded answer, or the chip's refusal in its place. Returns nonzero if
 * the register answered. */
static int v9x_answered(const char *key, DWORD offset)
{
    if (v9x_is_pri_error(v9x_value(offset))) {
        v9x_text("Decode", key, "refused-by-the-chip");
        return 0;
    }
    return 1;
}

/* An engine's stage, only if PMC_ENABLE has the engine on. */
static int v9x_engine_stage(const char *stage, DWORD mask,
                            const struct v9x_nvg_run *runs, DWORD count)
{
    DWORD enable = v9x_value(V9X_NVG_PMC_ENABLE);

    if (v9x_is_pri_error(enable) || (enable & mask) != mask) {
        v9x_text("Stages", stage, "skipped-disabled");
        return 0;
    }
    v9x_stage(stage, runs, count);
    return 1;
}

/* The first of our cards on buses 0-7, function 0; 0 if none. */
static DWORD v9x_find_card(DWORD *id)
{
    DWORD bus;
    DWORD slot;
    DWORD config;

    for (bus = 0ul; bus < V9X_PCI_BUSES; ++bus) {
        for (slot = 0ul; slot < V9X_PCI_DEVICES; ++slot) {
            config = V9X_PCI_ENABLE | (bus << 16) | (slot << 11);
            *id = v9x_config_read(config, 0ul);
            if (*id == V9X_GF108_ID || *id == V9X_GA102_ID) {
                return config;
            }
        }
    }
    return 0ul;
}

static void v9x_publish_config(DWORD config)
{
    char key[8];
    DWORD offset;

    for (offset = 0ul; offset < V9X_PCI_CONFIG_BYTES; offset += 4ul) {
        key[0] = 'C';
        v9x_hex(key + 1, offset, 2);
        v9x_key("Config", key, v9x_config_read(config, offset));
    }
}

/* dwords of the video memory page through PRAMIN, from byte at within it.
 * Returns zero, reading nothing, if the window does not cover the page. */
static int v9x_read_page(DWORD page, DWORD at, DWORD dwords)
{
    DWORD window;
    DWORD index;

    window = v9x_value(V9X_NVG_PRAMIN_WINDOW);
    if (v9x_is_pri_error(window)) {
        return 0;
    }
    window = (window & V9X_NVG_WINDOW_MASK) << V9X_NVG_WINDOW_SHIFT;
    if (page < window || page - window >= V9X_NVG_PRAMIN_PAGES) {
        return 0;
    }
    for (index = 0ul; index < dwords; ++index) {
        v9x_request.offsets[index] = V9X_NVG_PRAMIN +
            ((page - window) << V9X_NVG_PAGE_SHIFT) + at + index * 4ul;
    }
    v9x_request.count = dwords;
    v9x_capture();
    v9x_request.count = 0ul;
    return 1;
}

static void v9x_publish_page(const char *prefix, DWORD at)
{
    char key[24];
    char text[24];
    DWORD index;

    for (index = 0ul; index < v9x_result.accepted; ++index) {
        v9x_offset_key(key, prefix, at + index * 4ul);
        v9x_pair_text(text, index);
        v9x_text("Pramin", key, text);
    }
}

/*
 * Follows one BAR's table register to its instance block and page
 * directory. The instance names the directory at 200h, low dword then high,
 * its low 12 bits flags (subdev/mmu/vmmgf100.c, vmmgp100.c).
 */
static void v9x_follow_table(DWORD table_register, const char *in_use_key,
                             const char *found_key, const char *inst_prefix,
                             const char *directory_prefix)
{
    DWORD table = v9x_value(table_register);
    DWORD directory;

    if (!v9x_answered(in_use_key, table_register)) {
        return;
    }
    if ((table & V9X_NVG_TABLE_VALID) == 0ul) {
        v9x_text("Decode", in_use_key, "no");
        return;
    }
    v9x_text("Decode", in_use_key, "yes");
    if (!v9x_read_page(table & V9X_NVG_INST_PAGE, V9X_NVG_INST_PD, 4ul)) {
        v9x_text("Decode", found_key, "instance-outside-pramin-window");
        return;
    }
    v9x_publish_page(inst_prefix, V9X_NVG_INST_PD);
    directory = (v9x_result.first[0] >> V9X_NVG_PAGE_SHIFT) |
                (v9x_result.first[1] << (32u - V9X_NVG_PAGE_SHIFT));
    if (!v9x_read_page(directory, 0ul, V9X_NVG_PD_DWORDS)) {
        v9x_text("Decode", found_key, "directory-outside-pramin-window");
        return;
    }
    v9x_publish_page(directory_prefix, 0ul);
    v9x_text("Decode", found_key, "read");
}

static void v9x_follow_tables(DWORD bar1_register, DWORD bar3_register)
{
    v9x_begin_stage("Tables");
    v9x_follow_table(bar1_register, "Bar1TableInUse", "Bar1Directory",
                     "Bar1Instance.", "Bar1Directory.");
    v9x_follow_table(bar3_register, "Bar3TableInUse", "Bar3Directory",
                     "Bar3Instance.", "Bar3Directory.");
    v9x_text("Stages", "Tables", "taken");
}

/* Memory per partition, MiB, for each one present and not fused off
 * (gf108_ram_probe_fbp_amount). */
static void v9x_gf108_memory(void)
{
    struct v9x_nvg_run run;
    DWORD count;
    DWORD off;
    DWORD part;
    DWORD offset;
    DWORD total = 0ul;

    if (!v9x_answered("MemoryMiB", V9X_GF108_FBPAS) ||
        !v9x_answered("MemoryMiB", V9X_GF108_FBPA_OFF)) {
        return;
    }
    count = v9x_value(V9X_GF108_FBPAS);
    off = v9x_value(V9X_GF108_FBPA_OFF);
    if (count > V9X_GF108_FBPA_MAX) {
        count = V9X_GF108_FBPA_MAX;
    }
    v9x_begin_stage("Memory");
    run.count = 1ul;
    run.name = "PFBPA_MIB";
    for (part = 0ul; part < count; ++part) {
        if ((off & (1ul << part)) != 0ul) {
            continue;
        }
        offset = V9X_GF108_FBPA_SIZE + part * V9X_GF108_FBPA_STEP;
        run.offset = offset;
        v9x_read_runs(0ul, &run, 1ul);
        if (!v9x_answered("MemoryMiB", offset)) {
            return;
        }
        total += v9x_value(offset);
    }
    v9x_number("Decode", "MemoryMiB", total);
    v9x_text("Stages", "Memory", "taken");
}

/* Shader units per GPC, once FECS's own register says how many GPCs. */
static void v9x_gf108_gpcs(void)
{
    struct v9x_nvg_run run;
    DWORD gpcs;
    DWORD gpc;

    if (!v9x_answered("Gpcs", V9X_GF108_GR_UNITS)) {
        return;
    }
    gpcs = v9x_value(V9X_GF108_GR_UNITS) & V9X_GF108_GPC_MASK;
    v9x_number("Decode", "Gpcs", gpcs);
    if (gpcs > V9X_GF108_GPC_MAX) {
        v9x_text("Stages", "Gpc", "skipped-count");
        return;
    }
    v9x_begin_stage("Gpc");
    run.count = 1ul;
    run.name = "GPC_TPCS";
    for (gpc = 0ul; gpc < gpcs; ++gpc) {
        run.offset = V9X_GF108_GPC_TPCS + gpc * V9X_GF108_GPC_STEP;
        v9x_read_runs(0ul, &run, 1ul);
    }
    v9x_text("Stages", "Gpc", "taken");
}

static void v9x_run_gf108(void)
{
    v9x_stage("Global", V9X_RUNS(v9x_gf108_global));
    if (v9x_answered("TemperatureC", V9X_GF108_TEMP)) {
        v9x_number("Decode", "TemperatureC", v9x_value(V9X_GF108_TEMP));
    }
    v9x_gf108_memory();
    v9x_stage("Display", V9X_RUNS(v9x_gf108_display));
    if (v9x_answered("DisplayOwner", V9X_GF108_DISP_OWNER)) {
        v9x_text("Decode", "DisplayOwner",
                 (v9x_value(V9X_GF108_DISP_OWNER) & V9X_GF108_DISP_VBIOS)
                 != 0ul ? "bios" : "not-bios");
    }
    v9x_stage("Clock", V9X_RUNS(v9x_gf108_clock));
    v9x_follow_tables(V9X_GF108_BAR1_TABLE, V9X_GF108_BAR3_TABLE);
    v9x_engine_stage("Fifo", V9X_GF108_ENABLE_FIFO,
                     V9X_RUNS(v9x_gf108_fifo));
    v9x_engine_stage("Copy", V9X_GF108_ENABLE_CE0,
                     V9X_RUNS(v9x_gf108_copy));
    if (v9x_engine_stage("Graph", V9X_GF108_ENABLE_GR,
                         V9X_RUNS(v9x_gf108_graph))) {
        v9x_gf108_gpcs();
    }
}

/*
 * The device table, then each distinct runlist it names. The parse is the
 * VxD's, which finds the bases for itself and refuses any other.
 */
static void v9x_ga102_runlists(void)
{
    DWORD bases[V9X_RUNLIST_MAX];
    struct v9x_nvg_run run;
    DWORD count = 0ul;
    DWORD copies = 0ul;
    DWORD size;
    DWORD index;
    DWORD seen;
    DWORD word;
    DWORD base;
    DWORD part = 0ul;

    if (!v9x_answered("Runlists", V9X_GA102_TOP_SIZE)) {
        return;
    }
    size = v9x_value(V9X_GA102_TOP_SIZE) >> V9X_TOP_SIZE_SHIFT;
    if (size > V9X_GA102_TOP_MAX) {
        v9x_number("Decode", "DeviceTableEntries", size);
        size = V9X_GA102_TOP_MAX;
    }
    if (size == 0ul) {
        v9x_text("Decode", "Runlists", "empty-device-table");
        return;
    }
    v9x_begin_stage("DeviceTable");
    run.offset = V9X_GA102_TOP_TABLE;
    run.count = size;
    run.name = "PTOP_DEVICES";
    v9x_read_runs(0ul, &run, 1ul);
    v9x_text("Stages", "DeviceTable", "taken");

    for (index = 0ul; index < size; ++index) {
        word = v9x_value(V9X_GA102_TOP_TABLE + index * 4ul);
        if (v9x_is_pri_error(word)) {
            break;
        }
        if (word == 0ul && part == 0ul) {
            continue;
        }
        if (part == 0ul &&
            ((word >> V9X_TOP_TYPE_SHIFT) & V9X_TOP_TYPE_MASK) ==
            V9X_TOP_TYPE_COPY) {
            ++copies;
        }
        base = word & V9X_TOP_RUNLIST_MASK;
        if (part == 2ul && base != 0ul) {
            for (seen = 0ul; seen < count && bases[seen] != base; ++seen) {
            }
            if (seen == count && count < V9X_RUNLIST_MAX) {
                bases[count++] = base;
            }
        }
        part = (word & V9X_TOP_MORE) != 0ul ? part + 1ul : 0ul;
    }
    v9x_number("Decode", "CopyEngines", copies);
    v9x_number("Decode", "Runlists", count);

    for (index = 0ul; index < count; ++index) {
        v9x_begin_stage("Runlist");
        v9x_key("Report", "RunlistBase", bases[index]);
        v9x_commit();
        v9x_read_runs(bases[index], V9X_RUNS(v9x_ga102_runlist));
    }
    v9x_text("Stages", "Runlist", count != 0ul ? "taken" : "skipped-none");
}

static void v9x_ga102_decode(void)
{
    DWORD value;

    if (v9x_answered("MemoryMiB", V9X_GA102_MEM_MIB)) {
        v9x_number("Decode", "MemoryMiB", v9x_value(V9X_GA102_MEM_MIB));
    }
    if (v9x_answered("BootFirmwareDone", V9X_GA102_BOOT_DONE) &&
        v9x_answered("BootFirmwareDone", V9X_GA102_BOOT_STAGE)) {
        v9x_text("Decode", "BootFirmwareDone",
                 (v9x_value(V9X_GA102_BOOT_DONE) & V9X_GA102_BOOT_BIT) != 0ul
                 && (v9x_value(V9X_GA102_BOOT_STAGE) & V9X_GA102_BOOT_MASK)
                 == V9X_GA102_BOOT_MASK ? "yes" : "no");
    }
    if (v9x_answered("ProtectedMemoryLocked", V9X_GA102_MEM_LOCK)) {
        v9x_text("Decode", "ProtectedMemoryLocked",
                 (v9x_value(V9X_GA102_MEM_LOCK) & V9X_GA102_LOCKED) != 0ul
                 ? "yes" : "no");
    }
    if (v9x_answered("TemperatureC", V9X_GA102_TEMP)) {
        value = v9x_value(V9X_GA102_TEMP);
        if ((value & V9X_GA102_TEMP_VALID) != 0ul) {
            v9x_number("Decode", "TemperatureC",
                       (value & V9X_GA102_TEMP_MASK) >>
                       V9X_GA102_TEMP_SHIFT);
        } else {
            v9x_text("Decode", "TemperatureC", "not-valid");
        }
    }
}

static void v9x_run_ga102(void)
{
    v9x_stage("Global", V9X_RUNS(v9x_ga102_global));
    v9x_ga102_decode();
    v9x_ga102_runlists();
    v9x_stage("Copy", V9X_RUNS(v9x_ga102_copy));
    v9x_stage("Display", V9X_RUNS(v9x_ga102_display));
    if (v9x_answered("DisplayOwner", V9X_GA102_DISP_OWNER)) {
        v9x_text("Decode", "DisplayOwner",
                 (v9x_value(V9X_GA102_DISP_OWNER) & V9X_GA102_DISP_VBIOS)
                 != 0ul ? "bios" : "not-bios");
    }
    if (v9x_answered("DisplayUnits", V9X_GA102_DISP_UNITS)) {
        v9x_key("Decode", "DisplayUnits", v9x_value(V9X_GA102_DISP_UNITS));
        v9x_stage("DisplayState", V9X_RUNS(v9x_ga102_display_state));
    } else {
        v9x_text("Stages", "DisplayState", "skipped-refused");
    }
    v9x_follow_tables(V9X_GA102_BAR1_TABLE, V9X_GA102_BAR3_TABLE);
}

/* One window of video memory, samples dwords step apart. With compare set,
 * the words are counted against the framebuffer's in v9x_lfb; words that
 * match only because both are zero prove nothing, so they are counted
 * apart. */
static void v9x_vram_window(const char *section, DWORD window, DWORD step,
                            DWORD samples, int compare)
{
    char key[24];
    char text[24];
    DWORD index;
    DWORD word;
    DWORD same = 0ul;
    DWORD same_nonzero = 0ul;
    DWORD zero = 0ul;
    DWORD ones = 0ul;
    DWORD refused = 0ul;

    v9x_begin_stage(section);
    for (index = 0ul; index < samples; ++index) {
        v9x_request.offsets[index] = window | (index * step);
    }
    v9x_request.count = samples;
    v9x_capture();
    v9x_request.count = 0ul;
    for (index = 0ul; index < v9x_result.accepted; ++index) {
        word = v9x_result.first[index];
        lstrcpyA(key, "W");
        v9x_hex(key + 1, v9x_result.offsets[index] & V9X_NVG_VRAM_MASK, 8);
        v9x_pair_text(text, index);
        v9x_text(section, key, text);
        if (word == 0ul) {
            ++zero;
        }
        if (word == 0xfffffffful) {
            ++ones;
        }
        if (v9x_is_pri_error(word)) {
            ++refused;
        }
        if (window == V9X_NVG_VRAM_LFB) {
            v9x_lfb[index] = word;
        }
        if (compare && word == v9x_lfb[index]) {
            ++same;
            if (word != 0ul) {
                ++same_nonzero;
            }
        }
    }
    v9x_number(section, "Samples", v9x_result.accepted);
    v9x_number(section, "Zero", zero);
    v9x_number(section, "AllOnes", ones);
    v9x_number(section, "Refused", refused);
    if (compare) {
        v9x_number(section, "SameAsFramebuffer", same);
        v9x_number(section, "SameAndNotZero", same_nonzero);
    }
    v9x_text("Stages", section, "taken");
}

static void v9x_run_bar1(DWORD id)
{
    if (id == V9X_GF108_ID) {
        v9x_vram_window("Framebuffer", V9X_NVG_VRAM_LFB,
                        V9X_NVG_LFB_BYTES / V9X_NVG_VRAM_SAMPLES,
                        V9X_NVG_VRAM_SAMPLES, 0);
        v9x_vram_window("Bar1Compare", V9X_NVG_VRAM_BAR1,
                        V9X_NVG_LFB_BYTES / V9X_NVG_VRAM_SAMPLES,
                        V9X_NVG_VRAM_SAMPLES, 1);
    }
    v9x_vram_window("Bar1Spread", V9X_NVG_VRAM_BAR1,
                    V9X_NVG_BAR1_BYTES / V9X_NVG_VRAM_SAMPLES,
                    V9X_NVG_VRAM_SAMPLES, 0);
}

/* The image, a page at a time, to its own file. */
static void v9x_run_bios(void)
{
    static const struct v9x_nvg_run place = { V9X_GF108_ROM_PLACE, 1ul,
                                              "PDISP_ROM_PLACE" };
    HANDLE file;
    DWORD word;
    DWORD first;
    DWORD at;
    DWORD written;

    v9x_begin_stage("Bios");
    v9x_read_runs(0ul, &place, 1ul);
    word = v9x_value(V9X_GF108_ROM_PLACE);
    if (v9x_is_pri_error(word) || (word & V9X_GF108_ROM_ON) == 0ul ||
        (word & V9X_GF108_ROM_WHERE) != V9X_GF108_ROM_VRAM) {
        v9x_text("Stages", "Bios", "skipped-not-in-video-memory");
        return;
    }
    if ((word >> 8) == 0ul) {
        first = ((v9x_value(V9X_NVG_PRAMIN_WINDOW) & V9X_NVG_WINDOW_MASK)
                 << V9X_NVG_WINDOW_SHIFT) + V9X_GF108_ROM_LAST;
    } else {
        first = (word & 0xffffff00ul) >> V9X_GF108_ROM_AT_PAGE;
    }
    v9x_key("Decode", "BiosImagePage", first);
    file = CreateFileA(V9X_NVG_ROM_PATH, GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE) {
        v9x_text("Stages", "Bios", "no-file");
        return;
    }
    for (at = 0ul; at < V9X_NVG_ROM_BYTES;
         at += V9X_NVG_OFFSET_MAX * 4ul) {
        if (!v9x_read_page(first + (at >> V9X_NVG_PAGE_SHIFT),
                           at & ((1ul << V9X_NVG_PAGE_SHIFT) - 1ul),
                           V9X_NVG_OFFSET_MAX)) {
            v9x_text("Stages", "Bios", "outside-pramin-window");
            break;
        }
        if (at == 0ul && (v9x_result.first[0] & 0xfffful) !=
                             V9X_NVG_ROM_SIGNATURE) {
            v9x_text("Stages", "Bios", "no-signature");
            break;
        }
        WriteFile(file, v9x_result.first, V9X_NVG_OFFSET_MAX * 4ul,
                  &written, 0);
    }
    CloseHandle(file);
    if (at == V9X_NVG_ROM_BYTES) {
        v9x_text("Stages", "Bios", "taken");
    }
}

/* The VxD's refusals, on any machine: a malformed configuration address,
 * then the host bridge at 0:0.0, which is neither card. Neither may map
 * anything. */
static void v9x_selftest(void)
{
    DWORD bad_status;
    DWORD bridge_status;

    v9x_open_vxd();
    v9x_request.count = 1ul;
    v9x_request.offsets[0] = V9X_NVG_PMC_BOOT_0;
    v9x_request.config = 0ul;
    v9x_call();
    bad_status = v9x_result.status;
    v9x_request.config = V9X_PCI_ENABLE;
    v9x_call();
    bridge_status = v9x_result.status;
    v9x_key("Report", "BadAddressStatus", bad_status);
    v9x_key("Report", "HostBridgeStatus", bridge_status);
    v9x_key("Report", "HostBridgeId", v9x_result.id);
    if (bad_status != V9X_ST_ADDRESS_INVALID ||
        bridge_status != V9X_ST_NOT_OURS || v9x_result.accepted != 0ul) {
        v9x_finish("SELFTEST-FAILED", 6u);
    }
    v9x_finish("SELFTEST-PASS", 0u);
}

void __stdcall V9xNvgMmioEntry(void)
{
    DWORD config;
    DWORD id;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_NVG_PATH);
    v9x_text("Report", "Tool", "V9XNVG");
    v9x_text("Report", "Build", V9X_BUILD_ID);
    v9x_text("Report", "Access", "mmio-read-only");
    if (v9x_switch_given("/selftest")) {
        v9x_selftest();
    }

    config = v9x_find_card(&id);
    if (config == 0ul) {
        v9x_finish("NO-GF108-OR-GA102", 1u);
    }
    v9x_text("Report", "Card", id == V9X_GF108_ID ? "GF108" : "GA102");
    v9x_key("Report", "Config", config);
    v9x_publish_config(config);
    if ((v9x_config_read(config, V9X_PCI_COMMAND) & V9X_PCI_MEMORY_ON) ==
        0ul) {
        v9x_finish("CARD-MEMORY-DECODE-OFF", 5u);
    }

    v9x_open_vxd();
    v9x_request.config = config;
    if (id == V9X_GF108_ID) {
        v9x_run_gf108();
    } else {
        v9x_run_ga102();
    }
    v9x_key("Report", "Status", v9x_result.status);
    v9x_key("Report", "Bar0", v9x_result.bar0);
    v9x_key("Report", "Bar1", v9x_result.bar1);
    v9x_key("Report", "Bar3", v9x_result.bar3);
    v9x_key("Report", "Boot0", v9x_result.boot0);
    v9x_key("Decode", "Chipset",
            (v9x_result.boot0 >> V9X_NVG_CHIPSET_SHIFT) &
            V9X_NVG_CHIPSET_MASK);
    v9x_key("Decode", "ChipRevision",
            v9x_result.boot0 & V9X_NVG_REVISION_MASK);
    if (v9x_switch_given("/bar1")) {
        v9x_run_bar1(id);
    }
    if (id == V9X_GF108_ID && v9x_switch_given("/bios")) {
        v9x_run_bios();
    }
    v9x_text("Report", "Stage", "done");
    v9x_finish("COMPLETE", 0u);
}
