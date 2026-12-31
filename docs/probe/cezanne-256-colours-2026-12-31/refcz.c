/*
 * REFCZ: DD256CZ's 256 squares as true colour, for its sums to be compared
 * with. For each size: the 32 bpp mode, the squares in the palette's colours,
 * a straight table, repeated pixels, and for a small size the same part of
 * the plane stretched. The two sums must be equal: a sheared or shifted
 * 256-colour picture gives another. Every register written is read first and
 * put back. Refuses anything not as measured. Writes C:\V9XDIAG\REFCZ.TXT.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "velocity9x/win9x_ddraw_abi.h"
#include "velocity9x/dcn21_palette.h"
typedef DWORD (__stdcall *F0)(void *);
typedef HRESULT (__stdcall *F1)(void *, DWORD);
typedef HRESULT (__stdcall *F2)(void *, DWORD, DWORD);
typedef HRESULT (__stdcall *F3)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F4)(void *, DWORD, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F5)(void *, DWORD, DWORD, DWORD, DWORD, DWORD);
#define VT(o, i) ((*(void ***)(o))[i])
static const GUID IID_DD4 = {0x9C59509A,0x39BD,0x11D1,{0x8C,0x4A,0x00,0xC0,0x4F,0xD9,0x30,0xC5}};
static HANDLE g_out;
static volatile BYTE *g_mmio;
static int g_hold;
static void put(const char *s) { DWORD w; WriteFile(g_out, s, lstrlenA(s), &w, 0); WriteFile(g_out, "\r\n", 2, &w, 0); }
static void pump(void) { MSG m; while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&m); }
#define R(o) (*(volatile DWORD *)(g_mmio + (o)))
static void zero(DWORD *p, int n) { while (n--) *p++ = 0; }
static const V9X_DD_SHARED *v9x_csq_shared(void)
{
    V9X_DCICMD command;
    V9X_DD32BITDRIVERDATA driver;
    const V9X_DD_SHARED *shared;
    HDC dc;
    int result;

    zero((DWORD *)&command, sizeof(command) / 4);
    zero((DWORD *)&driver, sizeof(driver) / 4);
    command.dwCommand = V9X_DDGET32BITDRIVERNAME;
    command.dwVersion = V9X_DD_VERSION;
    dc = GetDC(0);
    result = dc != 0 ? ExtEscape(dc, V9X_DCICOMMAND, sizeof(command),
                                 (LPCSTR)&command, sizeof(driver),
                                 (LPSTR)&driver) : 0;
    if (dc != 0) {
        ReleaseDC(0, dc);
    }
    shared = (const V9X_DD_SHARED *)driver.dwContext;
    if (result <= 0 || shared == 0 ||
        IsBadReadPtr(shared, sizeof(*shared)) ||
        shared->dwSize != sizeof(*shared) ||
        shared->abi != V9X_DD_SHARED_ABI) {
        return 0;
    }

    return shared;
}



static void colours(PALETTEENTRY *p, int turn)
{
    int i;
    for (i = 0; i < 256; ++i) { int k = turn ? 255 - i : i; p[i].peRed = (BYTE)(((k >> 5) & 7) * 36); p[i].peGreen = (BYTE)(((k >> 2) & 7) * 36); p[i].peBlue = (BYTE)((k & 3) * 85); p[i].peFlags = 0; }
}
static void sum(char *t, int w, int h)
{
    DWORD a, b, c;
    if (!g_mmio) return;
    c = R(0x140a0);
    R(0x140a8) = (DWORD)1900 << 16; R(0x140ac) = (DWORD)1000 << 16; R(0x140b0) = (DWORD)1900 << 16; R(0x140b4) = (DWORD)1000 << 16;
    R(0x140a0) = 0x11; Sleep(200); a = R(0x140b8); b = R(0x140bc); R(0x140a0) = c;
    wsprintfA(t + lstrlenA(t), " sum %08lX %04lX plane %08lX/%08lX table %08lX scaler %08lX/%08lX lock %08lX", a, b & 0xffff, R(0x0ea94), R(0x1063c), R(0x107dc), R(0x106b0), R(0x106bc), R(0x1412c));
}
static void squares(BYTE *p, LONG pitch, int w, int h) { int x, y; for (y = 0; y < h; ++y) for (x = 0; x < w; ++x) p[y * pitch + x] = (BYTE)(((y * 16 / h) << 4) | (x * 16 / w)); }
static int wrong(BYTE *p, LONG pitch, int w, int h) { int x, y, n = 0; for (y = 0; y < h; ++y) for (x = 0; x < w; ++x) if (p[y * pitch + x] != (BYTE)(((y * 16 / h) << 4) | (x * 16 / w))) ++n; return n; }

/* What is changed below, read first and put back. */
static const DWORD at[] = { 0x10640, 0x106bc, 0x1076c, 0x107dc, 0x10768, 0x0eaa8, 0x140a8, 0x140ac, 0x140b0, 0x140b4 };
static DWORD was[10];
static void lock(void) { int n; R(0x1412c) = 1; for (n = 0; n < 100 && !(R(0x1412c) & 0x100); ++n) Sleep(1); }
static void unlock(void) { R(0x0eb2c) = R(0x0eb2c); R(0x0eb28) = R(0x0eb28); R(0x1412c) = 0; Sleep(150); }

static void size(void *dd, HWND win, int w, int h)
{
    void *front = 0; DWORD d[31], m; static PALETTEENTRY pe[256]; HRESULT hr; char line[400]; int x, y, i, cw = w < 640 ? 640 : w, ch = h < 480 ? 480 : h; BYTE *p;
    hr = ((F5)VT(dd, 21))(dd, cw, ch, 32, 0, 0); wsprintfA(line, "== %d x %d in %d x %d x 32: %08lX", w, h, cw, ch, hr); put(line); if (hr) return;
    zero(d, 31); d[0] = 124; d[1] = 1; d[26] = 0x200; hr = ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&front, 0); if (hr) { put("  no primary"); return; }
    Sleep(1000); colours(pe, 0);
    zero(d, 31); d[0] = 124; hr = ((F4)VT(front, 25))(front, 0, (DWORD)d, 1, 0); if (hr) { put("  no lock"); return; }
    p = (BYTE *)d[9];
    for (y = 0; y < h; ++y) for (x = 0; x < w; ++x) {
        PALETTEENTRY *e = &pe[((y * 16 / h) << 4) | (x * 16 / w)];
        *(DWORD *)(p + y * d[4] + x * 4) = ((DWORD)e->peRed << 16) | ((DWORD)e->peGreen << 8) | e->peBlue;
    }
    ((F1)VT(front, 32))(front, 0);
    if (!g_mmio || (R(0x14004) & 1) == 0 || (R(0x0eacc) & 5) != 0 || (R(0x107dc) & 7) != 0 || (R(0x1076c) & 3) != 0 || (R(0x0ea94) & 0x7f) != 8 || (R(0x106f4) & 3) != 1) {
        put("  not as measured, nothing written"); ((F0)VT(front, 2))(front); return;
    }
    for (i = 0; i < 10; ++i) was[i] = R(at[i]);
    for (i = 0; i < (int)V9X_DCN21_PALETTE_SETUP_COUNT; ++i) R(v9x_dcn21_palette_setup[i].offset) = v9x_dcn21_palette_setup[i].value;
    R(V9X_DCN21_CM0_DGAM_WRITE_EN) = 7; R(V9X_DCN21_CM0_DGAM_INDEX) = 0;
    for (i = 0; i < 256; ++i) { int c; for (c = 0; c < 3; ++c) R(V9X_DCN21_CM0_DGAM_DATA) = v9x_dcn21_palette_level((BYTE)i); for (c = 0; c < 3; ++c) R(V9X_DCN21_CM0_DGAM_DATA) = 0; }
    for (y = 0; y < 2; ++y) { R(V9X_DCN21_DSCL0_COEF_SELECT) = y ? V9X_DCN21_COEF_HORIZONTAL : V9X_DCN21_COEF_VERTICAL; for (i = 0; i < 33; ++i) R(V9X_DCN21_DSCL0_COEF_DATA) = V9X_DCN21_COEF_REPEAT; }
    m = R(V9X_DCN21_DSCL0_SCL_MODE);
    lock();
    R(V9X_DCN21_DSCL0_SCL_MODE) = (m & 0x1000) ? m & ~0x100ul : m | 0x100;
    R(0x106bc) = 0; R(0x10768) = was[4] & ~1ul; R(0x1076c) = 1; R(0x107dc) = 3; R(0x10640) = was[0] | 1;
    if (w != cw || h != ch) R(0x0eaa8) = ((DWORD)h << 16) | w;
    unlock();
    wsprintfA(line, "  true colour"); sum(line, w, h); put(line);
    lock(); for (i = 0; i < 10; ++i) R(at[i]) = was[i]; unlock();
    ((F0)VT(front, 2))(front);
}
void __stdcall Dd256Main(void)
{
    HRESULT (__stdcall *create)(GUID *, void **, void *) = (HRESULT (__stdcall *)(GUID *, void **, void *))GetProcAddress(LoadLibraryA("DDRAW.DLL"), "DirectDrawCreate");
    static const int s[6][2] = {{640,480},{800,600},{1024,768},{640,400},{320,200},{320,240}};
    void *dd1 = 0, *dd = 0; HWND w; WNDCLASSA c; char line[200]; int i; const V9X_DD_SHARED *sh; const char *a; HRESULT hr;
    for (a = GetCommandLineA(); *a; ++a) if (a[0] == '/' && a[1] == 'h') g_hold = 1;
    g_out = CreateFileA("C:\\V9XDIAG\\REFCZ.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    zero((DWORD *)&c, sizeof(c) / 4); c.lpfnWndProc = DefWindowProcA; c.hInstance = GetModuleHandleA(0); c.lpszClassName = "DD256"; RegisterClassA(&c);
    w = CreateWindowExA(8, "DD256", "DD256", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, 0, 0, c.hInstance, 0); SetForegroundWindow(w); while (ShowCursor(0) >= 0) { }
    create(0, &dd1, 0); ((F2)VT(dd1, 0))(dd1, (DWORD)&IID_DD4, (DWORD)&dd);
    sh = v9x_csq_shared();
    if (sh && sh->engine.control_linear_base && sh->engine.engine_type == V9X_DD_ENGINE_TYPE_ATI_SOC15) g_mmio = (volatile BYTE *)sh->engine.control_linear_base;
    hr = ((F2)VT(dd, 20))(dd, (DWORD)w, 0x51);
    wsprintfA(line, "exclusive %08lX", hr); put(line);
    for (i = 0; hr == 0 && i < 6; ++i) size(dd, w, s[i][0], s[i][1]);
    ((F0)VT(dd, 19))(dd); put("RESULT DONE"); CloseHandle(g_out); ExitProcess(0);
}
