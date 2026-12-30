#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "velocity9x/diagpaths.h"
#include "velocity9x/win9x_ddraw_abi.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_TEST_MESSAGE (WM_APP + 1u)

static const char v9x_class_name[] = "Velocity9xGdiSmokeWindow";
static const char v9x_title[] = "Velocity9x GDI framebuffer test";
static const char v9x_full_title[] =
    "Velocity9x GDI framebuffer test - " V9X_BUILD_ID;
static int v9x_test_posted;
static int v9x_auto_mode;
static DWORD v9x_exit_code;

static int v9x_ascii_equal_ci(char left, char right)
{
    if (left >= 'A' && left <= 'Z') {
        left = (char)(left + ('a' - 'A'));
    }
    if (right >= 'A' && right <= 'Z') {
        right = (char)(right + ('a' - 'A'));
    }
    return left == right;
}

static int v9x_has_switch(const char *command_line, const char *option)
{
    int offset;
    int index;

    for (offset = 0; command_line[offset] != '\0'; ++offset) {
        for (index = 0; option[index] != '\0'; ++index) {
            if (command_line[offset + index] == '\0' ||
                !v9x_ascii_equal_ci(command_line[offset + index],
                                    option[index])) {
                break;
            }
        }
        if (option[index] == '\0') {
            return 1;
        }
    }
    return 0;
}

static int v9x_has_auto_switch(const char *command_line)
{
    return v9x_has_switch(command_line, "/auto");
}

static void v9x_uint_text(char *text, UINT value)
{
    char reverse[12];
    int count = 0;
    int index;

    do {
        reverse[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value != 0u);
    for (index = 0; index < count; ++index) {
        text[index] = reverse[count - index - 1];
    }
    text[count] = '\0';
}

static void v9x_write_auto_result(HDC display, int passed)
{
    char number[12];
    POINT cursor;
    const char result_path[] = V9X_DIAG_GDI_INI;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    WritePrivateProfileStringA("Velocity9xGDI", 0, 0, result_path);
    WritePrivateProfileStringA("Velocity9xGDI", "Result",
                               passed ? "PASS" : "FAIL", result_path);
    WritePrivateProfileStringA("Velocity9xGDI", "Build", V9X_BUILD_ID,
                               result_path);
    v9x_uint_text(number, (UINT)GetDeviceCaps(display, HORZRES));
    WritePrivateProfileStringA("Velocity9xGDI", "Width", number, result_path);
    v9x_uint_text(number, (UINT)GetDeviceCaps(display, VERTRES));
    WritePrivateProfileStringA("Velocity9xGDI", "Height", number, result_path);
    v9x_uint_text(number, (UINT)(GetDeviceCaps(display, BITSPIXEL) *
                                GetDeviceCaps(display, PLANES)));
    WritePrivateProfileStringA("Velocity9xGDI", "BitsPerPixel", number,
                               result_path);
    v9x_uint_text(number, (UINT)GetPixel(display, 28, 72));
    WritePrivateProfileStringA("Velocity9xGDI", "BlackPixel", number,
                               result_path);
    v9x_uint_text(number, (UINT)GetPixel(display, 82, 72));
    WritePrivateProfileStringA("Velocity9xGDI", "WhitePixel", number,
                               result_path);
    v9x_uint_text(number, (UINT)GetPixel(display, 136, 72));
    WritePrivateProfileStringA("Velocity9xGDI", "RedPixel", number,
                               result_path);
    v9x_uint_text(number, (UINT)GetPixel(display, 28, 236));
    WritePrivateProfileStringA("Velocity9xGDI", "BltPixel", number,
                               result_path);
    v9x_uint_text(number, (UINT)GetPixel(display, 330, 250));
    WritePrivateProfileStringA("Velocity9xGDI", "SetPixel", number,
                               result_path);
    if (GetCursorPos(&cursor)) {
        v9x_uint_text(number, (UINT)cursor.x);
        WritePrivateProfileStringA("Velocity9xGDI", "CursorX", number,
                                   result_path);
        v9x_uint_text(number, (UINT)cursor.y);
        WritePrivateProfileStringA("Velocity9xGDI", "CursorY", number,
                                   result_path);
    }
    WritePrivateProfileStringA(0, 0, 0, result_path);
}

static int v9x_string_length(const char *text)
{
    int length = 0;
    while (text[length] != '\0') {
        ++length;
    }
    return length;
}

static int v9x_channel_near(BYTE actual, BYTE expected)
{
    int difference = (int)actual - (int)expected;
    if (difference < 0) {
        difference = -difference;
    }
    return difference <= 64;
}

static int v9x_color_near(COLORREF actual, COLORREF expected)
{
    return actual != CLR_INVALID &&
           v9x_channel_near(GetRValue(actual), GetRValue(expected)) &&
           v9x_channel_near(GetGValue(actual), GetGValue(expected)) &&
           v9x_channel_near(GetBValue(actual), GetBValue(expected));
}

static void v9x_paint_pattern(HWND window, HDC display)
{
    static const COLORREF colors[] = {
        RGB(0, 0, 0), RGB(255, 255, 255), RGB(255, 0, 0),
        RGB(0, 255, 0), RGB(0, 0, 255), RGB(255, 255, 0),
        RGB(0, 255, 255), RGB(255, 0, 255)
    };
    RECT client;
    RECT area;
    HBRUSH brush;
    HPEN pen;
    HPEN old_pen;
    HDC memory;
    HBITMAP bitmap;
    HBITMAP old_bitmap;
    WORD index;

    GetClientRect(window, &client);
    FillRect(display, &client, (HBRUSH)(COLOR_WINDOW + 1));
    SetBkMode(display, TRANSPARENT);
    SetTextColor(display, RGB(0, 0, 0));
    TextOutA(display, 18, 16,
        "DIB Engine screen-path test: colors, lines, text and blits",
        v9x_string_length(
          "DIB Engine screen-path test: colors, lines, text and blits"));

    for (index = 0u; index < 8u; ++index) {
        area.left = 18 + (int)index * 54;
        area.top = 48;
        area.right = area.left + 48;
        area.bottom = 112;
        brush = CreateSolidBrush(colors[index]);
        FillRect(display, &area, brush);
        DeleteObject(brush);
    }

    pen = CreatePen(PS_SOLID, 2, RGB(0, 0, 128));
    old_pen = (HPEN)SelectObject(display, pen);
    MoveToEx(display, 18, 136, 0);
    LineTo(display, 450, 136);
    MoveToEx(display, 18, 145, 0);
    LineTo(display, 450, 205);
    SelectObject(display, old_pen);
    DeleteObject(pen);

    brush = CreateSolidBrush(RGB(0, 0, 255));
    memory = CreateCompatibleDC(display);
    bitmap = CreateCompatibleBitmap(display, 96, 64);
    old_bitmap = (HBITMAP)SelectObject(memory, bitmap);
    area.left = 0;
    area.top = 0;
    area.right = 96;
    area.bottom = 64;
    FillRect(memory, &area, brush);
    DeleteObject(brush);
    brush = CreateSolidBrush(RGB(255, 255, 255));
    area.left = 38;
    area.right = 58;
    FillRect(memory, &area, brush);
    area.left = 0;
    area.top = 22;
    area.right = 96;
    area.bottom = 42;
    FillRect(memory, &area, brush);
    DeleteObject(brush);

    BitBlt(display, 18, 226, 96, 64, memory, 0, 0, SRCCOPY);
    StretchBlt(display, 142, 216, 144, 84, memory, 0, 0, 96, 64, SRCCOPY);
    SelectObject(memory, old_bitmap);
    DeleteObject(bitmap);
    DeleteDC(memory);

    SetPixel(display, 330, 250, RGB(255, 0, 0));
    SetPixel(display, 331, 250, RGB(255, 0, 0));
    SetPixel(display, 330, 251, RGB(255, 0, 0));
    SetPixel(display, 331, 251, RGB(255, 0, 0));
    TextOutA(display, 18, 315,
        "Leave this window visible while checking the software cursor.",
        v9x_string_length(
          "Leave this window visible while checking the software cursor."));

    if (!v9x_test_posted) {
        v9x_test_posted = 1;
        PostMessageA(window, V9X_TEST_MESSAGE, 0, 0);
    }
}

static void v9x_check_pixels(HWND window)
{
    HDC display = GetDC(window);
    int passed;

    passed = v9x_color_near(GetPixel(display, 28, 72), RGB(0, 0, 0)) &&
             v9x_color_near(GetPixel(display, 82, 72), RGB(255, 255, 255)) &&
             v9x_color_near(GetPixel(display, 136, 72), RGB(255, 0, 0)) &&
             v9x_color_near(GetPixel(display, 28, 236), RGB(0, 0, 255)) &&
             v9x_color_near(GetPixel(display, 330, 250), RGB(255, 0, 0));
    if (v9x_auto_mode) {
        v9x_write_auto_result(display, passed);
    }
    ReleaseDC(window, display);

    if (v9x_auto_mode) {
        v9x_exit_code = passed ? 0ul : 3ul;
        DestroyWindow(window);
        return;
    }

    MessageBoxA(window,
        passed ?
          "PASS: display writes, BitBlt and pixel readback are coherent. "
          "Move the cursor around the pattern, then close the window." :
          "FAIL: one or more framebuffer pixels did not read back as drawn. "
          "Keep the window visible and report the color corruption.",
        v9x_title, MB_OK | (passed ? MB_ICONINFORMATION : MB_ICONERROR));
}

static LRESULT CALLBACK v9x_window_proc(HWND window,
                                        UINT message,
                                        WPARAM wparam,
                                        LPARAM lparam)
{
    (void)wparam;
    (void)lparam;
    switch (message) {
    case WM_PAINT:
        {
            PAINTSTRUCT paint;
            HDC display = BeginPaint(window, &paint);
            v9x_paint_pattern(window, display);
            EndPaint(window, &paint);
        }
        return 0;
    case V9X_TEST_MESSAGE:
        v9x_check_pixels(window);
        return 0;
    case WM_CLOSE:
        DestroyWindow(window);
        return 0;
    case WM_DESTROY:
        PostQuitMessage((int)v9x_exit_code);
        return 0;
    }
    return DefWindowProcA(window, message, wparam, lparam);
}

/* ------------------------------------------------------------------------
 * /accel: the phase that can fail.
 *
 * The existing smoke path above is deliberately untouched, so Result=PASS in
 * C:\V9XDIAG\V9XGDI.INI keeps exactly the meaning the mode matrix already relies on.
 * This phase writes its own file.
 *
 * What it is for: a seeded stream of operations drawn on the screen and
 * mirrored into a reference DC, compared periodically, and then checked
 * against the driver's own counters. The comparison alone is not enough and
 * that is the whole point - a comparison harness that silently exercised the
 * decline path on every operation would pass perfectly and prove nothing,
 * which is exactly how the ati package shipped unable to enable for a release
 * (docs\issues\2026-08-26-ati-package-cannot-enable.md). Every check it had to
 * pass was a check it could pass without working.
 *
 * So the counters are read, and the run fails when a primitive is advertised
 * and enabled and its counter is nonetheless zero. On a build with nothing
 * enabled - which is every default build 000 - that check cannot fire, and the
 * one that can is Calls: if the dispatcher were not actually wired to ordinal
 * 1, no blit would have reached it at all.
 *
 * Colours come from a fixed table of 16 static system-palette entries. That is
 * not decoration either: on an 8-bpp desktop an arbitrary RGB is mapped to the
 * nearest palette entry, and comparing a screen readback against a reference
 * DC only means something if both map the same way. Static entries map to
 * themselves at every depth this driver offers.
 * ------------------------------------------------------------------------ */

#define V9X_ACCEL_PATH        V9X_DIAG_ACCEL_INI
#define V9X_ACCEL_SECTION     "Velocity9xAccel"
#define V9X_ACCEL_CLASS       "Velocity9xAccelWindow"
#define V9X_ACCEL_OPERATIONS  500
#define V9X_ACCEL_COMPARE_EVERY 25
#define V9X_ACCEL_WIDTH       320
#define V9X_ACCEL_HEIGHT      240
#define V9X_ACCEL_MARGIN        8

static const COLORREF v9x_accel_colors[16] = {
    RGB(0, 0, 0),       RGB(128, 0, 0),     RGB(0, 128, 0),
    RGB(128, 128, 0),   RGB(0, 0, 128),     RGB(128, 0, 128),
    RGB(0, 128, 128),   RGB(192, 192, 192), RGB(128, 128, 128),
    RGB(255, 0, 0),     RGB(0, 255, 0),     RGB(255, 255, 0),
    RGB(0, 0, 255),     RGB(255, 0, 255),   RGB(0, 255, 255),
    RGB(255, 255, 255)
};

/* The eight overlap directions a same-surface copy has to get right, plus the
 * two axis-aligned zero cases that make it eight rather than four. */
static const int v9x_accel_shift_x[8] = { -1, 0, 1, 1, 1, 0, -1, -1 };
static const int v9x_accel_shift_y[8] = { -1, -1, -1, 0, 1, 1, 1, 0 };

static DWORD v9x_accel_seed = 0x13579bdful;

static DWORD v9x_accel_random(DWORD limit)
{
    v9x_accel_seed = v9x_accel_seed * 1103515245ul + 12345ul;
    if (limit == 0ul) {
        return 0ul;
    }
    return ((v9x_accel_seed >> 16) & 0x7ffful) % limit;
}

static void v9x_accel_write_text(const char *key, const char *value)
{
    WritePrivateProfileStringA(V9X_ACCEL_SECTION, key, value, V9X_ACCEL_PATH);
}

static void v9x_accel_write_uint(const char *key, DWORD value)
{
    char text[12];

    v9x_uint_text(text, (UINT)value);
    v9x_accel_write_text(key, text);
}

/* Packed diagnostics read far better as hex, because the two halves of a
 * (high << 16) | low pair are then visible without dividing anything. */
static void v9x_accel_write_hex(const char *key, DWORD value)
{
    static const char digits[] = "0123456789abcdef";
    char text[12];
    int i;

    text[0] = '0';
    text[1] = 'x';
    for (i = 0; i < 8; ++i) {
        text[2 + i] = digits[(int)((value >> (28 - 4 * i)) & 0x0ful)];
    }
    text[10] = ' ';
    v9x_accel_write_text(key, text);
}

/*
 * The reference and the screen are COMPARED in 24-bpp RGB, but they are DRAWN
 * at the screen's own depth. The distinction is not cosmetic, and getting it
 * wrong is what the first run of this phase found:
 *
 * The reference bitmap was created as a 24-bpp DIBSection, and the comparison
 * failed identically on the ViRGE and on the engine-less ATI guest - same
 * operation, same byte - on a build where every operation declined and the DIB
 * Engine therefore drew both sides. The cause was PATINVERT, the decline-noise
 * operation: it XORs the destination, and on an 8-bpp desktop that XORs palette
 * *indices* while a 24-bpp reference XORs RGB *bytes*. Two different answers,
 * neither wrong, compared against each other.
 *
 * So the reference is a compatible bitmap - same format as the screen - and
 * only the readback is 24 bpp. Both sides then go through GetDIBits with the
 * same request, so the conversion is the same conversion, and one code path
 * covers 8 and 16 bpp. Any destination-dependent ROP is comparable again.
 */
static DWORD v9x_accel_dib_bytes(void)
{
    return (DWORD)(((V9X_ACCEL_WIDTH * 3 + 3) & ~3) * V9X_ACCEL_HEIGHT);
}

static void v9x_accel_fill_header(BITMAPINFO *info)
{
    unsigned index;
    unsigned char *bytes = (unsigned char *)info;

    for (index = 0u; index < sizeof(BITMAPINFO); ++index) {
        bytes[index] = 0u;
    }
    info->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info->bmiHeader.biWidth = V9X_ACCEL_WIDTH;
    /* Negative height would be a top-down DIB; either orientation compares
     * equal as long as both sides ask for the same one. */
    info->bmiHeader.biHeight = V9X_ACCEL_HEIGHT;
    info->bmiHeader.biPlanes = 1;
    info->bmiHeader.biBitCount = 24;
    info->bmiHeader.biCompression = BI_RGB;
}

/* The probe's variant: same call, caller-chosen dimensions. Kept separate so
 * the comparison's fixed 320x240 contract is untouched. */
static int v9x_accel_capture_size(HDC source, HBITMAP bitmap,
                                  unsigned char *bits, int width, int height)
{
    BITMAPINFO info;
    unsigned index;

    for (index = 0u; index < sizeof(info); ++index) {
        ((unsigned char *)&info)[index] = 0u;
    }
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 24;
    info.bmiHeader.biCompression = BI_RGB;
    return GetDIBits(source, bitmap, 0, height, bits, &info,
                     DIB_RGB_COLORS) == height;
}

static int v9x_accel_capture(HDC source, HBITMAP bitmap, unsigned char *bits)
{
    BITMAPINFO info;

    v9x_accel_fill_header(&info);
    return GetDIBits(source, bitmap, 0, V9X_ACCEL_HEIGHT, bits, &info,
                     DIB_RGB_COLORS) == V9X_ACCEL_HEIGHT;
}

/* First differing byte, or -1. Hand-rolled: this tool links no C runtime. */
static long v9x_accel_first_difference(const unsigned char *left,
                                       const unsigned char *right,
                                       DWORD bytes)
{
    DWORD index;

    for (index = 0ul; index < bytes; ++index) {
        if (left[index] != right[index]) {
            return (long)index;
        }
    }
    return -1l;
}

static DWORD v9x_accel_difference_count(const unsigned char *left,
                                        const unsigned char *right,
                                        DWORD bytes)
{
    DWORD index;
    DWORD count = 0ul;

    for (index = 0ul; index < bytes; ++index) {
        if (left[index] != right[index]) {
            ++count;
        }
    }
    return count;
}

typedef struct v9x_accel_state {
    HDC screen;          /* the window's client DC - the real framebuffer   */
    /* Memory DC every operation is mirrored into, at the screen's own pixel
     * format. This is the software reference: a memory bitmap is drawn by the
     * DIB Engine, which is precisely what the accelerated path has to agree
     * with. */
    HDC reference;
    HBITMAP reference_bitmap;
    HDC capture;         /* where the screen region is read back to         */
    HBITMAP capture_bitmap;
    unsigned char *screen_bits;
    unsigned char *reference_bits;
    int origin_x;
    int origin_y;
    HWND window;
} V9X_ACCEL_STATE;

/*
 * Enough about a mismatch to tell the failure modes apart without another
 * round trip to a guest. A wrong colour puts a specific value on the screen
 * side; a stale read leaves the screen holding what the previous operation
 * put there; a wrong rectangle disagrees over a shape rather than a hue. The
 * count and the coordinates are what separate those three.
 */
static void v9x_accel_report_mismatch(const V9X_ACCEL_STATE *state,
                                      long difference)
{
    DWORD stride = (DWORD)((V9X_ACCEL_WIDTH * 3 + 3) & ~3);
    DWORD offset = (DWORD)difference;
    DWORD row = offset / stride;
    DWORD column = (offset - row * stride) / 3ul;

    v9x_accel_write_uint("MismatchByte", offset);
    /* The DIB is bottom-up, so row 0 is the bottom scan line. */
    v9x_accel_write_uint("MismatchX", column);
    v9x_accel_write_uint("MismatchY", (DWORD)(V9X_ACCEL_HEIGHT - 1) - row);
    v9x_accel_write_uint("MismatchBytes",
                         v9x_accel_difference_count(state->screen_bits,
                                                    state->reference_bits,
                                                    v9x_accel_dib_bytes()));
    v9x_accel_write_uint("MismatchScreenB", state->screen_bits[offset]);
    v9x_accel_write_uint("MismatchRefB", state->reference_bits[offset]);
    if (offset + 2ul < v9x_accel_dib_bytes()) {
        v9x_accel_write_uint("MismatchScreenG", state->screen_bits[offset + 1]);
        v9x_accel_write_uint("MismatchRefG", state->reference_bits[offset + 1]);
        v9x_accel_write_uint("MismatchScreenR", state->screen_bits[offset + 2]);
        v9x_accel_write_uint("MismatchRefR", state->reference_bits[offset + 2]);
    }
}

/*
 * One operation, issued twice: once against the screen and once against the
 * reference DC, with identical coordinates. Anything the driver declines still
 * has to produce the same pixels, which is what makes the decline-noise
 * operations worth issuing.
 */
/*
 * Text, build 005. Two kinds: plain TextOut, alternating opaque and
 * transparent background, and an ExtTextOut with both an opaque rectangle
 * larger than the string and a clip rectangle that cuts through the glyphs.
 * The second is what exercises the driver's scissors, and the opaque-rect
 * callback with it. Fonts alternate between the stock system font and the
 * fixed-pitch one so glyph widths and byte-alignments vary.
 *
 * Both DCs are drawn with the same font, colours and background mode, so the
 * reference bitmap is the DIB Engine's software rendering of the same string
 * and the comparison is exactly the engine expansion against it.
 */
static const char *const v9x_accel_strings[6] = {
    "Velocity9x", "The quick brown fox", "0123456789", "GDI text 005",
    "iiii llll WWWW", "q"
};

static void v9x_accel_text_operation(V9X_ACCEL_STATE *state, int index,
                                     int clipped)
{
    const char *text = v9x_accel_strings[v9x_accel_random(6ul)];
    int length = lstrlenA(text);
    HFONT font = (HFONT)GetStockObject((index & 4) ? SYSTEM_FIXED_FONT
                                                   : SYSTEM_FONT);
    HFONT previous_screen = (HFONT)SelectObject(state->screen, font);
    HFONT previous_reference = (HFONT)SelectObject(state->reference, font);
    COLORREF foreground = v9x_accel_colors[v9x_accel_random(16ul)];
    COLORREF background = v9x_accel_colors[v9x_accel_random(16ul)];
    int transparent = (index & 1) != 0;
    int x = (int)v9x_accel_random((DWORD)(V9X_ACCEL_WIDTH - 200));
    int y = (int)v9x_accel_random((DWORD)(V9X_ACCEL_HEIGHT - 40));

    SetTextColor(state->screen, foreground);
    SetTextColor(state->reference, foreground);
    SetBkColor(state->screen, background);
    SetBkColor(state->reference, background);
    SetBkMode(state->screen, transparent ? TRANSPARENT : OPAQUE);
    SetBkMode(state->reference, transparent ? TRANSPARENT : OPAQUE);
    if (clipped) {
        /*
         * The opaque rectangle overhangs the string on every side, and a clip
         * region cuts into the glyphs from the left, the top and the right -
         * so the driver receives partial characters and partial rows, and an
         * opaque rectangle that is not the string's own cell. The region is
         * deselected before any readback, as the clipped pass does.
         */
        RECT opaque;
        HRGN screen_region = CreateRectRgn(
            state->origin_x + x + 5, state->origin_y + y + 3,
            state->origin_x + x + 90, state->origin_y + y + 40);
        HRGN reference_region = CreateRectRgn(x + 5, y + 3, x + 90, y + 40);

        SelectClipRgn(state->screen, screen_region);
        SelectClipRgn(state->reference, reference_region);
        SetRect(&opaque, state->origin_x + x - 4, state->origin_y + y - 4,
                state->origin_x + x + 150, state->origin_y + y + 30);
        ExtTextOutA(state->screen, state->origin_x + x, state->origin_y + y,
                    ETO_OPAQUE, &opaque, text, length, 0);
        SetRect(&opaque, x - 4, y - 4, x + 150, y + 30);
        ExtTextOutA(state->reference, x, y, ETO_OPAQUE, &opaque, text,
                    length, 0);
        SelectClipRgn(state->screen, 0);
        SelectClipRgn(state->reference, 0);
        if (screen_region != 0) { DeleteObject(screen_region); }
        if (reference_region != 0) { DeleteObject(reference_region); }
    } else {
        TextOutA(state->screen, state->origin_x + x, state->origin_y + y,
                 text, length);
        TextOutA(state->reference, x, y, text, length);
    }
    SetBkMode(state->screen, OPAQUE);
    SetBkMode(state->reference, OPAQUE);
    SelectObject(state->screen, previous_screen);
    SelectObject(state->reference, previous_reference);
}

/*
 * Bisection switches, 2026-09-06: the full /accel run hard-locks a physical
 * Trio64 (A8U4I5) while the register-level pumps of the same operations do
 * not, and the disk cache loses the progress key. /kinds:N is a bitmask of the
 * operation kinds to issue (1 fill, 2 copy, 4 overlap, 8 memory source, 16
 * text, 32 decline noise; masked kinds are skipped, the seed still advances);
 * /ops:N caps the operation count; /nocompare skips every readback so the
 * comparisons themselves can be ruled in or out. The anti-vacuous checks are
 * expected to fail on a restricted run - the verdict that matters is whether
 * the machine is still there.
 */
static DWORD v9x_accel_kind_mask = 0xfffful;
static DWORD v9x_accel_op_limit = V9X_ACCEL_OPERATIONS;
static int v9x_accel_no_compare;
static int v9x_accel_no_escape;
static int v9x_accel_no_inject;

static DWORD v9x_accel_parse_number(const char *command_line,
                                    const char *option, DWORD fallback)
{
    int offset;
    int index;
    DWORD value;

    for (offset = 0; command_line[offset] != '\0'; ++offset) {
        for (index = 0; option[index] != '\0'; ++index) {
            if (!v9x_ascii_equal_ci(command_line[offset + index],
                                    option[index])) {
                break;
            }
        }
        if (option[index] != '\0') {
            continue;
        }
        offset += index;
        value = 0ul;
        while (command_line[offset] >= '0' && command_line[offset] <= '9') {
            value = value * 10ul + (DWORD)(command_line[offset] - '0');
            ++offset;
        }
        return value;
    }
    return fallback;
}

static void v9x_accel_operation(V9X_ACCEL_STATE *state, int index,
                                DWORD *fills, DWORD *copies, DWORD *overlaps,
                                DWORD *texts, DWORD *noise)
{
    int kind = (int)v9x_accel_random(12ul);
    DWORD kind_bit = kind <= 4 ? 1ul : kind <= 6 ? 2ul : kind == 7 ? 4ul
                   : kind == 8 ? 8ul : kind <= 10 ? 16ul : 32ul;
    int width;
    int height;
    int x;
    int y;
    HBRUSH brush;
    HBRUSH previous_screen;
    HBRUSH previous_reference;
    COLORREF color = v9x_accel_colors[v9x_accel_random(16ul)];

    if ((v9x_accel_kind_mask & kind_bit) == 0ul) {
        return;
    }

    if (kind <= 4) {
        /* Solid fill. One in five is deliberately below the driver's
         * accelerated pixel threshold, so the gate that rejects a small
         * rectangle is exercised rather than assumed. */
        int small = (index % 5) == 0;

        width = small ? 4 + (int)v9x_accel_random(12ul)
                      : 40 + (int)v9x_accel_random(140ul);
        height = small ? 4 + (int)v9x_accel_random(12ul)
                       : 40 + (int)v9x_accel_random(120ul);
        x = (int)v9x_accel_random((DWORD)(V9X_ACCEL_WIDTH - width));
        y = (int)v9x_accel_random((DWORD)(V9X_ACCEL_HEIGHT - height));
        brush = CreateSolidBrush(color);
        previous_screen = (HBRUSH)SelectObject(state->screen, brush);
        previous_reference = (HBRUSH)SelectObject(state->reference, brush);
        if (kind == 0) {
            PatBlt(state->screen, state->origin_x + x, state->origin_y + y,
                   width, height, BLACKNESS);
            PatBlt(state->reference, x, y, width, height, BLACKNESS);
        } else if (kind == 1) {
            PatBlt(state->screen, state->origin_x + x, state->origin_y + y,
                   width, height, WHITENESS);
            PatBlt(state->reference, x, y, width, height, WHITENESS);
        } else {
            PatBlt(state->screen, state->origin_x + x, state->origin_y + y,
                   width, height, PATCOPY);
            PatBlt(state->reference, x, y, width, height, PATCOPY);
        }
        SelectObject(state->screen, previous_screen);
        SelectObject(state->reference, previous_reference);
        DeleteObject(brush);
        ++*fills;
        return;
    }
    if (kind <= 6) {
        /*
         * Non-overlapping screen-to-screen SRCCOPY - what build 002 turns on.
         *
         * Disjointness is constructed rather than hoped for: the source lies
         * entirely in the left half of the test area and the destination
         * entirely in the right, so they cannot intersect on x whatever the y
         * offsets are. The y offsets still vary, which exercises the engine's
         * scan direction on a copy where direction cannot affect the result.
         *
         * The smallest rectangle here is 32x32 = 1024 pixels, which is exactly
         * the accelerated threshold and therefore lands on its boundary - the
         * gate declines below it, so this is the smallest copy that should be
         * accepted.
         */
        int half = V9X_ACCEL_WIDTH / 2;
        int source_x;
        int source_y;

        width = 32 + (int)v9x_accel_random(64ul);
        height = 32 + (int)v9x_accel_random(48ul);
        source_x = (int)v9x_accel_random((DWORD)(half - width));
        source_y = (int)v9x_accel_random((DWORD)(V9X_ACCEL_HEIGHT - height));
        x = half + (int)v9x_accel_random((DWORD)(half - width));
        y = (int)v9x_accel_random((DWORD)(V9X_ACCEL_HEIGHT - height));
        BitBlt(state->screen, state->origin_x + x, state->origin_y + y,
               width, height, state->screen,
               state->origin_x + source_x, state->origin_y + source_y,
               SRCCOPY);
        BitBlt(state->reference, x, y, width, height, state->reference,
               source_x, source_y, SRCCOPY);
        ++*copies;
        return;
    }
    if (kind == 7) {
        /*
         * Overlapping screen-to-screen SRCCOPY. The shift table walks all eight
         * directions in turn and the shift is always smaller than the
         * rectangle, so the two really do overlap.
         *
         * Until build 003 these must all DECLINE, and the run checks that they
         * did - an overlapping copy accelerated by an engine walking from the
         * wrong corner produces a smeared rectangle, so "we declined it" is a
         * claim worth verifying rather than assuming.
         */
        int direction = index % 8;
        int shift = 8 + (int)v9x_accel_random(24ul);
        int source_x;
        int source_y;

        width = 48 + (int)v9x_accel_random(120ul);
        height = 48 + (int)v9x_accel_random(100ul);
        source_x = 40 + (int)v9x_accel_random(
            (DWORD)(V9X_ACCEL_WIDTH - width - 80));
        source_y = 40 + (int)v9x_accel_random(
            (DWORD)(V9X_ACCEL_HEIGHT - height - 80));
        x = source_x + v9x_accel_shift_x[direction] * shift;
        y = source_y + v9x_accel_shift_y[direction] * shift;
        BitBlt(state->screen, state->origin_x + x, state->origin_y + y,
               width, height, state->screen,
               state->origin_x + source_x, state->origin_y + source_y,
               SRCCOPY);
        BitBlt(state->reference, x, y, width, height, state->reference,
               source_x, source_y, SRCCOPY);
        ++*overlaps;
        return;
    }
    if (kind == 8) {
        /*
         * Memory-source blits - build 004's territory. Alternating a 1-bpp
         * source, which a build with upload enabled expands on the engine, and
         * a colour source, which is declined always because a colour upload
         * moves exactly the bytes the DIB Engine would move anyway.
         *
         * Both must produce the same pixels as the reference whichever way the
         * driver routes them, which is what makes this worth issuing even with
         * upload off.
         */
        int mono = (index & 2) == 0;
        HDC memory = CreateCompatibleDC(state->screen);
        HBITMAP bitmap;
        HBITMAP previous;

        width = 32 + (int)v9x_accel_random(64ul);
        height = 32 + (int)v9x_accel_random(48ul);
        x = (int)v9x_accel_random((DWORD)(V9X_ACCEL_WIDTH - width));
        y = (int)v9x_accel_random((DWORD)(V9X_ACCEL_HEIGHT - height));
        if (memory == 0) {
            return;
        }
        if (mono) {
            /* A recognisable 1-bpp pattern: alternating byte columns, which
             * expands to vertical bars the comparison can see. */
            static BYTE mono_bits[64 * 16];
            unsigned index2;

            for (index2 = 0u; index2 < sizeof(mono_bits); ++index2) {
                mono_bits[index2] = (BYTE)((index2 & 1u) != 0u ? 0xccu
                                                               : 0x33u);
            }
            bitmap = CreateBitmap(64, 64, 1, 1, mono_bits);
            SetTextColor(state->screen, v9x_accel_colors[11]);
            SetBkColor(state->screen, v9x_accel_colors[4]);
            SetTextColor(state->reference, v9x_accel_colors[11]);
            SetBkColor(state->reference, v9x_accel_colors[4]);
            width = 64;
            height = 64;
            x = (int)v9x_accel_random((DWORD)(V9X_ACCEL_WIDTH - width));
            y = (int)v9x_accel_random((DWORD)(V9X_ACCEL_HEIGHT - height));
        } else {
            bitmap = CreateCompatibleBitmap(state->screen, width, height);
        }
        if (bitmap == 0) {
            DeleteDC(memory);
            return;
        }
        previous = (HBITMAP)SelectObject(memory, bitmap);
        if (!mono) {
            HBRUSH brush = CreateSolidBrush(color);
            HBRUSH old_brush = (HBRUSH)SelectObject(memory, brush);

            PatBlt(memory, 0, 0, width, height, PATCOPY);
            SelectObject(memory, old_brush);
            DeleteObject(brush);
        }
        BitBlt(state->screen, state->origin_x + x, state->origin_y + y,
               width, height, memory, 0, 0, SRCCOPY);
        BitBlt(state->reference, x, y, width, height, memory, 0, 0, SRCCOPY);
        SelectObject(memory, previous);
        DeleteObject(bitmap);
        DeleteDC(memory);
        ++*noise;
        return;
    }
    if (kind == 9 || kind == 10) {
        v9x_accel_text_operation(state, index, kind == 10);
        ++*texts;
        return;
    }
    /*
     * Decline noise, and the other ROPs and brushes. Most engines take only
     * the four ROPs above with a solid brush, so these go to the DIB Engine
     * there - and must still land the same pixels on both sides. The FX 5200
     * (NV34) takes them all on the engine (2026-12-07): a pattern brush is
     * its pattern object, so mono, colour and dithered brushes, and ROPs
     * that read the screen as their source, are compared here. The test
     * area starts at (8, 8) on a full-screen window, so a pattern aligned
     * to the screen and one aligned to the reference bitmap agree.
     */
    {
        static const BYTE mono_rows[16] = {
            0x80u, 0, 0x41u, 0, 0x22u, 0, 0x13u, 0,
            0x0fu, 0, 0xf1u, 0, 0xc3u, 0, 0x7eu, 0
        };
        int variant = (int)v9x_accel_random(10ul);
        DWORD code = PATINVERT;
        int source = 0;
        int source_x = 0;
        int source_y = 0;
        HBITMAP pattern = 0;

        width = 32 + (int)v9x_accel_random(96ul);
        height = 32 + (int)v9x_accel_random(80ul);
        x = (int)v9x_accel_random((DWORD)(V9X_ACCEL_WIDTH - width));
        y = (int)v9x_accel_random((DWORD)(V9X_ACCEL_HEIGHT - height));
        if (variant == 2 || variant == 3 || variant == 8) {
            /* A PATTERNMONO brush, coloured by the DC at draw time. */
            pattern = CreateBitmap(8, 8, 1, 1, mono_rows);
            brush = pattern != 0 ? CreatePatternBrush(pattern) : 0;
            SetTextColor(state->screen, v9x_accel_colors[3]);
            SetTextColor(state->reference, v9x_accel_colors[3]);
            SetBkColor(state->screen, color);
            SetBkColor(state->reference, color);
        } else if (variant == 4) {
            /* A colour pattern brush. */
            HDC memory = CreateCompatibleDC(state->screen);
            int cell;

            pattern = CreateCompatibleBitmap(state->screen, 8, 8);
            if (memory != 0 && pattern != 0) {
                HBITMAP previous = (HBITMAP)SelectObject(memory, pattern);

                for (cell = 0; cell < 64; ++cell) {
                    SetPixel(memory, cell & 7, cell >> 3,
                             v9x_accel_colors[(cell * 5 + (cell >> 3)) & 15]);
                }
                SelectObject(memory, previous);
            }
            if (memory != 0) {
                DeleteDC(memory);
            }
            brush = pattern != 0 ? CreatePatternBrush(pattern) : 0;
        } else if (variant == 5) {
            /* Not exact at 8 or 16 bpp: a dithered brush there. */
            brush = CreateSolidBrush(RGB(37, 91, 163));
        } else if (variant == 6) {
            brush = CreateHatchBrush(HS_DIAGCROSS, color);
        } else {
            brush = CreateSolidBrush(color);
        }
        if (brush == 0) {
            if (pattern != 0) {
                DeleteObject(pattern);
            }
            return;
        }
        if (variant == 1) {
            code = DSTINVERT;
        } else if (variant == 2 || variant == 4 || variant == 5 ||
                   variant == 6) {
            code = PATCOPY;
        } else if (variant == 7 || variant == 8 || variant == 9) {
            /* The screen as the source: SRCINVERT disjoint, PSDPxax
             * (B8h, pattern, source and destination) disjoint, SRCPAINT
             * overlapping by a few pixels down and right. */
            int half = V9X_ACCEL_WIDTH / 2;

            source = 1;
            width = 32 + (int)v9x_accel_random(64ul);
            height = 32 + (int)v9x_accel_random(48ul);
            if (variant == 9) {
                source_x = (int)v9x_accel_random(
                    (DWORD)(V9X_ACCEL_WIDTH - width - 16));
                source_y = (int)v9x_accel_random(
                    (DWORD)(V9X_ACCEL_HEIGHT - height - 16));
                x = source_x + 3 + (int)v9x_accel_random(12ul);
                y = source_y + 3 + (int)v9x_accel_random(12ul);
                code = SRCPAINT;
            } else {
                source_x = (int)v9x_accel_random((DWORD)(half - width));
                source_y = (int)v9x_accel_random(
                    (DWORD)(V9X_ACCEL_HEIGHT - height));
                x = half + (int)v9x_accel_random((DWORD)(half - width));
                y = (int)v9x_accel_random((DWORD)(V9X_ACCEL_HEIGHT - height));
                code = variant == 7 ? SRCINVERT : 0x00b8074aul;
            }
        }
        previous_screen = (HBRUSH)SelectObject(state->screen, brush);
        previous_reference = (HBRUSH)SelectObject(state->reference, brush);
        if (source) {
            BitBlt(state->screen, state->origin_x + x, state->origin_y + y,
                   width, height, state->screen,
                   state->origin_x + source_x, state->origin_y + source_y,
                   code);
            BitBlt(state->reference, x, y, width, height, state->reference,
                   source_x, source_y, code);
        } else {
            PatBlt(state->screen, state->origin_x + x, state->origin_y + y,
                   width, height, code);
            PatBlt(state->reference, x, y, width, height, code);
        }
        SelectObject(state->screen, previous_screen);
        SelectObject(state->reference, previous_reference);
        DeleteObject(brush);
        if (pattern != 0) {
            DeleteObject(pattern);
        }
        ++*noise;
    }
}


/*
 * One fill, measured.
 *
 * Everything else in this file compares the screen against a reference render
 * and reports *whether* they differ. That is the wrong instrument for a driver
 * that mis-addresses: it says the pixels are wrong without saying where they
 * went. This phase asks the only question that matters for that -
 * **where did the engine actually write?** - and it asks without assuming
 * anything about the background, because it snapshots the screen before and
 * after a single operation and diffs the two snapshots.
 *
 * Both snapshots are read the same way, so the 24-bpp readback that caused an
 * earlier false failure is harmless here: it is the same conversion on both
 * sides of the diff.
 *
 * A note on why one fill and not many: on hardware eight were enough to corrupt
 * the framebuffer beyond attribution. One keeps the answer readable.
 */
static DWORD v9x_accel_probe(HWND window, int screen_width,
                             int screen_height)
{
    /* Deliberately not at the origin, and not square: an offset, asymmetric
     * rectangle makes a transposed or scaled result obvious, where a square at
     * (0,0) would hide both. */
    const int probe_x = 64;
    const int probe_y = 48;
    const int probe_w = 96;
    const int probe_h = 32;

    HDC screen = GetDC(window);
    HDC before_dc = 0;
    HDC after_dc = 0;
    HBITMAP before_bm = 0;
    HBITMAP after_bm = 0;
    unsigned char *before_bits = 0;
    unsigned char *after_bits = 0;
    /*
     * The whole screen, not the comparison's 320x240 corner. The first run of
     * this probe on hardware reported nothing changed inside that corner while
     * the engine had accepted the fill - so where the write went is the
     * question, and a sampling window smaller than the screen cannot answer it.
     */
    DWORD stride = (DWORD)((screen_width * 3 + 3) & ~3);
    DWORD bytes = stride * (DWORD)screen_height;
    DWORD result = 0ul;

    if (screen == 0) {
        v9x_accel_write_text("ProbeError", "no-screen-dc");
        return 1ul;
    }
    before_dc = CreateCompatibleDC(screen);
    after_dc = CreateCompatibleDC(screen);
    before_bm = CreateCompatibleBitmap(screen, screen_width, screen_height);
    after_bm = CreateCompatibleBitmap(screen, screen_width, screen_height);
    before_bits = (unsigned char *)GlobalAlloc(GPTR, bytes);
    after_bits = (unsigned char *)GlobalAlloc(GPTR, bytes);
    if (before_dc == 0 || after_dc == 0 || before_bm == 0 || after_bm == 0 ||
        before_bits == 0 || after_bits == 0) {
        v9x_accel_write_text("ProbeError", "alloc");
        result = 2ul;
        goto done;
    }
    SelectObject(before_dc, before_bm);
    SelectObject(after_dc, after_bm);

    /* Snapshot, single fill, snapshot. */
    BitBlt(before_dc, 0, 0, screen_width, screen_height,
           screen, 0, 0, SRCCOPY);
    if (!v9x_accel_capture_size(before_dc, before_bm, before_bits,
                                screen_width, screen_height)) {
        v9x_accel_write_text("ProbeError", "capture-before");
        result = 3ul;
        goto done;
    }
    {
        HBRUSH brush = CreateSolidBrush(RGB(255, 0, 255));
        HBRUSH previous = (HBRUSH)SelectObject(screen, brush);

        PatBlt(screen, probe_x, probe_y, probe_w, probe_h, PATCOPY);
        SelectObject(screen, previous);
        DeleteObject(brush);
    }
    BitBlt(after_dc, 0, 0, screen_width, screen_height,
           screen, 0, 0, SRCCOPY);
    if (!v9x_accel_capture_size(after_dc, after_bm, after_bits,
                                screen_width, screen_height)) {
        v9x_accel_write_text("ProbeError", "capture-after");
        result = 4ul;
        goto done;
    }

    /* Bounding box of every pixel that changed, in the sampled region's own
     * coordinates. GetDIBits handed back a bottom-up DIB, so row 0 of the
     * buffer is the bottom of the region and y is flipped on the way out. */
    {
        long min_x = -1l, min_y = -1l, max_x = -1l, max_y = -1l;
        DWORD changed = 0ul;
        int row;
        int col;

        for (row = 0; row < screen_height; ++row) {
            const unsigned char *a = before_bits + (DWORD)row * stride;
            const unsigned char *b = after_bits + (DWORD)row * stride;

            for (col = 0; col < screen_width; ++col) {
                if (a[col * 3] != b[col * 3] ||
                    a[col * 3 + 1] != b[col * 3 + 1] ||
                    a[col * 3 + 2] != b[col * 3 + 2]) {
                    long y = (long)(screen_height - 1 - row);

                    ++changed;
                    if (min_x < 0l || col < min_x) { min_x = col; }
                    if (max_x < 0l || col > max_x) { max_x = col; }
                    if (min_y < 0l || y < min_y) { min_y = y; }
                    if (max_y < 0l || y > max_y) { max_y = y; }
                }
            }
        }
        v9x_accel_write_uint("ProbeRequestedX", (DWORD)probe_x);
        v9x_accel_write_uint("ProbeRequestedY", (DWORD)probe_y);
        v9x_accel_write_uint("ProbeRequestedW", (DWORD)probe_w);
        v9x_accel_write_uint("ProbeRequestedH", (DWORD)probe_h);
        v9x_accel_write_uint("ProbeChangedPixels", changed);
        v9x_accel_write_uint("ProbeExpectedPixels",
                             (DWORD)(probe_w * probe_h));
        if (changed == 0ul) {
            v9x_accel_write_text("ProbeActual", "nothing-changed");
        } else {
            v9x_accel_write_uint("ProbeActualX0", (DWORD)min_x);
            v9x_accel_write_uint("ProbeActualY0", (DWORD)min_y);
            v9x_accel_write_uint("ProbeActualX1", (DWORD)max_x);
            v9x_accel_write_uint("ProbeActualY1", (DWORD)max_y);
            v9x_accel_write_uint("ProbeActualW", (DWORD)(max_x - min_x + 1l));
            v9x_accel_write_uint("ProbeActualH", (DWORD)(max_y - min_y + 1l));
        }
    }

done:
    if (before_bits != 0) { GlobalFree((HGLOBAL)before_bits); }
    if (after_bits != 0) { GlobalFree((HGLOBAL)after_bits); }
    if (before_dc != 0) { DeleteDC(before_dc); }
    if (after_dc != 0) { DeleteDC(after_dc); }
    if (before_bm != 0) { DeleteObject(before_bm); }
    if (after_bm != 0) { DeleteObject(after_bm); }
    ReleaseDC(window, screen);
    return result;
}
static int v9x_accel_compare(V9X_ACCEL_STATE *state, long *difference)
{
    BitBlt(state->capture, 0, 0, V9X_ACCEL_WIDTH, V9X_ACCEL_HEIGHT,
           state->screen, state->origin_x, state->origin_y, SRCCOPY);
    if (!v9x_accel_capture(state->capture, state->capture_bitmap,
                           state->screen_bits) ||
        !v9x_accel_capture(state->reference, state->reference_bitmap,
                           state->reference_bits)) {
        *difference = -2l;
        return 0;
    }
    *difference = v9x_accel_first_difference(state->screen_bits,
                                            state->reference_bits,
                                            v9x_accel_dib_bytes());
    return *difference < 0l;
}

/* The shell clips masks at arbitrary bit offsets. In particular a 28-pixel
 * strip starting at bit 7 crosses both byte and dword boundaries. */
static int v9x_accel_icon_pixels(V9X_ACCEL_STATE *state, long *difference)
{
    BYTE bits[32 * 8];
    HDC source = CreateCompatibleDC(state->screen);
    HBITMAP mask;
    HGDIOBJ original;
    HICON icon = LoadIconA(0, IDI_APPLICATION);
    HBITMAP colour = 0;
    int index, passed;

    for (index = 0; index < sizeof(bits); ++index)
        bits[index] = (BYTE)((index * 213) ^ (index >> 1));
    mask = CreateBitmap(64, 32, 1, 1, bits);
    original = source && mask ? SelectObject(source, mask) : 0;
    passed = original != 0 && icon != 0;
    for (index = 0; passed && index < 3; ++index) {
        int side;
        for (side = 0; side < 2; ++side) {
            HDC dc = side ? state->reference : state->screen;
            int x = 20 + (side ? 0 : state->origin_x);
            int y = 20 + (side ? 0 : state->origin_y);
            if (index == 2) {
                passed = DrawIcon(dc, x, y, icon) && passed;
            } else {
                COLORREF text = SetTextColor(dc, RGB(0, 0, 0));
                COLORREF back = SetBkColor(dc, RGB(255, 255, 255));
                passed = BitBlt(dc, x, y, 28, 19, source, 7, 3,
                                index ? MERGEPAINT : SRCAND) && passed;
                SetTextColor(dc, text);
                SetBkColor(dc, back);
            }
        }
        passed = passed && v9x_accel_compare(state, difference);
    }
    /* A native-colour source with odd width and an odd source X exercises
     * the final half-dword of an RGB565 scratch row. */
    if (passed) {
        colour = CreateCompatibleBitmap(state->screen, 32, 24);
        passed = colour && SelectObject(source, colour);
        if (passed) {
            int x, y;
            for (y = 0; y < 24; ++y)
                for (x = 0; x < 32; ++x)
                    SetPixel(source, x, y, RGB(x * 7, y * 11, x * 3 + y));
            passed = BitBlt(state->screen, state->origin_x + 20, state->origin_y + 20,
                            29, 21, source, 3, 3, SRCINVERT) &&
                     BitBlt(state->reference, 20, 20, 29, 21, source, 3, 3, SRCINVERT) &&
                     v9x_accel_compare(state, difference);
        }
    }
    if (original)
        SelectObject(source, original);
    if (colour)
        DeleteObject(colour);
    if (source)
        DeleteDC(source);
    if (mask)
        DeleteObject(mask);
    return passed;
}

/* At RGB565 this logical solid colour becomes an 8x8 dither tile. Check
 * the phase with a nonzero brush origin and an off-grid rectangle. */
static int v9x_accel_pattern_xor(V9X_ACCEL_STATE *state, long *difference)
{
    HBRUSH brush = CreateSolidBrush(RGB(40, 90, 160));
    int side, ok = brush != 0;

    for (side = 0; ok && side < 2; ++side) {
        HDC dc = side ? state->reference : state->screen;
        int x = side ? 0 : state->origin_x;
        int y = side ? 0 : state->origin_y;
        POINT previous;
        HGDIOBJ original;

        /* Restore the DC exactly as it was for the remaining GDI checks. */
        if (!SetBrushOrgEx(dc, x + 3, y + 5, &previous)) {
            ok = 0;
            break;
        }
        original = SelectObject(dc, brush);
        ok = original && PatBlt(dc, x + 7, y + 13, 61, 43, PATINVERT);
        SetBrushOrgEx(dc, previous.x, previous.y, 0);
        if (original)
            SelectObject(dc, original);
    }
    if (brush)
        DeleteObject(brush);
    return ok && v9x_accel_compare(state, difference);
}

static int v9x_accel_read_stats(HDC screen, V9X_GDI_STATS *stats)
{
    V9X_DCICMD command;
    unsigned char *bytes = (unsigned char *)stats;
    unsigned index;

    for (index = 0u; index < sizeof(V9X_GDI_STATS); ++index) {
        bytes[index] = 0u;
    }
    command.dwCommand = V9X_GDIGETSTATS;
    command.dwParam1 = 0ul;
    command.dwParam2 = 0ul;
    command.dwVersion = V9X_DD_VERSION;
    command.dwReserved = 0ul;
    if (ExtEscape(screen, V9X_DCICOMMAND, sizeof(command),
                  (LPCSTR)&command, sizeof(V9X_GDI_STATS),
                  (LPSTR)stats) <= 0) {
        return 0;
    }
    return stats->dwSize == sizeof(V9X_GDI_STATS);
}

static int v9x_accel_arm_fault(HDC screen, DWORD count)
{
    V9X_DCICMD command;

    command.dwCommand = V9X_GDIFAULTINJECT;
    command.dwParam1 = count;
    command.dwParam2 = 0ul;
    command.dwVersion = V9X_DD_VERSION;
    command.dwReserved = 0ul;
    return ExtEscape(screen, V9X_DCICOMMAND, sizeof(command),
                     (LPCSTR)&command, 0, 0) > 0;
}

static void v9x_accel_report_stats(const V9X_GDI_STATS *stats)
{
    v9x_accel_write_uint("Advertised", stats->advertised);
    v9x_accel_write_uint("Enabled", stats->enabled);
    v9x_accel_write_uint("EngineType", stats->engine_type);
    v9x_accel_write_uint("Threshold", stats->threshold);
    v9x_accel_write_uint("Calls", stats->calls);
    v9x_accel_write_uint("Declines", stats->declines);
    v9x_accel_write_uint("Fills", stats->fills);
    v9x_accel_write_uint("Copies", stats->copies);
    v9x_accel_write_uint("IdleTimeouts", stats->idle_timeouts);
    v9x_accel_write_uint("FifoTimeouts", stats->fifo_timeouts);
    v9x_accel_write_uint("Resets", stats->resets);
    v9x_accel_write_uint("Poisoned", stats->poisoned);
    v9x_accel_write_uint("FaultInjectRemaining", stats->fault_inject);
    v9x_accel_write_uint("Drains", stats->drains);
    v9x_accel_write_uint("DeclineDisabled", stats->decline_disabled);
    v9x_accel_write_uint("DeclinePoisoned", stats->decline_poisoned);
    v9x_accel_write_uint("DeclineNotScreen", stats->decline_not_screen);
    v9x_accel_write_uint("DeclineBusy", stats->decline_busy);
    v9x_accel_write_uint("DeclinePaletteXlat", stats->decline_palette_xlat);
    v9x_accel_write_uint("DeclineDepth", stats->decline_depth);
    v9x_accel_write_uint("DeclineRop", stats->decline_rop);
    v9x_accel_write_uint("DeclineGeometry", stats->decline_geometry);
    v9x_accel_write_uint("DeclineOverlap", stats->decline_overlap);
    v9x_accel_write_uint("DeclineThreshold", stats->decline_threshold);
    v9x_accel_write_uint("DeclineEngine", stats->decline_engine);
    v9x_accel_write_uint("DeclineUpload", stats->decline_upload);
    v9x_accel_write_uint("Uploads", stats->uploads);
    v9x_accel_write_hex("UploadRejectMask", stats->upload_reject_mask);
    v9x_accel_write_hex("UploadRejectDetail", stats->upload_reject_detail);
    v9x_accel_write_hex("LastBase", stats->last_base);
    v9x_accel_write_uint("LastPitch", stats->last_pitch);
    v9x_accel_write_hex("LastStatusEntry", stats->last_status_entry);
    v9x_accel_write_hex("LastStatusIssued", stats->last_status_issued);
    v9x_accel_write_hex("LastCR50", stats->last_cr50);
    v9x_accel_write_hex("LastCR6A", stats->last_cr6a);
    v9x_accel_write_hex("LastCR51", stats->last_cr51);
    v9x_accel_write_hex("LastCR31", stats->last_cr31);
    v9x_accel_write_uint("LastRop256", stats->last_rop256);
    v9x_accel_write_uint("LastColor", stats->last_color);
    v9x_accel_write_uint("LastBrushFlags", stats->last_brush_flags);
    v9x_accel_write_uint("LastBrushBpp", stats->last_brush_bpp);
    v9x_accel_write_uint("LastBrushStyle", stats->last_brush_style);
    v9x_accel_write_uint("LastBpp", stats->last_bpp);
    v9x_accel_write_hex("LastAdvFunc", stats->last_advfunc);
    v9x_accel_write_uint("AdvFuncRestores", stats->advfunc_restores);
    v9x_accel_write_uint("TextCalls", stats->text_calls);
    v9x_accel_write_uint("TextDeclines", stats->text_declines);
    v9x_accel_write_uint("TextAccepted", stats->text_accepted);
    v9x_accel_write_uint("TextBitmaps", stats->text_bitmaps);
    v9x_accel_write_uint("TextOrects", stats->text_orects);
    v9x_accel_write_uint("TextFallbacks", stats->text_fallbacks);
    v9x_accel_write_hex("TextRejectMask", stats->text_reject_mask);
    v9x_accel_write_hex("TextLastShape", stats->text_last_shape);
    v9x_accel_write_uint("Sync", stats->sync);
    v9x_accel_write_uint("SyncTimeouts", stats->sync_timeouts);
}

/* ------------------------------------------------------------------------
 * /soak: a window drag and scroll pass.
 *
 * What this is NOT, and why, because the gap matters more than the coverage:
 *
 * A copy makes the engine READ the framebuffer, so a software cursor sitting
 * over the source rectangle is part of the pixels it copies, and an exclusion
 * covering only the destination leaves that cursor to be duplicated into the
 * destination. The reference driver keeps a separate B_SWCursorExcludeUnion for
 * exactly this (98DDK\src\display\mini\s3v\S3BLT.ASM), and this driver had
 * only the destination form until build 002 fixed it.
 *
 * An automated check for that was written, and then measured to be vacuous: a
 * driver deliberately built to exclude only the destination passed it 40 out of
 * 40 iterations. It was removed rather than kept, and the reason it cannot work
 * is worth recording, because it is a property of the cursor contract rather
 * than a shortage of effort:
 *
 *   Every way a Win32 application can read the screen goes through GDI, GDI
 *   goes through the DIB Engine, and the DIB Engine announces framebuffer
 *   access through deBeginAccess - which lifts the software cursor before the
 *   read happens. The readback therefore never contains the cursor, whatever
 *   the driver did or did not exclude, so no comparison built on a readback can
 *   tell a correct exclusion from a missing one.
 *
 * So the cursor-over-source case has no automated coverage in this project. It
 * rests on the reference driver's authority for the shape of the fix, and on
 * somebody looking at a screen for confirmation. Saying so is better than a
 * green check that means nothing.
 *
 * What remains here is the soak the rollout plan asks for: volume through
 * USER's own screen-to-screen copy paths with the pointer kept on the window
 * being moved, checked for survival and for the desktop still rendering
 * afterwards.
 * ------------------------------------------------------------------------ */

#define V9X_SOAK_DRAGS              60

/*
 * Clipped drawing, which PLAN.md's Phase 5 exit gate names and which nothing
 * here covered until now.
 *
 * The argument for not covering it was that GDI clips before the driver sees a
 * blit, so the driver never receives a rectangle it could mishandle. That is an
 * argument rather than a measurement, and it is also not quite what happens: a
 * blit straddling a multi-rectangle clip region is *split*, and the driver
 * receives one call per piece. Those pieces are what this exercises.
 *
 * The region is two disjoint rectangles with a gap between them, so a fill drawn
 * across all three areas must come back as two painted bands with the original
 * contents surviving in between. Both DCs get the same region, so the reference
 * clips identically and the comparison is about the driver's handling of the
 * pieces rather than about clipping itself.
 *
 * Two things this has to avoid being vacuous about, both checked by the caller:
 * the pieces must stay above the accelerated pixel threshold - hence bands 140
 * wide rather than a few pixels - and the pass must be shown to have produced
 * accelerated operations rather than declines.
 *
 * The clip region is deselected before any readback: the comparison reads
 * through the same DC, and a region left selected would clip the readback too
 * and hide exactly what it is meant to inspect.
 */
#define V9X_CLIP_BAND_WIDTH   140
#define V9X_CLIP_OPERATIONS    24

static int v9x_accel_clipped_pass(V9X_ACCEL_STATE *state, DWORD *operations,
                                  long *difference)
{
    HRGN left = CreateRectRgn(state->origin_x,
                              state->origin_y,
                              state->origin_x + V9X_CLIP_BAND_WIDTH,
                              state->origin_y + V9X_ACCEL_HEIGHT);
    HRGN right = CreateRectRgn(state->origin_x + V9X_ACCEL_WIDTH -
                                   V9X_CLIP_BAND_WIDTH,
                               state->origin_y,
                               state->origin_x + V9X_ACCEL_WIDTH,
                               state->origin_y + V9X_ACCEL_HEIGHT);
    /* The reference DC has no window margin, so its region is the same two
     * bands translated to the bitmap's own origin. */
    HRGN reference_left = CreateRectRgn(0, 0, V9X_CLIP_BAND_WIDTH,
                                        V9X_ACCEL_HEIGHT);
    HRGN reference_right = CreateRectRgn(
        V9X_ACCEL_WIDTH - V9X_CLIP_BAND_WIDTH, 0, V9X_ACCEL_WIDTH,
        V9X_ACCEL_HEIGHT);
    int ok = 0;
    DWORD index;

    *operations = 0ul;
    if (left == 0 || right == 0 || reference_left == 0 ||
        reference_right == 0) {
        goto done;
    }
    CombineRgn(left, left, right, RGN_OR);
    CombineRgn(reference_left, reference_left, reference_right, RGN_OR);
    SelectClipRgn(state->screen, left);
    SelectClipRgn(state->reference, reference_left);

    for (index = 0ul; index < V9X_CLIP_OPERATIONS; ++index) {
        HBRUSH brush = CreateSolidBrush(
            v9x_accel_colors[v9x_accel_random(16ul)]);
        HBRUSH previous_screen = (HBRUSH)SelectObject(state->screen, brush);
        HBRUSH previous_reference = (HBRUSH)SelectObject(state->reference,
                                                        brush);
        int height = 40 + (int)v9x_accel_random(80ul);
        int y = (int)v9x_accel_random((DWORD)(V9X_ACCEL_HEIGHT - height));

        /* Full width, so every operation straddles both bands and the gap. */
        if ((index & 1u) == 0u) {
            PatBlt(state->screen, state->origin_x, state->origin_y + y,
                   V9X_ACCEL_WIDTH, height, PATCOPY);
            PatBlt(state->reference, 0, y, V9X_ACCEL_WIDTH, height, PATCOPY);
        } else {
            int source_y = (int)v9x_accel_random(
                (DWORD)(V9X_ACCEL_HEIGHT - height));

            BitBlt(state->screen, state->origin_x, state->origin_y + y,
                   V9X_ACCEL_WIDTH, height, state->screen,
                   state->origin_x, state->origin_y + source_y, SRCCOPY);
            BitBlt(state->reference, 0, y, V9X_ACCEL_WIDTH, height,
                   state->reference, 0, source_y, SRCCOPY);
        }
        SelectObject(state->screen, previous_screen);
        SelectObject(state->reference, previous_reference);
        DeleteObject(brush);
        ++*operations;
    }

    SelectClipRgn(state->screen, 0);
    SelectClipRgn(state->reference, 0);
    ok = v9x_accel_compare(state, difference);

done:
    if (left != 0) { DeleteObject(left); }
    if (right != 0) { DeleteObject(right); }
    if (reference_left != 0) { DeleteObject(reference_left); }
    if (reference_right != 0) { DeleteObject(reference_right); }
    return ok;
}

static void v9x_soak_drag_window(HWND window, DWORD drags)
{
    int screen_width = GetSystemMetrics(SM_CXSCREEN);
    int screen_height = GetSystemMetrics(SM_CYSCREEN);
    int width = 320;
    int height = 240;
    DWORD index;

    if (screen_width < width + 8 || screen_height < height + 8) {
        return;
    }
    for (index = 0ul; index < drags; ++index) {
        int x = (int)v9x_accel_random((DWORD)(screen_width - width));
        int y = (int)v9x_accel_random((DWORD)(screen_height - height));
        HDC client;

        /* Keep the pointer on the window being moved, which is what a real
         * drag does and what puts the cursor over the source of USER's copy. */
        SetCursorPos(x + width / 2, y + height / 2);
        SetWindowPos(window, HWND_TOP, x, y, width, height, SWP_NOZORDER);
        client = GetDC(window);
        if (client != 0) {
            ScrollWindow(window, 0, 16, 0, 0);
            ScrollWindow(window, 12, 0, 0, 0);
            ReleaseDC(window, client);
        }
    }
}

static DWORD v9x_accel_run(HWND window)
{
    V9X_ACCEL_STATE state;
    V9X_GDI_STATS stats;
    V9X_GDI_STATS before;
    RECT client;
    DWORD fills = 0ul;
    DWORD copies = 0ul;
    DWORD overlaps = 0ul;
    DWORD texts = 0ul;
    DWORD noise = 0ul;
    DWORD compares = 0ul;
    long difference = -1l;
    int screen_bpp;
    int accelerated_depth;
    int index;
    int stats_ok;
    int compared_ok = 1;
    const char *error = 0;

    for (index = 0; index < (int)sizeof(state); ++index) {
        ((unsigned char *)&state)[index] = 0u;
    }
    GetClientRect(window, &client);
    if (client.right < V9X_ACCEL_WIDTH + V9X_ACCEL_MARGIN * 2 ||
        client.bottom < V9X_ACCEL_HEIGHT + V9X_ACCEL_MARGIN * 2) {
        v9x_accel_write_text("Result", "FAIL");
        v9x_accel_write_text("Error", "client-too-small");
        v9x_accel_write_uint("ClientWidth", (DWORD)client.right);
        v9x_accel_write_uint("ClientHeight", (DWORD)client.bottom);
        return 4ul;
    }
    state.origin_x = V9X_ACCEL_MARGIN;
    state.origin_y = V9X_ACCEL_MARGIN;
    state.window = window;
    state.screen = GetDC(window);
    if (state.screen == 0) {
        v9x_accel_write_text("Result", "FAIL");
        v9x_accel_write_text("Error", "no-window-dc");
        return 4ul;
    }
    screen_bpp = GetDeviceCaps(state.screen, BITSPIXEL) *
                 GetDeviceCaps(state.screen, PLANES);
    v9x_accel_write_uint("ScreenBpp", (DWORD)screen_bpp);

    state.reference = CreateCompatibleDC(state.screen);
    state.reference_bitmap = CreateCompatibleBitmap(state.screen,
                                                   V9X_ACCEL_WIDTH,
                                                   V9X_ACCEL_HEIGHT);
    state.capture = CreateCompatibleDC(state.screen);
    state.capture_bitmap = CreateCompatibleBitmap(state.screen,
                                                 V9X_ACCEL_WIDTH,
                                                 V9X_ACCEL_HEIGHT);
    state.screen_bits = (unsigned char *)VirtualAlloc(
        0, v9x_accel_dib_bytes(), MEM_COMMIT, PAGE_READWRITE);
    state.reference_bits = (unsigned char *)VirtualAlloc(
        0, v9x_accel_dib_bytes(), MEM_COMMIT, PAGE_READWRITE);
    if (state.reference == 0 || state.reference_bitmap == 0 ||
        state.capture == 0 || state.capture_bitmap == 0 ||
        state.screen_bits == 0 || state.reference_bits == 0) {
        error = "setup-failed";
    } else {
        SelectObject(state.reference, state.reference_bitmap);
        SelectObject(state.capture, state.capture_bitmap);
    }

    if (error == 0) {
        /*
         * Both sides start from the same known contents, so a mismatch is
         * always attributable to an operation in this run and not to whatever
         * was on the desktop.
         */
        PatBlt(state.screen, state.origin_x, state.origin_y, V9X_ACCEL_WIDTH,
               V9X_ACCEL_HEIGHT, BLACKNESS);
        PatBlt(state.reference, 0, 0, V9X_ACCEL_WIDTH, V9X_ACCEL_HEIGHT,
               BLACKNESS);
        /* /noescape: a foreign display driver has no V9X escape. The fill and
         * readback loop still runs, which is the point on a machine whose
         * lock is being blamed on one driver or the other. */
        stats_ok = v9x_accel_no_escape ? 1
                 : v9x_accel_read_stats(state.screen, &before);
        if (!stats_ok) {
            error = "escape-rejected";
        }
    }

    if (error == 0) {
        for (index = 0; index < (int)v9x_accel_op_limit; ++index) {
            /*
             * Progress, flushed to disk every operation. Added 2026-09-06
             * after this phase hard-locked a physical Trio64 twice with no
             * record of how far it got; the cost is a file write per
             * operation on a run whose timing is not the measurement.
             */
            v9x_accel_write_uint("Progress", (DWORD)index);
            WritePrivateProfileStringA(0, 0, 0, V9X_ACCEL_PATH);
            v9x_accel_operation(&state, index, &fills, &copies, &overlaps,
                                &texts, &noise);
            if ((index + 1) % V9X_ACCEL_COMPARE_EVERY == 0 &&
                !v9x_accel_no_compare) {
                ++compares;
                if (!v9x_accel_compare(&state, &difference)) {
                    compared_ok = 0;
                    v9x_accel_write_uint("MismatchOperation",
                                         (DWORD)(index + 1));
                    break;
                }
            }
        }
    }

    if (v9x_accel_no_escape) {
        /* No counters to judge; the verdict is the comparison and the fact
         * that the machine is still here to write it. */
        v9x_accel_write_uint("Operations", (DWORD)index);
        v9x_accel_write_uint("Comparisons", compares);
        v9x_accel_write_text("Compared", compared_ok ? "PASS" : "FAIL");
        v9x_accel_write_text("Result",
                             (error == 0 && compared_ok) ? "PASS" : "FAIL");
        if (error != 0) {
            v9x_accel_write_text("Error", error);
        }
        WritePrivateProfileStringA(0, 0, 0, V9X_ACCEL_PATH);
        return (error == 0 && compared_ok) ? 0ul : 5ul;
    }

    if (error == 0 && !v9x_accel_read_stats(state.screen, &stats)) {
        error = "escape-rejected-after";
    }

    if (error == 0) {
        v9x_accel_report_stats(&stats);
        /*
         * The driver's counters are DGROUP statics with no per-Enable reset,
         * so they accumulate over a whole session - a second /accel run in one
         * boot, or a live mode switch between two runs, reads the first run's
         * totals as well as its own. The absolutes above are what the
         * zero-counter check uses (0 against non-0 is unambiguous either way);
         * these deltas are what a human comparing two runs needs.
         */
        v9x_accel_write_uint("CallsDelta", stats.calls - before.calls);
        v9x_accel_write_uint("FillsDelta", stats.fills - before.fills);
        v9x_accel_write_uint("CopiesDelta", stats.copies - before.copies);
        v9x_accel_write_uint("DeclineRopDelta",
                             stats.decline_rop - before.decline_rop);
        v9x_accel_write_uint("DeclinesDelta",
                             stats.declines - before.declines);
        v9x_accel_write_uint("DrainsDelta", stats.drains - before.drains);
        v9x_accel_write_uint("UploadsDelta", stats.uploads - before.uploads);
        v9x_accel_write_uint("DeclineUploadDelta",
                             stats.decline_upload - before.decline_upload);
        v9x_accel_write_uint("TextCallsDelta",
                             stats.text_calls - before.text_calls);
        v9x_accel_write_uint("TextAcceptedDelta",
                             stats.text_accepted - before.text_accepted);
        v9x_accel_write_uint("TextBitmapsDelta",
                             stats.text_bitmaps - before.text_bitmaps);
        v9x_accel_write_uint("TextOrectsDelta",
                             stats.text_orects - before.text_orects);
        v9x_accel_write_uint("TextFallbacksDelta",
                             stats.text_fallbacks - before.text_fallbacks);
        v9x_accel_write_uint("Operations", (DWORD)index);
        v9x_accel_write_uint("FillOperations", fills);
        v9x_accel_write_uint("CopyOperations", copies);
        v9x_accel_write_uint("OverlapOperations", overlaps);
        v9x_accel_write_uint("TextOperations", texts);
        v9x_accel_write_uint("NoiseOperations", noise);
        v9x_accel_write_uint("Comparisons", compares);
        v9x_accel_write_text("Compared", compared_ok ? "PASS" : "FAIL");
        if (!compared_ok) {
            if (difference >= 0l) {
                v9x_accel_report_mismatch(&state, difference);
            }
            error = difference == -2l ? "getdibits-failed" : "pixel-mismatch";
        }
    }

    /*
     * The anti-vacuous-pass check, and the single most important line here.
     *
     * A primitive that the build advertises and the configuration enabled must
     * have fired. Without this the whole comparison above can pass while every
     * operation quietly took the decline path - the failure mode this file
     * exists to make impossible.
     *
     * Conditioned on the depth, and that condition was measured rather than
     * anticipated. Run with GdiAccelFill=1 on a 1024x768x32 desktop this check
     * fired and the run failed, on a driver that was behaving perfectly: the
     * S3 primitives serve 8 and 16 bpp only, so at 32 bpp every fill is
     * declined at the depth gate by design (DeclineDepth=669 said so plainly).
     * Left unconditioned, every 32-bpp mode in the mode matrix would fail from
     * build 001 onward.
     *
     * The check is not weakened by this: it still runs in every mode the
     * primitives can actually serve, which is eight of the S3 family's eleven.
     * What it must never do is skip silently, so the depth it decided on is
     * reported either way.
     */
    /*
     * One predicate for both of the checks below, because they depend on the
     * same thing and gating them differently produced two false positives at
     * 32 bpp on a driver that was behaving perfectly. The S3 primitives serve
     * 8 and 16 bpp only; above that every operation is declined at the depth
     * gate, so no primitive can fire and no bounded wait can run. The MGA's
     * also serve 32 bpp, and leaving it out skipped all three checks there
     * on a driver that was drawing on the engine (2026-10-09). The FX 5200's
     * (NV34) serve 32 bpp as well (gdi_accel.c's depth gate, 2026-12-06), and
     * the GT218's and G96's (NV50) since 2026-12-30.
     */
    accelerated_depth = screen_bpp == 8 || screen_bpp == 16 ||
        (screen_bpp == 32 &&
         (stats.engine_type == V9X_DD_ENGINE_TYPE_MGA ||
          stats.engine_type == V9X_DD_ENGINE_TYPE_NV34 ||
          stats.engine_type == V9X_DD_ENGINE_TYPE_NV50 ||
          stats.engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN75));
    if (error == 0) {
        int serviceable = accelerated_depth;

        v9x_accel_write_uint("ZeroCounterChecked", serviceable ? 1ul : 0ul);
        if (!serviceable) {
            v9x_accel_write_text("ZeroCounterSkipped",
                                 "depth-not-accelerated");
        } else if ((stats.enabled & V9X_GDI_PRIM_FILL) != 0ul &&
                   stats.fills == before.fills) {
            error = "fill-enabled-but-never-fired";
        } else if ((stats.enabled & V9X_GDI_PRIM_COPY) != 0ul &&
                   stats.copies == before.copies) {
            error = "copy-enabled-but-never-fired";
        } else if ((stats.enabled & V9X_GDI_PRIM_OVERLAP) != 0ul &&
                   stats.decline_overlap != before.decline_overlap) {
            /*
             * With overlap enabled the mirror claim inverts: no overlapping
             * copy should be declined for overlapping. If any was, the gate is
             * still refusing what this build says it accelerates, and the
             * eight directions the generator walks are not being exercised on
             * the engine at all - the comparison would pass on the DIB
             * Engine's own work and prove nothing about the direction logic.
             */
            error = "overlap-enabled-but-still-declined";
        } else if ((stats.enabled & V9X_GDI_PRIM_COPY) != 0ul &&
                   (stats.enabled & V9X_GDI_PRIM_OVERLAP) == 0ul &&
                   stats.decline_overlap == before.decline_overlap) {
            /*
             * The mirror of the check above, and it matters for the same
             * reason. A build with copy on and overlap off claims two things:
             * that disjoint copies are accelerated, and that overlapping ones
             * are not. This run issues both deliberately, so if no overlapping
             * copy was declined then either the generator stopped producing
             * them or the gate stopped catching them - and the second would
             * mean an overlapping copy running on an engine that has not been
             * told which corner to start from.
             */
            error = "overlap-declines-never-exercised";
        } else if ((stats.enabled & V9X_GDI_PRIM_UPLOAD) != 0ul &&
                   stats.uploads == before.uploads) {
            /*
             * Build 004's claim, in the same shape as the three above: with
             * upload on, the monochrome memory-source operations this run
             * issues must reach the engine. The first enabled build declined
             * every one of them and still reported PASS, because the pixels
             * were right - the DIB Engine had drawn them.
             */
            error = "upload-enabled-but-never-fired";
        } else if (stats.enabled != 0ul &&
                   stats.decline_upload == before.decline_upload) {
            /*
             * The mirror, and it holds whether upload is on or off. Off, every
             * memory-source operation declines here; on, the colour-source ones
             * still do, because build 004 accelerates monochrome only. Either
             * way the count must move, or the generator has stopped issuing
             * memory-source work and neither claim above is being tested.
             *
             * `enabled != 0` is load-bearing, not defensive. On a family with
             * no GDI primitive every operation declines at the first gate and
             * no per-reason counter past it ever moves - so without this the
             * check would fail on every non-S3 family while it behaves exactly as
             * designed. The three checks above self-gate the same way, through
             * their own `enabled &` test.
             */
            error = "upload-declines-never-exercised";
        } else if ((stats.enabled & V9X_GDI_PRIM_UPLOAD) != 0ul &&
                   (stats.upload_reject_mask & ~0x0011ul) != 0ul) {
            /*
             * Only two reject reasons are legitimate with upload enabled: bit 0
             * (an upload was accepted) and bit 4 (a colour source refused for
             * not being 1 bpp). Any other bit means the dispatcher is refusing
             * monochrome work for a reason this build does not intend.
             *
             * This is the check that would have shortened today: bit 8 was set
             * on every run while the pixel comparison passed, because the
             * source address was computed from the wrong struct offset and the
             * DIB Engine quietly did the work instead. The counters said the
             * stage refused it; nothing said that was wrong.
             */
            error = "upload-unexpected-reject-reason";
        } else if ((stats.enabled & V9X_GDI_PRIM_TEXT) != 0ul &&
                   stats.text_bitmaps == before.text_bitmaps) {
            /*
             * Build 005's claim, same shape: with text on, the strings this
             * run draws must reach the engine as bitmaps. A build whose ordinal
             * 14 declined everything would pass the comparison on the DIB
             * Engine's own rendering.
             */
            error = "text-enabled-but-never-fired";
        } else if ((stats.enabled & V9X_GDI_PRIM_TEXT) != 0ul &&
                   stats.text_fallbacks != before.text_fallbacks) {
            /*
             * A fallback is the dispatcher noticing that a callback could not
             * draw and having the DIB Engine redraw the string. The pixels
             * are right when that happens, which is exactly why it has to be
             * asserted on: nothing this run draws is meant to need it, so any
             * fallback is a callback refusing work this build claims to do.
             */
            error = "text-fell-back-to-software";
        } else if ((stats.enabled & V9X_GDI_PRIM_TEXT) != 0ul &&
                   (stats.text_reject_mask & ~before.text_reject_mask &
                    ~0x0015ul) != 0ul) {
            /*
             * Three reject reasons are legitimate with text enabled: bit 0 (a
             * bitmap was expanded), bit 2 (an extent call, which GDI issues
             * for every string it measures) and bit 4 (a destination that is
             * not the screen - this run's own reference bitmap). Any other bit
             * newly set during this run is text being refused for a reason
             * this build does not intend.
             *
             * Newly set, because the mask accumulates over the session and the
             * desktop sets bit 12 on its own before any run starts: the first
             * Trio64 guest boot fell back seven strings for a negative origin
             * during startup, correctly, and this check then failed a run whose
             * every string had been expanded. The fallback delta check above is
             * what watches this run's own callbacks.
             */
            error = "text-unexpected-reject-reason";
        }
    }
    /*
     * Ordinal 14 has to have been reached, whatever is enabled - the same
     * claim dispatcher-never-called makes for ordinal 1. This run draws text
     * on every family; if the count did not move, GDI is not routing text
     * through the driver's ExtTextOut and no text check above means anything.
     */
    if (error == 0 && stats.text_calls <= before.text_calls) {
        error = "text-dispatcher-never-called";
    }

    /*
     * A poison this run did not ask for is a failure, and nothing was checking.
     *
     * The driver's counters do not reset per Enable, and the mode matrix runs
     * the original V9XGDI smoke phase in the same boot before this one - so
     * `stats.fills` can be non-zero because of work that happened before this
     * run started. Comparing against `before` above is what makes the
     * zero-counter check about *this* run; comparing against zero let the
     * earlier phase satisfy it.
     *
     * That is not hypothetical. On the Trio64 at its three largest modes a real
     * uninjected bounded wait expired during the smoke phase, latched the
     * poison, and turned acceleration off for the rest of the boot. This run
     * then performed 500 operations with every one of them declining at the
     * first gate, and passed - because `fills` was non-zero from before, and
     * because being poisoned is a legitimate state nobody had asserted against.
     * Two holes, one of which hid a driver defect.
     */
    if (error == 0 && before.poisoned != 0ul) {
        error = "poisoned-before-run";
    }
    if (error == 0 && stats.poisoned != 0ul) {
        error = "poisoned-during-run";
    }
    /*
     * And the check that still means something when nothing is enabled, which
     * is every default build 000: the dispatcher has to have been reached. If
     * ordinal 1 were not actually ours, five hundred blits would have produced
     * no calls at all and the pixel comparison would still be perfect.
     */
    if (error == 0 && stats.calls <= before.calls) {
        error = "dispatcher-never-called";
    }

    /*
     * The clipped pass runs BEFORE fault injection, and the order is not
     * incidental: injection poisons the session on purpose, and a poisoned
     * driver declines everything at the first gate. Run the other way round
     * this pass reported 100 dispatcher calls with 99 of them declining as
     * disabled, which is the latch doing its job rather than anything to do
     * with clipping.
     */
    /*
     * The clipped pass, which Phase 5's gate names and nothing covered before.
     * Its own anti-vacuous check is the accelerated-operation count: if the clip
     * split every blit into pieces the gates declined, the pixels would still
     * match and the pass would prove nothing about the driver.
     */
    if (error == 0 && accelerated_depth && stats.enabled != 0ul) {
        V9X_GDI_STATS clipped;
        DWORD clip_operations = 0ul;
        int clip_ok;

        v9x_accel_write_text("Progress", "clipped-pass");
        WritePrivateProfileStringA(0, 0, 0, V9X_ACCEL_PATH);
        clip_ok = v9x_accel_clipped_pass(&state, &clip_operations,
                                         &difference);

        v9x_accel_write_uint("ClipOperations", clip_operations);
        if (!v9x_accel_read_stats(state.screen, &clipped)) {
            error = "escape-rejected-clipped";
        } else {
            DWORD accelerated = (clipped.fills - stats.fills) +
                                (clipped.copies - stats.copies);

            v9x_accel_write_uint("ClipAccelerated", accelerated);
            /* Calls first: if the dispatcher was not reached at all then GDI
             * did not route a clipped blit through ordinal 1, which is an
             * answer about the platform rather than about the driver. */
            v9x_accel_write_uint("ClipCalls", clipped.calls - stats.calls);
            v9x_accel_write_uint("ClipDeclines",
                                 clipped.declines - stats.declines);
            v9x_accel_write_uint("ClipDeclineDisabled",
                                 clipped.decline_disabled -
                                     stats.decline_disabled);
            v9x_accel_write_uint("ClipDeclineNotScreen",
                                 clipped.decline_not_screen -
                                     stats.decline_not_screen);
            v9x_accel_write_uint("ClipDeclineBusy",
                                 clipped.decline_busy - stats.decline_busy);
            v9x_accel_write_uint("ClipDeclineRop",
                                 clipped.decline_rop - stats.decline_rop);
            v9x_accel_write_uint("ClipDeclineGeometry",
                                 clipped.decline_geometry -
                                     stats.decline_geometry);
            v9x_accel_write_uint("ClipDeclineOverlap",
                                 clipped.decline_overlap -
                                     stats.decline_overlap);
            v9x_accel_write_uint("ClipDeclineThreshold",
                                 clipped.decline_threshold -
                                     stats.decline_threshold);
            v9x_accel_write_uint("ClipDeclineEngine",
                                 clipped.decline_engine -
                                     stats.decline_engine);
            if (!clip_ok) {
                if (difference >= 0l) {
                    v9x_accel_report_mismatch(&state, difference);
                }
                error = "clipped-pixel-mismatch";
            } else if (accelerated == 0ul) {
                error = "clipped-operations-never-accelerated";
            }
        }
    } else if (error == 0) {
        v9x_accel_write_uint("ClipOperations", 0ul);
        v9x_accel_write_text("ClipSkipped",
                             accelerated_depth ? "no-primitive-enabled"
                                               : "depth-not-accelerated");
    }

    if (!error && !v9x_accel_no_compare && (stats.enabled & V9X_GDI_PRIM_INVERT)) {
        int passed = v9x_accel_pattern_xor(&state, &difference);
        v9x_accel_write_text("PatternXorPixels", passed ? "PASS" : "FAIL");
        if (!passed)
            error = "pattern-xor-mismatch";
    }
    if (!error && !v9x_accel_no_compare && (stats.enabled & V9X_GDI_PRIM_ICON)) {
        int passed = v9x_accel_icon_pixels(&state, &difference);
        v9x_accel_write_text("MaskedIconPixels", passed ? "PASS" : "FAIL");
        if (!passed)
            error = "masked-icon-mismatch";
    }

    /*
     * Fault injection, gated on the same condition as the zero-counter check -
     * and it has to be the *same* condition, not merely a similar one.
     *
     * An armed injection is only ever consumed by an operation that actually
     * reaches a bounded wait. Two things can stop that: no primitive enabled
     * (every default build 000, where no GDI wait ever runs), or a depth no
     * primitive serves (every 32-bpp mode, where the depth gate declines
     * before any wait). In both cases Poisoned stays 0 honestly, and asserting
     * otherwise fails a healthy driver. Gating on `enabled` alone got the first
     * and missed the second.
     */
    v9x_accel_write_uint("InjectionChecked",
                         (stats.enabled != 0ul && accelerated_depth) ? 1ul
                                                                     : 0ul);
    if (error == 0 && stats.enabled == 0ul) {
        v9x_accel_write_text("InjectionSkipped", "no-primitive-enabled");
    } else if (error == 0 && v9x_accel_no_inject) {
        /* /noinject: the injection poisons the arm for the rest of the
         * boot, so a run that goes on to other depths leaves it out. */
        v9x_accel_write_text("InjectionSkipped", "noinject");
    } else if (error == 0 && !accelerated_depth) {
        v9x_accel_write_text("InjectionSkipped", "depth-not-accelerated");
    } else if (error == 0) {
        V9X_GDI_STATS injected;
        HBRUSH brush = CreateSolidBrush(v9x_accel_colors[9]);
        /*
         * Into BOTH DCs. Selecting it into the screen alone left the reference
         * holding its default white brush, so this step compared a red screen
         * against a white reference and reported a pixel mismatch on a driver
         * that had just filled 197 rectangles correctly - two of every three
         * bytes differing, which is exactly red against white.
         */
        HBRUSH previous_screen = (HBRUSH)SelectObject(state.screen, brush);
        HBRUSH previous_reference = (HBRUSH)SelectObject(state.reference,
                                                        brush);

        v9x_accel_write_text("Progress", "inject");
        WritePrivateProfileStringA(0, 0, 0, V9X_ACCEL_PATH);
        v9x_accel_write_uint("InjectArmed",
                             v9x_accel_arm_fault(state.screen, 1ul) ? 1ul
                                                                    : 0ul);
        if ((stats.enabled & V9X_GDI_PRIM_FILL) != 0ul) {
            v9x_accel_write_text("InjectOperation", "fill");
            PatBlt(state.screen, state.origin_x, state.origin_y,
                   V9X_ACCEL_WIDTH, V9X_ACCEL_HEIGHT, PATCOPY);
            PatBlt(state.reference, 0, 0, V9X_ACCEL_WIDTH, V9X_ACCEL_HEIGHT,
                   PATCOPY);
        } else {
            /*
             * Fills can be off while copies run on the engine: the GT218
             * keeps fills on the CPU when the aperture is write-combined
             * (docs\decisions\2026-11-15-gt218-write-combining.md), and a
             * PatBlt then never reaches a bounded wait. A copy of the
             * left half onto the right half, the same in both DCs, does;
             * the halves do not overlap, so it needs only the copy
             * primitive, and 160x240 is far above the threshold.
             */
            v9x_accel_write_text("InjectOperation", "copy");
            BitBlt(state.screen, state.origin_x + V9X_ACCEL_WIDTH / 2,
                   state.origin_y, V9X_ACCEL_WIDTH / 2, V9X_ACCEL_HEIGHT,
                   state.screen, state.origin_x, state.origin_y, SRCCOPY);
            BitBlt(state.reference, V9X_ACCEL_WIDTH / 2, 0,
                   V9X_ACCEL_WIDTH / 2, V9X_ACCEL_HEIGHT, state.reference,
                   0, 0, SRCCOPY);
        }
        SelectObject(state.screen, previous_screen);
        SelectObject(state.reference, previous_reference);
        DeleteObject(brush);
        if (!v9x_accel_read_stats(state.screen, &injected)) {
            error = "escape-rejected-injected";
        } else {
            v9x_accel_write_uint("PoisonedAfterInject", injected.poisoned);
            v9x_accel_write_uint("IdleTimeoutsAfterInject",
                                 injected.idle_timeouts);
            v9x_accel_write_uint("FifoTimeoutsAfterInject",
                                 injected.fifo_timeouts);
            if (injected.poisoned == 0ul) {
                error = "injection-not-consumed";
            } else if (!v9x_accel_compare(&state, &difference)) {
                /* The forced timeout must leave the pixels correct: the
                 * operation the engine did not perform is still performed by
                 * the DIB Engine. */
                if (difference >= 0l) {
                    v9x_accel_report_mismatch(&state, difference);
                }
                error = "pixel-mismatch-after-inject";
            }
        }
    }

    if (state.screen_bits != 0) {
        VirtualFree(state.screen_bits, 0, MEM_RELEASE);
    }
    if (state.reference_bits != 0) {
        VirtualFree(state.reference_bits, 0, MEM_RELEASE);
    }
    if (state.capture_bitmap != 0) {
        DeleteObject(state.capture_bitmap);
    }
    if (state.capture != 0) {
        DeleteDC(state.capture);
    }
    if (state.reference_bitmap != 0) {
        DeleteObject(state.reference_bitmap);
    }
    if (state.reference != 0) {
        DeleteDC(state.reference);
    }
    ReleaseDC(window, state.screen);

    if (error != 0) {
        v9x_accel_write_text("Error", error);
        v9x_accel_write_text("Result", "FAIL");
        return 5ul;
    }
    v9x_accel_write_text("Result", "PASS");
    return 0ul;
}

static LRESULT CALLBACK v9x_accel_window_proc(HWND window, UINT message,
                                             WPARAM wparam, LPARAM lparam)
{
    if (message == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(window, message, wparam, lparam);
}

/*
 * Parse /inject:N. Returns 0 when the switch is absent.
 *
 * It exists because fault injection and the poison latch are properties of the
 * bounded-wait and recovery paths, not of any primitive's pixel output, and
 * /accel's own injection step is gated behind a passing comparison. With a
 * primitive that fires but paints the wrong colour - which is where build 000
 * left the fill - that gate is unreachable, and the recovery paths would have
 * gone untested for the wrong reason. Arming from outside separates the two
 * claims.
 */
static DWORD v9x_accel_parse_inject(const char *command_line)
{
    static const char option[] = "/inject:";
    int offset;
    int index;
    DWORD value;

    for (offset = 0; command_line[offset] != ' '; ++offset) {
        for (index = 0; option[index] != ' '; ++index) {
            if (!v9x_ascii_equal_ci(command_line[offset + index],
                                    option[index])) {
                break;
            }
        }
        if (option[index] != ' ') {
            continue;
        }
        offset += index;
        value = 0ul;
        while (command_line[offset] >= '0' && command_line[offset] <= '9') {
            value = value * 10ul + (DWORD)(command_line[offset] - '0');
            ++offset;
        }
        return value;
    }
    return 0ul;
}

/*
 * Arm the GDI fault injector and report the driver's counters, without drawing
 * anything. Also the way to read the counters back after a live mode switch,
 * which is what shows the poison latch surviving one.
 */
static DWORD v9x_accel_inject_phase(DWORD count)
{
    V9X_GDI_STATS stats;
    HDC screen = GetDC(0);
    int armed;

    WritePrivateProfileStringA(V9X_ACCEL_SECTION, 0, 0, V9X_ACCEL_PATH);
    v9x_accel_write_text("Build", V9X_BUILD_ID);
    v9x_accel_write_text("Phase", "inject");
    v9x_accel_write_uint("InjectRequested", count);
    if (screen == 0) {
        v9x_accel_write_text("Result", "FAIL");
        v9x_accel_write_text("Error", "no-screen-dc");
        return 1ul;
    }
    v9x_accel_write_uint("ScreenBpp",
                         (DWORD)(GetDeviceCaps(screen, BITSPIXEL) *
                                 GetDeviceCaps(screen, PLANES)));
    armed = count != 0ul ? v9x_accel_arm_fault(screen, count) : 1;
    v9x_accel_write_uint("InjectArmed", armed ? 1ul : 0ul);
    if (!v9x_accel_read_stats(screen, &stats)) {
        ReleaseDC(0, screen);
        v9x_accel_write_text("Result", "FAIL");
        v9x_accel_write_text("Error", "escape-rejected");
        return 2ul;
    }
    ReleaseDC(0, screen);
    v9x_accel_report_stats(&stats);
    v9x_accel_write_text("Result", armed ? "PASS" : "FAIL");
    WritePrivateProfileStringA(0, 0, 0, V9X_ACCEL_PATH);
    return armed ? 0ul : 3ul;
}

/*
 * /textdump: one known string, and what the driver was handed for it.
 *
 * Draws a fixed-pitch string on the screen through GDI, then reads back
 * through V9X_GDITEXTDUMP the arguments the DIB Engine passed to the driver's
 * string-bitmap callback and the head of the bitmap itself. Beside it, the
 * same string rendered by GDI into a 1-bpp memory bitmap on this side, row by
 * row, so the two encodings can be compared on the host byte for byte. In a
 * mono DDB GDI maps black text to 0 and white background to 1, so the reference
 * is expected to be the driver's buffer inverted if the two agree on layout.
 *
 * Exists because the first guest run of build 005 drew the left of every
 * string as garbage and the right correctly, and nothing but the bytes could
 * say why.
 */
#define V9X_TEXT_DUMP_SECTION "Velocity9xTextDump"
#define V9X_TEXT_DUMP_X 200
#define V9X_TEXT_DUMP_Y 300

static void v9x_text_dump_write(const char *key, const char *value)
{
    WritePrivateProfileStringA(V9X_TEXT_DUMP_SECTION, key, value,
                               V9X_DIAG_TEXT_INI);
}

static void v9x_text_dump_write_uint(const char *key, DWORD value)
{
    char text[12];

    v9x_uint_text(text, (UINT)value);
    v9x_text_dump_write(key, text);
}

static void v9x_text_dump_write_hex_row(const char *prefix, unsigned row,
                                        const unsigned char *bytes,
                                        unsigned count)
{
    static const char digits[] = "0123456789abcdef";
    char key[16];
    char value[3 * 64 + 1];
    unsigned index;
    unsigned length = 0u;

    lstrcpyA(key, prefix);
    v9x_uint_text(key + lstrlenA(key), row);
    if (count > 64u) {
        count = 64u;
    }
    for (index = 0u; index < count; ++index) {
        value[length++] = digits[bytes[index] >> 4];
        value[length++] = digits[bytes[index] & 15u];
        value[length++] = ' ';
    }
    value[length] = '\0';
    v9x_text_dump_write(key, value);
}

/*
 * /textprobe is /textdump with the driver armed first through
 * V9X_GDITEXTPROBE, so the one string this draws is accepted by the engine
 * path while GdiAccelText is off - the first accelerated string the machine
 * has drawn, with known arguments. The INI is written in stages, so if the
 * machine hangs on the string the last key present says how far it got.
 */
static int v9x_text_probe_arm(HDC screen, DWORD count)
{
    V9X_DCICMD command;

    command.dwCommand = V9X_GDITEXTPROBE;
    command.dwParam1 = count;
    command.dwParam2 = 0ul;
    command.dwVersion = V9X_DD_VERSION;
    command.dwReserved = 0ul;
    return ExtEscape(screen, V9X_DCICOMMAND, sizeof(command),
                     (LPCSTR)&command, 0, 0) > 0;
}

static void v9x_text_dump_stats(const char *prefix, const V9X_GDI_STATS *s)
{
    char key[40];

    lstrcpyA(key, prefix); lstrcatA(key, "Enabled");
    v9x_text_dump_write_uint(key, s->enabled);
    lstrcpyA(key, prefix); lstrcatA(key, "TextCalls");
    v9x_text_dump_write_uint(key, s->text_calls);
    lstrcpyA(key, prefix); lstrcatA(key, "TextAccepted");
    v9x_text_dump_write_uint(key, s->text_accepted);
    lstrcpyA(key, prefix); lstrcatA(key, "TextBitmaps");
    v9x_text_dump_write_uint(key, s->text_bitmaps);
    lstrcpyA(key, prefix); lstrcatA(key, "TextOrects");
    v9x_text_dump_write_uint(key, s->text_orects);
    lstrcpyA(key, prefix); lstrcatA(key, "TextFallbacks");
    v9x_text_dump_write_uint(key, s->text_fallbacks);
    lstrcpyA(key, prefix); lstrcatA(key, "TextRejectMask");
    v9x_text_dump_write_uint(key, s->text_reject_mask);
    lstrcpyA(key, prefix); lstrcatA(key, "FifoTimeouts");
    v9x_text_dump_write_uint(key, s->fifo_timeouts);
    lstrcpyA(key, prefix); lstrcatA(key, "IdleTimeouts");
    v9x_text_dump_write_uint(key, s->idle_timeouts);
    lstrcpyA(key, prefix); lstrcatA(key, "Poisoned");
    v9x_text_dump_write_uint(key, s->poisoned);
    lstrcpyA(key, prefix); lstrcatA(key, "LastAdvFunc");
    v9x_text_dump_write_uint(key, s->last_advfunc);
}

static DWORD v9x_text_dump_phase(int probe)
{
    static const char text[] = "ABCDEFGH";
    V9X_GDI_TEXT_DUMP dump;
    V9X_DCICMD command;
    V9X_GDI_STATS before;
    V9X_GDI_STATS after;
    HDC screen = GetDC(0);
    HFONT font = (HFONT)GetStockObject(SYSTEM_FIXED_FONT);
    HFONT previous;
    SIZE extent;
    HDC memory;
    HBITMAP mono;
    HBITMAP previous_bitmap;
    unsigned char reference[64 * 32];
    LONG reference_bytes;
    unsigned stride;
    unsigned row;
    unsigned char *bytes = (unsigned char *)&dump;
    unsigned index;

    WritePrivateProfileStringA(V9X_TEXT_DUMP_SECTION, 0, 0, V9X_DIAG_TEXT_INI);
    v9x_text_dump_write("Build", V9X_BUILD_ID);
    v9x_text_dump_write("Text", text);
    v9x_text_dump_write_uint("Probe", probe ? 1ul : 0ul);
    v9x_text_dump_write_uint("DrawX", V9X_TEXT_DUMP_X);
    v9x_text_dump_write_uint("DrawY", V9X_TEXT_DUMP_Y);
    v9x_text_dump_write("Font", "SYSTEM_FIXED_FONT");
    v9x_text_dump_write("BkMode", "OPAQUE");
    if (screen == 0) {
        v9x_text_dump_write("Result", "FAIL");
        v9x_text_dump_write("Error", "no-screen-dc");
        return 1ul;
    }
    if (!v9x_accel_read_stats(screen, &before)) {
        ReleaseDC(0, screen);
        v9x_text_dump_write("Result", "FAIL");
        v9x_text_dump_write("Error", "stats-escape-rejected");
        return 2ul;
    }
    v9x_text_dump_stats("Before", &before);
    if (probe) {
        if (!v9x_text_probe_arm(screen, 1ul)) {
            ReleaseDC(0, screen);
            v9x_text_dump_write("Result", "FAIL");
            v9x_text_dump_write("Error", "probe-escape-rejected");
            return 2ul;
        }
        v9x_text_dump_write("Phase", "armed");
    }
    /* Flush the INI to disk before the string is drawn: if the machine hangs
     * on it, this is the record that survives. */
    WritePrivateProfileStringA(0, 0, 0, V9X_DIAG_TEXT_INI);
    previous = (HFONT)SelectObject(screen, font);
    SetBkMode(screen, OPAQUE);
    SetTextColor(screen, RGB(0, 0, 0));
    SetBkColor(screen, RGB(255, 255, 255));
    TextOutA(screen, V9X_TEXT_DUMP_X, V9X_TEXT_DUMP_Y, text, lstrlenA(text));
    v9x_text_dump_write("Phase", "returned");
    WritePrivateProfileStringA(0, 0, 0, V9X_DIAG_TEXT_INI);
    GetTextExtentPoint32A(screen, text, lstrlenA(text), &extent);
    SelectObject(screen, previous);
    if (v9x_accel_read_stats(screen, &after)) {
        v9x_text_dump_stats("After", &after);
        v9x_text_dump_write_uint("AcceptedDelta",
                                 after.text_accepted - before.text_accepted);
        v9x_text_dump_write_uint("BitmapsDelta",
                                 after.text_bitmaps - before.text_bitmaps);
        v9x_text_dump_write_uint("FallbacksDelta",
                                 after.text_fallbacks - before.text_fallbacks);
    }
    /* Disarm whatever the string did not consume, so the desktop does not
     * draw its next string through the probe. */
    if (probe) {
        v9x_text_probe_arm(screen, 0ul);
    }
    v9x_text_dump_write_uint("ExtentWidth", (DWORD)extent.cx);
    v9x_text_dump_write_uint("ExtentHeight", (DWORD)extent.cy);

    for (index = 0u; index < sizeof(dump); ++index) {
        bytes[index] = 0u;
    }
    command.dwCommand = V9X_GDITEXTDUMP;
    command.dwParam1 = 0ul;
    command.dwParam2 = 0ul;
    command.dwVersion = V9X_DD_VERSION;
    command.dwReserved = 0ul;
    if (ExtEscape(screen, V9X_DCICOMMAND, sizeof(command), (LPCSTR)&command,
                  sizeof(dump), (LPSTR)&dump) <= 0 ||
        dump.dwSize != sizeof(dump)) {
        ReleaseDC(0, screen);
        v9x_text_dump_write("Result", "FAIL");
        v9x_text_dump_write("Error", "escape-rejected");
        return 2ul;
    }
    v9x_text_dump_write_uint("Sequence", dump.sequence);
    v9x_text_dump_write_uint("Buffer", dump.buffer);
    v9x_text_dump_write_uint("Flags", dump.flags);
    v9x_text_dump_write_uint("Background", dump.background);
    v9x_text_dump_write_uint("Foreground", dump.foreground);
    v9x_text_dump_write_uint("X", dump.x);
    v9x_text_dump_write_uint("Y", dump.y);
    v9x_text_dump_write_uint("WidthBytes", dump.width_bytes);
    v9x_text_dump_write_uint("Height", dump.height);
    v9x_text_dump_write_uint("ClipPresent", dump.clip_present);
    v9x_text_dump_write_uint("ClipLeft", dump.clip_left);
    v9x_text_dump_write_uint("ClipTop", dump.clip_top);
    v9x_text_dump_write_uint("ClipRight", dump.clip_right);
    v9x_text_dump_write_uint("ClipBottom", dump.clip_bottom);
    v9x_text_dump_write_uint("DeviceWidth", dump.device_width);
    v9x_text_dump_write_uint("DeviceWidthBytes", dump.device_width_bytes);
    v9x_text_dump_write_uint("DeviceBpp", dump.device_bpp);
    v9x_text_dump_write_uint("Copied", dump.copied);
    if (dump.width_bytes != 0ul && dump.copied != 0ul) {
        for (row = 0u; row * dump.width_bytes < dump.copied && row < 32u;
             ++row) {
            unsigned remaining =
                (unsigned)(dump.copied - row * dump.width_bytes);

            v9x_text_dump_write_hex_row(
                "Drv", row, dump.bits + row * dump.width_bytes,
                remaining < (unsigned)dump.width_bytes
                    ? remaining : (unsigned)dump.width_bytes);
        }
    }

    /* The reference: GDI's own rendering of the same string into a mono DDB,
     * whose rows are word-aligned. */
    memory = CreateCompatibleDC(screen);
    mono = CreateBitmap(extent.cx, extent.cy, 1, 1, 0);
    stride = (unsigned)(((extent.cx + 15) / 16) * 2);
    if (memory != 0 && mono != 0) {
        previous_bitmap = (HBITMAP)SelectObject(memory, mono);
        previous = (HFONT)SelectObject(memory, font);
        SetBkMode(memory, OPAQUE);
        SetTextColor(memory, RGB(0, 0, 0));
        SetBkColor(memory, RGB(255, 255, 255));
        TextOutA(memory, 0, 0, text, lstrlenA(text));
        SelectObject(memory, previous);
        SelectObject(memory, previous_bitmap);
        reference_bytes = GetBitmapBits(mono, sizeof(reference), reference);
        v9x_text_dump_write_uint("RefStride", stride);
        v9x_text_dump_write_uint("RefBytes", (DWORD)reference_bytes);
        for (row = 0u; row < (unsigned)extent.cy && row < 32u &&
                       (row + 1u) * stride <= (unsigned)reference_bytes;
             ++row) {
            v9x_text_dump_write_hex_row("Ref", row, reference + row * stride,
                                        stride);
        }
    }
    if (mono != 0) { DeleteObject(mono); }
    if (memory != 0) { DeleteDC(memory); }
    ReleaseDC(0, screen);
    v9x_text_dump_write("Result", dump.sequence != 0ul ? "PASS" : "FAIL");
    WritePrivateProfileStringA(0, 0, 0, V9X_DIAG_TEXT_INI);
    return dump.sequence != 0ul ? 0ul : 3ul;
}

/*
 * The probe phase: the same full-screen window the comparison uses, one fill,
 * and no comparison at all. Separate from /accel on purpose - /accel issues
 * hundreds of operations, and on hardware the first handful already corrupt the
 * framebuffer, so a measurement of where one fill landed has to be the only
 * thing that has happened since boot.
 */
static DWORD v9x_accel_probe_phase(HINSTANCE instance)
{
    WNDCLASSA window_class;
    HWND window;
    DWORD result;
    int screen_width = GetSystemMetrics(SM_CXSCREEN);
    int screen_height = GetSystemMetrics(SM_CYSCREEN);
    unsigned index;

    WritePrivateProfileStringA(V9X_ACCEL_SECTION, 0, 0, V9X_ACCEL_PATH);
    v9x_accel_write_text("Build", V9X_BUILD_ID);
    v9x_accel_write_text("Phase", "probe");
    v9x_accel_write_uint("Width", (DWORD)screen_width);
    v9x_accel_write_uint("Height", (DWORD)screen_height);

    for (index = 0u; index < sizeof(window_class); ++index) {
        ((unsigned char *)&window_class)[index] = 0u;
    }
    window_class.lpfnWndProc = v9x_accel_window_proc;
    window_class.hInstance = instance;
    window_class.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    window_class.lpszClassName = V9X_ACCEL_CLASS;
    window_class.hCursor = LoadCursorA(0, IDC_ARROW);
    if (!RegisterClassA(&window_class)) {
        v9x_accel_write_text("Result", "FAIL");
        v9x_accel_write_text("Error", "register-class");
        return 1ul;
    }
    window = CreateWindowExA(WS_EX_TOPMOST, V9X_ACCEL_CLASS,
                             "Velocity9x GDI fill probe",
                             WS_POPUP, 0, 0, screen_width, screen_height,
                             0, 0, instance, 0);
    if (window == 0) {
        v9x_accel_write_text("Result", "FAIL");
        v9x_accel_write_text("Error", "create-window");
        return 2ul;
    }
    ShowWindow(window, SW_SHOW);
    UpdateWindow(window);
    SetCursorPos(screen_width - 1, screen_height - 1);
    result = v9x_accel_probe(window, screen_width, screen_height);
    /* Stats after the fill, so the run says whether the engine took it at all -
     * a probe reporting "nothing changed" means something very different when
     * Fills moved than when it did not. */
    {
        HDC screen = GetDC(0);
        V9X_GDI_STATS stats;

        if (screen != 0) {
            if (v9x_accel_read_stats(screen, &stats)) {
                v9x_accel_report_stats(&stats);
            } else {
                v9x_accel_write_text("ProbeStats", "escape-rejected");
            }
            v9x_accel_write_uint("ScreenBpp",
                                 (DWORD)(GetDeviceCaps(screen, BITSPIXEL) *
                                         GetDeviceCaps(screen, PLANES)));
            ReleaseDC(0, screen);
        }
    }
    v9x_accel_write_text("Result", result == 0ul ? "PASS" : "FAIL");
    WritePrivateProfileStringA(0, 0, 0, V9X_ACCEL_PATH);
    DestroyWindow(window);
    return result;
}

static DWORD v9x_accel_phase(HINSTANCE instance)
{
    WNDCLASSA window_class;
    HWND window;
    DWORD result;
    int screen_width = GetSystemMetrics(SM_CXSCREEN);
    int screen_height = GetSystemMetrics(SM_CYSCREEN);
    const char *command_line = GetCommandLineA();
    unsigned index;

    v9x_accel_kind_mask = v9x_accel_parse_number(command_line, "/kinds:",
                                                 0xfffful);
    v9x_accel_op_limit = v9x_accel_parse_number(command_line, "/ops:",
                                                V9X_ACCEL_OPERATIONS);
    if (v9x_accel_op_limit > V9X_ACCEL_OPERATIONS) {
        v9x_accel_op_limit = V9X_ACCEL_OPERATIONS;
    }
    v9x_accel_no_compare = v9x_has_switch(command_line, "/nocompare");
    v9x_accel_no_escape = v9x_has_switch(command_line, "/noescape");
    v9x_accel_no_inject = v9x_has_switch(command_line, "/noinject");

    WritePrivateProfileStringA(V9X_ACCEL_SECTION, 0, 0, V9X_ACCEL_PATH);
    v9x_accel_write_text("Build", V9X_BUILD_ID);
    v9x_accel_write_uint("Width", (DWORD)screen_width);
    v9x_accel_write_uint("Height", (DWORD)screen_height);

    for (index = 0u; index < sizeof(window_class); ++index) {
        ((unsigned char *)&window_class)[index] = 0u;
    }
    window_class.lpfnWndProc = v9x_accel_window_proc;
    window_class.hInstance = instance;
    window_class.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    window_class.lpszClassName = V9X_ACCEL_CLASS;
    /*
     * A class cursor, and it is load bearing rather than cosmetic.
     *
     * This was zero, and with no class cursor USER draws no cursor at all over
     * the window - so there was no cursor image anywhere in the framebuffer
     * while this phase ran. The cursor-over-source check was therefore
     * vacuous, and it was measured vacuous: a driver built to exclude only the
     * destination rectangle passed it 40 times out of 40. An assertion never
     * observed failing is not known to work, and this one was not working.
     *
     * It also means the pointer-parking below was belt-and-braces over a window
     * that showed no pointer.
     */
    window_class.hCursor = LoadCursorA(0, IDC_ARROW);
    if (!RegisterClassA(&window_class)) {
        v9x_accel_write_text("Result", "FAIL");
        v9x_accel_write_text("Error", "register-class");
        return 1ul;
    }
    /*
     * A borderless full-screen topmost window, because the comparison reads
     * pixels back out of the framebuffer: anything overlapping the sampled
     * region would be read as a mismatch. The pointer is parked in the far
     * corner for the same reason - DIBENG's cursor exclusion should keep a
     * software cursor out of the readback, but not relying on that costs one
     * call.
     */
    window = CreateWindowExA(WS_EX_TOPMOST, V9X_ACCEL_CLASS,
                             "Velocity9x GDI acceleration test",
                             WS_POPUP, 0, 0, screen_width, screen_height,
                             0, 0, instance, 0);
    if (window == 0) {
        v9x_accel_write_text("Result", "FAIL");
        v9x_accel_write_text("Error", "create-window");
        return 2ul;
    }
    ShowWindow(window, SW_SHOW);
    UpdateWindow(window);
    SetCursorPos(screen_width - 1, screen_height - 1);
    result = v9x_accel_run(window);
    /*
     * The window drag and scroll soak the rollout plan asks for: volume through
     * USER's own screen-to-screen copy paths, with the pointer kept on the
     * window being moved. Checked for survival rather than for pixels - USER
     * may or may not blit content on a move on this platform, so a pixel
     * failure here would not be attributable, and the attributable version of
     * that test is the cursor-over-source check above.
     */
    v9x_soak_drag_window(window, V9X_SOAK_DRAGS);

    /*
     * Prove the desktop still renders after everything above, including a
     * forced engine timeout: a driver that poisoned itself into drawing
     * nothing would still have written PASS for the pixels it compared before
     * the injection.
     */
    {
        HDC screen = GetDC(window);
        COLORREF probe = CLR_INVALID;

        if (screen != 0) {
            HBRUSH brush = CreateSolidBrush(v9x_accel_colors[15]);
            HBRUSH previous = (HBRUSH)SelectObject(screen, brush);

            PatBlt(screen, 4, 4, 64, 64, PATCOPY);
            SelectObject(screen, previous);
            DeleteObject(brush);
            probe = GetPixel(screen, 32, 32);
            ReleaseDC(window, screen);
        }
        v9x_accel_write_uint("DesktopRenders",
                             v9x_color_near(probe, RGB(255, 255, 255)) ? 1ul
                                                                       : 0ul);
        if (result == 0ul && !v9x_color_near(probe, RGB(255, 255, 255))) {
            v9x_accel_write_text("Error", "desktop-stopped-rendering");
            v9x_accel_write_text("Result", "FAIL");
            result = 6ul;
        }
    }
    DestroyWindow(window);
    WritePrivateProfileStringA(0, 0, 0, V9X_ACCEL_PATH);
    return result;
}

void WINAPI V9xGdiSmokeEntry(void)
{
    HINSTANCE instance = GetModuleHandleA(0);
    const char *command_line = GetCommandLineA();
    WNDCLASSA window_class;
    HWND window;
    MSG message;

    /* Every phase below reports into V9X_DIAG_DIR, and
     * WritePrivateProfileString fails silently into a missing directory. */
    CreateDirectoryA(V9X_DIAG_DIR, 0);
    if (v9x_has_switch(command_line, "/inject:")) {
        ExitProcess(v9x_accel_inject_phase(
            v9x_accel_parse_inject(command_line)));
    }
    if (v9x_has_switch(command_line, "/stats")) {
        ExitProcess(v9x_accel_inject_phase(0ul));
    }
    if (v9x_has_switch(command_line, "/textprobe")) {
        ExitProcess(v9x_text_dump_phase(1));
    }
    if (v9x_has_switch(command_line, "/textdump")) {
        ExitProcess(v9x_text_dump_phase(0));
    }
    if (v9x_has_switch(command_line, "/probe")) {
        ExitProcess(v9x_accel_probe_phase(instance));
    }
    if (v9x_has_switch(command_line, "/accel")) {
        ExitProcess(v9x_accel_phase(instance));
    }

    v9x_auto_mode = v9x_has_auto_switch(command_line);

    window_class.style = CS_HREDRAW | CS_VREDRAW;
    window_class.lpfnWndProc = v9x_window_proc;
    window_class.cbClsExtra = 0;
    window_class.cbWndExtra = 0;
    window_class.hInstance = instance;
    window_class.hIcon = LoadIconA(0, IDI_APPLICATION);
    window_class.hCursor = LoadCursorA(0, IDC_ARROW);
    window_class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    window_class.lpszMenuName = 0;
    window_class.lpszClassName = v9x_class_name;
    if (!RegisterClassA(&window_class)) {
        ExitProcess(1ul);
    }

    window = CreateWindowExA(WS_EX_DLGMODALFRAME, v9x_class_name,
        v9x_full_title,
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        60, 40, 490, 390, 0, 0, instance, 0);
    if (window == 0) {
        ExitProcess(2ul);
    }
    ShowWindow(window, SW_SHOWNORMAL);
    /* Pixel readback is meaningful only while the sampled client area is
     * visible.  Boot-time utilities such as PowerStrip can leave a modal
     * dialog over the test window, causing GetPixel to return CLR_INVALID.
     * Keep only unattended runs above incidental desktop popups. */
    if (v9x_auto_mode) {
        SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    }
    UpdateWindow(window);
    while (GetMessageA(&message, 0, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageA(&message);
    }
    ExitProcess((DWORD)message.wParam);
}
