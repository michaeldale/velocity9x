/*
 * CIFSTRP: does our ATI3DCIF.DLL draw strips of quadrangles and rectangles?
 * 640x480x16, full screen, a back buffer. Four corners in Formula 1's order,
 * red, green, blue and white, as a triangle strip, a quadrangle strip, a
 * rectangle strip, and a quadrangle strip of six (two side by side). Read
 * back: each 100 x 80 block must equal the triangle strip's, without a hole.
 * Then the page is shown for two seconds. Writes C:\V9XDIAG\CIFSTRP.TXT.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef DWORD (__stdcall *F0)(void *);
typedef HRESULT (__stdcall *F1)(void *, DWORD);
typedef HRESULT (__stdcall *F2)(void *, DWORD, DWORD);
typedef HRESULT (__stdcall *F3)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F4)(void *, DWORD, DWORD, DWORD, DWORD);
#define VT(o, i) ((*(void ***)(o))[i])
typedef DWORD (__stdcall *C0)(void);
typedef DWORD (__stdcall *C1)(DWORD);
typedef DWORD (__stdcall *C2)(DWORD, DWORD);
typedef DWORD (__stdcall *C3)(DWORD, DWORD, DWORD);
typedef struct { float x, y, z, s, t, w, r, g, b, a; } V;
static HANDLE g_out;
static void put(const char *s) { DWORD w; WriteFile(g_out, s, lstrlenA(s), &w, 0); WriteFile(g_out, "\r\n", 2, &w, 0); }
static void zero(DWORD *p, int n) { while (n--) *p++ = 0; }
static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) { return DefWindowProcA(w, m, a, b); }
static HMODULE g_cif;
static FARPROC fn(const char *name) { FARPROC p = GetProcAddress(g_cif, name); if (!p) { put(name); put("RESULT MISSING"); ExitProcess(2); } return *(FARPROC *)p; }
static const float g_colour[6][3] = { { 255, 0, 0 }, { 0, 255, 0 }, { 0, 0, 255 }, { 255, 255, 255 }, { 255, 0, 0 }, { 0, 255, 0 } };
static void corners(V *v, int count, float x, float y)
{
    int i;
    for (i = 0; i < count; ++i) {
        v[i].x = x + (float)((i & 1) ? 100 : 0); v[i].y = y + (float)((i >> 1) * 80); v[i].z = 0.5f; v[i].s = v[i].t = 0; v[i].w = 1.0f;
        v[i].r = g_colour[i][0]; v[i].g = g_colour[i][1]; v[i].b = g_colour[i][2]; v[i].a = 255.0f;
    }
}
int _fltused;
void __stdcall CifStrpMain(void)
{
    HRESULT (__stdcall *create)(void *, void **, void *) = (HRESULT (__stdcall *)(void *, void **, void *))GetProcAddress(LoadLibraryA("DDRAW.DLL"), "DirectDrawCreate");
    static const int px[4] = { 50, 200, 350, 500 }; static const char *const name[4] = { "triangle strip", "quadrangle strip", "rectangle strip", "quadrangle strip of six" };
    static const DWORD prim[4] = { 1, 2, 3, 2 }, count[4] = { 4, 4, 4, 6 };
    void *dd = 0, *front = 0, *back = 0; static DWORD d[27]; WNDCLASSA c; HWND w; char l[300]; HRESULT hr; DWORD ctx, one, ptr, pitch; int i, x, y; static V v[6]; WORD *base;

    g_out = CreateFileA("C:\\V9XDIAG\\CIFSTRP.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    g_cif = LoadLibraryA("ATI3DCIF.DLL"); if (!g_cif) { put("RESULT NO DLL"); ExitProcess(2); }
    zero((DWORD *)&c, sizeof(c) / 4); c.lpfnWndProc = proc; c.hInstance = GetModuleHandleA(0); c.lpszClassName = "CIFSTRP"; RegisterClassA(&c);
    w = CreateWindowExA(8, "CIFSTRP", "CIFSTRP", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, 0, 0, c.hInstance, 0); SetForegroundWindow(w);
    hr = create(0, &dd, 0); if (!hr) hr = ((F2)VT(dd, 20))(dd, (DWORD)w, 0x11); if (!hr) hr = ((F3)VT(dd, 21))(dd, 640, 480, 16);
    zero(d, 27); d[0] = 108; d[1] = 0x21; d[5] = 1; d[26] = 0x2218; if (!hr) hr = ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&front, 0);
    one = 4; if (!hr) hr = ((F2)VT(front, 12))(front, (DWORD)&one, (DWORD)&back);
    wsprintfA(l, "mode and pages %08lX", hr); put(l); if (hr) ExitProcess(3);
    { char v[32]; GetPrivateProfileStringA("display", "Five6Five", "(none)", v, 32, "system.ini"); wsprintfA(l, "Five6Five %s", v); put(l); }
    wsprintfA(l, "Init %lu", ((C0)fn("ATI3DCIF_Init_lib"))()); put(l);
    { char v[32]; GetPrivateProfileStringA("display", "Five6Five", "(none)", v, 32, "system.ini"); wsprintfA(l, "Five6Five %s", v); put(l); }
    ctx = ((C0)fn("ATI3DCIF_ContextCreate_lib"))(); wsprintfA(l, "context %08lX", ctx); put(l);
    zero(d, 27); d[0] = 108; hr = ((F4)VT(back, 25))(back, 0, (DWORD)d, 1, 0); ptr = d[9]; pitch = d[4];
    wsprintfA(l, "lock %08lX at %08lX, pitch %lu, green mask %04lX", hr, ptr, pitch, d[23]); put(l); if (hr) ExitProcess(3);
    for (y = 0; y < 480; ++y) for (x = 0; x < 640; ++x) ((WORD *)(ptr + y * pitch))[x] = 0x1863;
    ((F1)VT(back, 32))(back, 0);
#define SET(id, val) { one = (val); ((C3)fn("ATI3DCIF_ContextSetState_lib"))(ctx, (id), (DWORD)&one); }
    SET(13, ptr); SET(14, pitch / 2); SET(4, 3);
    ((C1)fn("ATI3DCIF_RenderBegin_lib"))(ctx);
    for (i = 0; i < 4; ++i) { corners(v, (int)count[i], (float)px[i], 100.0f); SET(2, prim[i]); ((C2)fn("ATI3DCIF_RenderPrimStrip_lib"))((DWORD)v, count[i]); }
    ((C0)fn("ATI3DCIF_RenderEnd_lib"))();
    zero(d, 27); d[0] = 108; hr = ((F4)VT(back, 25))(back, 0, (DWORD)d, 1, 0); base = (WORD *)d[9]; pitch = d[4] / 2;
    for (i = 0; i < 4 && !hr; ++i) {
        int holes = 0, differ = 0, outside = 0, h = i == 3 ? 160 : 80;
        for (y = 90; y < 270; ++y) for (x = px[i] - 10; x < px[i] + 110; ++x) {
            WORD p = base[y * pitch + x]; int in = x >= px[i] && x < px[i] + 100 && y >= 100 && y < 100 + h;
            if (in && p == 0x1863) ++holes; if (!in && p != 0x1863) ++outside;
            if (in && y < 180 && p != base[y * pitch + px[0] + x - px[i]]) ++differ;
        }
        wsprintfA(l, "%-24s corners %04X %04X %04X %04X: %d holes, %d outside, %d unlike the triangle strip", name[i], base[101 * pitch + px[i] + 1], base[101 * pitch + px[i] + 98], base[178 * pitch + px[i] + 1], base[178 * pitch + px[i] + 98], holes, outside, differ); put(l);
    }
    ((F1)VT(back, 32))(back, 0); ((F2)VT(front, 11))(front, 0, 1); Sleep(2000);
    ((C1)fn("ATI3DCIF_ContextDestroy_lib"))(ctx); ((C0)fn("ATI3DCIF_Term_lib"))();
    ((F0)VT(dd, 19))(dd); put("RESULT DONE"); CloseHandle(g_out); ExitProcess(0);
}
