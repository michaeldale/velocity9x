/*
 * V9XN34MM.EXE: NVIDIA GeForce FX 5200 (NV34) read-only register snapshot.
 *
 * Finds PCI 10DE:0322 by a PCI scan (configuration mechanism #1, CF8h
 * restored after each read), dumps its configuration space, loads
 * N34MM.VXD and asks it for register offsets through BAR0, each read twice.
 * Writes C:\V9XDIAG\V9XN34MM.INI:
 *
 *   [Report]  build, the device found, its BARs, the VxD's status, what was
 *             taken;
 *   [Config]  configuration space, C<offset>=dword, all 256 bytes;
 *   [Mmio]    every register read, as R<offset>=first[,second if it moved],
 *             with Name.<offset>;
 *   [Pramin]  PRAMIN samples, P<offset into the window>, non-zero words only;
 *   [Decode]  chipset and revision, which engines PMC_ENABLE has on, the
 *             memory size, the PFIFO instance tables, PGRAPH busy, the CRTC
 *             start.
 *
 * Captures in order: the always-present units (PMC, PBUS, PTIMER, PFB,
 * PEXTDEV, PCRTC, PRAMDAC); then PFIFO only if PMC_ENABLE has it on, and
 * PGRAPH only if it has PGRAPH on, because an engine whose enable bit is off
 * "disappears from MMIO space" (envytools pmc.rst); then PRAMIN: its first
 * 64 KiB every 100h bytes, and the whole 1 MiB every 1000h. /dense adds,
 * at every dword, the BIOS's RAMHT (first 2 KiB), RAMFC and RAMRO, and the
 * instance range xf86-video-nv writes its objects to (see the /dense
 * block below).
 *
 * Nothing is ever written: not a register, not video memory, not
 * configuration space. Offsets are nouveau's (engine/fifo/regsnv04.h,
 * engine/gr/regs.h, nouveau_reg.h, nvkm/engine/device/base.c) and Linux
 * riva_hw.c's (PCRTC, PRAMDAC); the first run's record says which held.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>

#include "velocity9x/diagpaths.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_N34MM_PATH       V9X_DIAG_PATH("V9XN34MM.INI")
#define V9X_N34MM_VXD        "\\\\.\\N34MM.VXD"
#define V9X_N34MM_MAGIC      0x4d4d3433ul
#define V9X_N34MM_CAPTURE    1u
#define V9X_N34MM_OFFSET_MAX 256u
#define V9X_N34MM_HEADER     16u
#define V9X_PCI_ADDRESS      ((WORD)0x0cf8u)
#define V9X_PCI_DATA         ((WORD)0x0cfcu)
#define V9X_PCI_ENABLE       0x80000000ul
#define V9X_PCI_BUSES        8ul
#define V9X_PCI_DEVICES      32ul
#define V9X_PCI_CONFIG_BYTES 256ul
#define V9X_NV34_ID          0x032210deul

#define V9X_ST_ID_MATCH        0x00000001ul
#define V9X_ST_MMIO_MAPPED     0x00000004ul
#define V9X_ST_IDENTITY_MATCH  0x00000008ul
#define V9X_ST_SNAPSHOT_TAKEN  0x00000020ul

/* PRAMIN: BAR0 + 700000h, 1 MiB (nvkm/subdev/instmem/nv04.c). */
#define V9X_NV34_PRAMIN_START  0x700000ul
#define V9X_NV34_PRAMIN_BYTES  0x100000ul
#define V9X_NV34_PRAMIN_FINE   0x000100ul
#define V9X_NV34_PRAMIN_COARSE 0x001000ul

/* Registers the decode reads back. */
#define V9X_NV34_PMC_BOOT_0       0x000000ul
#define V9X_NV34_PMC_ENABLE       0x000200ul
#define V9X_NV34_PBUS_1218        0x001218ul
#define V9X_NV34_PFIFO_RAMHT      0x002210ul
#define V9X_NV34_PFIFO_RAMFC      0x002214ul
#define V9X_NV34_PFIFO_RAMRO      0x002218ul
#define V9X_NV34_PFIFO_CACHES     0x002500ul
#define V9X_NV34_PFIFO_MODE       0x002504ul
#define V9X_NV34_CACHE1_PUSH1     0x003204ul
#define V9X_NV34_PFB_CONFIG_0     0x100200ul
#define V9X_NV34_PFB_FIFO_DATA    0x10020cul
#define V9X_NV34_PSTRAPS          0x101000ul
#define V9X_NV34_PGRAPH_STATUS    0x400700ul
#define V9X_NV34_PCRTC_START      0x600800ul

/*
 * Field layouts. PMC_BOOT_0: chipset (boot0 & 1FF00000h) >> 20, revision
 * 7:0 (nvkm/engine/device/base.c). PMC_ENABLE: PFIFO bit 8, PGRAPH bit 12
 * (envytools pmc.rst). PFB FIFO_DATA: the amount in 31:20, in MiB units
 * (nouveau_reg.h NV10_PFB_FIFO_DATA_RAM_AMOUNT_MB_MASK FFF00000h), so the
 * masked value is the byte count. RAMHT/RAMFC/RAMRO: nv17_fifo writes
 * (addr >> 8) in the low bits, RAMHT's size as (bits - 9) in 17:16 and its
 * search in 25:24, RAMFC's bit 16 set (engine/fifo/nv17.c). PGRAPH STATUS
 * non-zero is busy (nouveau nv04 gr idle wait).
 */
#define V9X_NV34_BOOT_CHIPSET_MASK  0x1ff00000ul
#define V9X_NV34_BOOT_CHIPSET_SHIFT 20u
#define V9X_NV34_BOOT_REV_MASK      0x000000fful
#define V9X_NV34_ENABLE_PFIFO       0x00000100ul
#define V9X_NV34_ENABLE_PGRAPH      0x00001000ul
#define V9X_NV34_FIFO_AMOUNT_MASK   0xfff00000ul
#define V9X_NV34_TABLE_ADDR_MASK    0x0000fffful
#define V9X_NV34_TABLE_ADDR_SHIFT   8u
#define V9X_NV34_RAMHT_BITS_SHIFT   16u
#define V9X_NV34_RAMHT_BITS_MASK    0x3ul
#define V9X_NV34_RAMHT_BITS_BASE    9ul

static DWORD v9x_inpd(WORD port);
#pragma aux v9x_inpd = "in eax,dx" parm [dx] value [eax] modify exact [eax]
static void v9x_outpd(WORD port, DWORD value);
#pragma aux v9x_outpd = "out dx,eax" parm [dx] [eax] modify exact []

struct v9x_n34mm_register {
    DWORD offset;
    const char *name;
};

/* First capture: units that are always present. */
static const struct v9x_n34mm_register v9x_global[] = {
    { 0x000000ul, "PMC_BOOT_0" },
    { 0x000004ul, "PMC_BOOT_1" },
    { 0x000100ul, "PMC_INTR_0" },
    { 0x000140ul, "PMC_INTR_EN_0" },
    { 0x000200ul, "PMC_ENABLE" },
    { 0x001080ul, "PBUS_DEBUG_0" },
    { 0x001084ul, "PBUS_DEBUG_1" },
    { 0x001088ul, "PBUS_DEBUG_2" },
    { 0x00108cul, "PBUS_DEBUG_3" },
    { 0x001100ul, "PBUS_INTR_0" },
    { 0x001140ul, "PBUS_INTR_EN_0" },
    { 0x001218ul, "PBUS_1218" },
    { 0x009100ul, "PTIMER_INTR_0" },
    { 0x009140ul, "PTIMER_INTR_EN_0" },
    { 0x009200ul, "PTIMER_NUMERATOR" },
    { 0x009210ul, "PTIMER_DENOMINATOR" },
    { 0x009400ul, "PTIMER_TIME_0" },
    { 0x009410ul, "PTIMER_TIME_1" },
    { 0x100000ul, "PFB_BOOT_0" },
    { 0x100080ul, "PFB_DEBUG_0" },
    { 0x100200ul, "PFB_CONFIG_0" },
    { 0x100204ul, "PFB_CONFIG_1" },
    { 0x100208ul, "PFB_208" },
    { 0x10020cul, "PFB_FIFO_DATA" },
    { 0x100240ul, "PFB_TILE_0" },
    { 0x100244ul, "PFB_TLIMIT_0" },
    { 0x100248ul, "PFB_TSIZE_0" },
    { 0x10024cul, "PFB_TSTATUS_0" },
    { 0x100250ul, "PFB_TILE_1" },
    { 0x100260ul, "PFB_TILE_2" },
    { 0x100270ul, "PFB_TILE_3" },
    { 0x100280ul, "PFB_TILE_4" },
    { 0x100290ul, "PFB_TILE_5" },
    { 0x1002a0ul, "PFB_TILE_6" },
    { 0x1002b0ul, "PFB_TILE_7" },
    { 0x100300ul, "PFB_ZCOMP_0" },
    { 0x100320ul, "PFB_320" },
    { 0x101000ul, "PEXTDEV_BOOT_0" },
    { 0x600100ul, "PCRTC_INTR_0" },
    { 0x600140ul, "PCRTC_INTR_EN_0" },
    { 0x600800ul, "PCRTC_START" },
    { 0x600804ul, "PCRTC_804" },
    { 0x600810ul, "PCRTC_CURSOR_CONFIG" },
    { 0x600860ul, "PCRTC_HEAD" },
    { 0x680500ul, "PRAMDAC_NVPLL" },
    { 0x680504ul, "PRAMDAC_MPLL" },
    { 0x680508ul, "PRAMDAC_VPLL" },
    { 0x68050cul, "PRAMDAC_PLL_SELECT" },
    { 0x680520ul, "PRAMDAC_VPLL2" },
    { 0x680600ul, "PRAMDAC_GENERAL_CONTROL" }
};

/* Second capture: PFIFO (engine/fifo/regsnv04.h). */
static const struct v9x_n34mm_register v9x_pfifo[] = {
    { 0x002040ul, "PFIFO_DELAY_0" },
    { 0x002044ul, "PFIFO_DMA_TIMESLICE" },
    { 0x002050ul, "PFIFO_NEXT_CHANNEL" },
    { 0x002080ul, "PFIFO_DEBUG_0" },
    { 0x002100ul, "PFIFO_INTR_0" },
    { 0x002140ul, "PFIFO_INTR_EN_0" },
    { 0x002200ul, "PFIFO_CONFIG_0" },
    { 0x002210ul, "PFIFO_RAMHT" },
    { 0x002214ul, "PFIFO_RAMFC" },
    { 0x002218ul, "PFIFO_RAMRO" },
    { 0x002220ul, "PFIFO_NV40_RAMFC" },
    { 0x002400ul, "PFIFO_RUNOUT_STATUS" },
    { 0x002500ul, "PFIFO_CACHES" },
    { 0x002504ul, "PFIFO_MODE" },
    { 0x002508ul, "PFIFO_DMA" },
    { 0x00250cul, "PFIFO_SIZE" },
    { 0x003000ul, "PFIFO_CACHE0_PUSH0" },
    { 0x003050ul, "PFIFO_CACHE0_PULL0" },
    { 0x003054ul, "PFIFO_CACHE0_PULL1" },
    { 0x003200ul, "PFIFO_CACHE1_PUSH0" },
    { 0x003204ul, "PFIFO_CACHE1_PUSH1" },
    { 0x003210ul, "PFIFO_CACHE1_PUT" },
    { 0x003220ul, "PFIFO_CACHE1_DMA_PUSH" },
    { 0x003224ul, "PFIFO_CACHE1_DMA_FETCH" },
    { 0x003228ul, "PFIFO_CACHE1_DMA_STATE" },
    { 0x00322cul, "PFIFO_CACHE1_DMA_INSTANCE" },
    { 0x003230ul, "PFIFO_CACHE1_DMA_CTL" },
    { 0x003240ul, "PFIFO_CACHE1_DMA_PUT" },
    { 0x003244ul, "PFIFO_CACHE1_DMA_GET" },
    { 0x003248ul, "PFIFO_CACHE1_REF_CNT" },
    { 0x00324cul, "PFIFO_CACHE1_DMA_SUBROUTINE" },
    { 0x003250ul, "PFIFO_CACHE1_PULL0" },
    { 0x003254ul, "PFIFO_CACHE1_PULL1" },
    { 0x003258ul, "PFIFO_CACHE1_HASH" },
    { 0x003270ul, "PFIFO_CACHE1_GET" },
    { 0x003280ul, "PFIFO_CACHE1_ENGINE" },
    { 0x0032a0ul, "PFIFO_CACHE1_DMA_DCOUNT" }
};

/* Third capture: PGRAPH (engine/gr/regs.h). */
static const struct v9x_n34mm_register v9x_pgraph[] = {
    { 0x400080ul, "PGRAPH_DEBUG_0" },
    { 0x400084ul, "PGRAPH_DEBUG_1" },
    { 0x400088ul, "PGRAPH_DEBUG_2" },
    { 0x40008cul, "PGRAPH_DEBUG_3" },
    { 0x400090ul, "PGRAPH_DEBUG_4" },
    { 0x400100ul, "PGRAPH_INTR" },
    { 0x400104ul, "PGRAPH_NSTATUS" },
    { 0x400108ul, "PGRAPH_NSOURCE" },
    { 0x400140ul, "PGRAPH_INTR_EN" },
    { 0x400144ul, "PGRAPH_CTX_CONTROL" },
    { 0x400148ul, "PGRAPH_CTX_USER" },
    { 0x400640ul, "PGRAPH_BOFFSET0" },
    { 0x400644ul, "PGRAPH_BOFFSET1" },
    { 0x400648ul, "PGRAPH_BOFFSET2" },
    { 0x40064cul, "PGRAPH_BOFFSET3" },
    { 0x400650ul, "PGRAPH_BOFFSET4" },
    { 0x400654ul, "PGRAPH_BOFFSET5" },
    { 0x400658ul, "PGRAPH_BBASE0" },
    { 0x40065cul, "PGRAPH_BBASE1" },
    { 0x400660ul, "PGRAPH_BBASE2" },
    { 0x400664ul, "PGRAPH_BBASE3" },
    { 0x400668ul, "PGRAPH_BBASE4" },
    { 0x40066cul, "PGRAPH_BBASE5" },
    { 0x400670ul, "PGRAPH_BPITCH0" },
    { 0x400674ul, "PGRAPH_BPITCH1" },
    { 0x400678ul, "PGRAPH_BPITCH2" },
    { 0x40067cul, "PGRAPH_BPITCH3" },
    { 0x400680ul, "PGRAPH_BPITCH4" },
    { 0x400684ul, "PGRAPH_BLIMIT0" },
    { 0x400688ul, "PGRAPH_BLIMIT1" },
    { 0x40068cul, "PGRAPH_BLIMIT2" },
    { 0x400690ul, "PGRAPH_BLIMIT3" },
    { 0x400694ul, "PGRAPH_BLIMIT4" },
    { 0x400698ul, "PGRAPH_BLIMIT5" },
    { 0x400700ul, "PGRAPH_STATUS" },
    { 0x400704ul, "PGRAPH_TRAPPED_ADDR" },
    { 0x400708ul, "PGRAPH_TRAPPED_DATA" },
    { 0x40070cul, "PGRAPH_SURFACE_NV04" },
    { 0x400710ul, "PGRAPH_SURFACE" },
    { 0x400714ul, "PGRAPH_STATE" },
    { 0x400720ul, "PGRAPH_FIFO" },
    { 0x400780ul, "PGRAPH_CHANNEL_CTX_TABLE" },
    { 0x400784ul, "PGRAPH_CHANNEL_CTX_POINTER" },
    { 0x400788ul, "PGRAPH_CHANNEL_CTX_XFER" }
};

struct v9x_n34mm_request {
    DWORD config;
    DWORD count;
    DWORD offsets[V9X_N34MM_OFFSET_MAX];
};

struct v9x_n34mm_result {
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
    DWORD reserved[5];
    DWORD offsets[V9X_N34MM_OFFSET_MAX];
    DWORD first[V9X_N34MM_OFFSET_MAX];
    DWORD second[V9X_N34MM_OFFSET_MAX];
};

/* The header must be the VxD's N34_HEADER_DWORDS long. */
typedef char v9x_n34mm_header_matches[
    offsetof(struct v9x_n34mm_result, offsets) ==
    sizeof(DWORD) * V9X_N34MM_HEADER ? 1 : -1];

struct v9x_n34mm_value {
    DWORD offset;
    DWORD value;
};

static struct v9x_n34mm_request v9x_request;
static struct v9x_n34mm_result v9x_result;
static struct v9x_n34mm_value v9x_values[V9X_N34MM_OFFSET_MAX];
static DWORD v9x_value_count;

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
    WritePrivateProfileStringA(section, key, value, V9X_N34MM_PATH);
}

static void v9x_key(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_hex(text, value, 8);
    v9x_text(section, key, text);
}

static void v9x_number(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_decimal(text, value);
    v9x_text(section, key, text);
}

static void v9x_offset_key(char *key, const char *prefix, DWORD offset)
{
    lstrcpyA(key, prefix);
    v9x_hex(key + lstrlenA(prefix), offset, 6);
}

static void v9x_request_list(const struct v9x_n34mm_register *list,
                             DWORD count)
{
    char key[24];
    DWORD index;

    v9x_request.count = 0ul;
    for (index = 0ul; index < count && index < V9X_N34MM_OFFSET_MAX;
         ++index) {
        v9x_request.offsets[v9x_request.count++] = list[index].offset;
        v9x_offset_key(key, "Name.", list[index].offset);
        v9x_text("Mmio", key, list[index].name);
    }
}

/* PRAMIN from start, bytes long, every step bytes, at most one capture. */
static void v9x_request_pramin(DWORD start, DWORD bytes, DWORD step)
{
    DWORD at;

    v9x_request.count = 0ul;
    for (at = 0ul;
         at < bytes && v9x_request.count < V9X_N34MM_OFFSET_MAX &&
         start + at < V9X_NV34_PRAMIN_BYTES;
         at += step) {
        v9x_request.offsets[v9x_request.count++] =
            V9X_NV34_PRAMIN_START + start + at;
    }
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

/* One DIOC call of v9x_request. Returns nonzero on a snapshot. */
static int v9x_capture(void)
{
    HANDLE device;
    DWORD returned;
    BOOL ok;

    device = CreateFileA(V9X_N34MM_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        v9x_text("Report", "Result", "VXD-LOAD-FAILED");
        v9x_key("Report", "LoadError", GetLastError());
        return 0;
    }
    returned = 0ul;
    ok = DeviceIoControl(device, V9X_N34MM_CAPTURE, &v9x_request,
                         sizeof(v9x_request), &v9x_result,
                         sizeof(v9x_result), &returned, 0);
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_result) ||
        v9x_result.magic != V9X_N34MM_MAGIC) {
        v9x_text("Report", "Result", "DIOC-FAILED");
        v9x_key("Report", "Returned", returned);
        return 0;
    }
    return (v9x_result.status & V9X_ST_SNAPSHOT_TAKEN) != 0ul;
}

static void v9x_remember(DWORD offset, DWORD value)
{
    if (v9x_value_count < V9X_N34MM_OFFSET_MAX) {
        v9x_values[v9x_value_count].offset = offset;
        v9x_values[v9x_value_count].value = value;
        ++v9x_value_count;
    }
}

static void v9x_publish_mmio(void)
{
    char key[24];
    char text[24];
    DWORD index;
    DWORD offset;

    for (index = 0ul; index < v9x_result.accepted; ++index) {
        offset = v9x_result.offsets[index];
        v9x_offset_key(key, "R", offset);
        v9x_hex(text, v9x_result.first[index], 8);
        if (v9x_result.second[index] != v9x_result.first[index]) {
            text[8] = ',';
            v9x_hex(text + 9, v9x_result.second[index], 8);
        }
        v9x_text("Mmio", key, text);
        v9x_remember(offset, v9x_result.first[index]);
    }
}

/* PRAMIN words, keyed by offset into the window; zero words left out. */
static void v9x_publish_pramin(const char *section)
{
    char key[24];
    char text[24];
    DWORD index;

    for (index = 0ul; index < v9x_result.accepted; ++index) {
        if (v9x_result.first[index] == 0ul &&
            v9x_result.second[index] == 0ul) {
            continue;
        }
        v9x_offset_key(key, "P",
                       v9x_result.offsets[index] - V9X_NV34_PRAMIN_START);
        v9x_hex(text, v9x_result.first[index], 8);
        if (v9x_result.second[index] != v9x_result.first[index]) {
            text[8] = ',';
            v9x_hex(text + 9, v9x_result.second[index], 8);
        }
        v9x_text(section, key, text);
    }
}

/* A value read in an earlier capture, or 0. */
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

/* The first FX 5200 on buses 0-7, function 0; 0 if none. */
static DWORD v9x_find_nv34(void)
{
    DWORD bus;
    DWORD slot;
    DWORD config;

    for (bus = 0ul; bus < V9X_PCI_BUSES; ++bus) {
        for (slot = 0ul; slot < V9X_PCI_DEVICES; ++slot) {
            config = V9X_PCI_ENABLE | (bus << 16) | (slot << 11);
            if (v9x_config_read(config, 0ul) == V9X_NV34_ID) {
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

static void v9x_decode_global(DWORD revision)
{
    DWORD value;

    value = v9x_value(V9X_NV34_PMC_BOOT_0);
    v9x_key("Decode", "Chipset",
            (value & V9X_NV34_BOOT_CHIPSET_MASK) >>
            V9X_NV34_BOOT_CHIPSET_SHIFT);
    v9x_key("Decode", "BootRevision", value & V9X_NV34_BOOT_REV_MASK);
    v9x_key("Decode", "PciRevision", revision);

    value = v9x_value(V9X_NV34_PMC_ENABLE);
    v9x_text("Decode", "PfifoEnabled",
             (value & V9X_NV34_ENABLE_PFIFO) != 0ul ? "yes" : "no");
    v9x_text("Decode", "PgraphEnabled",
             (value & V9X_NV34_ENABLE_PGRAPH) != 0ul ? "yes" : "no");

    v9x_number("Decode", "MemoryBytes",
               v9x_value(V9X_NV34_PFB_FIFO_DATA) &
               V9X_NV34_FIFO_AMOUNT_MASK);
    v9x_key("Decode", "PfbConfig0", v9x_value(V9X_NV34_PFB_CONFIG_0));
    v9x_key("Decode", "Pbus1218", v9x_value(V9X_NV34_PBUS_1218));
    v9x_key("Decode", "Straps", v9x_value(V9X_NV34_PSTRAPS));
    v9x_key("Decode", "CrtcStart", v9x_value(V9X_NV34_PCRTC_START));
}

/* An instance table's address as nv17_fifo writes it: (addr >> 8). */
static DWORD v9x_table_address(DWORD value)
{
    return (value & V9X_NV34_TABLE_ADDR_MASK) << V9X_NV34_TABLE_ADDR_SHIFT;
}

static void v9x_decode_pfifo(void)
{
    DWORD value;

    value = v9x_value(V9X_NV34_PFIFO_RAMHT);
    v9x_key("Decode", "RamhtAddress", v9x_table_address(value));
    v9x_number("Decode", "RamhtBits",
               ((value >> V9X_NV34_RAMHT_BITS_SHIFT) &
                V9X_NV34_RAMHT_BITS_MASK) + V9X_NV34_RAMHT_BITS_BASE);
    v9x_key("Decode", "RamfcAddress",
            v9x_table_address(v9x_value(V9X_NV34_PFIFO_RAMFC)));
    v9x_key("Decode", "RamroAddress",
            v9x_table_address(v9x_value(V9X_NV34_PFIFO_RAMRO)));
    v9x_key("Decode", "Caches", v9x_value(V9X_NV34_PFIFO_CACHES));
    v9x_key("Decode", "Mode", v9x_value(V9X_NV34_PFIFO_MODE));
    v9x_key("Decode", "Cache1Push1", v9x_value(V9X_NV34_CACHE1_PUSH1));
}

static void v9x_finish(const char *result, UINT code)
{
    v9x_text("Report", "Result", result);
    WritePrivateProfileStringA(0, 0, 0, V9X_N34MM_PATH);
    ExitProcess(code);
}

/* One PRAMIN capture into section; exits on failure. */
static void v9x_pramin(DWORD start, DWORD bytes, DWORD step,
                       const char *section)
{
    v9x_request_pramin(start, bytes, step);
    if (!v9x_capture()) {
        v9x_finish("PRAMIN-CAPTURE-FAILED", 5u);
    }
    v9x_publish_pramin(section);
}

void __stdcall V9xNv34MmioEntry(void)
{
    DWORD config;
    DWORD revision;
    DWORD enable;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_N34MM_PATH);
    v9x_text("Report", "Tool", "V9XN34MM");
    v9x_text("Report", "Build", V9X_BUILD_ID);
    v9x_text("Report", "Access", "mmio-read-only");

    config = v9x_find_nv34();
    if (config == 0ul) {
        v9x_finish("NO-NV34", 1u);
    }
    revision = v9x_config_read(config, 0x08ul) & 0xfful;
    v9x_key("Report", "Config", config);
    v9x_key("Report", "Bar0", v9x_config_read(config, 0x10ul));
    v9x_key("Report", "Bar1", v9x_config_read(config, 0x14ul));
    v9x_publish_config(config);

    v9x_request.config = config;
    v9x_request_list(v9x_global, sizeof(v9x_global) / sizeof(v9x_global[0]));
    if (!v9x_capture()) {
        v9x_key("Report", "Status", v9x_result.status);
        v9x_key("Report", "Boot0", v9x_result.boot0);
        v9x_key("Report", "RefusedOffset", v9x_result.refused_offset);
        v9x_finish("GLOBAL-CAPTURE-FAILED", 2u);
    }
    v9x_key("Report", "Status", v9x_result.status);
    v9x_key("Report", "Boot0", v9x_result.boot0);
    v9x_publish_mmio();
    v9x_decode_global(revision);

    enable = v9x_value(V9X_NV34_PMC_ENABLE);
    if ((enable & V9X_NV34_ENABLE_PFIFO) != 0ul) {
        v9x_request_list(v9x_pfifo,
                         sizeof(v9x_pfifo) / sizeof(v9x_pfifo[0]));
        if (!v9x_capture()) {
            v9x_finish("PFIFO-CAPTURE-FAILED", 3u);
        }
        v9x_publish_mmio();
        v9x_decode_pfifo();
        v9x_text("Report", "PfifoCapture", "taken");
    } else {
        v9x_text("Report", "PfifoCapture", "skipped-disabled");
    }

    if ((enable & V9X_NV34_ENABLE_PGRAPH) != 0ul) {
        v9x_request_list(v9x_pgraph,
                         sizeof(v9x_pgraph) / sizeof(v9x_pgraph[0]));
        if (!v9x_capture()) {
            v9x_finish("PGRAPH-CAPTURE-FAILED", 4u);
        }
        v9x_publish_mmio();
        v9x_text("Decode", "PgraphBusy",
                 v9x_value(V9X_NV34_PGRAPH_STATUS) != 0ul ? "yes" : "no");
        v9x_text("Report", "PgraphCapture", "taken");
    } else {
        v9x_text("Report", "PgraphCapture", "skipped-disabled");
    }

    v9x_pramin(0ul, V9X_NV34_PRAMIN_FINE * V9X_N34MM_OFFSET_MAX,
               V9X_NV34_PRAMIN_FINE, "Pramin");
    v9x_pramin(0ul, V9X_NV34_PRAMIN_BYTES, V9X_NV34_PRAMIN_COARSE,
               "Pramin");
    v9x_text("Report", "PraminCapture", "taken");

    if (v9x_switch_given("/dense")) {
        /*
         * The tables where this card's BIOS put them (PFIFO 210h-218h on
         * the first run: RAMHT 10000h, RAMFC 11000h, RAMRO 11400h) and
         * where xf86-video-nv writes its objects (instance 12000h-120A0h,
         * nv_hw.c NVLoadStateExt), 1 KiB per capture.
         */
        v9x_pramin(0x10000ul, 0x400ul, 4ul, "PraminDense");
        v9x_pramin(0x10400ul, 0x400ul, 4ul, "PraminDense");
        v9x_pramin(0x11000ul, 0x400ul, 4ul, "PraminDense");
        v9x_pramin(0x11400ul, 0x200ul, 4ul, "PraminDense");
        v9x_pramin(0x12000ul, 0x400ul, 4ul, "PraminDense");
        v9x_text("Report", "DenseCapture", "taken");
    }
    v9x_finish("COMPLETE", 0u);
}
