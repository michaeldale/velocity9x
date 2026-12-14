/*
 * V9XVMS.EXE: virtual display adapter survey, from Windows.
 *
 * Phase 0 of docs\plans\vm-family.md. Writes C:\V9XDIAG\V9XVMS.INI with,
 * for every display-class PCI function: its ids, command word and BARs.
 * Then, for each function that is a known virtual adapter (VMware SVGA II
 * 15AD:0405, VirtualBox 80EE:BEEF, QEMU/Bochs 1234:1111):
 *
 *   - SVGA II, through the first I/O BAR (index port +0, value port +1,
 *     svga_reg.h): the initial SVGA_REG_ID, the highest SVGA_ID_n the
 *     device accepts, the register file, and with SVGA_CAP_GBOBJECTS every
 *     3D device cap through SVGA_REG_DEV_CAP.
 *   - Bochs DISPI, through ports 01CEh/01CFh: the ID register, the current
 *     mode registers, the 64 KiB VRAM count, the maximum resolution and
 *     depth (VBE_DISPI_GETCAPS), and which further ID values the device
 *     accepts.
 *
 * What it writes, all to identify the device and nothing else:
 *   - CF8h, to select config registers; restored after every access.
 *   - SVGA_REG_ID, the version negotiation (SVGA_ID_2, then _1, then _0).
 *     The device is left at the highest version it accepted; the guest's
 *     display is not in SVGA mode (SVGA_REG_ENABLE is only read), so no
 *     running driver depends on the version.
 *   - SVGA_REG_DEV_CAP, the index of the cap to read back.
 *   - The DISPI index port; the DISPI ID register, probed with candidate
 *     values and restored; the DISPI enable register, with GETCAPS added
 *     to the current value while the maxima are read, then restored. The
 *     ENABLED bit is never changed, so no mode is set.
 *   - With /pan only: DISPI Y_OFFSET moved down a quarter screen for eight
 *     seconds and restored, so a host-side screenshot can show whether the
 *     scanout follows it.
 *   - With /traces only, under a driver that has the SVGA II FIFO up
 *     (CONFIG_DONE set): SVGA_REG_TRACES cleared for eight seconds while a
 *     red square is drawn at 100,100, then restored for eight seconds while
 *     a green one is drawn, then the screen repainted. Host-side
 *     screenshots in each window show whether the host still sees CPU
 *     writes without traces (Decision 2 in docs\plans\vm-family.md).
 *
 * The DISPI ports are touched only when a virtual adapter id was found:
 * on real hardware 01CEh/01CFh are ATI extended registers.
 *
 * No FIFO: SVGA_FIFO_CAPABILITIES and the legacy 3D caps live in the FIFO
 * (BAR2), which the host fills only once a driver has set the FIFO up and
 * written SVGA_REG_CONFIG_DONE. That changes display state and needs a
 * mapping a Win32 process does not have, so it is left to the Phase 1
 * driver's own log.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "velocity9x/diagpaths.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_VMS_PATH           V9X_DIAG_PATH("V9XVMS.INI")
#define V9X_PCI_CONFIG_ADDRESS ((WORD)0x0cf8u)
#define V9X_PCI_CONFIG_DATA    ((WORD)0x0cfcu)
#define V9X_PCI_ENABLE         0x80000000ul
#define V9X_PCI_BUSES          256ul
#define V9X_DEVICES_PER_BUS    32ul
#define V9X_FUNCTIONS          8ul
#define V9X_HEADER_MULTI       0x00800000ul
#define V9X_CLASS_DISPLAY      0x03ul
#define V9X_COMMAND_IO         0x0001ul
#define V9X_BAR_IO             0x00000001ul
#define V9X_BAR_IO_MASK        0x0000fffcul
#define V9X_BAR_COUNT          6ul

#define V9X_ID_VMWARE_SVGA2    0x040515adul
#define V9X_ID_VBOX_VGA        0xbeef80eeul
#define V9X_ID_BOCHS_VGA       0x11111234ul

/* svga_reg.h (Mesa, MIT), revision pinned in the Phase 0 record. */
#define V9X_SVGA_INDEX_PORT    0u
#define V9X_SVGA_VALUE_PORT    1u
#define V9X_SVGA_MAGIC         0x900000ul
#define V9X_SVGA_ID(version)   ((V9X_SVGA_MAGIC << 8) | (version))
#define V9X_SVGA_REG_ID        0ul
#define V9X_SVGA_REG_CAPS      17ul
#define V9X_SVGA_REG_DEV_CAP   52ul
#define V9X_SVGA_REG_CONFIG_DONE 20ul
#define V9X_SVGA_REG_TRACES    45ul
#define V9X_SVGA_REG_CAP2      59ul
#define V9X_SVGA_REG_TOP       60ul
#define V9X_SVGA_CAP_GBOBJECTS 0x08000000ul
#define V9X_SVGA_CAP_CAP2      0x80000000ul
#define V9X_SVGA3D_DEVCAP_MAX  262ul

/* Bochs DISPI (QEMU hw/display/vga.h, VirtualBox DevVGA.h). */
#define V9X_DISPI_INDEX_PORT   ((WORD)0x01ceu)
#define V9X_DISPI_DATA_PORT    ((WORD)0x01cfu)
#define V9X_DISPI_ID           0u
#define V9X_DISPI_XRES         1u
#define V9X_DISPI_YRES         2u
#define V9X_DISPI_BPP          3u
#define V9X_DISPI_ENABLE       4u
#define V9X_DISPI_VIRT_HEIGHT  7u
#define V9X_DISPI_Y_OFFSET     9u
#define V9X_DISPI_REGISTERS    11u
#define V9X_DISPI_ENABLED      0x0001u
#define V9X_DISPI_GETCAPS      0x0002u
#define V9X_DISPI_ID_FIRST     0xb0c0u
#define V9X_DISPI_ID_LAST      0xb0c5u
#define V9X_DISPI_PAN_MS       8000ul

static DWORD v9x_inpd(WORD port);
#pragma aux v9x_inpd = "in eax,dx" parm [dx] value [eax] modify exact [eax]
static void v9x_outpd(WORD port, DWORD value);
#pragma aux v9x_outpd = "out dx,eax" parm [dx] [eax] modify exact []
static WORD v9x_inpw(WORD port);
#pragma aux v9x_inpw = "in ax,dx" parm [dx] value [ax] modify exact [ax]
static void v9x_outpw(WORD port, WORD value);
#pragma aux v9x_outpw = "out dx,ax" parm [dx] [ax] modify exact []

/* Only names the record needs to quote; the rest are dumped by number. */
static const char *const v9x_svga_reg_names[V9X_SVGA_REG_TOP] = {
    "Id", "Enable", "Width", "Height", "MaxWidth", "MaxHeight", "Depth",
    "BitsPerPixel", "PseudoColor", "RedMask", "GreenMask", "BlueMask",
    "BytesPerLine", "FbStart", "FbOffset", "VramSize", "FbSize",
    "Capabilities", "MemStart", "MemSize", "ConfigDone", 0, "Busy",
    "GuestId", 0, 0, 0, 0, "HostBitsPerPixel", "ScratchSize", "MemRegs",
    "NumDisplays", "Pitchlock", "IrqMask", "NumGuestDisplays", 0, 0, 0, 0,
    0, 0, 0, 0, "GmrMaxIds", "GmrMaxDescriptorLength", "Traces",
    "GmrsMaxPages", "MemorySize", 0, 0, "MaxPrimaryBoundingBoxMem",
    "SuggestedGbobjectMemSizeKb", 0, 0, 0, "ScreenTargetMaxWidth",
    "ScreenTargetMaxHeight", "MobMaxSize", "BlankScreenTargets", "Cap2"
};

/* SVGA3D_DEVCAP_* (svga3d_devcaps.h) quoted by name in the summary. */
static const struct {
    DWORD index;
    const char *name;
} v9x_devcap_names[] = {
    { 0ul, "3D" },
    { 4ul, "VertexShaderVersion" },
    { 6ul, "FragmentShaderVersion" },
    { 19ul, "MaxTextureWidth" },
    { 20ul, "MaxTextureHeight" },
    { 27ul, "MaxVertexShaderInstructions" },
    { 28ul, "MaxFragmentShaderInstructions" },
    { 95ul, "DxContext" },
    { 244ul, "SM41" },
    { 258ul, "SM5" }
};

static char v9x_text[32768];
static DWORD v9x_used;
static DWORD v9x_unstable;
static DWORD v9x_devcap[V9X_SVGA3D_DEVCAP_MAX];

static void v9x_put(const char *text)
{
    DWORD length;
    DWORD index;

    /* A byte loop, not CopyMemory: that is memcpy, and there is no CRT. */
    length = (DWORD)lstrlenA(text);
    if (v9x_used + length >= sizeof(v9x_text)) {
        return;
    }
    for (index = 0ul; index < length; ++index) {
        v9x_text[v9x_used + index] = text[index];
    }
    v9x_used += length;
}

static void v9x_hex_digits(char *text, DWORD value, int digits)
{
    static const char hex[] = "0123456789ABCDEF";
    int index;

    for (index = 0; index < digits; ++index) {
        text[index] = hex[(value >> ((digits - 1 - index) * 4)) & 15ul];
    }
    text[digits] = '\0';
}

static void v9x_key(const char *key, DWORD value, int digits)
{
    char text[12];

    v9x_put(key);
    v9x_put("=");
    v9x_hex_digits(text, value, digits);
    v9x_put(text);
    v9x_put("\r\n");
}

static void v9x_key_dec(const char *key, DWORD value)
{
    char text[12];
    int index;

    index = 11;
    text[index] = '\0';
    do {
        text[--index] = (char)('0' + value % 10ul);
        value /= 10ul;
    } while (value != 0ul);

    v9x_put(key);
    v9x_put("=");
    v9x_put(text + index);
    v9x_put("\r\n");
}

static void v9x_key_indexed(const char *prefix, DWORD index, int digits,
                            DWORD value)
{
    char key[40];
    int length;

    length = lstrlenA(prefix);
    lstrcpyA(key, prefix);
    v9x_hex_digits(key + length, index, digits);
    v9x_key(key, value, 8);
}

static DWORD v9x_config_read(DWORD bus, DWORD device, DWORD function,
                             DWORD offset)
{
    DWORD saved;
    DWORD first;
    DWORD second;
    DWORD address;

    address = V9X_PCI_ENABLE | (bus << 16) | (device << 11) |
              (function << 8) | (offset & 0xfcul);
    saved = v9x_inpd(V9X_PCI_CONFIG_ADDRESS);
    v9x_outpd(V9X_PCI_CONFIG_ADDRESS, address);
    first = v9x_inpd(V9X_PCI_CONFIG_DATA);
    v9x_outpd(V9X_PCI_CONFIG_ADDRESS, address);
    second = v9x_inpd(V9X_PCI_CONFIG_DATA);
    v9x_outpd(V9X_PCI_CONFIG_ADDRESS, saved);

    if (first != second) {
        ++v9x_unstable;
    }
    return first;
}

static DWORD v9x_svga_read(WORD base, DWORD reg)
{
    v9x_outpd((WORD)(base + V9X_SVGA_INDEX_PORT), reg);
    return v9x_inpd((WORD)(base + V9X_SVGA_VALUE_PORT));
}

static void v9x_svga_write(WORD base, DWORD reg, DWORD value)
{
    v9x_outpd((WORD)(base + V9X_SVGA_INDEX_PORT), reg);
    v9x_outpd((WORD)(base + V9X_SVGA_VALUE_PORT), value);
}

/* Negotiate down from SVGA_ID_2: the device echoes an id it accepts. */
static DWORD v9x_svga_negotiate(WORD base)
{
    DWORD version;

    version = 3ul;
    while (version != 0ul) {
        --version;
        v9x_svga_write(base, V9X_SVGA_REG_ID, V9X_SVGA_ID(version));
        if (v9x_svga_read(base, V9X_SVGA_REG_ID) == V9X_SVGA_ID(version)) {
            return version;
        }
    }
    return 0xfffffffful;
}

static void v9x_survey_svga(WORD base)
{
    DWORD initial;
    DWORD version;
    DWORD reg;
    DWORD top;
    DWORD caps;
    DWORD index;
    DWORD named;

    v9x_put("\r\n[Svga]\r\n");
    v9x_key("IoBase", base, 4);

    initial = v9x_svga_read(base, V9X_SVGA_REG_ID);
    v9x_key("InitialId", initial, 8);
    version = v9x_svga_negotiate(base);
    if (version == 0xfffffffful) {
        v9x_put("Negotiated=none\r\n");
        return;
    }
    v9x_key_dec("Negotiated", version);

    /* Registers from 17 up exist from SVGA_ID_1. SYNC (21) is left alone:
     * writing it is a request, reading it means nothing. The command,
     * prepend and GMR id/descriptor registers (41, 42, 48, 49, 53, 54) are
     * not read either: they are submissions, not state. */
    top = version >= 1ul ? V9X_SVGA_REG_TOP : V9X_SVGA_REG_CAPS;
    for (reg = 0ul; reg < top; ++reg) {
        if (v9x_svga_reg_names[reg] == 0) {
            continue;
        }
        v9x_key(v9x_svga_reg_names[reg], v9x_svga_read(base, reg), 8);
    }

    caps = version >= 1ul ? v9x_svga_read(base, V9X_SVGA_REG_CAPS) : 0ul;
    if ((caps & V9X_SVGA_CAP_GBOBJECTS) == 0ul) {
        v9x_put("DevCapSource=none\r\n");
        return;
    }

    v9x_put("DevCapSource=register\r\n");
    for (index = 0ul; index < V9X_SVGA3D_DEVCAP_MAX; ++index) {
        v9x_svga_write(base, V9X_SVGA_REG_DEV_CAP, index);
        v9x_devcap[index] = v9x_svga_read(base, V9X_SVGA_REG_DEV_CAP);
    }

    v9x_put("\r\n[SvgaDevCapSummary]\r\n");
    for (named = 0ul;
         named < sizeof(v9x_devcap_names) / sizeof(v9x_devcap_names[0]);
         ++named) {
        v9x_key(v9x_devcap_names[named].name,
                v9x_devcap[v9x_devcap_names[named].index], 8);
    }

    v9x_put("\r\n[SvgaDevCap]\r\n");
    for (index = 0ul; index < V9X_SVGA3D_DEVCAP_MAX; ++index) {
        v9x_key_indexed("Cap.", index, 3, v9x_devcap[index]);
    }
}

static WORD v9x_dispi_read(WORD index)
{
    v9x_outpw(V9X_DISPI_INDEX_PORT, index);
    return v9x_inpw(V9X_DISPI_DATA_PORT);
}

static void v9x_dispi_write(WORD index, WORD value)
{
    v9x_outpw(V9X_DISPI_INDEX_PORT, index);
    v9x_outpw(V9X_DISPI_DATA_PORT, value);
}

/* Which ID values the device takes: the Bochs range and VirtualBox's own
 * (VBE_DISPI_ID_VBOX_VIDEO, _HGSMI, _ANYX, _CFG). Restored afterwards. */
static void v9x_dispi_ids(WORD initial)
{
    static const WORD vbox_ids[] = { 0xbe00u, 0xbe01u, 0xbe02u, 0xbe03u };
    WORD id;
    DWORD accepted;
    DWORD index;

    accepted = 0ul;
    for (id = V9X_DISPI_ID_FIRST; id <= V9X_DISPI_ID_LAST; ++id) {
        v9x_dispi_write(V9X_DISPI_ID, id);
        if (v9x_dispi_read(V9X_DISPI_ID) == id) {
            accepted |= 1ul << (id - V9X_DISPI_ID_FIRST);
        }
    }
    v9x_key("BochsIdsAccepted", accepted, 2);

    accepted = 0ul;
    for (index = 0ul; index < sizeof(vbox_ids) / sizeof(vbox_ids[0]);
         ++index) {
        v9x_dispi_write(V9X_DISPI_ID, vbox_ids[index]);
        if (v9x_dispi_read(V9X_DISPI_ID) == vbox_ids[index]) {
            accepted |= 1ul << index;
        }
    }
    v9x_key("VboxIdsAccepted", accepted, 2);

    v9x_dispi_write(V9X_DISPI_ID, initial);
    v9x_key("IdRestored", v9x_dispi_read(V9X_DISPI_ID), 4);
}

static void v9x_survey_dispi(int pan)
{
    static const char *const names[V9X_DISPI_REGISTERS] = {
        "Id", "XRes", "YRes", "Bpp", "Enable", "Bank", "VirtWidth",
        "VirtHeight", "XOffset", "YOffset", "VideoMemory64K"
    };
    WORD saved[V9X_DISPI_REGISTERS];
    WORD index;
    WORD restored;

    v9x_put("\r\n[Dispi]\r\n");
    for (index = 0u; index < V9X_DISPI_REGISTERS; ++index) {
        saved[index] = v9x_dispi_read(index);
        v9x_key(names[index], saved[index], 4);
    }
    if (saved[V9X_DISPI_ID] < V9X_DISPI_ID_FIRST ||
        saved[V9X_DISPI_ID] > 0xbeffu) {
        v9x_put("Present=0\r\n");
        return;
    }
    v9x_put("Present=1\r\n");

    v9x_dispi_ids(saved[V9X_DISPI_ID]);

    /* GETCAPS turns XRES/YRES/BPP reads into the maxima. ENABLED keeps its
     * current state, so this sets no mode. */
    v9x_dispi_write(V9X_DISPI_ENABLE,
                    (WORD)(saved[V9X_DISPI_ENABLE] | V9X_DISPI_GETCAPS));
    v9x_key_dec("MaxXRes", v9x_dispi_read(V9X_DISPI_XRES));
    v9x_key_dec("MaxYRes", v9x_dispi_read(V9X_DISPI_YRES));
    v9x_key_dec("MaxBpp", v9x_dispi_read(V9X_DISPI_BPP));
    v9x_dispi_write(V9X_DISPI_ENABLE, saved[V9X_DISPI_ENABLE]);
    v9x_key("EnableRestored", v9x_dispi_read(V9X_DISPI_ENABLE), 4);

    /* Which widths the XRES register takes: 1366x768 was not set on QEMU
     * (docs\decisions\2026-12-14-vm-phase1-register-modes.md). QEMU stores
     * XRES and applies it only at the next ENABLE, so a write here sets no
     * mode; the saved value is put back after each. */
    {
        static const WORD widths[] = { 1360u, 1364u, 1366u, 1367u, 1368u };
        char key[16];
        DWORD index;

        for (index = 0ul; index < sizeof(widths) / sizeof(widths[0]);
             ++index) {
            v9x_dispi_write(V9X_DISPI_XRES, widths[index]);
            lstrcpyA(key, "XResTake.");
            v9x_hex_digits(key + 9, widths[index], 4);
            v9x_key(key, v9x_dispi_read(V9X_DISPI_XRES), 4);
            v9x_dispi_write(V9X_DISPI_XRES, saved[V9X_DISPI_XRES]);
        }
        v9x_key("XResRestored", v9x_dispi_read(V9X_DISPI_XRES), 4);
    }

    if (!pan) {
        return;
    }
    if ((saved[V9X_DISPI_ENABLE] & V9X_DISPI_ENABLED) == 0u) {
        v9x_put("Pan=not-enabled\r\n");
        return;
    }

    /* The register may take the value without the scanout following it;
     * only a host-side screenshot taken during the wait tells. */
    v9x_dispi_write(V9X_DISPI_Y_OFFSET,
                    (WORD)(saved[V9X_DISPI_Y_OFFSET] +
                           saved[V9X_DISPI_YRES] / 4u));
    v9x_key("PanReadback", v9x_dispi_read(V9X_DISPI_Y_OFFSET), 4);
    Sleep(V9X_DISPI_PAN_MS);
    v9x_dispi_write(V9X_DISPI_Y_OFFSET, saved[V9X_DISPI_Y_OFFSET]);
    restored = v9x_dispi_read(V9X_DISPI_Y_OFFSET);
    v9x_key("PanRestored", restored, 4);
}

/* /traces: one square, redrawn every half second for a phase. */
#define V9X_TRACES_PHASE_MS 8000ul
#define V9X_TRACES_STEP_MS  500ul

static void v9x_traces_draw(COLORREF colour)
{
    RECT square;
    HDC screen;
    HBRUSH brush;
    DWORD waited;

    square.left = 100;
    square.top = 100;
    square.right = 300;
    square.bottom = 300;
    for (waited = 0ul; waited < V9X_TRACES_PHASE_MS;
         waited += V9X_TRACES_STEP_MS) {
        screen = GetDC(0);
        brush = CreateSolidBrush(colour);
        if (screen != 0 && brush != 0) {
            FillRect(screen, &square, brush);
        }
        if (brush != 0) {
            DeleteObject(brush);
        }
        if (screen != 0) {
            ReleaseDC(0, screen);
        }
        Sleep(V9X_TRACES_STEP_MS);
    }
}

static void v9x_survey_traces(WORD base)
{
    DWORD saved;

    v9x_put("\r\n[Traces]\r\n");
    v9x_key("ConfigDone", v9x_svga_read(base, V9X_SVGA_REG_CONFIG_DONE), 8);
    saved = v9x_svga_read(base, V9X_SVGA_REG_TRACES);
    v9x_key("Before", saved, 8);
    if (v9x_svga_read(base, V9X_SVGA_REG_CONFIG_DONE) == 0ul) {
        v9x_put("Traces=no-fifo\r\n");
        return;
    }

    v9x_svga_write(base, V9X_SVGA_REG_TRACES, 0ul);
    v9x_key("Off", v9x_svga_read(base, V9X_SVGA_REG_TRACES), 8);
    v9x_traces_draw(RGB(255, 0, 0));
    v9x_svga_write(base, V9X_SVGA_REG_TRACES, saved);
    v9x_key("Restored", v9x_svga_read(base, V9X_SVGA_REG_TRACES), 8);
    v9x_traces_draw(RGB(0, 255, 0));
    InvalidateRect(0, 0, TRUE);
}

static int v9x_is_virtual(DWORD id)
{
    return id == V9X_ID_VMWARE_SVGA2 || id == V9X_ID_VBOX_VGA ||
           id == V9X_ID_BOCHS_VGA;
}

/* Returns the function's first decoded I/O BAR base, or 0. */
static WORD v9x_survey_function(DWORD bus, DWORD device, DWORD function,
                                DWORD id)
{
    char text[12];
    char key[8];
    DWORD command;
    DWORD bar;
    DWORD index;
    WORD io_base;

    command = v9x_config_read(bus, device, function, 0x04ul) & 0xfffful;

    v9x_put("\r\n[Pci.");
    v9x_hex_digits(text, bus, 2);
    v9x_put(text);
    v9x_put(".");
    v9x_hex_digits(text, device, 2);
    v9x_put(text);
    v9x_put(".");
    v9x_hex_digits(text, function, 1);
    v9x_put(text);
    v9x_put("]\r\n");
    v9x_key("VendorDevice", id, 8);
    v9x_key("Class", v9x_config_read(bus, device, function, 0x08ul), 8);
    v9x_key("Subsystem", v9x_config_read(bus, device, function, 0x2cul), 8);
    v9x_key("Command", command, 4);

    io_base = 0u;
    for (index = 0ul; index < V9X_BAR_COUNT; ++index) {
        bar = v9x_config_read(bus, device, function, 0x10ul + index * 4ul);
        lstrcpyA(key, "Bar0");
        key[3] = (char)('0' + index);
        v9x_key(key, bar, 8);
        if (io_base == 0u && (bar & V9X_BAR_IO) != 0ul) {
            io_base = (WORD)(bar & V9X_BAR_IO_MASK);
        }
    }
    v9x_key("Virtual", (DWORD)v9x_is_virtual(id), 1);

    if ((command & V9X_COMMAND_IO) == 0ul) {
        return 0u;
    }
    return io_base;
}

static int v9x_has_switch(const char *line, const char *name)
{
    int length;

    length = lstrlenA(name);
    while (*line != '\0') {
        if (*line == '/' && CompareStringA(LOCALE_SYSTEM_DEFAULT,
                                           NORM_IGNORECASE, line + 1,
                                           length, name, length) == 2) {
            return 1;
        }
        ++line;
    }
    return 0;
}

void __stdcall V9xVmSurveyEntry(void)
{
    HANDLE file;
    DWORD written;
    DWORD bus;
    DWORD device;
    DWORD function;
    DWORD functions;
    DWORD id;
    DWORD class_code;
    DWORD displays;
    DWORD virtual_found;
    WORD io_base;
    int pan;
    int traces;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    pan = v9x_has_switch(GetCommandLineA(), "pan");
    traces = v9x_has_switch(GetCommandLineA(), "traces");

    v9x_put("; Velocity9x virtual display adapter survey (V9XVMS)\r\n");
    v9x_put("\r\n[Report]\r\nTool=V9XVMS\r\nBuild=" V9X_BUILD_ID "\r\n");
    v9x_key("Pan", (DWORD)pan, 1);
    v9x_key("TracesProbe", (DWORD)traces, 1);

    displays = 0ul;
    virtual_found = 0ul;
    for (bus = 0ul; bus < V9X_PCI_BUSES; ++bus) {
        for (device = 0ul; device < V9X_DEVICES_PER_BUS; ++device) {
            id = v9x_config_read(bus, device, 0ul, 0ul);
            if ((id & 0xfffful) == 0xfffful) {
                continue;
            }

            functions = (v9x_config_read(bus, device, 0ul, 0x0cul) &
                         V9X_HEADER_MULTI) != 0ul ? V9X_FUNCTIONS : 1ul;
            for (function = 0ul; function < functions; ++function) {
                id = v9x_config_read(bus, device, function, 0ul);
                if ((id & 0xfffful) == 0xfffful) {
                    continue;
                }
                class_code = v9x_config_read(bus, device, function, 0x08ul);
                if ((class_code >> 24) != V9X_CLASS_DISPLAY) {
                    continue;
                }

                ++displays;
                io_base = v9x_survey_function(bus, device, function, id);
                if (!v9x_is_virtual(id)) {
                    continue;
                }
                ++virtual_found;
                if (io_base != 0u && id != V9X_ID_BOCHS_VGA) {
                    v9x_survey_svga(io_base);
                    if (traces) {
                        v9x_survey_traces(io_base);
                    }
                }
            }
        }
    }

    if (virtual_found != 0ul) {
        v9x_survey_dispi(pan);
    }

    v9x_put("\r\n[Summary]\r\n");
    v9x_key_dec("DisplayFunctions", displays);
    v9x_key_dec("VirtualAdapters", virtual_found);
    v9x_key("UnstableReads", v9x_unstable, 4);
    v9x_put(virtual_found != 0ul ? "Result=COMPLETE\r\n"
                                 : "Result=NO-VIRTUAL-ADAPTER\r\n");

    file = CreateFileA(V9X_VMS_PATH, GENERIC_WRITE, FILE_SHARE_READ, 0,
                       CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE) {
        ExitProcess(2u);
    }
    WriteFile(file, v9x_text, v9x_used, &written, 0);
    CloseHandle(file);
    ExitProcess(0u);
}
