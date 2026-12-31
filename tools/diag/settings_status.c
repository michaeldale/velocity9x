/*
 * Shared read-only status collection for the Velocity9x settings surfaces.
 *
 * The values are read from the driver-published INI files in C:\V9XDIAG
 * (include\velocity9x\diagpaths.h):
 *   V9XHW.INI    hardware identity and clock diagnostics
 *   V9XBOOT.INI  boot-trace stage
 *   V9XGDI.INI   last GDI framebuffer test result
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "velocity9x/d3dmode.h"
#include "velocity9x/engine_abi.h"
#include "velocity9x/vsync.h"
#include "velocity9x/diagpaths.h"

#include "settings_status.h"

/*
 * The one setting these surfaces read from somewhere other than C:\V9XDIAG.
 *
 * [Velocity9x] Direct3D lives in SYSTEM.INI because that is where the 16-bit
 * driver reads it at Enable, beside the GdiAccel keys. The same two literals
 * are in src\display16\dd16.c and src\display16\gdi_accel.c under their own
 * names, and scripts\check-tree.ps1 asserts all three readers agree - a typo
 * in any one of them would silently read defaults for ever.
 */
#define V9X_SETTINGS_INI     "SYSTEM.INI"
#define V9X_SETTINGS_SECTION "Velocity9x"

/*
 * The family's mode list, supplied at build time from the manifest's
 * Package.ModesSummary by build-settings-page.ps1. It cannot be derived here:
 * one source serves every family and the families no longer offer the same
 * depths. The fallback is for a standalone build with no family to ask, and
 * says so rather than naming modes that may not exist.
 */
#ifndef V9X_MODES_SUMMARY
#define V9X_MODES_SUMMARY "see Display Properties, Settings"
#endif

unsigned long v9x_settings_string_length(const char *text)
{
    unsigned long length = 0ul;
    while (text[length] != '\0') {
        ++length;
    }
    return length;
}

static void v9x_append(char *destination, DWORD capacity, const char *text)
{
    DWORD offset = v9x_settings_string_length(destination);
    DWORD index = 0ul;
    while (text[index] != '\0' && offset + index + 1ul < capacity) {
        destination[offset + index] = text[index];
        ++index;
    }
    destination[offset + index] = '\0';
}

/*
 * Whether a chip's Direct3D= word names an engine this driver implements.
 *
 * The convention, not a list: every such word is "hardware-" and the engine's
 * short name - "hardware-s3d", "hardware-gen3". Testing the convention is
 * what keeps this tool from needing an edit per engine, which is exactly the
 * edit that was missed when Gen3 arrived and left the Hardware entry hidden
 * on the card the engine was written for.
 *
 * Case-insensitive, because every other read of these keys is: the INI is
 * hand-editable and lstrcmpiA is what the callers around this use.
 */
static int v9x_is_hardware_engine(const char *word)
{
    static const char prefix[] = "hardware-";
    DWORD index = 0ul;

    if (word == 0) {
        return 0;
    }
    /* sizeof - 1 to drop the terminator: a word equal to the prefix and
     * nothing else names no engine, and the check below rejects it. */
    while (index < sizeof(prefix) - 1ul) {
        char left = word[index];
        char right = prefix[index];

        if (left >= 'A' && left <= 'Z') {
            left = (char)(left - 'A' + 'a');
        }
        if (left != right) {
            return 0;
        }
        ++index;
    }
    /* Something must follow it. "hardware-" alone is a truncated value, and
     * reading a truncation as a capability is how a half-written INI would
     * offer an engine nobody named. */
    return word[index] != '\0' ? 1 : 0;
}

/*
 * The engine's name for the Direct3D sentence, from the chip's Direct3D=
 * word. A word not listed here, or a chip whose engine is granted only at
 * runtime and whose word is therefore "not-advertised", reads as "the
 * chip's own engine": true, if less specific. Short, because the sentence
 * is also rendered into the 160-unit selector on the Advanced tab.
 */
static const struct v9x_engine_name {
    const char *word;
    const char *name;
} v9x_engine_names[] = {
    { "hardware-s3d",          "S3D triangle engine" },
    { "hardware-gen3",         "Gen3 render engine" },
    { "hardware-gen4",         "Gen4 render engine" },
    { "hardware-gen5",         "Gen5 render engine" },
    { "hardware-gen6",         "Gen6 render engine" },
    { "hardware-gen7",         "Gen7 render engine" },
    { "hardware-gen75",        "Gen7.5 render engine" },
    { "hardware-mach64",       "Rage Pro 3D engine" },
    { "hardware-rage2",        "Rage II 3D engine" },
    { "hardware-rage128-cce",  "Rage 128 CCE" },
    { "hardware-rv280-pio",    "R200 3D engine" },
    { "hardware-rs690-pio",    "RS690 3D engine" },
    { "hardware-r600-cp",      "R600 command processor" },
    { "hardware-evergreen-cp", "Evergreen command processor" },
    { "hardware-mga1064sg",    "Mystique 3D engine" },
    { "hardware-mga2164w",     "Millennium II 3D engine" },
    { "hardware-nv3",          "RIVA 128 3D engine" },
    { "hardware-nv50",         "Tesla render engine" },
    { "hardware-sis6326",      "SiS 6326 3D engine" },
    { "hardware-vsa100",       "VSA-100 3D engine" }
};
#define V9X_ENGINE_NAME_COUNT \
    (sizeof(v9x_engine_names) / sizeof(v9x_engine_names[0]))

static const char *v9x_engine_name(const char *word)
{
    UINT index;

    for (index = 0u; index < V9X_ENGINE_NAME_COUNT; ++index) {
        if (lstrcmpiA(word, v9x_engine_names[index].word) == 0) {
            return v9x_engine_names[index].name;
        }
    }
    return "the chip's own engine";
}

static void v9x_append_uint(char *destination, DWORD capacity, UINT value)
{
    char reverse[12];
    char number[12];
    int count = 0;
    int index;
    do {
        reverse[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value != 0u);
    for (index = 0; index < count; ++index) {
        number[index] = reverse[count - index - 1];
    }
    number[count] = '\0';
    v9x_append(destination, capacity, number);
}

static BOOL v9x_parse_u32(const char *text, DWORD *value)
{
    DWORD result = 0ul;
    DWORD index = 0ul;

    if (text == 0 || value == 0 || text[0] == '\0') {
        return FALSE;
    }
    while (text[index] != '\0') {
        DWORD digit;
        if (text[index] < '0' || text[index] > '9') {
            return FALSE;
        }
        digit = (DWORD)(text[index] - '0');
        if (result > 429496729ul ||
            (result == 429496729ul && digit > 5ul)) {
            return FALSE;
        }
        result = result * 10ul + digit;
        ++index;
    }
    *value = result;
    return TRUE;
}

/* The first occurrence of `needle` in `text`, or null. */
static const char *v9x_find_text(const char *text, const char *needle)
{
    DWORD at;

    if (text == 0 || needle == 0 || needle[0] == '\0') {
        return 0;
    }
    for (at = 0ul; text[at] != '\0'; ++at) {
        DWORD index = 0ul;

        while (needle[index] != '\0' && text[at + index] == needle[index]) {
            ++index;
        }
        if (needle[index] == '\0') {
            return text + at + index;
        }
    }
    return 0;
}

/* Exactly eight hex digits, as dd16.c writes every EngineStamp field. */
static BOOL v9x_parse_hex32(const char *text, DWORD *value)
{
    DWORD result = 0ul;
    DWORD index;

    for (index = 0ul; index < 8ul; ++index) {
        char digit = text[index];

        result <<= 4;
        if (digit >= '0' && digit <= '9') {
            result |= (DWORD)(digit - '0');
        } else if (digit >= 'A' && digit <= 'F') {
            result |= (DWORD)(digit - 'A' + 10);
        } else if (digit >= 'a' && digit <= 'f') {
            result |= (DWORD)(digit - 'a' + 10);
        } else {
            return FALSE;
        }
    }
    *value = result;
    return TRUE;
}

/* Whether V9XHW.INI names this PCI vendor and device. */
static BOOL v9x_hw_is(const char *vendor_id, const char *device_id)
{
    char vendor[8];
    char device[8];

    GetPrivateProfileStringA("Velocity9xHardware", "VendorId", "", vendor,
                             sizeof(vendor), V9X_DIAG_HW_INI);
    GetPrivateProfileStringA("Velocity9xHardware", "DeviceId", "", device,
                             sizeof(device), V9X_DIAG_HW_INI);
    return lstrcmpiA(vendor, vendor_id) == 0 &&
           lstrcmpiA(device, device_id) == 0;
}

static void v9x_format_clock(char *destination,
                             DWORD capacity,
                             const char *khz_text,
                             BOOL shared_memory)
{
    DWORD khz;
    DWORD fraction;
    char fraction_text[4];

    destination[0] = '\0';
    if (!v9x_parse_u32(khz_text, &khz) || khz == 0ul) {
        v9x_append(destination, capacity, "Unavailable");
        return;
    }
    v9x_append_uint(destination, capacity, (UINT)(khz / 1000ul));
    v9x_append(destination, capacity, ".");
    fraction = khz % 1000ul;
    fraction_text[0] = (char)('0' + fraction / 100ul);
    fraction_text[1] = (char)('0' + (fraction / 10ul) % 10ul);
    fraction_text[2] = (char)('0' + fraction % 10ul);
    fraction_text[3] = '\0';
    v9x_append(destination, capacity, fraction_text);
    v9x_append(destination, capacity, " MHz");
    if (shared_memory) {
        v9x_append(destination, capacity, " (shared with memory)");
    }
}

/*
 * The PCI revision, from the name Windows gave the device's Enum key:
 * HKLM\Enum\PCI\VEN_vvvv&DEV_dddd&SUBSYS_ssssssss&REV_rr. Read there rather
 * than from the chip because the page does no hardware access, and the
 * driver publishes no revision. A device Windows did not enumerate on PCI -
 * the VLB Trio64, root-enumerated as *PNP0913 - has no such key.
 */
static void v9x_collect_revision(V9X_SETTINGS_STATUS *status)
{
    char vendor[8];
    char device[8];
    char prefix[24];
    HKEY pci;
    DWORD index = 0ul;

    status->revision[0] = '\0';
    GetPrivateProfileStringA("Velocity9xHardware", "VendorId", "", vendor,
                             sizeof(vendor), V9X_DIAG_HW_INI);
    GetPrivateProfileStringA("Velocity9xHardware", "DeviceId", "", device,
                             sizeof(device), V9X_DIAG_HW_INI);
    prefix[0] = '\0';
    v9x_append(prefix, sizeof(prefix), "VEN_");
    v9x_append(prefix, sizeof(prefix), vendor);
    v9x_append(prefix, sizeof(prefix), "&DEV_");
    v9x_append(prefix, sizeof(prefix), device);
    if (vendor[0] != '\0' && device[0] != '\0' &&
        RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Enum\\PCI", 0ul, KEY_READ,
                      &pci) == ERROR_SUCCESS) {
        for (;;) {
            char name[96];
            DWORD length = sizeof(name);
            const char *rev;

            if (RegEnumKeyExA(pci, index++, name, &length, 0, 0, 0, 0) !=
                    ERROR_SUCCESS) {
                break;
            }
            if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, name,
                               (int)v9x_settings_string_length(prefix),
                               prefix, -1) != CSTR_EQUAL) {
                continue;
            }
            rev = v9x_find_text(name, "&REV_");
            if (rev != 0 && rev[0] != '\0' && rev[1] != '\0') {
                status->revision[0] = rev[0];
                status->revision[1] = rev[1];
                status->revision[2] = '\0';
                break;
            }
        }
        RegCloseKey(pci);
    }
    if (status->revision[0] == '\0') {
        v9x_append(status->revision, sizeof(status->revision), "Unavailable");
    }
}

/*
 * The mini-VDD's build, from the "velocity9x:<build>" marker the build
 * stamps into V9XMINI.VXD (scripts\build-minivdd-skeleton.ps1, which also
 * fails a build whose image lacks it). The file is read, not loaded.
 */
/* Heap, not static: the Watcom linker writes a static array into the image
 * as zeros, and two of these grew both settings binaries by 96 KiB, which
 * pushed the s3 floppy over capacity. */
#define V9X_MINIVDD_READ_BYTES 65536ul

static void v9x_collect_minivdd_build(V9X_SETTINGS_STATUS *status)
{
    static const char marker[] = "velocity9x:";
    char *image;
    char path[MAX_PATH];
    HANDLE file;
    DWORD read = 0ul;
    DWORD at;

    status->minivdd_build[0] = '\0';
    image = (char *)HeapAlloc(GetProcessHeap(), 0, V9X_MINIVDD_READ_BYTES);
    if (image == 0) {
        v9x_append(status->minivdd_build, sizeof(status->minivdd_build),
                   "Unavailable");
        return;
    }
    if (GetSystemDirectoryA(path, sizeof(path) - 16u) != 0u) {
        v9x_append(path, sizeof(path), "\\V9XMINI.VXD");
        file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, 0,
                           OPEN_EXISTING, 0, 0);
        if (file != INVALID_HANDLE_VALUE) {
            if (!ReadFile(file, image, V9X_MINIVDD_READ_BYTES - 1ul, &read,
                          0)) {
                read = 0ul;
            }
            CloseHandle(file);
        }
    }
    image[read] = '\0';
    for (at = 0ul; at + sizeof(marker) <= read; ++at) {
        DWORD index = 0ul;

        while (index + 1ul < sizeof(marker) &&
               image[at + index] == marker[index]) {
            ++index;
        }
        if (index + 1ul == sizeof(marker)) {
            const char *build = image + at + index;
            DWORD length = 0ul;

            while (length + 1ul < sizeof(status->minivdd_build) &&
                   build[length] >= ' ' && build[length] <= '~') {
                status->minivdd_build[length] = build[length];
                ++length;
            }
            status->minivdd_build[length] = '\0';
            break;
        }
    }
    HeapFree(GetProcessHeap(), 0, image);
    if (status->minivdd_build[0] == '\0') {
        v9x_append(status->minivdd_build, sizeof(status->minivdd_build),
                   "Unavailable");
    }
}

#define V9X_DDRAW_SECTION_BYTES 32000ul

/*
 * The last V9XDDP run, from C:\V9XDIAG\V9XDD.INI: its result and how many of
 * its pixel checks held. Flip* checks are left out of the count:
 * FlipPixelOk cannot be read as a verdict
 * (docs\issues\2026-09-02-flippixelok-is-uninterpretable.md).
 */ void v9x_collect_ddraw_test(V9X_SETTINGS_STATUS *status)
{
    /* Under 32767: Windows 9x's profile API refuses larger buffers. On the
     * heap for the reason given over V9X_MINIVDD_READ_BYTES. */
    char *section;
    char result[24];
    const char *line;
    DWORD checks = 0ul;
    DWORD passed = 0ul;

    status->ddraw_test[0] = '\0';
    GetPrivateProfileStringA("Velocity9xDDraw", "Result", "", result,
                             sizeof(result), V9X_DIAG_DD_INI);
    if (result[0] == '\0') {
        v9x_append(status->ddraw_test, sizeof(status->ddraw_test), "Not run");
        return;
    }
    section = (char *)HeapAlloc(GetProcessHeap(), 0, V9X_DDRAW_SECTION_BYTES);
    if (section == 0) {
        v9x_append(status->ddraw_test, sizeof(status->ddraw_test), result);
        return;
    }
    if (GetPrivateProfileSectionA("Velocity9xDDraw", section,
                                  V9X_DDRAW_SECTION_BYTES,
                                  V9X_DIAG_DD_INI) == 0ul) {
        section[0] = '\0';
        section[1] = '\0';
    }
    for (line = section; *line != '\0';
         line += v9x_settings_string_length(line) + 1ul) {
        const char *equals = v9x_find_text(line, "=");
        DWORD key_length;

        if (equals == 0) {
            continue;
        }
        key_length = (DWORD)(equals - line) - 1ul;
        if (key_length < 7ul ||
            (line[0] == 'F' && line[1] == 'l' && line[2] == 'i' &&
             line[3] == 'p')) {
            continue;
        }
        if (CompareStringA(LOCALE_SYSTEM_DEFAULT, 0,
                           line + key_length - 7ul, 7, "PixelOk", 7) !=
                CSTR_EQUAL) {
            continue;
        }
        ++checks;
        if (equals[0] == '1') {
            ++passed;
        }
    }
    HeapFree(GetProcessHeap(), 0, section);
    v9x_append(status->ddraw_test, sizeof(status->ddraw_test),
               lstrcmpiA(result, "COMPLETE") == 0 ? "Complete" : result);
    if (checks != 0ul) {
        v9x_append(status->ddraw_test, sizeof(status->ddraw_test), ", ");
        v9x_append_uint(status->ddraw_test, sizeof(status->ddraw_test),
                        (UINT)passed);
        v9x_append(status->ddraw_test, sizeof(status->ddraw_test), " of ");
        v9x_append_uint(status->ddraw_test, sizeof(status->ddraw_test),
                        (UINT)checks);
        v9x_append(status->ddraw_test, sizeof(status->ddraw_test),
                   " pixel checks pass");
    }
}

/*
 * 2D drawing as GDI gets it. GdiAcceleration= is written by ddi.c from
 * v9x_gdi_accel_state_text: "none", "gdi-poisoned", or "gdi" followed by one
 * "-word" per enabled primitive.
 */
static void v9x_collect_gdi_rendering(V9X_SETTINGS_STATUS *status)
{
    char state[48];
    const char *word;
    int first = 1;

    status->gdi_rendering[0] = '\0';
    GetPrivateProfileStringA("Velocity9xHardware", "GdiAcceleration", "none",
                             state, sizeof(state), V9X_DIAG_HW_INI);
    if (lstrcmpiA(state, "gdi-poisoned") == 0) {
        v9x_append(status->gdi_rendering, sizeof(status->gdi_rendering),
                   "CPU (engine off after a timeout)");
        return;
    }
    if (state[0] != 'g' || state[1] != 'd' || state[2] != 'i' ||
        state[3] != '-') {
        v9x_append(status->gdi_rendering, sizeof(status->gdi_rendering),
                   "CPU (Windows DIB Engine)");
        return;
    }
    v9x_append(status->gdi_rendering, sizeof(status->gdi_rendering),
               "Engine:");
    for (word = state + 3; *word == '-'; ) {
        char name[16];
        DWORD length = 0ul;

        ++word;
        while (*word != '\0' && *word != '-' && length + 1ul < sizeof(name)) {
            name[length++] = *word++;
        }
        name[length] = '\0';
        v9x_append(status->gdi_rendering, sizeof(status->gdi_rendering),
                   first ? " " : ", ");
        first = 0;
        v9x_append(status->gdi_rendering, sizeof(status->gdi_rendering),
                   name);
    }
}

/*
 * Write combining on the framebuffer aperture, from what enable16.c and the
 * chips' PAT routes record in V9XBOOT.INI:
 *
 *   MtrrWrite= present | ok ... | why=N ... | refused | off-marker
 *   PatWrite=  ok pages=... | why=N ... | plan=N ... | off-marker
 *
 * Neither key means the chip does not opt in (device->write_combine is 0),
 * which is not a fault. The page reports; it has no switch for this, and the
 * recovery route stays the NOWC.TXT marker
 * (docs\plans\write-combining-stage-b.md).
 */
static void v9x_collect_write_combining(V9X_SETTINGS_STATUS *status)
{
    char mtrr[48];
    char pat[48];

    GetPrivateProfileStringA("Velocity9x", "MtrrWrite", "", mtrr,
                             sizeof(mtrr), V9X_DIAG_BOOT_INI);
    GetPrivateProfileStringA("Velocity9x", "PatWrite", "", pat,
                             sizeof(pat), V9X_DIAG_BOOT_INI);
    status->wc_applicable = mtrr[0] != '\0' || pat[0] != '\0';
    status->wc_marker =
        GetFileAttributesA(V9X_DIAG_NOWC_TXT) != 0xFFFFFFFFul;
    status->write_combining[0] = '\0';
    if (lstrcmpiA(mtrr, "present") == 0 ||
        (mtrr[0] == 'o' && mtrr[1] == 'k')) {
        v9x_append(status->write_combining,
                   sizeof(status->write_combining), "On (MTRR)");
    } else if (pat[0] == 'o' && pat[1] == 'k') {
        v9x_append(status->write_combining,
                   sizeof(status->write_combining), "On (PAT)");
    } else if (lstrcmpiA(mtrr, "off-marker") == 0 ||
               lstrcmpiA(pat, "off-marker") == 0) {
        v9x_append(status->write_combining,
                   sizeof(status->write_combining),
                   "Off (NOWC.TXT is present)");
    } else if (mtrr[0] != '\0' || pat[0] != '\0') {
        v9x_append(status->write_combining,
                   sizeof(status->write_combining),
                   "Off (refused or failed; see report)");
    } else {
        v9x_append(status->write_combining,
                   sizeof(status->write_combining), "Not used on this chip");
    }
}

/*
 * The rows only the property page shows, collected after everything they
 * are derived from.
 */
static void v9x_collect_page_rows(V9X_SETTINGS_STATUS *status, UINT width,
                                  UINT height, UINT bits)
{
    HDC display = GetDC(0);
    int refresh = GetDeviceCaps(display, VREFRESH);

    ReleaseDC(0, display);

    status->resolution[0] = '\0';
    v9x_append_uint(status->resolution, sizeof(status->resolution), width);
    v9x_append(status->resolution, sizeof(status->resolution), " x ");
    v9x_append_uint(status->resolution, sizeof(status->resolution), height);

    /* A 16-bit desktop names its layout, from the sentence built out of
     * ColourLayout=: at 5:5:5 it shows 32,768 colours, not 65,536. A driver
     * that published no layout keeps the old wording. */
    status->colour_depth[0] = '\0';
    v9x_append_uint(status->colour_depth, sizeof(status->colour_depth), bits);
    if (bits == 16u && status->colour_layout[0] == '5' &&
        status->colour_layout[2] == '5') {
        v9x_append(status->colour_depth, sizeof(status->colour_depth),
                   "-bit 5:5:5 (32,768 colours)");
    } else if (bits == 16u && status->colour_layout[0] == '5' &&
               status->colour_layout[2] == '6') {
        v9x_append(status->colour_depth, sizeof(status->colour_depth),
                   "-bit 5:6:5 (65,536 colours)");
    } else {
        v9x_append(status->colour_depth, sizeof(status->colour_depth),
                   bits == 8u ? "-bit (256 colours)"
                              : (bits == 16u ? "-bit (65,536 colours)"
                                             : (bits >= 24u
                                                    ? "-bit (true colour)"
                                                    : "-bit")));
    }

    v9x_collect_write_combining(status);

    /* GDI answers 0 or 1 for "the hardware default", which is what a VBE
     * mode set gives: the BIOS's own timing for the mode. */
    status->refresh_rate[0] = '\0';
    if (refresh > 1) {
        v9x_append_uint(status->refresh_rate, sizeof(status->refresh_rate),
                        (UINT)refresh);
        v9x_append(status->refresh_rate, sizeof(status->refresh_rate), " Hz");
    } else {
        v9x_append(status->refresh_rate, sizeof(status->refresh_rate),
                   "Adapter default");
    }

    v9x_collect_revision(status);
    v9x_collect_minivdd_build(status);
    v9x_collect_ddraw_test(status);
    v9x_collect_gdi_rendering(status);

    /* The GDI test's result and mode without its build id, which the report
     * keeps. */
    status->gdi_short[0] = '\0';
    {
        DWORD at = 0ul;

        while (status->gdi_status[at] != '\0' &&
               status->gdi_status[at] != '(' &&
               at + 1ul < sizeof(status->gdi_short)) {
            status->gdi_short[at] = status->gdi_status[at];
            ++at;
        }
        while (at != 0ul && status->gdi_short[at - 1ul] == ' ') {
            --at;
        }
        status->gdi_short[at] = '\0';
    }

    status->driver_short[0] = '\0';
    if (lstrcmpiA(status->driver_stage, "enable-ok") == 0) {
        /* The stage name stays in the report's "Driver stage:" line. */
        v9x_append(status->driver_short, sizeof(status->driver_short),
                   "Running");
    } else {
        v9x_append(status->driver_short, sizeof(status->driver_short),
                   status->driver_stage);
    }
}

void v9x_settings_collect(V9X_SETTINGS_STATUS *status,
                          const char *version,
                          const char *build_id)
{
    HDC display = GetDC(0);
    UINT width = (UINT)GetDeviceCaps(display, HORZRES);
    UINT height = (UINT)GetDeviceCaps(display, VERTRES);
    UINT bits = (UINT)(GetDeviceCaps(display, BITSPIXEL) *
                       GetDeviceCaps(display, PLANES));
    char result[16];
    char test_build[80];
    char test_width[12];
    char test_height[12];
    char test_bits[12];
    char clock_status[24];
    char core_clock_khz[16];
    char memory_clock_khz[16];
    char core_relation[32];
    ReleaseDC(0, display);

    status->active_mode[0] = '\0';
    v9x_append_uint(status->active_mode, sizeof(status->active_mode), width);
    v9x_append(status->active_mode, sizeof(status->active_mode), " x ");
    v9x_append_uint(status->active_mode, sizeof(status->active_mode), height);
    v9x_append(status->active_mode, sizeof(status->active_mode), " x ");
    v9x_append_uint(status->active_mode, sizeof(status->active_mode), bits);
    v9x_append(status->active_mode, sizeof(status->active_mode), " bpp");

    GetPrivateProfileStringA("Velocity9xHardware", "Adapter",
        "Unknown VGA adapter", status->adapter_name,
        sizeof(status->adapter_name), V9X_DIAG_HW_INI);
    GetPrivateProfileStringA("Velocity9xHardware", "ClockStatus",
        "unavailable", clock_status, sizeof(clock_status),
        V9X_DIAG_HW_INI);
    GetPrivateProfileStringA("Velocity9xHardware", "CoreClockKHz", "",
        core_clock_khz, sizeof(core_clock_khz), V9X_DIAG_HW_INI);
    GetPrivateProfileStringA("Velocity9xHardware", "MemoryClockKHz", "",
        memory_clock_khz, sizeof(memory_clock_khz), V9X_DIAG_HW_INI);
    GetPrivateProfileStringA("Velocity9xHardware", "CoreClockRelation", "",
        core_relation, sizeof(core_relation), V9X_DIAG_HW_INI);
    GetPrivateProfileStringA("Velocity9xHardware", "ClockDetector",
        "none", status->clock_detector, sizeof(status->clock_detector),
        V9X_DIAG_HW_INI);
    if (lstrcmpiA(clock_status, "valid") == 0) {
        v9x_format_clock(status->core_clock, sizeof(status->core_clock),
            core_clock_khz,
            lstrcmpiA(core_relation, "shared-memory-clock") == 0);
        v9x_format_clock(status->memory_clock, sizeof(status->memory_clock),
                         memory_clock_khz, FALSE);
    } else if (v9x_hw_is("10DE", "0640")) {
        /*
         * The 9500 GT's clocks are the HAL's: it may raise them after the
         * 16-bit driver has written V9XHW.INI, so it records them itself
         * (eng_nv50.c), and an empty record reads as Unavailable. Only for
         * that chip, so a file left by a card since removed is not shown.
         */
        GetPrivateProfileStringA("Nv50Clock", "CoreKHz", "", core_clock_khz,
            sizeof(core_clock_khz), V9X_DIAG_NV50_CLOCK_INI);
        GetPrivateProfileStringA("Nv50Clock", "MemoryKHz", "",
            memory_clock_khz, sizeof(memory_clock_khz),
            V9X_DIAG_NV50_CLOCK_INI);
        v9x_format_clock(status->core_clock, sizeof(status->core_clock),
                         core_clock_khz, FALSE);
        v9x_format_clock(status->memory_clock, sizeof(status->memory_clock),
                         memory_clock_khz, FALSE);
    } else {
        v9x_format_clock(status->core_clock, sizeof(status->core_clock),
                         "", FALSE);
        v9x_format_clock(status->memory_clock, sizeof(status->memory_clock),
                         "", FALSE);
    }

    {
        char vendor[16];
        char device[16];

        GetPrivateProfileStringA("Velocity9xHardware", "VendorId", "",
                                 vendor, sizeof(vendor), V9X_DIAG_HW_INI);
        GetPrivateProfileStringA("Velocity9xHardware", "DeviceId", "",
                                 device, sizeof(device), V9X_DIAG_HW_INI);
        status->pci_id[0] = '\0';
        if (vendor[0] != '\0' && device[0] != '\0') {
            v9x_append(status->pci_id, sizeof(status->pci_id), vendor);
            v9x_append(status->pci_id, sizeof(status->pci_id), ":");
            v9x_append(status->pci_id, sizeof(status->pci_id), device);
        } else {
            v9x_append(status->pci_id, sizeof(status->pci_id), "Unavailable");
        }
    }

    /*
     * Installed video memory, reported in whole MB when it divides evenly.
     *
     * Two sources, and the chip's own wins. VideoMemoryBytes= is a register
     * decode, written only by a family with a read_video_memory hook - the
     * S3 parts' CR36 - and marked invalid when the encoding is unknown.
     * VbeVramBytes= is the VBE BIOS's 4F00h total, which every tier-0 family
     * publishes (ati, intel-gma, matrox, sis, vbe). Reading only the first
     * left every card but an S3 at "Unavailable" while the driver had sized
     * its heap from the second (Matrox 2064W, A8U4I5, 2026-10-09). On a GMA
     * the BIOS figure is the stolen system memory, which is what the driver
     * uses as video memory there. A card whose source answered nothing
     * still shows "Unavailable" rather than a fabricated size.
     */
    {
        char memory_status[16];
        char memory_bytes_text[16];
        DWORD memory_bytes = 0ul;

        GetPrivateProfileStringA("Velocity9xHardware", "VideoMemoryStatus",
                                 "unavailable", memory_status,
                                 sizeof(memory_status), V9X_DIAG_HW_INI);
        GetPrivateProfileStringA("Velocity9xHardware", "VideoMemoryBytes",
                                 "0", memory_bytes_text,
                                 sizeof(memory_bytes_text), V9X_DIAG_HW_INI);
        if (lstrcmpiA(memory_status, "valid") != 0 ||
            !v9x_parse_u32(memory_bytes_text, &memory_bytes)) {
            memory_bytes = 0ul;
        }
        if (memory_bytes == 0ul) {
            GetPrivateProfileStringA("Velocity9xHardware", "VbeVramBytes",
                                     "0", memory_bytes_text,
                                     sizeof(memory_bytes_text),
                                     V9X_DIAG_HW_INI);
            if (!v9x_parse_u32(memory_bytes_text, &memory_bytes)) {
                memory_bytes = 0ul;
            }
        }
        status->video_memory[0] = '\0';
        if (memory_bytes != 0ul) {
            if ((memory_bytes % (1024ul * 1024ul)) == 0ul) {
                v9x_append_uint(status->video_memory,
                                sizeof(status->video_memory),
                                (UINT)(memory_bytes / (1024ul * 1024ul)));
                v9x_append(status->video_memory,
                           sizeof(status->video_memory), " MB");
            } else {
                v9x_append_uint(status->video_memory,
                                sizeof(status->video_memory),
                                (UINT)(memory_bytes / 1024ul));
                v9x_append(status->video_memory,
                           sizeof(status->video_memory), " KB");
            }
        } else {
            v9x_append(status->video_memory, sizeof(status->video_memory),
                       "Unavailable");
        }
    }

    {
        char switching[32];
        char acceleration[40];
        char direct3d[32];
        char direct3d_mode[32];
        /* Its own buffer. ColourLayout= was read into direct3d_mode, which
         * the Direct3D sentence below still needs, so that sentence compared
         * a layout word against mode words and could never report a
         * disabled, unimplemented or software mode. */
        char colour_layout[32];
        /* Whether the chip's hook reported a Direct3D engine, from the
         * capability bits; see the direct3d_capable assignment below. */
        int engine_d3d = 0;
        /* And a 2D fill or copy, from the same raw bits. */
        int engine_2d = 0;

        GetPrivateProfileStringA("Velocity9xHardware", "ModeSwitching",
                                 "reboot-selected", switching,
                                 sizeof(switching), V9X_DIAG_HW_INI);
        /* vbe-lfb, the tier-0 word nine chips carry, switches through the
         * same ReEnable path at any depth: measured on the MGA-2064W, 13
         * modes across 8, 16 and 32 bpp with no restart (V9XMSW, A8U4I5,
         * 2026-10-09). It read as "At boot" until then. */
        status->live_mode_switching =
            lstrcmpiA(switching, "live-any-depth") == 0 ||
            lstrcmpiA(switching, "live-same-depth") == 0 ||
            lstrcmpiA(switching, "vbe-lfb") == 0;
        status->live_depth_switching =
            lstrcmpiA(switching, "live-any-depth") == 0 ||
            lstrcmpiA(switching, "vbe-lfb") == 0;
        status->mode_switching[0] = '\0';
        v9x_append(status->mode_switching, sizeof(status->mode_switching),
                   status->live_depth_switching
                       ? "Live, any depth"
                       : (status->live_mode_switching
                          ? "Live, same depth"
                          : "At boot"));
        GetPrivateProfileStringA("Velocity9xHardware", "Acceleration",
                                 "disabled", acceleration,
                                 sizeof(acceleration), V9X_DIAG_HW_INI);
        status->hardware_acceleration =
            lstrcmpiA(acceleration, "directdraw-fill-blt") == 0 ||
            lstrcmpiA(acceleration, "directdraw-fill-copy") == 0 ||
            lstrcmpiA(acceleration, "directdraw-copy") == 0 ||
            lstrcmpiA(acceleration, "directdraw-fill") == 0 ||
            lstrcmpiA(acceleration, "directdraw-solid-fill") == 0;

        /*
         * What the DirectDraw HAL actually does, from the capability bits
         * the driver stamped when DirectDraw built its driver object
         * (EngineStamp= caps, src\display16\dd16.c), not from the
         * Acceleration= word.
         *
         * The word could not say it. It names what the engine draws, and
         * this sentence used to add "page flip" to every word that named an
         * engine - so the SiS, ATI and Matrox pages all promised flips, and
         * the Matrox HAL declines every flip (no CAP_FLIP; A8U4I5,
         * 2026-10-09). Surfaces and the vertical blank wait are served on
         * every family: the HAL exports WaitForVerticalBlank unconditionally
         * and reads the blank through the VGA status port or the chip's own
         * counter. Fill, copy and flip are each the chip's own bit.
         *
         * No stamp means DirectDraw has not started since boot; the page says
         * so rather than guessing from the manifest word.
         */
        {
            char stamp[64];
            char raw_text[16];
            const char *caps_text;
            const char *type_text;
            const char *ring_text;
            DWORD caps = 0ul;
            DWORD raw_caps = 0ul;
            DWORD stamp_type = 0ul;
            DWORD stamp_ring = 0ul;
            int have_caps = 0;
            int gen3_ring = 0;

            GetPrivateProfileStringA("Velocity9xHardware", "EngineStamp", "",
                                     stamp, sizeof(stamp), V9X_DIAG_HW_INI);
            caps_text = v9x_find_text(stamp, "caps=");
            if (caps_text != 0) {
                have_caps = v9x_parse_hex32(caps_text, &caps);
            }

            /*
             * The Gen3-type engine (GMA 950 to Ironlake) blits without a
             * bit: its descriptors set no SOLID_FILL or SCREEN_COPY, and
             * the HAL routes fills and copies by engine type to
             * eng_i9xx.c, which uses the ring whenever it is up and the
             * CPU otherwise. So for that type the stamp's ring= decides.
             * Reading the bits alone called every such chip "CPU fill and
             * copy" (GitHub issue 28, an Ironlake laptop).
             */
            type_text = v9x_find_text(stamp, "type=");
            ring_text = v9x_find_text(stamp, "ring=");
            if (type_text != 0 && ring_text != 0 &&
                v9x_parse_hex32(type_text, &stamp_type) &&
                v9x_parse_hex32(ring_text, &stamp_ring) &&
                stamp_type == V9X_DD_ENGINE_TYPE_INTEL_GEN3 &&
                stamp_ring != 0ul) {
                gen3_ring = 1;
            }

            /*
             * Whether the chip has a Direct3D engine, from the bits rather
             * than the manifest word. Some chips grant the capability at
             * runtime, once the mini-VDD has mapped their ring window, and
             * keep "not-advertised" as their static word: Cedar, Carrizo,
             * Mullins and Oland. Reading only the word hid Hardware on all
             * of them while the driver ran it.
             *
             * Two sources, either enough. EngineCaps= is the descriptor's
             * raw answer at Enable, before any SYSTEM.INI policy, so a
             * user who turned Direct3D off still sees Hardware offered. The
             * stamp is later (Gen3 maps its engine after Enable) but is
             * masked by the resolved mode, and the software engine sets the
             * same D3D bit, so it counts only without D3D_SOFTWARE beside it.
             */
            if (have_caps && (caps & V9X_DD_ENGINE_CAP_D3D) != 0ul &&
                (caps & V9X_DD_ENGINE_CAP_D3D_SOFTWARE) == 0ul) {
                engine_d3d = 1;
            }
            GetPrivateProfileStringA("Velocity9xHardware", "EngineCaps", "",
                                     raw_text, sizeof(raw_text),
                                     V9X_DIAG_HW_INI);
            if (v9x_parse_hex32(raw_text, &raw_caps) &&
                (raw_caps & V9X_DD_ENGINE_CAP_D3D) != 0ul) {
                engine_d3d = 1;
            }
            if ((raw_caps & (V9X_DD_ENGINE_CAP_SOLID_FILL |
                             V9X_DD_ENGINE_CAP_SCREEN_COPY)) != 0ul) {
                engine_2d = 1;
            }
            /* The stamp is the later word - Gen3 maps its engine after
             * Enable - but any mode change since DirectDraw ran clears it.
             * EngineCaps= is the descriptor's answer at Enable, written
             * every time (ddi.c). */
            if (!have_caps) {
                GetPrivateProfileStringA("Velocity9xHardware", "EngineCaps",
                                         "", stamp, sizeof(stamp),
                                         V9X_DIAG_HW_INI);
                have_caps = v9x_parse_hex32(stamp, &caps);
            }
            status->directdraw[0] = '\0';
            if (!have_caps) {
                v9x_append(status->directdraw, sizeof(status->directdraw),
                           "Not reported by this driver build");
            } else {
                /* Short enough for the 174-unit row on the standard-size
                 * page: surfaces and the blank wait are every family's and
                 * go unsaid; what varies is who blits and whether it flips. */
                int fill = gen3_ring ||
                           (caps & V9X_DD_ENGINE_CAP_SOLID_FILL) != 0ul;
                int copy = gen3_ring ||
                           (caps & V9X_DD_ENGINE_CAP_SCREEN_COPY) != 0ul;
                int flip = (caps & V9X_DD_ENGINE_CAP_FLIP) != 0ul;

                v9x_append(status->directdraw, sizeof(status->directdraw),
                           fill && copy ? "Engine fill and copy"
                                        : (fill ? "Engine fill, CPU copy"
                                                : (copy ? "Engine copy, CPU fill"
                                                        : "CPU fill and copy")));
                v9x_append(status->directdraw, sizeof(status->directdraw),
                           flip ? ", page flip" : "; no page flip");
            }
        }

        /*
         * Two keys, and the second one decides.
         *
         * Direct3D= is the chip module's manifest word for what the silicon
         * carries. Direct3DMode= is what the driver resolved this boot from
         * [Velocity9x] Direct3D in SYSTEM.INI, having already masked the
         * request against that same chip - see src\common\d3dmode.c, whose
         * v9x_d3d_mode_text spellings these are.
         *
         * The mode key is read second and answered first, because the only
         * case where the two disagree is the one worth reporting: a card that
         * has Direct3D and a setting that turned it off. An old V9XHW.INI
         * written before the key existed has no Direct3DMode=, and the
         * "hardware" default below then reproduces this page's previous
         * wording exactly.
         */
        GetPrivateProfileStringA("Velocity9xHardware", "Direct3D",
                                 "not-advertised", direct3d,
                                 sizeof(direct3d), V9X_DIAG_HW_INI);
        GetPrivateProfileStringA("Velocity9xHardware", "Direct3DMode",
                                 "hardware", direct3d_mode,
                                 sizeof(direct3d_mode), V9X_DIAG_HW_INI);
        /* What the chip can do, and what the user last asked for. A page that
         * offers to change the setting needs both; the sentence below cannot
         * be reversed back into either.
         *
         * A PREFIX, not a literal. This tested lstrcmpiA(direct3d,
         * "hardware-s3d"), which names S3's engine - so the page's notion of
         * "this card has a 3D engine" was the name of the only engine that
         * existed when it was written. A Gen3 part carrying hardware-gen3
         * read as having none, and the Hardware entry was hidden on the one
         * card the engine was built for. The next engine would have repeated
         * it; the convention is what is tested now. */
        status->direct3d_capable = v9x_is_hardware_engine(direct3d);
        /* Or the bits, for an engine granted at runtime (above). */
        if (engine_d3d) {
            status->direct3d_capable = 1;
        }
        status->engine_name[0] = '\0';
        v9x_append(status->engine_name, sizeof(status->engine_name),
                   v9x_engine_name(direct3d));
        /*
         * The absent-key default is the driver's, not this tool's.
         *
         * It is a build property of the package - the vbe family ships the
         * CPU rasterizer on - so the driver publishes the number it used and
         * this reads it back. Defaulting to HARDWARE here instead would show
         * the wrong entry selected on exactly the packages that set it, and
         * an OK on that page would then write the wrong value.
         *
         * A V9XHW.INI from before the key existed has none, and 0 is then
         * both this default and what those builds actually did.
         */
        status->direct3d_request = (int)GetPrivateProfileIntA(
            V9X_SETTINGS_SECTION, V9X_D3D_SETTING_KEY,
            GetPrivateProfileIntA("Velocity9xHardware", "Direct3DDefault",
                                  (INT)V9X_D3D_REQUEST_HARDWARE,
                                  V9X_DIAG_HW_INI),
            V9X_SETTINGS_INI);

        /*
         * The 16-bit layout: the setting, and what the driver made of it.
         * ColourLayout= is written by ddi.c from v9x_modes16_layout_text, and
         * the four spellings below are its. A V9XHW.INI from before the key
         * existed has none, and the page then says so rather than guessing.
         */
        status->highcolor_request = (int)GetPrivateProfileIntA(
            V9X_SETTINGS_SECTION, "HighColor", 0, V9X_SETTINGS_INI);

        /* The two Enable-time keys the Advanced tab also writes. 1 is
         * gdi_accel.c's V9X_GDI_DEFAULT_MASTER; D3DSoftSysMem is off when
         * absent (dd16.c). */
        status->gdi_accel_request = (int)GetPrivateProfileIntA(
            V9X_SETTINGS_SECTION, "GdiAccel", 1, V9X_SETTINGS_INI);
        status->gdi_engine_capable = engine_2d;
        status->soft_sysmem_request = (int)GetPrivateProfileIntA(
            V9X_SETTINGS_SECTION, "D3DSoftSysMem", 0, V9X_SETTINGS_INI);
        GetPrivateProfileStringA("Velocity9xHardware", "ColourLayout", "",
                                 colour_layout, sizeof(colour_layout),
                                 V9X_DIAG_HW_INI);
        status->colour_layout[0] = '\0';
        if (lstrcmpiA(colour_layout, "555-auto") == 0) {
            v9x_append(status->colour_layout, sizeof(status->colour_layout),
                       "5:5:5 this boot, chosen for hardware Direct3D");
        } else if (lstrcmpiA(colour_layout, "565-auto") == 0) {
            v9x_append(status->colour_layout, sizeof(status->colour_layout),
                       "5:6:5 this boot");
        } else if (lstrcmpiA(colour_layout, "555-ini") == 0) {
            v9x_append(status->colour_layout, sizeof(status->colour_layout),
                       "5:5:5 this boot, set in SYSTEM.INI");
        } else if (lstrcmpiA(colour_layout, "565-ini") == 0) {
            v9x_append(status->colour_layout, sizeof(status->colour_layout),
                       "5:6:5 this boot, set in SYSTEM.INI");
        } else {
            v9x_append(status->colour_layout, sizeof(status->colour_layout),
                       "Not reported by this driver build");
        }
        /*
         * Vertical sync: the setting, and what the driver last stamped.
         * VSync= is written by dd16.c from v9x_vsync_text when DirectDraw
         * creates its driver object, so a value changed since the last
         * DirectDraw program reads as the previous one until the next.
         */
        status->vsync_request = (int)GetPrivateProfileIntA(
            V9X_SETTINGS_SECTION, V9X_VSYNC_SETTING_KEY,
            (INT)V9X_VSYNC_REQUEST_APPLICATION, V9X_SETTINGS_INI);
        {
            char vsync[16];

            GetPrivateProfileStringA("Velocity9xHardware", "VSync", "",
                                     vsync, sizeof(vsync), V9X_DIAG_HW_INI);
            status->vsync[0] = '\0';
            v9x_append(status->vsync, sizeof(status->vsync),
                       lstrcmpiA(vsync, "always-on") == 0
                           ? "Always on"
                           : (lstrcmpiA(vsync, "always-off") == 0
                              ? "Always off"
                              : (lstrcmpiA(vsync, "application") == 0
                                 ? "Game decides"
                                 : "Not yet stamped by DirectDraw")));
        }
        /*
         * The Direct3D interface: Direct3DDdi= is stamped by dd16.c beside
         * VSync=. "A" is the per-program choice, which is wider than
         * "Direct3D 8 programs": a two-stage engine gives every program
         * DrawPrimitives2, and Haswell answers it with DDI 7 or 8
         * (v9x_d3d_dp2_for_process). dd16.c also stamps 5 on a chip with
         * no Direct3D at all, where "DirectX 5 only" would read as a choice,
         * so the absence of Direct3D is said first.
         */
        {
            char ddi[8];
            int asked = (int)GetPrivateProfileIntA(
                V9X_SETTINGS_SECTION, "Direct3DDdi", 0, V9X_SETTINGS_INI);

            status->ddi_request = asked == 5 || asked == 6 ? asked : 0;
            GetPrivateProfileStringA("Velocity9xHardware", "Direct3DDdi", "",
                                     ddi, sizeof(ddi), V9X_DIAG_HW_INI);
            status->ddi[0] = '\0';
            if (lstrcmpiA(direct3d_mode, "user-disabled") == 0) {
                v9x_append(status->ddi, sizeof(status->ddi),
                           "Direct3D is turned off");
            } else if (!status->direct3d_capable &&
                       lstrcmpiA(direct3d_mode, "software") != 0) {
                v9x_append(status->ddi, sizeof(status->ddi),
                           "Direct3D is not running");
            } else {
                v9x_append(status->ddi, sizeof(status->ddi),
                           lstrcmpiA(ddi, "6") == 0
                               ? "DrawPrimitives2 for every program"
                               : (lstrcmpiA(ddi, "5") == 0
                                  ? "DirectX 5 interface only"
                                  : (lstrcmpiA(ddi, "A") == 0
                                     ? "Chosen per program"
                                     : "Known once a DirectDraw program "
                                       "runs")));
            }
        }
        status->direct3d[0] = '\0';
        if (lstrcmpiA(direct3d_mode, "user-disabled") == 0) {
            v9x_append(status->direct3d, sizeof(status->direct3d),
                       "Turned off in SYSTEM.INI ([Velocity9x] Direct3D=1)");
        } else if (lstrcmpiA(direct3d_mode, "mode-unimplemented") == 0) {
            /* Short enough to fit the selector on the property page, which is
             * where this string is rendered on a chip with no 3D engine: the
             * control is 166 dialog units and the previous wording, "Requested
             * mode is not in this build; none advertised", clipped at "none
             * adver" on the Trio64 guest. That the mode advertises nothing is
             * already said by the greyed control and by the report line, which
             * carries the request number too. */
            v9x_append(status->direct3d, sizeof(status->direct3d),
                       "Requested mode is not in this build");
        } else if (lstrcmpiA(direct3d_mode, "software") == 0) {
            /* The CPU rasterizer, which this chain did not have a branch for
             * at all: a card running software Direct3D was reported as
             * advertising none, which is the opposite of what it was doing.
             * Found while fixing the line below, in the same chain. */
            v9x_append(status->direct3d, sizeof(status->direct3d),
                       "Software (CPU rasterizer)");
        } else if (lstrcmpiA(direct3d_mode, "hardware") == 0 &&
                   status->direct3d_capable) {
            /* The engine named from its word (v9x_engine_names), short for
             * the reason recorded above: this string can be rendered into
             * the selector as the entry carrying the loaded value. */
            v9x_append(status->direct3d, sizeof(status->direct3d),
                       "Hardware (");
            v9x_append(status->direct3d, sizeof(status->direct3d),
                       v9x_engine_name(direct3d));
            v9x_append(status->direct3d, sizeof(status->direct3d), ")");
        } else {
            /*
             * Everything else, and the important member is a chip that HAS an
             * engine which this boot did not permit: Direct3DMode= is then
             * "none" and this is the honest sentence for it. Keying the
             * hardware branches on the resolved mode rather than on the chip
             * word is what makes that true - the chip word alone would have
             * reported hardware Direct3D on a boot where the engine refused.
             */
            v9x_append(status->direct3d, sizeof(status->direct3d),
                       "Not advertised on this chip");
        }

        status->rendering[0] = '\0';
        v9x_append(status->rendering, sizeof(status->rendering),
                   "Windows DIB Engine (software GDI)");
    }

    /*
     * The runtime mode table, from the validated inventory the driver writes
     * after a successful enable. An absent or torn inventory reads as the
     * static list rather than as partial numbers: Complete=1 is the same
     * sentinel the registry synchronizer requires.
     */
    {
        char table_line[96];
        DWORD rows = 0ul;
        DWORD published = 0ul;

        status->dynamic_modes[0] = '\0';
        if (GetPrivateProfileIntA("Velocity9xModes", "Complete", 0,
                                  V9X_DIAG_MODES_INI) == 1 &&
            GetPrivateProfileStringA("Velocity9xModes", "Table", "",
                                     table_line, sizeof(table_line),
                                     V9X_DIAG_MODES_INI) != 0ul) {
            /* "rows=N published=N first=N dropped=N": two bounded fields. */
            const char *at = table_line;
            DWORD out = 0ul;
            int field = 0;

            while (*at != '\0' && field < 2) {
                if (at[0] == '=' && at > table_line) {
                    const char *cursor = at + 1;

                    out = 0ul;
                    while (*cursor >= '0' && *cursor <= '9') {
                        out = out * 10ul + (DWORD)(*cursor - '0');
                        ++cursor;
                    }
                    if (field == 0) {
                        rows = out;
                    } else {
                        published = out;
                    }
                    ++field;
                    at = cursor;
                    continue;
                }
                ++at;
            }
        }
        if (rows != 0ul && published != 0ul && published <= rows) {
            v9x_append_uint(status->dynamic_modes,
                            sizeof(status->dynamic_modes), (UINT)published);
            v9x_append(status->dynamic_modes, sizeof(status->dynamic_modes),
                       " published");
            if (published < rows) {
                v9x_append(status->dynamic_modes,
                           sizeof(status->dynamic_modes), ", ");
                v9x_append_uint(status->dynamic_modes,
                                sizeof(status->dynamic_modes),
                                (UINT)(rows - published));
                v9x_append(status->dynamic_modes,
                           sizeof(status->dynamic_modes),
                           " hidden (scan/EDID-contradicted)");
            }
        } else {
            v9x_append(status->dynamic_modes, sizeof(status->dynamic_modes),
                       "Static mode list (no runtime inventory)");
        }
    }

    GetPrivateProfileStringA("Velocity9x", "Stage", "not recorded",
                             status->driver_stage,
                             sizeof(status->driver_stage),
                             V9X_DIAG_BOOT_INI);
    status->framebuffer_status[0] = '\0';
    if (lstrcmpiA(status->driver_stage, "enable-ok") == 0) {
        v9x_append(status->framebuffer_status,
                   sizeof(status->framebuffer_status),
                   "Active - linear aperture mapped");
    } else {
        v9x_append(status->framebuffer_status,
                   sizeof(status->framebuffer_status),
                   "Not confirmed - stage: ");
        v9x_append(status->framebuffer_status,
                   sizeof(status->framebuffer_status),
                   status->driver_stage);
    }

    GetPrivateProfileStringA("Velocity9xGDI", "Result", "not run", result,
                             sizeof(result), V9X_DIAG_GDI_INI);
    GetPrivateProfileStringA("Velocity9xGDI", "Build", "unknown", test_build,
                             sizeof(test_build), V9X_DIAG_GDI_INI);
    GetPrivateProfileStringA("Velocity9xGDI", "Width", "?", test_width,
                             sizeof(test_width), V9X_DIAG_GDI_INI);
    GetPrivateProfileStringA("Velocity9xGDI", "Height", "?", test_height,
                             sizeof(test_height), V9X_DIAG_GDI_INI);
    GetPrivateProfileStringA("Velocity9xGDI", "BitsPerPixel", "?", test_bits,
                             sizeof(test_bits), V9X_DIAG_GDI_INI);
    status->gdi_status[0] = '\0';
    v9x_append(status->gdi_status, sizeof(status->gdi_status), result);
    if (lstrcmpiA(result, "not run") != 0) {
        v9x_append(status->gdi_status, sizeof(status->gdi_status), " - ");
        v9x_append(status->gdi_status, sizeof(status->gdi_status), test_width);
        v9x_append(status->gdi_status, sizeof(status->gdi_status), "x");
        v9x_append(status->gdi_status, sizeof(status->gdi_status), test_height);
        v9x_append(status->gdi_status, sizeof(status->gdi_status), "x");
        v9x_append(status->gdi_status, sizeof(status->gdi_status), test_bits);
        v9x_append(status->gdi_status, sizeof(status->gdi_status), " (");
        v9x_append(status->gdi_status, sizeof(status->gdi_status), test_build);
        v9x_append(status->gdi_status, sizeof(status->gdi_status), ")");
    }

    v9x_collect_page_rows(status, width, height, bits);

    status->report[0] = '\0';
    v9x_append(status->report, sizeof(status->report),
               "Velocity9x settings report\r\nVersion: ");
    v9x_append(status->report, sizeof(status->report), version);
    v9x_append(status->report, sizeof(status->report), "\r\nBuild: ");
    v9x_append(status->report, sizeof(status->report), build_id);
    v9x_append(status->report, sizeof(status->report), "\r\nAdapter: ");
    v9x_append(status->report, sizeof(status->report), status->adapter_name);
    v9x_append(status->report, sizeof(status->report), "\r\nPCI ID: ");
    v9x_append(status->report, sizeof(status->report), status->pci_id);
    v9x_append(status->report, sizeof(status->report), "\r\nRevision: ");
    v9x_append(status->report, sizeof(status->report), status->revision);
    v9x_append(status->report, sizeof(status->report), "\r\nVideo memory: ");
    v9x_append(status->report, sizeof(status->report), status->video_memory);
    v9x_append(status->report, sizeof(status->report), "\r\nMini-VDD build: ");
    v9x_append(status->report, sizeof(status->report), status->minivdd_build);
    v9x_append(status->report, sizeof(status->report), "\r\n2D (GDI): ");
    v9x_append(status->report, sizeof(status->report), status->gdi_rendering);
    v9x_append(status->report, sizeof(status->report),
               "\r\nLast DirectDraw test: ");
    v9x_append(status->report, sizeof(status->report), status->ddraw_test);
    v9x_append(status->report, sizeof(status->report), "\r\nActive mode: ");
    v9x_append(status->report, sizeof(status->report), status->active_mode);
    v9x_append(status->report, sizeof(status->report),
               "\r\nCore / engine clock: ");
    v9x_append(status->report, sizeof(status->report), status->core_clock);
    v9x_append(status->report, sizeof(status->report), "\r\nMemory clock: ");
    v9x_append(status->report, sizeof(status->report), status->memory_clock);
    v9x_append(status->report, sizeof(status->report), "\r\nClock detector: ");
    v9x_append(status->report, sizeof(status->report), status->clock_detector);
    v9x_append(status->report, sizeof(status->report), "\r\nDriver stage: ");
    v9x_append(status->report, sizeof(status->report), status->driver_stage);
    v9x_append(status->report, sizeof(status->report), "\r\nFramebuffer: ");
    v9x_append(status->report, sizeof(status->report),
               status->framebuffer_status);
    v9x_append(status->report, sizeof(status->report), "\r\nLast GDI test: ");
    v9x_append(status->report, sizeof(status->report), status->gdi_status);
    v9x_append(status->report, sizeof(status->report),
               "\r\nMode switching: ");
    v9x_append(status->report, sizeof(status->report),
               status->mode_switching);
    /* Both halves, because the sentence alone does not say what to change. A
     * pasted report should let somebody see the SYSTEM.INI value that
     * produced it without asking for the file as well. */
    v9x_append(status->report, sizeof(status->report), "\r\nDirect3D: ");
    v9x_append(status->report, sizeof(status->report), status->direct3d);
    v9x_append(status->report, sizeof(status->report),
               " (SYSTEM.INI Direct3D=");
    v9x_append_uint(status->report, sizeof(status->report),
                    (UINT)status->direct3d_request);
    v9x_append(status->report, sizeof(status->report), ")");
    v9x_append(status->report, sizeof(status->report), "\r\nVSync: ");
    v9x_append(status->report, sizeof(status->report), status->vsync);
    v9x_append(status->report, sizeof(status->report),
               " (SYSTEM.INI VSync=");
    v9x_append_uint(status->report, sizeof(status->report),
                    (UINT)status->vsync_request);
    v9x_append(status->report, sizeof(status->report), ")");
    v9x_append(status->report, sizeof(status->report),
               "\r\nDirect3D interface: ");
    v9x_append(status->report, sizeof(status->report), status->ddi);
    v9x_append(status->report, sizeof(status->report),
               " (SYSTEM.INI Direct3DDdi=");
    v9x_append_uint(status->report, sizeof(status->report),
                    (UINT)status->ddi_request);
    v9x_append(status->report, sizeof(status->report), ")");
    v9x_append(status->report, sizeof(status->report),
               "\r\n16-bit layout: ");
    v9x_append(status->report, sizeof(status->report), status->colour_layout);
    v9x_append(status->report, sizeof(status->report), " (SYSTEM.INI HighColor=");
    v9x_append_uint(status->report, sizeof(status->report),
                    (UINT)status->highcolor_request);
    v9x_append(status->report, sizeof(status->report), ")");
    /* The sentence, then both raw records, so a refusal's reason code
     * travels with a pasted report. */
    {
        char line[48];

        v9x_append(status->report, sizeof(status->report),
                   "\r\nWrite combining: ");
        v9x_append(status->report, sizeof(status->report),
                   status->write_combining);
        GetPrivateProfileStringA("Velocity9x", "MtrrWrite", "none", line,
                                 sizeof(line), V9X_DIAG_BOOT_INI);
        v9x_append(status->report, sizeof(status->report), " (MtrrWrite=");
        v9x_append(status->report, sizeof(status->report), line);
        GetPrivateProfileStringA("Velocity9x", "PatWrite", "none", line,
                                 sizeof(line), V9X_DIAG_BOOT_INI);
        v9x_append(status->report, sizeof(status->report), ", PatWrite=");
        v9x_append(status->report, sizeof(status->report), line);
        v9x_append(status->report, sizeof(status->report), ")");
    }
    v9x_append(status->report, sizeof(status->report),
        "\r\nBaseline modes: " V9X_MODES_SUMMARY
        "\r\nRuntime modes: ");
    v9x_append(status->report, sizeof(status->report), status->dynamic_modes);

    /* The rest of the runtime-table story, verbatim from the inventory and
     * the synchronizer report: scan state and counts, per-reason drop tally,
     * the panel's EDID recommendation, and the generation the registry was
     * last synchronized against - so a stale Settings page is identifiable
     * rather than mysterious. */
    {
        char line[112];

        GetPrivateProfileStringA("Velocity9xModes", "Scan", "not collected",
                                 line, sizeof(line), V9X_DIAG_MODES_INI);
        v9x_append(status->report, sizeof(status->report), "\r\nMode scan: ");
        v9x_append(status->report, sizeof(status->report), line);
        GetPrivateProfileStringA("Velocity9xModes", "Reasons", "none",
                                 line, sizeof(line), V9X_DIAG_MODES_INI);
        v9x_append(status->report, sizeof(status->report),
                   "\r\nDrop reasons: ");
        v9x_append(status->report, sizeof(status->report), line);
        GetPrivateProfileStringA("Velocity9xModes", "Recommendation", "none",
                                 line, sizeof(line), V9X_DIAG_MODES_INI);
        v9x_append(status->report, sizeof(status->report),
                   "\r\nEDID recommendation: ");
        v9x_append(status->report, sizeof(status->report), line);
        /* The display's own size and what became of it (modes16.c
         * v9x_modes16_display_text): "unpublished" is a machine left
         * below its display's size. */
        GetPrivateProfileStringA("Velocity9xModes", "Display",
                                 "not reported by this driver build",
                                 line, sizeof(line), V9X_DIAG_MODES_INI);
        v9x_append(status->report, sizeof(status->report),
                   "\r\nDisplay size: ");
        v9x_append(status->report, sizeof(status->report), line);
        GetPrivateProfileStringA("Velocity9xModes", "Generation", "0",
                                 line, sizeof(line), V9X_DIAG_MODES_INI);
        v9x_append(status->report, sizeof(status->report),
                   "\r\nInventory generation: ");
        v9x_append(status->report, sizeof(status->report), line);
        GetPrivateProfileStringA("Velocity9xSync", "Status", "never ran",
                                 line, sizeof(line), V9X_DIAG_SYNC_INI);
        v9x_append(status->report, sizeof(status->report),
                   "\r\nRegistry sync: ");
        v9x_append(status->report, sizeof(status->report), line);
        GetPrivateProfileStringA("Velocity9xSync", "Generation", "",
                                 line, sizeof(line), V9X_DIAG_SYNC_INI);
        if (line[0] != '\0') {
            v9x_append(status->report, sizeof(status->report),
                       " (generation ");
            v9x_append(status->report, sizeof(status->report), line);
            v9x_append(status->report, sizeof(status->report), ")");
        }
    }

    v9x_append(status->report, sizeof(status->report),
        "\r\nRendering: ");
    v9x_append(status->report, sizeof(status->report), status->rendering);
    v9x_append(status->report, sizeof(status->report), "\r\nDirectDraw: ");
    v9x_append(status->report, sizeof(status->report), status->directdraw);
    v9x_append(status->report, sizeof(status->report), "\r\nDirect3D: ");
    v9x_append(status->report, sizeof(status->report), status->direct3d);
    /*
     * A static statement of what the mini-VDD installs, not a query: the
     * dispatch table is registered once at Device_Init and the build gate in
     * scripts\build-minivdd-skeleton.ps1 asserts the set, so the two cannot
     * drift. This said "master VDD defaults" until 2026-08-28, by which time
     * it had been wrong since the power callbacks landed - and it was read as
     * evidence of what the mini-VDD hooked, which it never was.
     */
    v9x_append(status->report, sizeof(status->report),
               "\r\nMini-VDD callbacks: VESA, monitor power");

    /* The code of the last report V9XUPD.EXE sent, so a pasted settings
     * report points at the files behind it. */
    {
        char line[40];

        GetPrivateProfileStringA("Velocity9xReport", "LastReport", "none",
                                 line, sizeof(line), V9X_DIAG_REPORT_INI);
        v9x_append(status->report, sizeof(status->report),
                   "\r\nLast report sent: ");
        v9x_append(status->report, sizeof(status->report), line);
        GetPrivateProfileStringA("Velocity9xReport", "LastReportTime", "",
                                 line, sizeof(line), V9X_DIAG_REPORT_INI);
        if (line[0] != '\0') {
            v9x_append(status->report, sizeof(status->report), " (");
            v9x_append(status->report, sizeof(status->report), line);
            v9x_append(status->report, sizeof(status->report), ")");
        }
    }
    v9x_append(status->report, sizeof(status->report), "\r\n");
}

int v9x_settings_copy_report(void *owner_window,
                             const char *caption,
                             const char *report)
{
    HWND window = (HWND)owner_window;
    DWORD length = v9x_settings_string_length(report) + 1ul;
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, length);
    char *destination;
    DWORD index;

    if (memory == 0) {
        MessageBoxA(window, "Could not allocate the report buffer.",
                    caption, MB_OK | MB_ICONERROR);
        return 0;
    }
    destination = (char *)GlobalLock(memory);
    if (destination == 0) {
        GlobalFree(memory);
        return 0;
    }
    for (index = 0ul; index < length; ++index) {
        destination[index] = report[index];
    }
    GlobalUnlock(memory);

    if (!OpenClipboard(window)) {
        GlobalFree(memory);
        MessageBoxA(window, "Could not open the clipboard.", caption,
                    MB_OK | MB_ICONERROR);
        return 0;
    }
    EmptyClipboard();
    if (SetClipboardData(CF_TEXT, memory) == 0) {
        CloseClipboard();
        GlobalFree(memory);
        MessageBoxA(window, "Could not copy the report.", caption,
                    MB_OK | MB_ICONERROR);
        return 0;
    }
    CloseClipboard();
    MessageBoxA(window, "The diagnostic report is on the clipboard.",
                caption, MB_OK | MB_ICONINFORMATION);
    return 1;
}
