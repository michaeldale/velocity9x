/*
 * FLIPKEY: a full-screen flip chain at 800x600x16. Each frame puts
 * twenty keyed 100x100 sprites on it straight after the last
 * flip, and flips. Whether the driver let those land on the page still shown
 * is read from its own counters (V9XTRACE before and after). Every 50th
 * frame's back buffer is checked before its flip.
 * Writes C:\V9XDIAG\FLIPKEY.TXT.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef HRESULT (__stdcall *F1)(void *, DWORD);
typedef HRESULT (__stdcall *F2)(void *, DWORD, DWORD);
typedef HRESULT (__stdcall *F3)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F4)(void *, DWORD, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F5)(void *, DWORD, DWORD, DWORD, DWORD, DWORD);
#define VT(o, i) ((*(void ***)(o))[i])
#define KEY 0xF81Fu
#define FRAMES 400
static HANDLE g_out;
static const GUID IID_DD4 = {0x9C59509A,0x39BD,0x11D1,{0x8C,0x4A,0x00,0xC0,0x4F,0xD9,0x30,0xC5}};
static void put(const char *s) { DWORD w; WriteFile(g_out, s, lstrlenA(s), &w, 0); WriteFile(g_out, "\r\n", 2, &w, 0); }
static void zero(DWORD *p, int n) { while (n--) *p++ = 0; }
static WORD *lock(void *s, DWORD *pitch)
{
    DWORD d[31];
    zero(d, 31); d[0] = 124;
    if (((F4)VT(s, 25))(s, 0, (DWORD)d, 1, 0) != 0) return 0;
    *pitch = d[4] / 2ul; return (WORD *)d[9];
}
void __stdcall FlipKeyMain(void)
{
    HRESULT (__stdcall *create)(GUID *, void **, void *) = (HRESULT (__stdcall *)(GUID *, void **, void *))
        GetProcAddress(LoadLibraryA("DDRAW.DLL"), "DirectDrawCreate");
    void *dd1 = 0, *dd = 0, *front = 0, *back = 0, *spr = 0;
    DWORD d[31], caps[4], key[2], fx[25], p, start, ms;
    LONG r[4], q[4];
    WORD *m;
    HRESULT hr = 0;
    char line[200];
    int f, i, x, y, bad = 0, fails = 0, checked = 0;
    HWND w;
    WNDCLASSA c;

    g_out = CreateFileA("C:\\V9XDIAG\\FLIPKEY.TXT", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    zero((DWORD *)&c, sizeof(c) / 4); c.lpfnWndProc = DefWindowProcA; c.hInstance = GetModuleHandleA(0); c.lpszClassName = "FLIPKEY";
    RegisterClassA(&c);
    w = CreateWindowExA(8, "FLIPKEY", "FLIPKEY", WS_POPUP | WS_VISIBLE, 0, 0, 800, 600, 0, 0, c.hInstance, 0);
    create(0, &dd1, 0); ((F2)VT(dd1, 0))(dd1, (DWORD)&IID_DD4, (DWORD)&dd);
    hr = ((F2)VT(dd, 20))(dd, (DWORD)w, 0x11);          /* EXCLUSIVE | FULLSCREEN */
    if (hr == 0) hr = ((F5)VT(dd, 21))(dd, 800, 600, 16, 0, 0);
    wsprintfA(line, "mode hr=%08lX", hr); put(line);
    zero(d, 31); d[0] = 124; d[1] = 0x21; d[5] = 1; d[26] = 0x200 | 0x10 | 8 | 0x4000;
    hr = ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&front, 0);
    wsprintfA(line, "flip chain hr=%08lX", hr); put(line);
    if (hr != 0) { CloseHandle(g_out); ExitProcess(2); }
    zero(caps, 4); caps[0] = 4;
    ((F2)VT(front, 12))(front, (DWORD)caps, (DWORD)&back);
    zero(d, 31); d[0] = 124; d[1] = 7; d[2] = 100; d[3] = 100; d[26] = 0x40 | 0x4000;
    hr = ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&spr, 0);
    wsprintfA(line, "sprite hr=%08lX back=%s", hr, back ? "yes" : "no"); put(line);
    if (hr != 0 || !back) { CloseHandle(g_out); ExitProcess(2); }
    key[0] = key[1] = KEY; ((F2)VT(spr, 29))(spr, 8, (DWORD)key);
    m = lock(spr, &p);
    for (y = 0; y < 100 && m; ++y) for (x = 0; x < 100; ++x) m[y * p + x] = (WORD)(((x + y) % 3) ? 0x07E0 : KEY);
    ((F1)VT(spr, 32))(spr, 0);
    start = GetTickCount();
    for (f = 0; f < FRAMES && hr == 0; ++f) {
        zero(fx, 25); fx[0] = 100; fx[20] = 0x001F;
        r[0] = 0; r[1] = 0; r[2] = 800; r[3] = 600;
        /* Only the first two: the engine does the clear, and it waits for
         * the flip, which would cover the sprites that follow it. */
        if (f < 2) hr = ((F5)VT(back, 5))(back, (DWORD)r, 0, 0, 0x01000400ul, (DWORD)fx);
        for (i = 0; i < 20 && hr == 0; ++i) {
            q[0] = 0; q[1] = 0; q[2] = 100; q[3] = 100;
            r[0] = (i % 5) * 140 + (f % 90); r[1] = (i / 5) * 140 + 10; r[2] = r[0] + 100; r[3] = r[1] + 100;
            hr = ((F5)VT(back, 5))(back, (DWORD)r, (DWORD)spr, (DWORD)q, 0x01008000ul, 0);
        }
        if (f % 50 == 49) {
            m = lock(back, &p); ++checked;
            for (i = 0; i < 20 && m; ++i)
                for (y = 0; y < 100; ++y) for (x = 0; x < 100; ++x)
                    if ((x + y) % 3 && m[((i / 5) * 140 + 10 + y) * p + (i % 5) * 140 + (f % 90) + x] != 0x07E0) ++bad;
            ((F1)VT(back, 32))(back, 0);
            if (!m) ++fails;
        }
        if (hr == 0) hr = ((F2)VT(front, 11))(front, 0, 1); /* Flip, DDFLIP_WAIT */
    }
    ms = GetTickCount() - start;
    wsprintfA(line, "%d frames in %lu ms, %lu.%lu a second, hr=%08lX", f, ms, f * 1000ul / ms, f * 10000ul / ms % 10ul, hr); put(line);
    wsprintfA(line, "checked %d back buffers, wrong pixels %d, locks failed %d", checked, bad, fails); put(line);
    put(hr == 0 && f == FRAMES && bad == 0 && fails == 0 ? "RESULT PASS" : "RESULT FAIL");
    ((F1)VT(dd, 19))(dd, 0);
    CloseHandle(g_out);
    ExitProcess(0);
}
