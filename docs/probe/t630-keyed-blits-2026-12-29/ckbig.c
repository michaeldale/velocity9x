/*
 * CKBLT: source colour-keyed blits between video-memory surfaces, checked
 * pixel by pixel. Blt with DDBLT_KEYSRC, with DDBLT_KEYSRCOVERRIDE,
 * BltFast with DDBLTFAST_SRCCOLORKEY, and a keyed blit overlapping itself
 * inside one surface. Writes C:\V9XDIAG\CKBIG.TXT. Windowed (DDSCL_NORMAL),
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

/* Source: column x of row y is KEY where (x + y) % 3 == 0, else a colour. */
static WORD src_px(int x, int y)
{
    return ((x + y) % 3 == 0) ? (WORD)KEY : (WORD)(0x0100u * (WORD)y + (WORD)x + 1u);
}

static void fill(void *src, void *dst)
{
    DWORD p;
    WORD *q;
    int x;
    int y;

    q = lock(src, &p);
    for (y = 0; y < H && q; ++y) {
        for (x = 0; x < W; ++x) {
            q[y * p + x] = src_px(x, y);
        }
    }
    unlock(src);
    q = lock(dst, &p);
    for (y = 0; y < H && q; ++y) {
        for (x = 0; x < W; ++x) {
            q[y * p + x] = (WORD)BG;
        }
    }
    unlock(dst);
}

static void check(void *dst, const char *what, HRESULT hr)
{
    DWORD p;
    WORD *q = lock(dst, &p);
    int bad = 0;
    int x;
    int y;
    char line[160];

    for (y = 0; y < H && q; ++y) {
        for (x = 0; x < W; ++x) {
            WORD want = src_px(x, y) == (WORD)KEY ? (WORD)BG : src_px(x, y);

            if (q[y * p + x] != want) {
                ++bad;
            }
        }
    }
    unlock(dst);
    wsprintfA(line, "%-36s hr=%08lX wrong pixels %d of %d%s", what, hr, q ? bad : -1,
              W * H, (hr == 0 && q && bad == 0) ? "  PASS" : "  FAIL");
    put(line);
    if (!(hr == 0 && q && bad == 0)) {
        g_fail = 1;
    }
}

void __stdcall CkBltMain(void)
{
    HMODULE ddm = LoadLibraryA("DDRAW.DLL");
    HRESULT (__stdcall *create)(GUID *, void **, void *) =
        (HRESULT (__stdcall *)(GUID *, void **, void *))GetProcAddress(ddm, "DirectDrawCreate");
    void *dd1 = 0;
    void *dd4 = 0;
    void *src;
    void *dst;
    DWORD caps[96];
    DWORD key[2];
    DWORD fx[25];
    LONG r[4];
    HRESULT hr;
    char line[160];
    int i;

    g_out = CreateFileA("C:\\V9XDIAG\\CKBIG.TXT", GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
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

    src = surface(dd4, W, H);
    dst = surface(dd4, W, H);
    if (src == 0 || dst == 0) {
        put("no surfaces");
        CloseHandle(g_out);
        ExitProcess(2);
    }
    key[0] = KEY;
    key[1] = KEY;
    hr = ((F2)VT(src, 29))(src, 8, (DWORD)key);  /* SetColorKey(DDCKEY_SRCBLT) */
    wsprintfA(line, "SetColorKey -> %08lX", hr);
    put(line);

    r[0] = 0; r[1] = 0; r[2] = W; r[3] = H;

    /* Blt(dstrect, src, srcrect, DDBLT_KEYSRC | DDBLT_WAIT, NULL): slot 5. */
    fill(src, dst);
    hr = ((F5)VT(dst, 5))(dst, (DWORD)r, (DWORD)src, (DWORD)r, 0x00008000ul | 0x01000000ul, 0);
    check(dst, "Blt DDBLT_KEYSRC", hr);

    /* Override: the surface key cleared, the key in bltFX. */
    fill(src, dst);
    for (i = 0; i < 25; ++i) {
        fx[i] = 0;
    }
    fx[0] = sizeof(fx);
    /* DDBLTFX.ddckSrcColorkey: the last of its fields, low then high. */
    fx[23] = KEY;
    fx[24] = KEY;
    hr = ((F5)VT(dst, 5))(dst, (DWORD)r, (DWORD)src, (DWORD)r, 0x00010000ul | 0x01000000ul, (DWORD)fx);
    check(dst, "Blt DDBLT_KEYSRCOVERRIDE", hr);

    /* BltFast(x, y, src, srcrect, DDBLTFAST_SRCCOLORKEY | WAIT): slot 7. */
    fill(src, dst);
    hr = ((F5)VT(dst, 7))(dst, 0, 0, (DWORD)src, (DWORD)r, 0x1ul | 0x10ul);
    check(dst, "BltFast SRCCOLORKEY", hr);

    /* Unkeyed, as before the change. */
    fill(src, dst);
    hr = ((F5)VT(dst, 5))(dst, (DWORD)r, (DWORD)src, (DWORD)r, 0x01000000ul, 0);
    {
        DWORD p;
        WORD *q = lock(dst, &p);
        int bad = 0;
        int x;
        int y;

        for (y = 0; y < H && q; ++y) {
            for (x = 0; x < W; ++x) {
                if (q[y * p + x] != src_px(x, y)) {
                    ++bad;
                }
            }
        }
        unlock(dst);
        wsprintfA(line, "%-36s hr=%08lX wrong pixels %d of %d%s", "Blt plain copy", hr, bad, W * H,
                  (hr == 0 && bad == 0) ? "  PASS" : "  FAIL");
        put(line);
        if (!(hr == 0 && bad == 0)) {
            g_fail = 1;
        }
    }

    /* Overlap: row 0 of src keyed onto itself one pixel to the right. */
    {
        DWORD p;
        WORD *q;
        WORD before[W];
        LONG rs[4];
        LONG rd[4];
        int bad = 0;
        int x;

        fill(src, dst);
        q = lock(src, &p);
        for (x = 0; x < W && q; ++x) {
            before[x] = q[x];
        }
        unlock(src);
        rs[0] = 0; rs[1] = 0; rs[2] = W - 1; rs[3] = 1;
        rd[0] = 1; rd[1] = 0; rd[2] = W; rd[3] = 1;
        hr = ((F5)VT(src, 5))(src, (DWORD)rd, (DWORD)src, (DWORD)rs, 0x00008000ul | 0x01000000ul, 0);
        q = lock(src, &p);
        for (x = 1; x < W && q; ++x) {
            WORD want = before[x - 1] == (WORD)KEY ? before[x] : before[x - 1];

            if (q[x] != want) {
                ++bad;
            }
        }
        unlock(src);
        wsprintfA(line, "%-36s hr=%08lX wrong pixels %d of %d%s", "Blt KEYSRC overlapping, same surface",
                  hr, bad, W - 1, (hr == 0 && bad == 0) ? "  PASS" : "  FAIL");
        put(line);
        if (!(hr == 0 && bad == 0)) {
            g_fail = 1;
        }
    }

    /* Speed: the same keyed blit, for about two seconds, three times. */
    {
        DWORD run;

        fill(src, dst);
        for (run = 0; run < 3; ++run) {
            DWORD start = GetTickCount();
            DWORD n = 0;
            DWORD ms;

            do {
                hr = ((F5)VT(dst, 5))(dst, (DWORD)r, (DWORD)src, (DWORD)r, 0x00008000ul | 0x01000000ul, 0);
                ++n;
                ms = GetTickCount() - start;
            } while (ms < 2000ul && hr == 0);
            wsprintfA(line, "speed: %lu keyed blits of %dx%d in %lu ms, %lu ns a pixel, hr=%08lX", n, W, H, ms,
                      (ms * 1000ul / n) * 1000ul / (DWORD)(W * H), hr);
            put(line);
        }
        check(dst, "after the timed blits", hr);
    }

    put(g_fail ? "RESULT FAIL" : "RESULT PASS");
    CloseHandle(g_out);
    ExitProcess(g_fail);
}
