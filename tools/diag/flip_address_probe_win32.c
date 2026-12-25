/*
 * V9XFLPA: does the display controller keep a flip's whole address?
 *
 * For each size below: a two-buffer flip chain, then three flips. After each
 * one the shown buffer's address, from Lock, is set beside the address the
 * controller holds, read by V9XCKMM.EXE (Mullins, read only) while the frame
 * is held. A controller that drops low address bits differs at the sizes
 * whose second buffer does not start on the boundary it keeps
 * (docs\decisions\2026-11-21-rv515-flip-address-alignment.md is the X1300's).
 *
 * Run from the folder that has V9XCKMM.EXE and CKMM.VXD. Writes
 * C:\V9XDIAG\V9XFLPA.INI, a section per size. Shown<n> and Held<n> are both
 * offsets from the start of video memory; Result=COMPLETE means every size
 * was tried, not that they match.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "velocity9x/diagpaths.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_FLPA_PATH       V9X_DIAG_PATH("V9XFLPA.INI")
#define V9X_FLPA_READER_INI V9X_DIAG_PATH("V9XCKMM.INI")
#define V9X_FLPA_READER     "V9XCKMM.EXE"
#define V9X_FLPA_READER_MS  20000ul
/* Long enough for a queued flip to be taken at a blank, at any refresh. */
#define V9X_FLPA_SETTLE_MS  200ul
#define V9X_FLPA_FLIPS      3u

/* DDSURFACEDESC, version 1, as dwords. */
#define V9X_DESC_DWORDS     27u
#define V9X_DESC_FLAGS      1u
#define V9X_DESC_PITCH      4u
#define V9X_DESC_BACKS      5u
#define V9X_DESC_SURFACE    9u
#define V9X_DESC_CAPS       26u
#define V9X_DDSD_CAPS_BACKS 0x00000021ul
#define V9X_CAPS_CHAIN      0x00000218ul /* PRIMARYSURFACE, FLIP, COMPLEX */
#define V9X_CAPS_BACK       0x00000004ul
#define V9X_COOP_EXCLUSIVE  0x00000011ul
#define V9X_COOP_NORMAL     0x00000008ul
#define V9X_WAIT            0x00000001ul

/* Method slots, IDirectDraw and IDirectDrawSurface version 1. */
#define V9X_SLOT_RELEASE    2u
#define V9X_DD_CREATE       6u
#define V9X_DD_RESTORE      19u
#define V9X_DD_COOP         20u
#define V9X_DD_SETMODE      21u
#define V9X_DDS_FLIP        11u
#define V9X_DDS_ATTACHED    12u
#define V9X_DDS_LOCK        25u
#define V9X_DDS_UNLOCK      32u

#define V9X_METHOD(object, slot) ((*(void ***)(object))[slot])

typedef HRESULT (WINAPI *V9X_FN_CREATE)(void *, void **, void *);
typedef HRESULT (WINAPI *V9X_FN_1)(void *);
typedef HRESULT (WINAPI *V9X_FN_COOP)(void *, HWND, DWORD);
typedef HRESULT (WINAPI *V9X_FN_MODE)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (WINAPI *V9X_FN_SURFACE)(void *, DWORD *, void **, void *);
typedef HRESULT (WINAPI *V9X_FN_ATTACHED)(void *, DWORD *, void **);
typedef HRESULT (WINAPI *V9X_FN_FLIP)(void *, void *, DWORD);
typedef HRESULT (WINAPI *V9X_FN_LOCK)(void *, RECT *, DWORD *, DWORD,
                                      HANDLE);
typedef HRESULT (WINAPI *V9X_FN_UNLOCK)(void *, void *);

typedef struct v9x_flpa_size {
    DWORD width;
    DWORD height;
    DWORD bits;
} V9X_FLPA_SIZE;

static const V9X_FLPA_SIZE v9x_flpa_sizes[] = {
    { 800ul, 600ul, 32ul },
    { 640ul, 480ul, 32ul },
    { 1024ul, 768ul, 32ul },
    { 800ul, 600ul, 16ul }
};

static char v9x_flpa_section[24];

static void v9x_flpa_text(const char *key, const char *value)
{
    (void)WritePrivateProfileStringA(v9x_flpa_section, key, value,
                                     V9X_FLPA_PATH);
}

static void v9x_flpa_hex(const char *key, DWORD value)
{
    char text[12];

    wsprintfA(text, "%08lX", value);
    v9x_flpa_text(key, text);
}

static void v9x_flpa_flush(void)
{
    (void)WritePrivateProfileStringA(0, 0, 0, V9X_FLPA_PATH);
}

/* A numbered key: "Shown" and 1 make "Shown1". */
static void v9x_flpa_key(char *key, const char *name, unsigned int index)
{
    wsprintfA(key, "%s%u", name, index);
}

/* Locks for the address and pitch, painting the surface one byte value so
 * the two buffers can be told apart on a monitor. */
static HRESULT v9x_flpa_address(void *surface, DWORD height, int paint,
                                DWORD *address, DWORD *pitch)
{
    DWORD desc[V9X_DESC_DWORDS];
    HRESULT result;
    DWORD index;
    DWORD count;
    DWORD *pixels;

    for (index = 0ul; index < V9X_DESC_DWORDS; ++index) {
        desc[index] = 0ul;
    }
    desc[0] = sizeof(desc);
    result = ((V9X_FN_LOCK)V9X_METHOD(surface, V9X_DDS_LOCK))(
        surface, 0, desc, V9X_WAIT, 0);
    if (result != 0) {
        return result;
    }
    *address = desc[V9X_DESC_SURFACE];
    *pitch = desc[V9X_DESC_PITCH];
    if (paint >= 0) {
        pixels = (DWORD *)desc[V9X_DESC_SURFACE];
        count = desc[V9X_DESC_PITCH] / 4ul * height;
        for (index = 0ul; index < count; ++index) {
            pixels[index] = (DWORD)paint * 0x01010101ul;
        }
    }
    return ((V9X_FN_UNLOCK)V9X_METHOD(surface, V9X_DDS_UNLOCK))(surface, 0);
}

/* Runs the register reader and copies what it says of controller D1. */
static void v9x_flpa_read(unsigned int flip)
{
    STARTUPINFOA startup;
    PROCESS_INFORMATION process;
    char command[] = V9X_FLPA_READER;
    char key[16];
    char value[40];
    DWORD index;
    DWORD waited;

    for (index = 0ul; index < sizeof(startup); ++index) {
        ((char *)&startup)[index] = 0;
    }
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    v9x_flpa_key(key, "Reader", flip);
    if (!CreateProcessA(0, command, 0, 0, FALSE, 0, 0, 0, &startup,
                        &process)) {
        v9x_flpa_text(key, "NOT-STARTED");
        return;
    }
    waited = WaitForSingleObject(process.hProcess, V9X_FLPA_READER_MS);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    if (waited != WAIT_OBJECT_0) {
        v9x_flpa_text(key, "TIMEOUT");
        return;
    }

    (void)WritePrivateProfileStringA(0, 0, 0, V9X_FLPA_READER_INI);
    (void)GetPrivateProfileStringA("Report", "Result", "none", value,
                                   sizeof(value), V9X_FLPA_READER_INI);
    v9x_flpa_text(key, value);
    (void)GetPrivateProfileStringA("D1", "LfbOffset", "none", value,
                                   sizeof(value), V9X_FLPA_READER_INI);
    v9x_flpa_key(key, "Held", flip);
    v9x_flpa_text(key, value);
    (void)GetPrivateProfileStringA("D1", "UpdatePending", "none", value,
                                   sizeof(value), V9X_FLPA_READER_INI);
    v9x_flpa_key(key, "Pending", flip);
    v9x_flpa_text(key, value);
    (void)GetPrivateProfileStringA("D1", "PitchPixels", "none", value,
                                   sizeof(value), V9X_FLPA_READER_INI);
    v9x_flpa_key(key, "HeldPitch", flip);
    v9x_flpa_text(key, value);
}

static void v9x_flpa_size(void *ddraw, const V9X_FLPA_SIZE *size)
{
    DWORD desc[V9X_DESC_DWORDS];
    DWORD caps = V9X_CAPS_BACK;
    DWORD first = 0ul;
    DWORD address = 0ul;
    DWORD pitch = 0ul;
    DWORD index;
    void *primary = 0;
    void *back = 0;
    HRESULT result;
    unsigned int flip;
    char key[16];

    wsprintfA(v9x_flpa_section, "%lux%lux%lu", size->width, size->height,
              size->bits);
    result = ((V9X_FN_MODE)V9X_METHOD(ddraw, V9X_DD_SETMODE))(
        ddraw, size->width, size->height, size->bits);
    v9x_flpa_hex("SetModeHr", (DWORD)result);
    if (result != 0) {
        return;
    }

    for (index = 0ul; index < V9X_DESC_DWORDS; ++index) {
        desc[index] = 0ul;
    }
    desc[0] = sizeof(desc);
    desc[V9X_DESC_FLAGS] = V9X_DDSD_CAPS_BACKS;
    desc[V9X_DESC_BACKS] = 1ul;
    desc[V9X_DESC_CAPS] = V9X_CAPS_CHAIN;
    result = ((V9X_FN_SURFACE)V9X_METHOD(ddraw, V9X_DD_CREATE))(
        ddraw, desc, &primary, 0);
    v9x_flpa_hex("CreateHr", (DWORD)result);
    if (result != 0 || primary == 0) {
        return;
    }
    result = ((V9X_FN_ATTACHED)V9X_METHOD(primary, V9X_DDS_ATTACHED))(
        primary, &caps, &back);
    if (result == 0) {
        result = v9x_flpa_address(primary, size->height, 0x40, &first,
                                  &pitch);
    }
    if (result == 0) {
        result = v9x_flpa_address(back, size->height, 0xa0, &address,
                                  &pitch);
    }
    v9x_flpa_hex("BuffersHr", (DWORD)result);
    if (result == 0) {
        v9x_flpa_hex("Pitch", pitch);
        v9x_flpa_hex("SecondBuffer", address - first);
        v9x_flpa_flush();
        for (flip = 1u; flip <= V9X_FLPA_FLIPS; ++flip) {
            result = ((V9X_FN_FLIP)V9X_METHOD(primary, V9X_DDS_FLIP))(
                primary, 0, V9X_WAIT);
            v9x_flpa_key(key, "FlipHr", flip);
            v9x_flpa_hex(key, (DWORD)result);
            Sleep(V9X_FLPA_SETTLE_MS);
            /* A flip moves the memory between the interfaces, so the
             * primary's address is now the shown buffer's. */
            if (v9x_flpa_address(primary, size->height, -1, &address,
                                 &pitch) == 0) {
                v9x_flpa_key(key, "Shown", flip);
                v9x_flpa_hex(key, address - first);
            }
            v9x_flpa_read(flip);
            v9x_flpa_flush();
        }
    }
    if (back != 0) {
        (void)((V9X_FN_1)V9X_METHOD(back, V9X_SLOT_RELEASE))(back);
    }
    (void)((V9X_FN_1)V9X_METHOD(primary, V9X_SLOT_RELEASE))(primary);
}

void WINAPI V9xFlipAddressEntry(void)
{
    WNDCLASSA window_class;
    HMODULE module;
    V9X_FN_CREATE create = 0;
    HWND window;
    void *ddraw = 0;
    HRESULT result = (HRESULT)-1;
    DWORD index;

    lstrcpyA(v9x_flpa_section, "Report");
    (void)DeleteFileA(V9X_FLPA_PATH);
    v9x_flpa_text("Build", V9X_BUILD_ID);

    for (index = 0ul; index < sizeof(window_class); ++index) {
        ((char *)&window_class)[index] = 0;
    }
    window_class.lpfnWndProc = DefWindowProcA;
    window_class.hInstance = GetModuleHandleA(0);
    window_class.lpszClassName = "V9xFlipAddress";
    (void)RegisterClassA(&window_class);
    window = CreateWindowExA(0ul, "V9xFlipAddress", "V9XFLPA", WS_POPUP,
                             0, 0, 64, 64, 0, 0, window_class.hInstance, 0);
    if (window != 0) {
        (void)ShowWindow(window, SW_SHOWNORMAL);
        (void)SetForegroundWindow(window);
    }

    module = LoadLibraryA("DDRAW.DLL");
    if (module != 0) {
        create = (V9X_FN_CREATE)GetProcAddress(module, "DirectDrawCreate");
    }
    if (create != 0) {
        result = create(0, &ddraw, 0);
    }
    if (result == 0 && ddraw != 0) {
        result = ((V9X_FN_COOP)V9X_METHOD(ddraw, V9X_DD_COOP))(
            ddraw, window, V9X_COOP_EXCLUSIVE);
    }
    v9x_flpa_hex("DirectDrawHr", (DWORD)result);
    if (result != 0 || ddraw == 0) {
        v9x_flpa_text("Result", "FAILED");
        v9x_flpa_flush();
        ExitProcess(1u);
    }

    for (index = 0ul;
         index < sizeof(v9x_flpa_sizes) / sizeof(v9x_flpa_sizes[0]);
         ++index) {
        v9x_flpa_size(ddraw, &v9x_flpa_sizes[index]);
    }

    (void)((V9X_FN_1)V9X_METHOD(ddraw, V9X_DD_RESTORE))(ddraw);
    (void)((V9X_FN_COOP)V9X_METHOD(ddraw, V9X_DD_COOP))(ddraw, window,
                                                       V9X_COOP_NORMAL);
    (void)((V9X_FN_1)V9X_METHOD(ddraw, V9X_SLOT_RELEASE))(ddraw);
    lstrcpyA(v9x_flpa_section, "Report");
    v9x_flpa_text("Result", "COMPLETE");
    v9x_flpa_flush();
    ExitProcess(0u);
}
