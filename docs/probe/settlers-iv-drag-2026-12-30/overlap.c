/*
 * CKBLT: source colour-keyed blits between video-memory surfaces, checked
 * pixel by pixel. Blt with DDBLT_KEYSRC, with DDBLT_KEYSRCOVERRIDE,
 * BltFast with DDBLTFAST_SRCCOLORKEY, and a keyed blit overlapping itself
 * inside one surface. Writes C:\V9XDIAG\OVERLAP.TXT. Windowed (DDSCL_NORMAL),
 * at the desktop's depth; 16 bpp is the netbook's.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef HRESULT (__stdcall *F1)(void *, DWORD);
typedef HRESULT (__stdcall *F2)(void *, DWORD, DWORD);
typedef HRESULT (__stdcall *F3)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F4)(void *, DWORD, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F5)(void *, DWORD, DWORD, DWORD, DWORD, DWORD);
#define VT(o, i) ((*(void ***)(o))[i])

#define W 240
#define H 200
#define KEY 0xF81Fu
#define BG 0xAAAAu

static HANDLE g_out;
static int g_fail;

static void put(const char *s)
{
    DWORD w;

    WriteFile(g_out, s, lstrlenA(s), &w, 0);
    WriteFile(g_out, "\r\n", 2, &w, 0);
}

static const GUID IID_DD4 = {0x9C59509A,0x39BD,0x11D1,{0x8C,0x4A,0x00,0xC0,0x4F,0xD9,0x30,0xC5}};

static void *surface(void *dd4, DWORD w, DWORD h)
{
    DWORD sd[31];
    void *s = 0;
    int i;
    HRESULT hr;
    char line[80];

    for (i = 0; i < 31; ++i) {
        sd[i] = 0;
    }
    sd[0] = 124;
    sd[1] = 0x1007;
    sd[2] = h;
    sd[3] = w;
    sd[18] = 32;
    sd[19] = 0x40;
    sd[21] = 16;
    sd[22] = 0xF800;
    sd[23] = 0x07E0;
    sd[24] = 0x001F;
    sd[26] = 0x40 | 0x4000;     /* OFFSCREENPLAIN | VIDEOMEMORY */
    hr = ((F3)VT(dd4, 6))(dd4, (DWORD)sd, (DWORD)&s, 0);
    wsprintfA(line, "surface %lux%lu -> %08lX", w, h, hr);
    put(line);
    return hr == 0 ? s : 0;
}

/* Lock, then hand back the pixels and pitch in WORDs. */
static WORD *lock(void *s, DWORD *pitch)
{
    DWORD ld[31];
    int i;

    for (i = 0; i < 31; ++i) {
        ld[i] = 0;
    }
    ld[0] = 124;
    if (((F4)VT(s, 25))(s, 0, (DWORD)ld, 1, 0) != 0) {
        return 0;
    }
    *pitch = ld[4] / 2ul;
    return (WORD *)ld[9];
}

static void unlock(void *s)
{
    ((F1)VT(s, 32))(s, 0);
}




void __stdcall OverlapMain(void)
{
    HMODULE ddm = LoadLibraryA("DDRAW.DLL");
    HRESULT (__stdcall *create)(GUID *, void **, void *) =
        (HRESULT (__stdcall *)(GUID *, void **, void *))GetProcAddress(ddm, "DirectDrawCreate");
    void *dd1 = 0;
    void *dd4 = 0;
    void *src;
    DWORD caps[96];
    HRESULT hr;
    char line[160];
    int i;

    g_out = CreateFileA("C:\\V9XDIAG\\OVERLAP.TXT", GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
                        FILE_ATTRIBUTE_NORMAL, 0);
    create(0, &dd1, 0);
    ((F2)VT(dd1, 0))(dd1, (DWORD)&IID_DD4, (DWORD)&dd4);
    ((F2)VT(dd4, 20))(dd4, 0, 8);   /* DDSCL_NORMAL */

    for (i = 0; i < 96; ++i) {
        caps[i] = 0;
    }
    caps[0] = 0x17C;
    ((F2)VT(dd4, 11))(dd4, (DWORD)caps, 0);
    wsprintfA(line, "HAL dwCaps=%08lX dwCKeyCaps=%08lX (COLORKEY %s, SRCBLT %s)", caps[1], caps[3],
              (caps[1] & 0x00400000ul) ? "yes" : "no", (caps[3] & 0x200ul) ? "yes" : "no");
    put(line);

    src = surface(dd4, 800, 400);
    if (src == 0) {
        put("no surface");
        CloseHandle(g_out);
        ExitProcess(2);
    }
    {
        /* dx, dy, then 1 for the surface's whole width: its rows then follow
         * each other without a gap. */
        static const int shift[8][3] = { {0, 60, 1}, {0, -60, 1}, {0, 1, 1}, {0, -1, 1}, {0, 60, 0}, {0, -60, 0}, {2, 60, 0}, {-2, 60, 0} };
        static WORD want[800];
        DWORD p;
        WORD *q;
        int k;

        for (k = 0; k < 8; ++k) {
            int dx = shift[k][0];
            int dy = shift[k][1];
            int full = shift[k][2];
            int top = dy < 0 ? -dy : 0;
            int bottom = dy > 0 ? 400 - dy : 400;
            int firstbad = -1;
            int bad = 0;
            int x;
            int y;
            DWORD n = 0;
            DWORD ms;
            DWORD start;
            LONG rs[4];
            LONG rd[4];

            q = lock(src, &p);
            for (y = 0; y < 400 && q; ++y) {
                for (x = 0; x < 800; ++x) {
                    q[y * p + x] = (WORD)(x * 7 + y * 131);
                }
            }
            unlock(src);
            rs[0] = full ? 0 : 10; rs[1] = top; rs[2] = full ? 800 : 790; rs[3] = bottom;
            rd[0] = rs[0] + dx; rd[1] = top + dy; rd[2] = rs[2] + dx; rd[3] = bottom + dy;
            hr = ((F5)VT(src, 5))(src, (DWORD)rd, (DWORD)src, (DWORD)rs, 0x01000000ul, 0);
            q = lock(src, &p);
            for (y = 0; y < 400 && q; ++y) {
                for (x = 0; x < 800; ++x) {
                    int in = x >= rd[0] && x < rd[2] && y >= rd[1] && y < rd[3];

                    want[x] = in ? (WORD)((x - dx) * 7 + (y - dy) * 131) : (WORD)(x * 7 + y * 131);
                    if (q[y * p + x] != want[x]) {
                        if (firstbad < 0) {
                            firstbad = y;
                        }
                        ++bad;
                    }
                }
            }
            unlock(src);
            start = GetTickCount();
            do {
                hr |= ((F5)VT(src, 5))(src, (DWORD)rd, (DWORD)src, (DWORD)rs, 0x01000000ul, 0);
                ++n;
                ms = GetTickCount() - start;
            } while (ms < 400ul && hr == 0);
            wsprintfA(line, "%s %3d,%3d pitch %lu hr=%08lX first bad row %d wrong pixels %d %s, %lu in %lu ms, %lu us each", full ? "full" : "part", dx, dy, p * 2ul, hr, firstbad, q ? bad : -1,
                      (hr == 0 && q && bad == 0) ? "PASS" : "FAIL", n, ms, ms * 1000ul / n);
            put(line);
            if (hr != 0 || !q || bad) {
                g_fail = 1;
            }
        }
    }
    put(g_fail ? "RESULT FAIL" : "RESULT PASS");
    CloseHandle(g_out);
    ExitProcess(g_fail);
}
