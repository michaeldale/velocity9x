/*
 * DACTEST: is the VGA DAC's table applied to a 16 or 32 bpp desktop?
 *
 * Without arguments it reads the 256 entries through 3C7h and 3C9h and
 * writes them to C:\V9XDIAG\DACTEST.TXT: a table that is no ramp under a
 * desktop with right colours is not the one scanned out. /dim halves every
 * entry for five seconds, puts the entries read back, and reads them once
 * more. Only a person at the monitor can say whether it went dark: a
 * screenshot reads the frame buffer, ahead of the DAC.
 *
 * Port access from a Win32 program works on Windows 9x only.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static unsigned char inp_(unsigned short port);
#pragma aux inp_ = "in al,dx" parm [dx] value [al] modify exact [al];
static void outp_(unsigned short port, unsigned char value);
#pragma aux outp_ = "out dx,al" parm [dx] [al] modify exact [];

#define DAC_READ_INDEX  0x3c7
#define DAC_WRITE_INDEX 0x3c8
#define DAC_DATA        0x3c9
#define DAC_MASK        0x3c6

static HANDLE g_out;
static unsigned char g_was[768], g_dim[768], g_now[768];

static void put(const char *s)
{
    DWORD w;

    WriteFile(g_out, s, lstrlenA(s), &w, 0);
    WriteFile(g_out, "\r\n", 2, &w, 0);
}

static void dac_read(unsigned char *t)
{
    int i;

    outp_(DAC_READ_INDEX, 0);
    for (i = 0; i < 768; ++i) {
        t[i] = (unsigned char)inp_(DAC_DATA);
    }
}

static void dac_write(const unsigned char *t)
{
    int i;

    outp_(DAC_WRITE_INDEX, 0);
    for (i = 0; i < 768; ++i) {
        outp_(DAC_DATA, t[i]);
    }
}

static int differ(const unsigned char *a, const unsigned char *b)
{
    int i, n = 0;

    for (i = 0; i < 768; ++i) {
        if (a[i] != b[i]) {
            ++n;
        }
    }
    return n;
}

static void table(const char *name, const unsigned char *t)
{
    char l[128];
    int i, up = 0, grey = 0, top = 0;

    for (i = 0; i < 256; ++i) {
        if (t[i * 3] == t[i * 3 + 1] && t[i * 3] == t[i * 3 + 2]) {
            ++grey;
        }
        if (i && t[i * 3] >= t[i * 3 - 3] && t[i * 3 + 1] >= t[i * 3 - 2] &&
            t[i * 3 + 2] >= t[i * 3 - 1]) {
            ++up;
        }
        if (t[i * 3] > top) {
            top = t[i * 3];
        }
    }
    wsprintfA(l, "%s: grey entries %d of 256, rising steps %d of 255, highest red %d", name, grey, up, top);
    put(l);
    for (i = 0; i < 256; i += 15) {
        wsprintfA(l, "  %3d: %3d %3d %3d", i, t[i * 3], t[i * 3 + 1], t[i * 3 + 2]);
        put(l);
    }
}

static int has_dim(const char *c)
{
    for (; *c; ++c) {
        if (c[0] == '/' && c[1] == 'd' && c[2] == 'i' && c[3] == 'm') {
            return 1;
        }
    }
    return 0;
}

void __stdcall DacTestMain(void)
{
    HDC dc = GetDC(0);
    char l[128];
    int i;

    CreateDirectoryA("C:\\V9XDIAG", 0);
    g_out = CreateFileA("C:\\V9XDIAG\\DACTEST.TXT", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    wsprintfA(l, "desktop %dx%dx%d", GetDeviceCaps(dc, HORZRES), GetDeviceCaps(dc, VERTRES), GetDeviceCaps(dc, BITSPIXEL));
    put(l);
    ReleaseDC(0, dc);
    if (GetVersion() < 0x80000000ul) {
        put("RESULT not Windows 9x");
        ExitProcess(2);
    }
    wsprintfA(l, "pixel mask %02X", inp_(DAC_MASK));
    put(l);
    dac_read(g_was);
    dac_read(g_now);
    wsprintfA(l, "two reads differ in %d of 768 bytes", differ(g_was, g_now));
    put(l);
    table("table", g_was);
    if (has_dim(GetCommandLineA())) {
        if (differ(g_was, g_now) != 0) {
            put("RESULT not dimmed: the table does not read back steadily");
            ExitProcess(3);
        }
        for (i = 0; i < 768; ++i) {
            g_dim[i] = (unsigned char)(g_was[i] >> 1);
        }
        dac_write(g_dim);
        dac_read(g_now);
        wsprintfA(l, "dimmed: %d of 768 bytes are not what was written", differ(g_dim, g_now));
        put(l);
        Sleep(5000);
        dac_write(g_was);
        dac_read(g_now);
        wsprintfA(l, "restored: %d of 768 bytes are not what was read first", differ(g_was, g_now));
        put(l);
    }
    put("RESULT DONE");
    CloseHandle(g_out);
    ExitProcess(0);
}
