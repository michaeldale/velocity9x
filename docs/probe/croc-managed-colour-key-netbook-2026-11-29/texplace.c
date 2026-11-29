/*
 * TEXPLACE: where DirectDraw puts a texture surface that names no memory
 * type, the way Croc asks for one. Writes C:\V9XDIAG\TEXPLACE.TXT.
 * No C runtime (KERNEL32/USER32 only; DDRAW by LoadLibrary).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef HRESULT (__stdcall *F0)(void *);
typedef HRESULT (__stdcall *F1)(void *, DWORD);
typedef HRESULT (__stdcall *F2)(void *, DWORD, DWORD);
typedef HRESULT (__stdcall *F3)(void *, DWORD, DWORD, DWORD);
#define VT(o, i) ((*(void ***)(o))[i])

static HANDLE g_out;

static void put(const char *s)
{
    DWORD w;

    WriteFile(g_out, s, lstrlenA(s), &w, 0);
    WriteFile(g_out, "\r\n", 2, &w, 0);
}

static const GUID IID_DD4 = {0x9C59509A,0x39BD,0x11D1,{0x8C,0x4A,0x00,0xC0,0x4F,0xD9,0x30,0xC5}};

static void one(void *dd4, DWORD caps, DWORD w, DWORD h, const char *what)
{
    DWORD sd[31];
    DWORD got[31];
    void *surf = 0;
    char line[200];
    HRESULT hr;
    int i;

    for (i = 0; i < 31; ++i) {
        sd[i] = 0;
        got[i] = 0;
    }
    sd[0] = 124;                    /* DDSURFACEDESC2 */
    sd[1] = 0x1007;                 /* CAPS|HEIGHT|WIDTH|PIXELFORMAT */
    sd[2] = h;
    sd[3] = w;
    sd[18] = 32;                    /* DDPIXELFORMAT: RGB 565 */
    sd[19] = 0x40;
    sd[21] = 16;
    sd[22] = 0xF800;
    sd[23] = 0x07E0;
    sd[24] = 0x001F;
    sd[26] = caps;
    hr = ((F3)VT(dd4, 6))(dd4, (DWORD)sd, (DWORD)&surf, 0);
    if (hr == 0 && surf != 0) {
        got[0] = 124;
        /* IDirectDrawSurface4::GetSurfaceDesc is slot 22. */
        ((F1)VT(surf, 22))(surf, (DWORD)got);
        ((F1)VT(surf, 2))(surf, 0);
    }
    wsprintfA(line, "%-28s %lux%lu caps=%08lX -> hr=%08lX result caps=%08lX%s%s",
              what, w, h, caps, hr, got[26],
              (got[26] & 0x4000ul) ? " VIDEOMEMORY" : "",
              (got[26] & 0x800ul) ? " SYSTEMMEMORY" : "");
    put(line);
}

void __stdcall TexPlaceMain(void)
{
    HMODULE dd = LoadLibraryA("DDRAW.DLL");
    HRESULT (__stdcall *create)(GUID *, void **, void *);
    void *dd1 = 0;
    void *dd4 = 0;
    char line[120];
    HRESULT hr;

    g_out = CreateFileA("C:\\V9XDIAG\\TEXPLACE.TXT", GENERIC_WRITE, 0, 0,
                        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    create = (HRESULT (__stdcall *)(GUID *, void **, void *))GetProcAddress(dd, "DirectDrawCreate");
    {
        /* "/guid" on the command line: create the object for the display
         * device GUID Croc keeps ({67685559-...}, \\.\Display1), not NULL. */
        static GUID dev = {0x67685559,0x3106,0x11D0,{0xB9,0x71,0x00,0xAA,0x00,0x34,0x2F,0x9F}};
        const char *cmd = GetCommandLineA();
        int byguid = 0;

        for (; *cmd != 0; ++cmd) {
            if (cmd[0] == '/' && cmd[1] == 'g') {
                byguid = 1;
            }
        }
        hr = create(byguid ? &dev : 0, &dd1, 0);
        wsprintfA(line, "DirectDrawCreate(%s) -> %08lX", byguid ? "GMA device GUID" : "NULL", hr);
    }
    put(line);
    if (hr != 0) {
        ExitProcess(1);
    }
    hr = ((F2)VT(dd1, 0))(dd1, (DWORD)&IID_DD4, (DWORD)&dd4);
    wsprintfA(line, "QI IDirectDraw4 -> %08lX", hr);
    put(line);
    if (hr != 0) {
        ExitProcess(1);
    }
    /* Croc's sequence, a texture placed after each step. */
    {
        HWND wnd = CreateWindowExA(0, "STATIC", "TEXPLACE", WS_POPUP | WS_VISIBLE,
                                   0, 0, 640, 480, 0, 0, 0, 0);
        DWORD sd[31];
        void *prim = 0;
        void *back = 0;
        void *z = 0;
        void *d3d3 = 0;
        void *dev = 0;
        DWORD bbcaps[4];
        int i;
        static const GUID IID_D3D3 = {0xBB223240,0xE72B,0x11D0,{0xA9,0xB4,0x00,0xAA,0x00,0xC0,0x99,0x3E}};
        static const GUID IID_HAL = {0x84E63DE0,0x46AA,0x11CF,{0x81,0x6F,0x00,0x00,0xC0,0x20,0x15,0x6E}};

        hr = ((F2)VT(dd4, 20))(dd4, (DWORD)wnd, 0x13);
        wsprintfA(line, "SetCooperativeLevel exclusive -> %08lX", hr);
        put(line);
        one(dd4, 0x1000ul, 64, 64, "after exclusive: TEXTURE");

        /* IDirectDraw4::SetDisplayMode(640, 480, 16, 0, 0). */
        hr = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD, DWORD, DWORD))VT(dd4, 21))(dd4, 640, 480, 16, 0, 0);
        wsprintfA(line, "SetDisplayMode 640x480x16 -> %08lX", hr);
        put(line);
        one(dd4, 0x1000ul, 64, 64, "after mode: TEXTURE");

        for (i = 0; i < 31; ++i) {
            sd[i] = 0;
        }
        sd[0] = 124;
        sd[1] = 0x21;               /* CAPS|BACKBUFFERCOUNT */
        sd[5] = 1;
        sd[26] = 0x6218;            /* PRIMARY|FLIP|COMPLEX|3DDEVICE|VIDEOMEMORY */
        hr = ((F3)VT(dd4, 6))(dd4, (DWORD)sd, (DWORD)&prim, 0);
        wsprintfA(line, "flip chain -> %08lX", hr);
        put(line);
        if (hr == 0) {
            bbcaps[0] = 4;          /* DDSCAPS_BACKBUFFER; DDSCAPS2 is 4 DWORDs */
            bbcaps[1] = bbcaps[2] = bbcaps[3] = 0;
            /* IDirectDrawSurface4::GetAttachedSurface is slot 12. */
            hr = ((F2)VT(prim, 12))(prim, (DWORD)bbcaps, (DWORD)&back);
            wsprintfA(line, "GetAttachedSurface back -> %08lX", hr);
            put(line);
        }
        one(dd4, 0x1000ul, 64, 64, "after flip chain: TEXTURE");

        for (i = 0; i < 31; ++i) {
            sd[i] = 0;
        }
        sd[0] = 124;
        sd[1] = 0x1007;
        sd[2] = 480;
        sd[3] = 640;
        sd[18] = 32;
        sd[19] = 0x400;             /* DDPF_ZBUFFER */
        sd[21] = 16;
        sd[23] = 0xFFFF;
        sd[26] = 0x20000;           /* ZBUFFER */
        hr = ((F3)VT(dd4, 6))(dd4, (DWORD)sd, (DWORD)&z, 0);
        wsprintfA(line, "Z buffer -> %08lX", hr);
        put(line);
        if (hr == 0 && back != 0) {
            /* IDirectDrawSurface4::AddAttachedSurface is slot 3. */
            hr = ((F1)VT(back, 3))(back, (DWORD)z);
            wsprintfA(line, "attach Z -> %08lX", hr);
            put(line);
        }
        one(dd4, 0x1000ul, 64, 64, "after Z: TEXTURE");

        hr = ((F2)VT(dd4, 0))(dd4, (DWORD)&IID_D3D3, (DWORD)&d3d3);
        wsprintfA(line, "QI IDirect3D3 -> %08lX", hr);
        put(line);
        if (hr == 0 && back != 0) {
            hr = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD, DWORD))VT(d3d3, 8))(
                d3d3, (DWORD)&IID_HAL, (DWORD)back, (DWORD)&dev, 0);
            wsprintfA(line, "CreateDevice HAL -> %08lX", hr);
            put(line);
        }
        one(dd4, 0x1000ul, 64, 64, "after device: TEXTURE");
        one(dd4, 0x1000ul, 1, 1, "after device: TEXTURE");
        one(dd4, 0x1000ul | 0x4000ul, 64, 64, "after device: TEXTURE|VIDMEM");

        /*
         * A DirectX 6 managed texture (DDSCAPS2_TEXTUREMANAGE), as Croc makes
         * them, set on stage 0 and drawn with once. The runtime should then
         * put a video-memory copy through the HAL; the snapshot taken after
         * this run says whether it did.
         */
        if (dev != 0) {
            static const GUID IID_TEX2 = {0x93281502,0x8CF8,0x11D0,{0x89,0xAB,0x00,0xA0,0xC9,0x05,0x41,0x29}};
            void *msurf = 0;
            void *tex2 = 0;
            void *vp = 0;
            DWORD vpd[11];
            DWORD v[24];

            for (i = 0; i < 31; ++i) {
                sd[i] = 0;
            }
            sd[0] = 124;
            sd[1] = 0x1007;
            sd[2] = 64;
            sd[3] = 64;
            sd[18] = 32;
            sd[19] = 0x40;
            sd[21] = 16;
            sd[22] = 0xF800;
            sd[23] = 0x07E0;
            sd[24] = 0x001F;
            sd[26] = 0x1000;        /* TEXTURE */
            sd[27] = 0x10;          /* DDSCAPS2_TEXTUREMANAGE */
            hr = ((F3)VT(dd4, 6))(dd4, (DWORD)sd, (DWORD)&msurf, 0);
            wsprintfA(line, "managed texture -> %08lX", hr);
            put(line);
            if (hr == 0) {
                hr = ((F2)VT(msurf, 0))(msurf, (DWORD)&IID_TEX2, (DWORD)&tex2);
                wsprintfA(line, "QI IDirect3DTexture2 -> %08lX", hr);
                put(line);
            }
            /* IDirect3D3::CreateViewport (slot 6), then AddViewport (5),
             * SetViewport2 (17), SetCurrentViewport (12). */
            hr = ((F3)VT(d3d3, 6))(d3d3, (DWORD)&vp, 0, 0);
            wsprintfA(line, "CreateViewport -> %08lX", hr);
            put(line);
            if (hr == 0) {
                ((F1)VT(dev, 5))(dev, (DWORD)vp);
                vpd[0] = sizeof(vpd);
                vpd[1] = 0;
                vpd[2] = 0;
                vpd[3] = 640;
                vpd[4] = 480;
                vpd[5] = 0xBF800000ul;  /* -1.0 */
                vpd[6] = 0x3F800000ul;  /* 1.0 */
                vpd[7] = 0x40000000ul;  /* 2.0 */
                vpd[8] = 0x40000000ul;  /* 2.0 */
                vpd[9] = 0;             /* 0.0 */
                vpd[10] = 0x3F800000ul; /* 1.0 */
                hr = ((F1)VT(vp, 17))(vp, (DWORD)vpd);
                wsprintfA(line, "SetViewport2 -> %08lX", hr);
                put(line);
                hr = ((F1)VT(dev, 12))(dev, (DWORD)vp);
                wsprintfA(line, "SetCurrentViewport -> %08lX", hr);
                put(line);
            }
            /* One D3DTLVERTEX triangle: x, y, z, rhw, colour, specular, u, v. */
            for (i = 0; i < 24; ++i) {
                v[i] = 0;
            }
            v[0] = 0x42C80000ul; v[1] = 0x42C80000ul; v[3] = 0x3F800000ul; v[4] = 0xFFFFFFFFul;
            v[8] = 0x43C80000ul; v[9] = 0x42C80000ul; v[11] = 0x3F800000ul; v[12] = 0xFFFFFFFFul; v[14] = 0x3F800000ul;
            v[16] = 0x42C80000ul; v[17] = 0x43C80000ul; v[19] = 0x3F800000ul; v[20] = 0xFFFFFFFFul; v[23] = 0x3F800000ul;
            if (tex2 != 0) {
                hr = ((F2)VT(dev, 38))(dev, 0, (DWORD)tex2);
                wsprintfA(line, "SetTexture(0, managed) -> %08lX", hr);
                put(line);
            }
            hr = ((F0)VT(dev, 9))(dev);
            wsprintfA(line, "BeginScene -> %08lX", hr);
            put(line);
            /* DrawPrimitive(TRIANGLELIST, D3DFVF_TLVERTEX, v, 3, 0). */
            hr = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD, DWORD, DWORD))VT(dev, 28))(
                dev, 4, 0x1C4, (DWORD)v, 3, 0);
            wsprintfA(line, "DrawPrimitive -> %08lX", hr);
            put(line);
            hr = ((F0)VT(dev, 10))(dev);
            wsprintfA(line, "EndScene -> %08lX", hr);
            put(line);
            if (tex2 != 0) {
                ((F2)VT(dev, 38))(dev, 0, 0);
                ((F1)VT(tex2, 2))(tex2, 0);
            }
            if (msurf != 0) {
                ((F1)VT(msurf, 2))(msurf, 0);
            }
            if (vp != 0) {
                ((F1)VT(vp, 2))(vp, 0);
            }
        }

        if (dev != 0) {
            ((F1)VT(dev, 2))(dev, 0);
        }
        if (d3d3 != 0) {
            ((F1)VT(d3d3, 2))(d3d3, 0);
        }
        if (z != 0) {
            ((F1)VT(z, 2))(z, 0);
        }
        if (prim != 0) {
            ((F1)VT(prim, 2))(prim, 0);
        }
        /* RestoreDisplayMode, then normal. */
        ((F1)VT(dd4, 19))(dd4, 0);
        ((F2)VT(dd4, 20))(dd4, (DWORD)wnd, 8);
    }
    put("done");
    CloseHandle(g_out);
    ExitProcess(0);
}
