/*
 * V9XGDIT.EXE: times the GDI calls a desktop makes, on the screen, at the
 * current depth or at each depth it is asked for - to find which ones the
 * display driver leaves to the CPU and what they cost (the FX 5200's
 * 32 bpp desktop, docs\decisions\2026-12-06-nv34-gdi-32bpp.md).
 *
 * Usage: V9XGDIT [bpp ...]   e.g. V9XGDIT 32 16
 * With no depth it times the current one. A depth is set with
 * ChangeDisplaySettings for this run only (no registry write) and the
 * registry mode is put back at the end.
 *
 * Each call kind repeats for at least V9X_GDIT_MS of GetTickCount on a
 * topmost popup window, then GetPixel waits for the engine. Results go to
 * C:\V9XDIAG\V9XGDIT.INI, a section per depth: microseconds per call and
 * calls made, per kind.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "velocity9x/diagpaths.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_GDIT_INI        V9X_DIAG_PATH("V9XGDIT.INI")
#define V9X_GDIT_MS         600ul
#define V9X_GDIT_WIDTH      640
#define V9X_GDIT_HEIGHT     480
#define V9X_GDIT_SQUARE     256
/* A window-drag frame as USER draws it: four PATINVERT strips of the
 * halftone brush around a 400x300 window, SM_CXFRAME-ish thick. */
#define V9X_GDIT_FRAME_W    400
#define V9X_GDIT_FRAME_H    300
#define V9X_GDIT_FRAME_T    4
#define V9X_GDIT_TEXT       "The quick brown fox jumps over the lazy dog 0123"
#define V9X_GDIT_LINES      32
#define V9X_GDIT_MAX_DEPTHS 4

#define V9X_GDIT_KINDS      13

static const char *const v9x_gdit_names[V9X_GDIT_KINDS] = {
    "FillSolid256",
    "CopyScreen256",
    "DragFrameHalftone",
    "DstInvert256",
    "PatInvertSolid256",
    "TextOpaque",
    "TextTransparent",
    "UploadDdb256",
    "SetDIBits32bpp256",
    "DrawIcon32",
    "ReadScreen256",
    "Lines32x256",
    "FillHalftone256"
};

static HWND v9x_gdit_window;
static HDC v9x_gdit_dc;
static HDC v9x_gdit_memory_dc;
static HBITMAP v9x_gdit_ddb;
static HBITMAP v9x_gdit_old_bitmap;
static HBRUSH v9x_gdit_solid;
static HBRUSH v9x_gdit_halftone;
static HICON v9x_gdit_icon;
static DWORD v9x_gdit_dib[V9X_GDIT_SQUARE * V9X_GDIT_SQUARE];
static BITMAPINFOHEADER v9x_gdit_dib_header;

/* ZeroMemory is memset, and the tool links no C runtime. */
static void v9x_gdit_zero(void *target, DWORD bytes)
{
    BYTE *byte = (BYTE *)target;

    while (bytes != 0ul) {
        *byte++ = 0u;
        --bytes;
    }
}

static void v9x_gdit_pump(void)
{
    MSG message;

    while (PeekMessageA(&message, 0, 0, 0, PM_REMOVE)) {
        TranslateMessage(&message);
        DispatchMessageA(&message);
    }
}

static void v9x_gdit_frame(HDC dc, int x, int y)
{
    int w = V9X_GDIT_FRAME_W;
    int h = V9X_GDIT_FRAME_H;
    int t = V9X_GDIT_FRAME_T;

    PatBlt(dc, x, y, w, t, PATINVERT);
    PatBlt(dc, x, y + h - t, w, t, PATINVERT);
    PatBlt(dc, x, y + t, t, h - 2 * t, PATINVERT);
    PatBlt(dc, x + w - t, y + t, t, h - 2 * t, PATINVERT);
}

/* One call of a kind. */
static void v9x_gdit_once(DWORD kind, DWORD i)
{
    HDC dc = v9x_gdit_dc;
    int n;

    switch (kind) {
    case 0ul:
        SelectObject(dc, v9x_gdit_solid);
        PatBlt(dc, 0, 0, V9X_GDIT_SQUARE, V9X_GDIT_SQUARE, PATCOPY);
        break;
    case 1ul:
        BitBlt(dc, 0, (int)(i & 7ul), V9X_GDIT_SQUARE, V9X_GDIT_SQUARE, dc,
               0, 8, SRCCOPY);
        break;
    case 2ul:
        SelectObject(dc, v9x_gdit_halftone);
        v9x_gdit_frame(dc, 20 + (int)(i & 15ul), 20);
        break;
    case 3ul:
        PatBlt(dc, 0, 0, V9X_GDIT_SQUARE, V9X_GDIT_SQUARE, DSTINVERT);
        break;
    case 4ul:
        SelectObject(dc, v9x_gdit_solid);
        PatBlt(dc, 0, 0, V9X_GDIT_SQUARE, V9X_GDIT_SQUARE, PATINVERT);
        break;
    case 5ul:
        SetBkMode(dc, OPAQUE);
        TextOutA(dc, 0, (int)(i & 255ul), V9X_GDIT_TEXT,
                 (int)(sizeof(V9X_GDIT_TEXT) - 1));
        break;
    case 6ul:
        SetBkMode(dc, TRANSPARENT);
        TextOutA(dc, 0, (int)(i & 255ul), V9X_GDIT_TEXT,
                 (int)(sizeof(V9X_GDIT_TEXT) - 1));
        break;
    case 7ul:
        BitBlt(dc, 0, 0, V9X_GDIT_SQUARE, V9X_GDIT_SQUARE,
               v9x_gdit_memory_dc, 0, 0, SRCCOPY);
        break;
    case 8ul:
        SetDIBitsToDevice(dc, 0, 0, V9X_GDIT_SQUARE, V9X_GDIT_SQUARE, 0, 0,
                          0, V9X_GDIT_SQUARE, v9x_gdit_dib,
                          (BITMAPINFO *)&v9x_gdit_dib_header,
                          DIB_RGB_COLORS);
        break;
    case 9ul:
        DrawIcon(dc, (int)(i & 255ul), 300, v9x_gdit_icon);
        break;
    case 10ul:
        BitBlt(v9x_gdit_memory_dc, 0, 0, V9X_GDIT_SQUARE, V9X_GDIT_SQUARE,
               dc, 0, 0, SRCCOPY);
        break;
    case 11ul:
        for (n = 0; n < V9X_GDIT_LINES; ++n) {
            MoveToEx(dc, n * 8, 0, 0);
            LineTo(dc, n * 8 + 128, V9X_GDIT_SQUARE);
        }
        break;
    default:
        SelectObject(dc, v9x_gdit_halftone);
        PatBlt(dc, 0, 0, V9X_GDIT_SQUARE, V9X_GDIT_SQUARE, PATCOPY);
        break;
    }
}

static void v9x_gdit_ini(const char *section, const char *key, DWORD value)
{
    char text[16];

    wsprintfA(text, "%lu", value);
    WritePrivateProfileStringA(section, key, text, V9X_GDIT_INI);
}

static int v9x_gdit_setup(void)
{
    static const WORD halftone_rows[8] = {
        0x5555u, 0xaaaau, 0x5555u, 0xaaaau, 0x5555u, 0xaaaau, 0x5555u,
        0xaaaau
    };
    HBITMAP pattern;
    WNDCLASSA window_class;
    DWORD index;

    v9x_gdit_zero(&window_class, sizeof(window_class));
    window_class.lpfnWndProc = DefWindowProcA;
    window_class.hInstance = GetModuleHandleA(0);
    window_class.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    window_class.lpszClassName = "V9XGDIT";
    RegisterClassA(&window_class);
    v9x_gdit_window = CreateWindowExA(WS_EX_TOPMOST, "V9XGDIT", "V9XGDIT",
                                      WS_POPUP | WS_VISIBLE, 0, 0,
                                      V9X_GDIT_WIDTH, V9X_GDIT_HEIGHT, 0, 0,
                                      window_class.hInstance, 0);
    if (v9x_gdit_window == 0) {
        return 0;
    }
    v9x_gdit_pump();
    v9x_gdit_dc = GetDC(v9x_gdit_window);
    v9x_gdit_memory_dc = CreateCompatibleDC(v9x_gdit_dc);
    v9x_gdit_ddb = CreateCompatibleBitmap(v9x_gdit_dc, V9X_GDIT_SQUARE,
                                          V9X_GDIT_SQUARE);
    v9x_gdit_old_bitmap = (HBITMAP)SelectObject(v9x_gdit_memory_dc,
                                                v9x_gdit_ddb);
    v9x_gdit_solid = CreateSolidBrush(RGB(40, 90, 160));
    pattern = CreateBitmap(8, 8, 1, 1, halftone_rows);
    v9x_gdit_halftone = CreatePatternBrush(pattern);
    DeleteObject(pattern);
    v9x_gdit_icon = LoadIconA(0, IDI_APPLICATION);
    SelectObject(v9x_gdit_memory_dc, v9x_gdit_solid);
    PatBlt(v9x_gdit_memory_dc, 0, 0, V9X_GDIT_SQUARE, V9X_GDIT_SQUARE,
           PATCOPY);
    for (index = 0ul; index < V9X_GDIT_SQUARE * V9X_GDIT_SQUARE; ++index) {
        v9x_gdit_dib[index] = (index * 2654435761ul) >> 8;
    }
    v9x_gdit_zero(&v9x_gdit_dib_header, sizeof(v9x_gdit_dib_header));
    v9x_gdit_dib_header.biSize = sizeof(v9x_gdit_dib_header);
    v9x_gdit_dib_header.biWidth = V9X_GDIT_SQUARE;
    v9x_gdit_dib_header.biHeight = V9X_GDIT_SQUARE;
    v9x_gdit_dib_header.biPlanes = 1;
    v9x_gdit_dib_header.biBitCount = 32;
    v9x_gdit_dib_header.biCompression = BI_RGB;
    SetTextColor(v9x_gdit_dc, RGB(255, 255, 255));
    SetBkColor(v9x_gdit_dc, RGB(0, 0, 128));
    return 1;
}

static void v9x_gdit_teardown(void)
{
    SelectObject(v9x_gdit_dc, GetStockObject(BLACK_BRUSH));
    SelectObject(v9x_gdit_memory_dc, v9x_gdit_old_bitmap);
    DeleteObject(v9x_gdit_ddb);
    DeleteDC(v9x_gdit_memory_dc);
    DeleteObject(v9x_gdit_solid);
    DeleteObject(v9x_gdit_halftone);
    ReleaseDC(v9x_gdit_window, v9x_gdit_dc);
    DestroyWindow(v9x_gdit_window);
    v9x_gdit_pump();
}

static void v9x_gdit_run(const char *section)
{
    DWORD kind;
    DWORD calls;
    DWORD start;
    DWORD elapsed;
    char key[48];

    v9x_gdit_ini(section, "ScreenBpp",
                 (DWORD)GetDeviceCaps(v9x_gdit_dc, BITSPIXEL));
    v9x_gdit_ini(section, "ScreenWidth",
                 (DWORD)GetDeviceCaps(v9x_gdit_dc, HORZRES));
    for (kind = 0ul; kind < V9X_GDIT_KINDS; ++kind) {
        v9x_gdit_pump();
        /* One untimed call first, so a brush realization or a font
         * cache fill is not in the figure. */
        v9x_gdit_once(kind, 0ul);
        (void)GetPixel(v9x_gdit_dc, 1, 1);
        calls = 0ul;
        start = GetTickCount();
        do {
            v9x_gdit_once(kind, calls);
            ++calls;
            elapsed = GetTickCount() - start;
        } while (elapsed < V9X_GDIT_MS);
        (void)GetPixel(v9x_gdit_dc, 1, 1);
        elapsed = GetTickCount() - start;
        wsprintfA(key, "%sUs", v9x_gdit_names[kind]);
        v9x_gdit_ini(section, key, (elapsed * 1000ul) / calls);
        wsprintfA(key, "%sCalls", v9x_gdit_names[kind]);
        v9x_gdit_ini(section, key, calls);
    }
}

static DWORD v9x_gdit_number(const char **text)
{
    DWORD value = 0ul;

    while (**text == ' ') {
        ++*text;
    }
    while (**text >= '0' && **text <= '9') {
        value = value * 10ul + (DWORD)(**text - '0');
        ++*text;
    }
    return value;
}

void __stdcall V9xGdiTimeEntry(void)
{
    const char *command;
    DWORD depths[V9X_GDIT_MAX_DEPTHS];
    DWORD depth_count = 0ul;
    DWORD index;
    DWORD value;
    DEVMODEA mode;
    LONG change;
    char section[32];

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_GDIT_INI);
    WritePrivateProfileStringA("Report", "Tool", "V9XGDIT", V9X_GDIT_INI);
    WritePrivateProfileStringA("Report", "Build", V9X_BUILD_ID,
                               V9X_GDIT_INI);

    /* Skip the program name, quoted or not. */
    command = GetCommandLineA();
    if (*command == '"') {
        ++command;
        while (*command != '\0' && *command != '"') {
            ++command;
        }
        if (*command == '"') {
            ++command;
        }
    } else {
        while (*command != '\0' && *command != ' ') {
            ++command;
        }
    }
    for (;;) {
        value = v9x_gdit_number(&command);
        if (value == 0ul || depth_count == V9X_GDIT_MAX_DEPTHS) {
            break;
        }
        depths[depth_count++] = value;
    }

    if (depth_count == 0ul) {
        if (!v9x_gdit_setup()) {
            WritePrivateProfileStringA("Report", "Result", "NO-WINDOW",
                                       V9X_GDIT_INI);
            ExitProcess(1ul);
        }
        v9x_gdit_run("Current");
        v9x_gdit_teardown();
    }
    for (index = 0ul; index < depth_count; ++index) {
        wsprintfA(section, "Bpp%lu", depths[index]);
        v9x_gdit_zero(&mode, sizeof(mode));
        mode.dmSize = sizeof(mode);
        mode.dmBitsPerPel = depths[index];
        mode.dmFields = DM_BITSPERPEL;
        change = ChangeDisplaySettingsA(&mode, 0);
        v9x_gdit_ini(section, "ChangeResult", (DWORD)change);
        if (change != DISP_CHANGE_SUCCESSFUL) {
            continue;
        }
        Sleep(1500ul);
        if (!v9x_gdit_setup()) {
            v9x_gdit_ini(section, "NoWindow", 1ul);
            continue;
        }
        v9x_gdit_run(section);
        v9x_gdit_teardown();
    }
    if (depth_count != 0ul) {
        v9x_gdit_ini("Report", "Restore",
                     (DWORD)ChangeDisplaySettingsA(0, 0));
    }
    WritePrivateProfileStringA("Report", "Result", "DONE", V9X_GDIT_INI);
    InvalidateRect(0, 0, TRUE);
    ExitProcess(0ul);
}
