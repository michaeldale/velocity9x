/*
 * MTEX: DirectX 6 managed textures drawn on the HAL device, with switches
 * for each way Croc differs from a one-texture test, to find which one
 * stops the runtime making the video-memory copy. Appends a line per run
 * to C:\V9XDIAG\MTEX.TXT. No C runtime (KERNEL32/USER32; DDRAW by
 * LoadLibrary).
 *
 *   /n:N      textures (default 1)        /s:N    edge in texels (64)
 *   /f4       ARGB4444 instead of RGB565  /dip    DrawIndexedPrimitive
 *   /z        ZENABLE and ZWRITEENABLE    /tss    Croc's stage-0 states
 *   /fl       draw flags 0x1C as Croc     /early  textures before device
 *   /fr:N     scenes (default 1)          /lock   fill each by Lock first
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef HRESULT (__stdcall *F0)(void *);
typedef HRESULT (__stdcall *F1)(void *, DWORD);
typedef HRESULT (__stdcall *F2)(void *, DWORD, DWORD);
typedef HRESULT (__stdcall *F3)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F4)(void *, DWORD, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F5)(void *, DWORD, DWORD, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F7)(void *, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);
#define VT(o, i) ((*(void ***)(o))[i])

#define MAXTEX 800

static const GUID IID_DD4 = {0x9C59509A,0x39BD,0x11D1,{0x8C,0x4A,0x00,0xC0,0x4F,0xD9,0x30,0xC5}};
static const GUID IID_D3D3 = {0xBB223240,0xE72B,0x11D0,{0xA9,0xB4,0x00,0xAA,0x00,0xC0,0x99,0x3E}};
static const GUID IID_HAL = {0x84E63DE0,0x46AA,0x11CF,{0x81,0x6F,0x00,0x00,0xC0,0x20,0x15,0x6E}};
static const GUID IID_TEX2 = {0x93281502,0x8CF8,0x11D0,{0x89,0xAB,0x00,0xA0,0xC9,0x05,0x41,0x29}};

static void *g_surf[MAXTEX];
static void *g_tex[MAXTEX];
static DWORD g_sd[31];

static int has(const char *sw)
{
    const char *c = GetCommandLineA();
    int n = lstrlenA(sw);

    for (; *c != 0; ++c) {
        int i;

        for (i = 0; i < n && c[i] == sw[i]; ++i) {
        }
        if (i == n) {
            return 1;
        }
    }
    return 0;
}

static DWORD num(const char *sw, DWORD def)
{
    const char *c = GetCommandLineA();
    int n = lstrlenA(sw);

    for (; *c != 0; ++c) {
        int i;

        for (i = 0; i < n && c[i] == sw[i]; ++i) {
        }
        if (i == n) {
            DWORD v = 0;

            c += n;
            while (*c >= '0' && *c <= '9') {
                v = v * 10ul + (DWORD)(*c - '0');
                ++c;
            }
            return v;
        }
    }
    return def;
}

static void zero(DWORD *p, int n)
{
    int i;

    for (i = 0; i < n; ++i) {
        p[i] = 0;
    }
}

static int make_textures(void *dd4, DWORD count, DWORD edge, int f4, int lock)
{
    DWORD i;
    int made = 0;

    for (i = 0; i < count; ++i) {
        zero(g_sd, 31);
        g_sd[0] = 124;
        g_sd[1] = 0x1007;
        g_sd[2] = edge;
        g_sd[3] = edge;
        g_sd[18] = 32;
        g_sd[21] = 16;
        if (f4) {
            g_sd[19] = 0x41;
            g_sd[22] = 0x0F00;
            g_sd[23] = 0x00F0;
            g_sd[24] = 0x000F;
            g_sd[25] = 0xF000;
        } else {
            g_sd[19] = 0x40;
            g_sd[22] = 0xF800;
            g_sd[23] = 0x07E0;
            g_sd[24] = 0x001F;
        }
        g_sd[26] = 0x1000;          /* TEXTURE */
        g_sd[27] = 0x10;            /* DDSCAPS2_TEXTUREMANAGE */
        if (((F3)VT(dd4, 6))(dd4, (DWORD)g_sd, (DWORD)&g_surf[i], 0) != 0) {
            break;
        }
        if (lock) {
            DWORD ld[31];

            zero(ld, 31);
            ld[0] = 124;
            /* IDirectDrawSurface4::Lock (25), Unlock (32). */
            if (((F4)VT(g_surf[i], 25))(g_surf[i], 0, (DWORD)ld, 1, 0) == 0) {
                BYTE *p = (BYTE *)ld[9];
                DWORD y;
                DWORD x;

                for (y = 0; y < edge; ++y) {
                    for (x = 0; x < edge * 2ul; ++x) {
                        p[y * ld[4] + x] = (BYTE)(x ^ y);
                    }
                }
                ((F1)VT(g_surf[i], 32))(g_surf[i], 0);
            }
        }
        if (has("/ck")) {
            DWORD key[2];

            key[0] = 0;     /* black, as a colour-key game keys */
            key[1] = 0;
            /* IDirectDrawSurface4::SetColorKey (29), DDCKEY_SRCBLT. */
            ((F2)VT(g_surf[i], 29))(g_surf[i], 8, (DWORD)key);
        }
        ((F2)VT(g_surf[i], 0))(g_surf[i], (DWORD)&IID_TEX2, (DWORD)&g_tex[i]);
        ++made;
    }
    return made;
}

void __stdcall MtexMain(void)
{
    HMODULE ddm = LoadLibraryA("DDRAW.DLL");
    HRESULT (__stdcall *create)(GUID *, void **, void *) =
        (HRESULT (__stdcall *)(GUID *, void **, void *))GetProcAddress(ddm, "DirectDrawCreate");
    HANDLE out;
    HWND wnd;
    void *dd1 = 0;
    void *dd4 = 0;
    void *prim = 0;
    void *back = 0;
    void *z = 0;
    void *d3d3 = 0;
    void *dev = 0;
    void *vp = 0;
    DWORD caps[4];
    DWORD vpd[11];
    DWORD v[32];
    WORD idx[6];
    DWORD count = num("/n:", 1);
    DWORD edge = num("/s:", 64);
    DWORD frames = num("/fr:", 1);
    int f4 = has("/f4");
    int dip = has("/dip");
    int zon = has("/z");
    int tss = has("/tss");
    int fl = has("/fl");
    int early = has("/early");
    int lock = has("/lock");
    int made = 0;
    DWORD fails = 0;
    DWORD i;
    DWORD f;
    char line[300];
    DWORD w;

    if (count > MAXTEX) {
        count = MAXTEX;
    }
    out = CreateFileA("C:\\V9XDIAG\\MTEX.TXT", GENERIC_WRITE, 0, 0, OPEN_ALWAYS,
                      FILE_ATTRIBUTE_NORMAL, 0);
    SetFilePointer(out, 0, 0, FILE_END);
    wnd = CreateWindowExA(0, "STATIC", "MTEX", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, 0, 0, 0, 0);
    create(0, &dd1, 0);
    ((F2)VT(dd1, 0))(dd1, (DWORD)&IID_DD4, (DWORD)&dd4);
    if (has("/two")) {
        /* As Croc's enumeration leaves it: a second DirectDraw object for
         * the display device's own GUID, its IDirectDraw4 kept, an
         * IDirect3D3 taken from it and released. */
        static GUID devguid = {0x67685559,0x3106,0x11D0,{0xB9,0x71,0x00,0xAA,0x00,0x34,0x2F,0x9F}};
        void *second1 = 0;
        void *second4 = 0;
        void *second3d = 0;

        create(&devguid, &second1, 0);
        ((F2)VT(second1, 0))(second1, (DWORD)&IID_DD4, (DWORD)&second4);
        ((F1)VT(second1, 2))(second1, 0);
        ((F2)VT(second4, 0))(second4, (DWORD)&IID_D3D3, (DWORD)&second3d);
        if (second3d != 0) {
            ((F1)VT(second3d, 2))(second3d, 0);
        }
    }
    if (has("/rel1")) {
        /* Croc also releases the IDirectDraw it QI'd from. */
        ((F1)VT(dd1, 2))(dd1, 0);
    }
    ((F2)VT(dd4, 20))(dd4, (DWORD)wnd, 0x13);
    ((F5)VT(dd4, 21))(dd4, 640, 480, 16, 0, 0);
    if (early) {
        made = make_textures(dd4, count, edge, f4, lock);
    }
    zero(g_sd, 31);
    g_sd[0] = 124;
    g_sd[1] = 0x21;
    g_sd[5] = 1;
    g_sd[26] = 0x6218;
    ((F3)VT(dd4, 6))(dd4, (DWORD)g_sd, (DWORD)&prim, 0);
    caps[0] = 4;
    caps[1] = caps[2] = caps[3] = 0;
    ((F2)VT(prim, 12))(prim, (DWORD)caps, (DWORD)&back);
    zero(g_sd, 31);
    g_sd[0] = 124;
    g_sd[1] = 0x1007;
    g_sd[2] = 480;
    g_sd[3] = 640;
    g_sd[18] = 32;
    g_sd[19] = 0x400;
    g_sd[21] = 16;
    g_sd[23] = 0xFFFF;
    g_sd[26] = 0x20000;
    ((F3)VT(dd4, 6))(dd4, (DWORD)g_sd, (DWORD)&z, 0);
    ((F1)VT(back, 3))(back, (DWORD)z);
    ((F2)VT(dd4, 0))(dd4, (DWORD)&IID_D3D3, (DWORD)&d3d3);
    ((F4)VT(d3d3, 8))(d3d3, (DWORD)&IID_HAL, (DWORD)back, (DWORD)&dev, 0);
    ((F3)VT(d3d3, 6))(d3d3, (DWORD)&vp, 0, 0);
    ((F1)VT(dev, 5))(dev, (DWORD)vp);
    vpd[0] = sizeof(vpd);
    vpd[1] = 0;
    vpd[2] = 0;
    vpd[3] = 640;
    vpd[4] = 480;
    vpd[5] = 0xBF800000ul;
    vpd[6] = 0x3F800000ul;
    vpd[7] = 0x40000000ul;
    vpd[8] = 0x40000000ul;
    vpd[9] = 0;
    vpd[10] = 0x3F800000ul;
    ((F1)VT(vp, 17))(vp, (DWORD)vpd);
    ((F1)VT(dev, 12))(dev, (DWORD)vp);
    if (!early) {
        made = make_textures(dd4, count, edge, f4, lock);
    }
    if (has("/vk")) {
        /* A colour-keyed texture straight into video memory, as the
         * runtime asks for a managed texture's copy: DDSD_CKSRCBLT. */
        void *s = 0;
        HRESULT hr;
        char t[160];
        DWORD w2;

        zero(g_sd, 31);
        g_sd[0] = 124;
        g_sd[1] = 0x1007 | 0x10000;     /* + DDSD_CKSRCBLT */
        g_sd[2] = 32;
        g_sd[3] = 32;
        g_sd[16] = 0;                   /* ddckCKSrcBlt low, high */
        g_sd[17] = 0;
        g_sd[18] = 32;
        g_sd[19] = 0x40;
        g_sd[21] = 16;
        g_sd[22] = 0xF800;
        g_sd[23] = 0x07E0;
        g_sd[24] = 0x001F;
        g_sd[26] = 0x1000 | 0x4000;     /* TEXTURE | VIDEOMEMORY */
        hr = ((F3)VT(dd4, 6))(dd4, (DWORD)g_sd, (DWORD)&s, 0);
        wsprintfA(t, "vidmem keyed texture (DDSD_CKSRCBLT) -> %08lX\r\n", hr);
        WriteFile(out, t, lstrlenA(t), &w2, 0);
        g_sd[1] = 0x1007;
        hr = ((F3)VT(dd4, 6))(dd4, (DWORD)g_sd, (DWORD)&s, 0);
        wsprintfA(t, "vidmem texture, no key -> %08lX\r\n", hr);
        WriteFile(out, t, lstrlenA(t), &w2, 0);
    }

    /* One D3DTLVERTEX quad as two triangles. */
    zero(v, 32);
    v[0] = 0x42C80000ul; v[1] = 0x42C80000ul; v[3] = 0x3F800000ul; v[4] = 0xFFFFFFFFul;
    v[8] = 0x43C80000ul; v[9] = 0x42C80000ul; v[11] = 0x3F800000ul; v[12] = 0xFFFFFFFFul; v[14] = 0x3F800000ul;
    v[16] = 0x42C80000ul; v[17] = 0x43C80000ul; v[19] = 0x3F800000ul; v[20] = 0xFFFFFFFFul; v[23] = 0x3F800000ul;
    v[24] = 0x43C80000ul; v[25] = 0x43C80000ul; v[27] = 0x3F800000ul; v[28] = 0xFFFFFFFFul; v[30] = 0x3F800000ul; v[31] = 0x3F800000ul;
    idx[0] = 0; idx[1] = 1; idx[2] = 2; idx[3] = 2; idx[4] = 1; idx[5] = 3;

    if (has("/ck")) {
        ((F2)VT(dev, 22))(dev, 41, 1);      /* COLORKEYENABLE */
    }
    if (zon) {
        ((F2)VT(dev, 22))(dev, 7, 1);       /* ZENABLE */
        ((F2)VT(dev, 22))(dev, 14, 1);      /* ZWRITEENABLE */
    }
    for (f = 0; f < frames; ++f) {
        ((F0)VT(dev, 9))(dev);
        if (tss) {
            ((F3)VT(dev, 40))(dev, 0, 1, 2);    /* COLOROP SELECTARG1 */
            ((F3)VT(dev, 40))(dev, 0, 13, 3);   /* ADDRESSU CLAMP */
            ((F3)VT(dev, 40))(dev, 0, 14, 3);   /* ADDRESSV CLAMP */
            ((F3)VT(dev, 40))(dev, 0, 17, 2);   /* MINFILTER LINEAR */
            ((F3)VT(dev, 40))(dev, 0, 16, 2);   /* MAGFILTER LINEAR */
            ((F3)VT(dev, 40))(dev, 0, 18, 1);   /* MIPFILTER NONE */
        }
        for (i = 0; i < (DWORD)made; ++i) {
            HRESULT hr = ((F2)VT(dev, 38))(dev, 0, (DWORD)g_tex[i]);

            if (hr != 0) {
                ++fails;
            }
            if (dip) {
                hr = ((F7)VT(dev, 29))(dev, 4, 0x1C4, (DWORD)v, 4, (DWORD)idx, 6, fl ? 0x1Cul : 0ul);
            } else {
                hr = ((F5)VT(dev, 28))(dev, 4, 0x1C4, (DWORD)v, 3, fl ? 0x1Cul : 0ul);
            }
            if (hr != 0) {
                ++fails;
            }
        }
        ((F0)VT(dev, 10))(dev);
        ((F2)VT(prim, 11))(prim, 0, 1);     /* Flip(NULL, DDFLIP_WAIT) */
    }
    ((F2)VT(dev, 38))(dev, 0, 0);

    wsprintfA(line, "%s -> textures %d of %lu, edge %lu, %s, %s, z=%d tss=%d flags=%d early=%d lock=%d frames=%lu, failed calls %lu",
              GetCommandLineA(), made, count, edge, f4 ? "4444" : "565",
              dip ? "DIP" : "DP", zon, tss, fl, early, lock, frames, fails);
    WriteFile(out, line, lstrlenA(line), &w, 0);
    WriteFile(out, "\r\n", 2, &w, 0);
    CloseHandle(out);
    ((F1)VT(dd4, 19))(dd4, 0);
    ExitProcess(0);
}
