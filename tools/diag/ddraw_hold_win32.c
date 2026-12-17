/*
 * V9XDDHLD: holds a DirectDraw object open, as Explorer does under an HTML
 * desktop, while a second program's Direct3D is tested over it.
 *
 * The runtime makes one driver object for the machine, and the driver fixes
 * its DDI level by the program it is made for. This program loads no
 * Direct3D DLL, so the object gets what a DirectDraw-only program gets.
 * Sets no cooperative level and no mode.
 *
 * V9XDDHLD [seconds], 90 by default. It writes C:\V9XDIAG\V9XDDHLD.INI:
 * Result=HOLDING with the object open, DONE after it is released.
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "velocity9x/types.h"

#define V9X_HOLD_PATH    "C:\\V9XDIAG\\V9XDDHLD.INI"
#define V9X_HOLD_SECONDS 90ul
#define V9X_HOLD_MAX     3600ul

typedef HRESULT (WINAPI *V9X_HOLD_CREATE)(void *guid, void **object,
                                          void *outer);
typedef ULONG (WINAPI *V9X_HOLD_RELEASE)(void *object);

static void v9x_hold_text(const char *key, const char *value)
{
    (void)WritePrivateProfileStringA("Hold", key, value, V9X_HOLD_PATH);
}

/* The last number on the command line, or the default. */
static DWORD v9x_hold_seconds(void)
{
    const char *at = GetCommandLineA();
    DWORD value = 0ul;
    int quoted = 0;

    while (*at != '\0' && (quoted || *at != ' ')) {
        if (*at == '"') {
            quoted = !quoted;
        }
        ++at;
    }
    for (; *at != '\0'; ++at) {
        if (*at >= '0' && *at <= '9' && value <= V9X_HOLD_MAX) {
            value = value * 10ul + (DWORD)(*at - '0');
        }
    }
    if (value == 0ul || value > V9X_HOLD_MAX) {
        return V9X_HOLD_SECONDS;
    }
    return value;
}

void WINAPI V9xDdrawHoldEntry(void)
{
    char text[12];
    HMODULE ddraw;
    V9X_HOLD_CREATE create = 0;
    void *object = 0;
    HRESULT result = (HRESULT)-1;

    (void)DeleteFileA(V9X_HOLD_PATH);
    v9x_hold_text("Build", V9X_BUILD_ID);
    ddraw = LoadLibraryA("DDRAW.DLL");
    if (ddraw != 0) {
        create = (V9X_HOLD_CREATE)GetProcAddress(ddraw, "DirectDrawCreate");
    }
    if (create != 0) {
        result = create(0, &object, 0);
    }
    wsprintfA(text, "%08lX", (DWORD)result);
    v9x_hold_text("CreateHr", text);
    if (result != 0 || object == 0) {
        v9x_hold_text("Result", "FAILED");
        ExitProcess(1u);
    }

    v9x_hold_text("Result", "HOLDING");
    Sleep(v9x_hold_seconds() * 1000ul);

    (void)((V9X_HOLD_RELEASE)(*(void ***)object)[2])(object);
    v9x_hold_text("Result", "DONE");
    ExitProcess(0u);
}
