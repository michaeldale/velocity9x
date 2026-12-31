/* Cursor-square probe: what does GDI's cursor leave on a full-screen game?
 *
 * Issue 2026-11-13-evergreen-cursor-square-over-fullscreen-game.md: on an
 * HD 5570, Bug! (full screen, 320x240 and 640x480) showed a small
 * flickering square that followed the mouse, and NOSHADOW.TXT is the
 * leading suspect. This is a game that does what a game that never hides
 * the cursor does, and then looks at the frame buffer under the cursor:
 *
 *  - an exclusive, full-screen window whose class cursor is the arrow;
 *  - DirectDraw at 320x240x16 and 640x480x16 (ALLOWMODEX, so the smaller
 *    mode is offered at all);
 *  - per mode two styles, 90 frames each, the cursor moved every frame
 *    on a small circle around the centre with SetCursorPos:
 *      flip: a primary with one back buffer, the back buffer filled by
 *            the engine with one colour, then Flip(WAIT);
 *      blit: the primary alone, filled by the engine, then locked and a
 *            row written by the CPU, as a game that draws directly does;
 *  - after the frames, the cursor held still, every buffer of the chain
 *    read back through a Lock: the pixels that are not the fill colour,
 *    their box, and how much of the box they fill.
 *
 * The arrow is mostly transparent: drawn over the game it fills well under
 * half of its box. A copy of a cursor-sized rectangle of something else
 * (the desktop under the cursor, from the screen shadow) fills all of it.
 * So a case reads SQUARE when its differing pixels lie near the cursor and
 * fill at least V9X_CSQ_SQUARE_FILL of a box of at least
 * V9X_CSQ_SQUARE_AREA pixels; CURSOR when some differ near the cursor
 * otherwise; CLEAN when none differ; FAR when pixels away from the cursor
 * differ (not this issue, but recorded).
 *
 * Two more cases at 640x480, after those four, are a game whose picture
 * does not change where the cursor is: FS98's cockpit on Roman's HD 7570
 * (M-P2BQPT, 2026-12-08) kept every arrow the pointer passed over. Each
 * fills for V9X_CSQ_STILL_SETTLE frames and then stops: still is a lone
 * primary locked each frame and a row written; still flip is a flip
 * chain flipped each frame, which is where the HAL draws GDI's cursor into
 * the pages (flip_cursor.h). Their verdict is TRAIL when white pixels lie
 * outside the cursor's last rectangle (V9X_CSQ_TRAIL_MARGIN around the
 * arrow's 32x32 cell, hot spot at its top left).
 *
 * Two copy cases, run first so that no flip chain has given the screen
 * back to GDI, are what FS98 does on that card: it renders off screen and
 * copies the picture to the primary every frame, never flipping and never
 * locking, while the pointer rests. The picture changes colour each frame.
 * With a clipper on the primary DirectDraw brackets each copy with a
 * cursor exclusion, as it does FS98's; without one it does not (both on
 * M-P2BQPT, 2026-12-28), and nothing tells the driver to draw the pointer
 * again: that case is reported and does not fail the run. After each copy
 * the frame buffer is read through its flat address, not through a Lock,
 * which would itself make the driver redraw the cursor. Verdict HIDDEN
 * when the pointer was missing from more than one frame in ten, STALE when
 * an earlier frame's colour was left around it as often, CURSOR otherwise.
 *
 * Case640Moves is FS98 with its menu open on the same card (2026-12-29): the
 * program holds the screen, its picture is in the frame buffer only, and
 * nothing draws while the pointer goes a few pixels at a time. The DIB
 * Engine saves and puts back a block wider than the pointer, and what the
 * driver had not read back of it came onto the screen. The primary is filled
 * once the window's repaint is over, so the shadow still holds the window;
 * the pointer crosses a field in rows and leaves it, and every pixel of the
 * field has to be the fill again. Verdict PATCHES when one is not, CLEAN
 * otherwise, and NOT-TESTED when the shadow held the fill already, or there
 * is no shadow: then nothing old could have come out. It runs before every
 * other case: on an HP t630 GDI had the screen again (ShadowHold 0) from the
 * second case on, and the shadow is then kept in step (2026-12-29).
 *
 * Writes C:\V9XDIAG\V9XCURSQ.INI (one section a case, the shadow's event
 * log before and after) and, for each case with differing pixels, the box
 * eight times enlarged as C:\V9XDIAG\V9XCSQ<n>.PPM. 16 bpp only. Result is
 * PASS when no case reads SQUARE, TRAIL, HIDDEN, STALE or PATCHES
 * (Case640Copy aside), FAIL when one does.
 */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <ddraw.h>
#include "velocity9x/build.h"
#include "velocity9x/win9x_ddraw_abi.h"

#define V9X_CSQ_PATH "C:\\V9XDIAG\\V9XCURSQ.INI"
#define V9X_CSQ_FRAMES 90ul
/* The circle the cursor moves on, and how near a differing pixel must be
 * to the cursor's hot spot to count as the cursor's. */
#define V9X_CSQ_RADIUS 12l
#define V9X_CSQ_REACH 48l
#define V9X_CSQ_SQUARE_FILL_PERCENT 90ul
#define V9X_CSQ_SQUARE_AREA 64ul
#define V9X_CSQ_ZOOM 8l
/* 5:6:5 green: unlike the desktop, the arrow, and black. */
#define V9X_CSQ_FILL_565 0x07e0ul
#define V9X_CSQ_FILL_555 0x03e0ul
#define V9X_CSQ_MAX_WIDTH 640ul
/* The case styles: still is a Lock of a primary not repainted, still flip
 * a flip chain whose pages are not repainted. */
#define V9X_CSQ_STYLE_BLIT 0
#define V9X_CSQ_STYLE_FLIP 1
#define V9X_CSQ_STYLE_STILL 2
#define V9X_CSQ_STYLE_STILL_FLIP 3
/* The arrow's white. */
#define V9X_CSQ_WHITE_565 0xfffful
#define V9X_CSQ_WHITE_555 0x7ffful
/* The arrow's cell, and the slack around it a still case allows. */
#define V9X_CSQ_CURSOR_CELL 32l
#define V9X_CSQ_TRAIL_MARGIN 2l
/* Frames the still case fills before it holds the picture. */
#define V9X_CSQ_STILL_SETTLE 16ul
/* The copy case: frames sampled, and the second of its two colours in turn
 * (green as above, and a blue the arrow does not hold). */
#define V9X_CSQ_COPY_FRAMES 120ul
#define V9X_CSQ_COPY_OTHER 0x001ful
/* Fills of the picture queued ahead of each copy, so it is still running
 * when Blt returns, as behind a 3D frame. One fill was too quick: the
 * pointer stayed in 120 of 120 frames (HD 7570, 2026-12-28). */
#define V9X_CSQ_COPY_FILLS 48ul
/* Case640Moves: the field the pointer crosses, its rows and its steps. Far
 * from where the pointer waits, V9X_CSQ_MOVES_PARK_*: the first lift puts
 * back what lay under it before the fill. */
#define V9X_CSQ_MOVES_LEFT 40l
#define V9X_CSQ_MOVES_TOP 40l
#define V9X_CSQ_MOVES_ROWS 4l
#define V9X_CSQ_MOVES_ROW_HEIGHT 40l
#define V9X_CSQ_MOVES_STEPS 50l
#define V9X_CSQ_MOVES_STEP 5l
#define V9X_CSQ_MOVES_PARK_X 520l
#define V9X_CSQ_MOVES_PARK_Y 400l

typedef HRESULT (WINAPI *V9X_CSQ_CREATE)(GUID *, LPDIRECTDRAW *, IUnknown *);

static HWND v9x_csq_window;
static DWORD v9x_csq_ppm_number;
static int v9x_csq_square_seen;
static int v9x_csq_trail_seen;
static int v9x_csq_copy_bad;
static WORD v9x_csq_copy[V9X_CSQ_MAX_WIDTH * 480ul];

static void v9x_csq_zero(void *block, DWORD bytes)
{
    volatile BYTE *at = (volatile BYTE *)block;

    while (bytes-- != 0ul) {
        *at++ = 0u;
    }
}

static void v9x_csq_text(const char *section, const char *key,
                         const char *value)
{
    WritePrivateProfileStringA(section, key, value, V9X_CSQ_PATH);
}

static void v9x_csq_uint(const char *section, const char *key, DWORD value)
{
    char text[16];

    wsprintfA(text, "%lu", value);
    v9x_csq_text(section, key, text);
}

static void v9x_csq_hr(const char *section, const char *key, HRESULT hr)
{
    char text[16];

    wsprintfA(text, "%08lX", (DWORD)hr);
    v9x_csq_text(section, key, text);
}

/* The DirectDraw shared block, found as V9XFBCMP finds it; 0 when the
 * driver does not answer or the block is not this build's. */
static const V9X_DD_SHARED *v9x_csq_shared(void)
{
    V9X_DCICMD command;
    V9X_DD32BITDRIVERDATA driver;
    const V9X_DD_SHARED *shared;
    HDC dc;
    int result;

    v9x_csq_zero(&command, sizeof(command));
    v9x_csq_zero(&driver, sizeof(driver));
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

/* The shadow's event log. */
static void v9x_csq_log(const char *section)
{
    static const char *const names[] = {
        "?", "begin", "end", "take", "overlap", "copy", "output", "cursor",
        "flush-all", "stale"
    };
    const V9X_DD_SHARED *shared;
    DWORD count;
    DWORD first;
    DWORD number;
    char key[16];
    char value[64];

    WritePrivateProfileStringA(section, 0, 0, V9X_CSQ_PATH);
    shared = v9x_csq_shared();
    if (shared == 0) {
        v9x_csq_text(section, "Taken", "no");
        return;
    }
    count = shared->shadow_log_count;
    v9x_csq_uint(section, "Count", count);
    first = count > V9X_SHADOW_LOG_EVENTS ? count - V9X_SHADOW_LOG_EVENTS : 0ul;
    for (number = first; number < count; ++number) {
        const struct v9x_shadow_event *event =
            &shared->shadow_log[number & (V9X_SHADOW_LOG_EVENTS - 1u)];
        const char *name = event->kind < sizeof(names) / sizeof(names[0]) ?
                           names[event->kind] : "?";

        wsprintfA(key, "E%lu", number);
        wsprintfA(value, "%s %04X %d,%d,%d,%d", name,
                  (unsigned int)event->detail, (int)event->rect.left,
                  (int)event->rect.top, (int)event->rect.right,
                  (int)event->rect.bottom);
        v9x_csq_text(section, key, value);
    }
}

/*
 * /peek: the cursor the 16-bit driver keeps for flipped pages
 * (velocity9x\flip_cursor.h), as it stands while another program runs full
 * screen. No window, no DirectDraw, so the program in front keeps its
 * mode. The AND mask's opaque pixels and the colour image's nonzero bytes
 * are counted, to tell an empty capture from a real one.
 */
static void v9x_csq_peek(void)
{
    const V9X_DD_SHARED *shared;
    const struct v9x_flip_cursor *cursor;
    DWORD opaque = 0ul;
    DWORD colored = 0ul;
    DWORD index;
    DWORD bit;
    HDC dc;

    WritePrivateProfileStringA("FlipCursor", 0, 0, V9X_CSQ_PATH);
    v9x_csq_text("FlipCursor", "Build", V9X_BUILD_ID);
    shared = v9x_csq_shared();
    if (shared == 0) {
        v9x_csq_text("FlipCursor", "Taken", "no");
        return;
    }

    cursor = &shared->flip_cursor;
    for (index = 0ul; index < V9X_FLIP_CURSOR_MASK_BYTES; ++index) {
        for (bit = 0ul; bit < 8ul; ++bit) {
            if ((cursor->and_mask[index] & (0x80u >> bit)) == 0u) {
                ++opaque;
            }
        }
    }
    for (index = 0ul; index < V9X_FLIP_CURSOR_COLOR_BYTES; ++index) {
        if (cursor->color[index] != 0u) {
            ++colored;
        }
    }
    v9x_csq_uint("FlipCursor", "Serial", cursor->serial);
    v9x_csq_uint("FlipCursor", "Shown", cursor->shown);
    v9x_csq_uint("FlipCursor", "X", (DWORD)(long)cursor->x);
    v9x_csq_uint("FlipCursor", "Y", (DWORD)(long)cursor->y);
    v9x_csq_uint("FlipCursor", "HotX", cursor->hot_x);
    v9x_csq_uint("FlipCursor", "HotY", cursor->hot_y);
    v9x_csq_uint("FlipCursor", "Width", cursor->width);
    v9x_csq_uint("FlipCursor", "Height", cursor->height);
    v9x_csq_uint("FlipCursor", "BitsPixel", cursor->bits_pixel);
    v9x_csq_uint("FlipCursor", "OpaquePixels", opaque);
    v9x_csq_uint("FlipCursor", "ColorBytesNonzero", colored);
    v9x_csq_uint("FlipCursor", "Shapes", cursor->shapes);
    v9x_csq_uint("FlipCursor", "Nulls", cursor->nulls);
    v9x_csq_uint("FlipCursor", "Refused", cursor->refused);
    {
        char text[48];

        wsprintfA(text, "%04X %04X %04X %04X %04X %04X",
                  (unsigned int)cursor->header[0],
                  (unsigned int)cursor->header[1],
                  (unsigned int)cursor->header[2],
                  (unsigned int)cursor->header[3],
                  (unsigned int)cursor->header[4],
                  (unsigned int)cursor->header[5]);
        v9x_csq_text("FlipCursor", "LastHeader", text);
    }
    dc = GetDC(0);
    if (dc != 0) {
        v9x_csq_uint("FlipCursor", "ScreenBits",
                     (DWORD)GetDeviceCaps(dc, BITSPIXEL));
        ReleaseDC(0, dc);
    }

    /* Whether the HAL holds the shadow for an exclusive-mode process, and
     * what the shadow did lately: a program in front that writes the
     * primary without flipping meets the DIB Engine's own cursor here. */
    v9x_csq_uint("FlipCursor", "ShadowHold", shared->shadow_hold);
    v9x_csq_log("PeekLog");
}

/* /watch: the shadow's events for fifteen seconds while another program
 * runs in front, polled every 5 ms so the 128-entry ring is not lapped, and
 * kept in memory until the end: writing each one as it came lost events
 * while a tooltip slid in. Events wholly below V9X_CSQ_WATCH_SKIP_TOP (a
 * taskbar redrawn every frame on the owner's machine) are counted, not
 * kept. Written to V9XCSQW.LOG, one line each. */
#define V9X_CSQ_WATCH_MS 15000ul
#define V9X_CSQ_WATCH_LOG "C:\\V9XDIAG\\V9XCSQW.LOG"
/* Written once the watch has begun, so a caller can wait for it before
 * moving the pointer: v9xctl's exec returns before the program runs. */
#define V9X_CSQ_WATCH_STARTED "C:\\V9XDIAG\\V9XCSQW.TXT"
#define V9X_CSQ_WATCH_LINES 20000ul

static struct v9x_shadow_event v9x_csq_watch_events[V9X_CSQ_WATCH_LINES];
static DWORD v9x_csq_watch_ticks[V9X_CSQ_WATCH_LINES];
static DWORD v9x_csq_watch_gaps[V9X_CSQ_WATCH_LINES];
#define V9X_CSQ_WATCH_SKIP_TOP 930
#define V9X_CSQ_WATCH_BEFORE 1500ul
#define V9X_CSQ_WATCH_AFTER 1500ul

/* The cell /watch samples: the 32x32 at 420,700 (FS98's turn coordinator,
 * which shows a tooltip), in the frame buffer (which 0) or the shadow
 * (1), as a checksum. Not an event kind the driver logs. */
#define V9X_CSQ_WATCH_CELL 20u
#define V9X_CSQ_CELL_X 420ul
#define V9X_CSQ_CELL_Y 700ul
#define V9X_CSQ_CELL_SIDE 32ul

static DWORD v9x_csq_cell_sum(const V9X_DD_SHARED *shared, DWORD which)
{
    const BYTE *base = which == 0ul ? (const BYTE *)shared->fb.linear_base
                                    : (const BYTE *)shared->shadow_linear;
    DWORD bytes = shared->fb.bits_per_pixel / 8ul;
    DWORD sum = 0ul;
    DWORD x;
    DWORD y;

    if (base == 0 || bytes == 0ul ||
        shared->fb.width < V9X_CSQ_CELL_X + V9X_CSQ_CELL_SIDE ||
        shared->fb.height < V9X_CSQ_CELL_Y + V9X_CSQ_CELL_SIDE) {
        return 0ul;
    }
    for (y = 0ul; y < V9X_CSQ_CELL_SIDE; ++y) {
        const BYTE *row = base + (V9X_CSQ_CELL_Y + y) * shared->fb.pitch +
                          V9X_CSQ_CELL_X * bytes;

        for (x = 0ul; x < V9X_CSQ_CELL_SIDE * bytes; ++x) {
            sum = (sum << 5 | sum >> 27) ^ row[x];
        }
    }
    return sum;
}

static void v9x_csq_watch(void)
{
    static const char *const names[] = {
        "?", "begin", "end", "take", "overlap", "copy", "output", "cursor",
        "flush-all", "stale"
    };
    const V9X_DD_SHARED *shared;
    DWORD start;
    DWORD seen;
    DWORD now;
    DWORD written = 0ul;
    DWORD skipped = 0ul;
    DWORD lost = 0ul;
    DWORD repeats = 0ul;
    DWORD recent_next = 0ul;
    DWORD gap = 0ul;
    DWORD hold_before;
    DWORD index;
    struct v9x_shadow_event recent[V9X_CSQ_WATCH_BEFORE];
    DWORD keep = 0ul;
    DWORD sums[2];
    DWORD which;
    HANDLE log;
    DWORD wrote;
    char value[80];

    /* Nothing of this goes to V9XCURSQ.INI: an earlier /watch wrote 900
     * keys there, the file passed 52 KB, and the next profile write faulted
     * in KRNL386 (Windows 9x profile files stop at 64 KB). */
    v9x_csq_zero(recent, sizeof(recent));
    shared = v9x_csq_shared();
    if (shared == 0) {
        return;
    }
    hold_before = shared->shadow_hold;
    sums[0] = 0ul;
    sums[1] = 0ul;
    /* Above the program in front, so a burst of its GDI calls (a menu
     * opening) does not lap the ring between two polls. */
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    start = GetTickCount();
    seen = shared->shadow_log_count;
    {
        HANDLE file = CreateFileA(V9X_CSQ_WATCH_STARTED, GENERIC_WRITE, 0, 0,
                                  CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
        DWORD wrote;

        if (file != INVALID_HANDLE_VALUE) {
            WriteFile(file, "started\r\n", 9u, &wrote, 0);
            CloseHandle(file);
        }
    }
    while (GetTickCount() - start < V9X_CSQ_WATCH_MS &&
           written < V9X_CSQ_WATCH_LINES) {
        now = shared->shadow_log_count;
        if (now - seen > V9X_SHADOW_LOG_EVENTS) {
            lost += now - seen - V9X_SHADOW_LOG_EVENTS;
            gap += now - seen - V9X_SHADOW_LOG_EVENTS;
            seen = now - V9X_SHADOW_LOG_EVENTS;
        }
        for (; seen != now && written < V9X_CSQ_WATCH_LINES; ++seen) {
            const struct v9x_shadow_event *event =
                &shared->shadow_log[seen & (V9X_SHADOW_LOG_EVENTS - 1u)];

            if (event->kind != 7u && event->rect.top >= V9X_CSQ_WATCH_SKIP_TOP) {
                ++skipped;
                continue;
            }
            /* A program presenting every frame repeats the same few events
             * hundreds of times a second (FS98: an exclusion each blit).
             * Kept: the V9X_CSQ_WATCH_BEFORE events before each cursor call
             * (SetCursor, MoveCursor) and V9X_CSQ_WATCH_AFTER after it;
             * everything else is counted only. */
            if (event->kind == 7u) {
                DWORD back = recent_next > V9X_CSQ_WATCH_BEFORE ?
                             recent_next - V9X_CSQ_WATCH_BEFORE : 0ul;

                if (written != 0ul) {
                    gap += 1ul;
                }
                for (; back < recent_next &&
                       written < V9X_CSQ_WATCH_LINES; ++back) {
                    v9x_csq_watch_events[written] =
                        recent[back % V9X_CSQ_WATCH_BEFORE];
                    v9x_csq_watch_ticks[written] = GetTickCount() - start;
                    v9x_csq_watch_gaps[written] = gap;
                    gap = 0ul;
                    ++written;
                }
                recent_next = 0ul;
                keep = V9X_CSQ_WATCH_AFTER;
            }
            if (keep == 0ul) {
                recent[recent_next % V9X_CSQ_WATCH_BEFORE] = *event;
                ++recent_next;
                ++repeats;
                continue;
            }
            --keep;
            v9x_csq_watch_events[written] = *event;
            v9x_csq_watch_ticks[written] = GetTickCount() - start;
            v9x_csq_watch_gaps[written] = gap;
            gap = 0ul;
            ++written;
        }

        /* The sampled cell, frame buffer then shadow: a line whenever
         * either changes, so its state can be set against the events. */
        for (which = 0ul; which < 2ul && written < V9X_CSQ_WATCH_LINES;
             ++which) {
            DWORD sum = v9x_csq_cell_sum(shared, which);

            if (sum == sums[which]) {
                continue;
            }
            sums[which] = sum;
            v9x_csq_zero(&v9x_csq_watch_events[written],
                         sizeof(v9x_csq_watch_events[written]));
            v9x_csq_watch_events[written].kind = V9X_CSQ_WATCH_CELL;
            v9x_csq_watch_events[written].detail = (WORD)which;
            v9x_csq_watch_events[written].rect.left = (v9x_s16)(sum >> 16);
            v9x_csq_watch_events[written].rect.top = (v9x_s16)sum;
            v9x_csq_watch_ticks[written] = GetTickCount() - start;
            v9x_csq_watch_gaps[written] = 0ul;
            ++written;
        }
        Sleep(1u);
    }

    log = CreateFileA(V9X_CSQ_WATCH_LOG, GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
                      FILE_ATTRIBUTE_NORMAL, 0);
    if (log != INVALID_HANDLE_VALUE) {
        wsprintfA(value,
                  "build %s hold %lu..%lu kept %lu skipped %lu lost %lu "
                  "repeats %lu\r\n",
                  V9X_BUILD_ID, hold_before, shared->shadow_hold, written,
                  skipped, lost, repeats);
        WriteFile(log, value, (DWORD)lstrlenA(value), &wrote, 0);
    }
    for (index = 0ul; index < written && log != INVALID_HANDLE_VALUE;
         ++index) {
        const struct v9x_shadow_event *event = &v9x_csq_watch_events[index];
        const char *name = event->kind < sizeof(names) / sizeof(names[0]) ?
                           names[event->kind] : "?";

        if (v9x_csq_watch_gaps[index] != 0ul) {
            wsprintfA(value, "-- lost %lu\r\n", v9x_csq_watch_gaps[index]);
            WriteFile(log, value, (DWORD)lstrlenA(value), &wrote, 0);
        }
        if (event->kind == V9X_CSQ_WATCH_CELL) {
            wsprintfA(value, "%lu CELL %s %04X%04X\r\n",
                      v9x_csq_watch_ticks[index],
                      event->detail == 0u ? "fb" : "shadow",
                      (unsigned int)(WORD)event->rect.left,
                      (unsigned int)(WORD)event->rect.top);
            WriteFile(log, value, (DWORD)lstrlenA(value), &wrote, 0);
            continue;
        }
        wsprintfA(value, "%lu %s %04X %d,%d,%d,%d\r\n",
                  v9x_csq_watch_ticks[index], name,
                  (unsigned int)event->detail, (int)event->rect.left,
                  (int)event->rect.top, (int)event->rect.right,
                  (int)event->rect.bottom);
        WriteFile(log, value, (DWORD)lstrlenA(value), &wrote, 0);
    }
    if (log != INVALID_HANDLE_VALUE) {
        CloseHandle(log);
    }
}

/*
 * /dump: the frame buffer and the screen shadow side by side while another
 * program holds the screen. Both are read through the flat addresses in
 * the shared block (the frame buffer's mapping and the shadow's are in the
 * shared arena, valid in every process). Counts the pixels that differ
 * below V9X_CSQ_DUMP_SPLIT (the panel under FS98's 3D view) and writes one
 * box of both, full size, as V9XCSQF.PPM (frame buffer) and V9XCSQS.PPM
 * (shadow). 32 and 16 bpp (5:6:5).
 */
#define V9X_CSQ_DUMP_PANEL_TOP 480ul
/* /dumpsky: the same box from the top, the sky under FS98's menu. */
static DWORD v9x_csq_dump_top = V9X_CSQ_DUMP_PANEL_TOP;
static DWORD v9x_csq_dump_left = 0ul;
/* /dumpmid: the box centred on a 1280x960 desktop, where the owner's photo
 * of 3DMark 99's splash shows the pointers left behind (2026-12-12). */
#define V9X_CSQ_DUMP_MID_LEFT 280ul
#define V9X_CSQ_DUMP_MID_TOP 270ul
#define V9X_CSQ_DUMP_WIDTH 720ul
#define V9X_CSQ_DUMP_HEIGHT 420ul
#define V9X_CSQ_DUMP_SPLIT 528ul

static DWORD v9x_csq_dump_pixel(const BYTE *base, DWORD pitch, DWORD bpp,
                                DWORD x, DWORD y)
{
    const BYTE *at = base + y * pitch + x * (bpp / 8ul);

    if (bpp == 32ul) {
        return *(const DWORD *)at & 0x00ffffffUL;
    }
    {
        DWORD v = *(const WORD *)at;

        return ((v >> 11) & 31ul) << 19 | ((v >> 5) & 63ul) << 10 |
               (v & 31ul) << 3;
    }
}

static void v9x_csq_dump_ppm(const char *path, const BYTE *base, DWORD pitch,
                             DWORD bpp)
{
    static BYTE row[V9X_CSQ_DUMP_WIDTH * 3ul];
    HANDLE file;
    DWORD wrote;
    DWORD x;
    DWORD y;
    char header[32];

    file = CreateFileA(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    wsprintfA(header, "P6\n%lu %lu\n255\n", V9X_CSQ_DUMP_WIDTH,
              V9X_CSQ_DUMP_HEIGHT);
    WriteFile(file, header, (DWORD)lstrlenA(header), &wrote, 0);
    for (y = 0ul; y < V9X_CSQ_DUMP_HEIGHT; ++y) {
        for (x = 0ul; x < V9X_CSQ_DUMP_WIDTH; ++x) {
            DWORD rgb = v9x_csq_dump_pixel(base, pitch, bpp,
                                           v9x_csq_dump_left + x,
                                           v9x_csq_dump_top + y);

            row[x * 3ul] = (BYTE)(rgb >> 16);
            row[x * 3ul + 1ul] = (BYTE)(rgb >> 8);
            row[x * 3ul + 2ul] = (BYTE)rgb;
        }
        WriteFile(file, row, sizeof(row), &wrote, 0);
    }
    CloseHandle(file);
}

static void v9x_csq_dump(void)
{
    const V9X_DD_SHARED *shared;
    const BYTE *fb;
    const BYTE *shadow;
    DWORD pitch;
    DWORD bpp;
    DWORD width;
    DWORD height;
    DWORD x;
    DWORD y;
    DWORD differ = 0ul;
    DWORD left = 0xffffffffUL;
    DWORD top = 0xffffffffUL;
    DWORD right = 0ul;
    DWORD bottom = 0ul;
    char text[48];

    WritePrivateProfileStringA("Dump", 0, 0, V9X_CSQ_PATH);
    shared = v9x_csq_shared();
    if (shared == 0) {
        v9x_csq_text("Dump", "Taken", "no");
        return;
    }
    fb = (const BYTE *)shared->fb.linear_base;
    shadow = (const BYTE *)shared->shadow_linear;
    pitch = shared->fb.pitch;
    bpp = shared->fb.bits_per_pixel;
    width = shared->fb.width;
    height = shared->fb.height;
    v9x_csq_uint("Dump", "ShadowHold", shared->shadow_hold);
    v9x_csq_uint("Dump", "Bpp", bpp);
    v9x_csq_uint("Dump", "Width", width);
    v9x_csq_uint("Dump", "Height", height);
    if (fb == 0 || shadow == 0 || (bpp != 32ul && bpp != 16ul) ||
        width < v9x_csq_dump_left + V9X_CSQ_DUMP_WIDTH ||
        height < v9x_csq_dump_top + V9X_CSQ_DUMP_HEIGHT ||
        IsBadReadPtr(fb, pitch * height) ||
        IsBadReadPtr(shadow, pitch * height)) {
        v9x_csq_text("Dump", "Result", "FAIL-ADDRESS");
        return;
    }

    for (y = V9X_CSQ_DUMP_SPLIT; y < height; ++y) {
        for (x = 0ul; x < width; ++x) {
            if (v9x_csq_dump_pixel(fb, pitch, bpp, x, y) ==
                v9x_csq_dump_pixel(shadow, pitch, bpp, x, y)) {
                continue;
            }
            ++differ;
            if (x < left) {
                left = x;
            }
            if (x > right) {
                right = x;
            }
            if (y < top) {
                top = y;
            }
            bottom = y;
        }
    }
    v9x_csq_uint("Dump", "PanelDiffer", differ);
    if (differ != 0ul) {
        wsprintfA(text, "%lu,%lu,%lu,%lu", left, top, right + 1ul,
                  bottom + 1ul);
        v9x_csq_text("Dump", "PanelDifferBox", text);
    }
    v9x_csq_dump_ppm("C:\\V9XDIAG\\V9XCSQF.PPM", fb, pitch, bpp);
    v9x_csq_dump_ppm("C:\\V9XDIAG\\V9XCSQS.PPM", shadow, pitch, bpp);
    v9x_csq_text("Dump", "Result", "DONE");
}

/* Whether the command line holds word (lower case), in any case. No C
 * runtime: the probe starts at its own entry point. */
static int v9x_csq_has_switch(const char *word)
{
    const char *line = GetCommandLineA();
    const char *at;
    const char *want;

    for (; *line != '\0'; ++line) {
        at = line;
        want = word;
        while (*want != '\0' && *at != '\0' &&
               (*at == *want || (*at >= 'A' && *at <= 'Z' &&
                                 *at + ('a' - 'A') == *want))) {
            ++at;
            ++want;
        }
        if (*want == '\0') {
            return 1;
        }
    }

    return 0;
}

/*
 * /splash: the owner's 3DMark 99 case (M-P2BQPT, 2026-12-12) in one
 * process, because a relay call takes longer than the splash lasts. Start
 * 3DMark 99 Max, wait for its splash, sweep the pointer left to right in
 * rows across the band above it with SetCursorPos (the owner: left to
 * right leaves pointers, right to left erases them), then /dumpmid. The
 * times go into [Splash]; the box into [Dump].
 */
#define V9X_CSQ_SPLASH_EXE "C:\\Program Files\\3DMark 99 Max\\3DMark.exe"
#define V9X_CSQ_SPLASH_DIR "C:\\Program Files\\3DMark 99 Max"
#define V9X_CSQ_SPLASH_WAIT_MS 900ul
#define V9X_CSQ_SPLASH_X0 320ul
#define V9X_CSQ_SPLASH_X1 960ul
#define V9X_CSQ_SPLASH_Y0 340ul
#define V9X_CSQ_SPLASH_ROWS 5ul
#define V9X_CSQ_SPLASH_ROW_GAP 24ul
#define V9X_CSQ_SPLASH_STEP 9ul
#define V9X_CSQ_SPLASH_STEP_MS 6ul
#define V9X_CSQ_SPLASH_LOG_MS 5000ul

static void v9x_csq_dump(void);

/* /splash keeps every shadow event from the start of 3DMark to the dump,
 * drained after each move (the ring holds 128; a move makes about 17), and
 * writes them to V9XCSQL.LOG: tick, kind, detail, rectangle. */
#define V9X_CSQ_SPLASH_LOG "C:\\V9XDIAG\\V9XCSQL.LOG"
#define V9X_CSQ_SPLASH_EVENTS 12000ul
static struct v9x_shadow_event v9x_csq_splash_events[V9X_CSQ_SPLASH_EVENTS];
static DWORD v9x_csq_splash_ticks[V9X_CSQ_SPLASH_EVENTS];
static DWORD v9x_csq_splash_count;
static DWORD v9x_csq_splash_seen;
static DWORD v9x_csq_splash_lost;

static void v9x_csq_splash_drain(const V9X_DD_SHARED *shared, DWORD start)
{
    DWORD now;

    if (shared == 0) {
        return;
    }
    now = shared->shadow_log_count;
    if (now - v9x_csq_splash_seen > V9X_SHADOW_LOG_EVENTS) {
        v9x_csq_splash_lost += now - v9x_csq_splash_seen -
                               V9X_SHADOW_LOG_EVENTS;
        v9x_csq_splash_seen = now - V9X_SHADOW_LOG_EVENTS;
    }
    for (; v9x_csq_splash_seen != now &&
           v9x_csq_splash_count < V9X_CSQ_SPLASH_EVENTS;
         ++v9x_csq_splash_seen) {
        v9x_csq_splash_events[v9x_csq_splash_count] =
            shared->shadow_log[v9x_csq_splash_seen &
                               (V9X_SHADOW_LOG_EVENTS - 1u)];
        v9x_csq_splash_ticks[v9x_csq_splash_count] = GetTickCount() - start;
        ++v9x_csq_splash_count;
    }
}

static void v9x_csq_splash_write(void)
{
    static const char *const names[] = {
        "?", "begin", "end", "take", "overlap", "copy", "output", "cursor",
        "flush-all", "stale"
    };
    HANDLE log;
    DWORD i;
    DWORD wrote;
    char line[96];

    log = CreateFileA(V9X_CSQ_SPLASH_LOG, GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
                      FILE_ATTRIBUTE_NORMAL, 0);
    if (log == INVALID_HANDLE_VALUE) {
        return;
    }
    for (i = 0ul; i < v9x_csq_splash_count; ++i) {
        const struct v9x_shadow_event *event = &v9x_csq_splash_events[i];
        WORD kind = event->kind;

        wsprintfA(line, "%lu %s %04x %d,%d,%d,%d\r\n",
                  v9x_csq_splash_ticks[i],
                  kind < 10u ? names[kind] : "?", (UINT)event->detail,
                  (int)event->rect.left, (int)event->rect.top,
                  (int)event->rect.right, (int)event->rect.bottom);
        WriteFile(log, line, (DWORD)lstrlenA(line), &wrote, 0);
    }
    CloseHandle(log);
}

static void v9x_csq_splash(void)
{
    STARTUPINFOA startup;
    PROCESS_INFORMATION process;
    DWORD start;
    DWORD row;
    DWORD x;
    DWORD moves = 0ul;
    DWORD held_moves = 0ul;
    DWORD held_first = 0ul;
    DWORD held_last = 0ul;
    DWORD log_before = 0ul;
    const V9X_DD_SHARED *shared = v9x_csq_shared();
    int use_mouse = v9x_csq_has_switch("/splashmouse");
    DWORD screen_w = (DWORD)GetSystemMetrics(SM_CXSCREEN);
    DWORD screen_h = (DWORD)GetSystemMetrics(SM_CYSCREEN);

    WritePrivateProfileStringA("Splash", 0, 0, V9X_CSQ_PATH);
    v9x_csq_uint("Splash", "MouseEvent", use_mouse ? 1ul : 0ul);
    if (shared != 0) {
        log_before = shared->shadow_log_count;
        v9x_csq_splash_seen = log_before;
    }
    /* No C runtime here, so no memset: clear the two structures by hand. */
    {
        BYTE *at = (BYTE *)&startup;
        DWORD i;

        for (i = 0ul; i < sizeof(startup); ++i) {
            at[i] = 0u;
        }
        at = (BYTE *)&process;
        for (i = 0ul; i < sizeof(process); ++i) {
            at[i] = 0u;
        }
    }
    startup.cb = sizeof(startup);
    SetCursorPos((int)V9X_CSQ_SPLASH_X0, (int)V9X_CSQ_SPLASH_Y0);
    start = GetTickCount();
    if (!CreateProcessA(V9X_CSQ_SPLASH_EXE, 0, 0, 0, FALSE, 0, 0,
                        V9X_CSQ_SPLASH_DIR, &startup, &process)) {
        v9x_csq_text("Splash", "Result", "FAIL-START");
        return;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    /* The wait in slices, draining the ring, so 3DMark's start is kept.
     * /splashlog moves nothing: the owner moves the real mouse (the mouse
     * interrupt's path, which SetCursorPos and mouse_event did not
     * reproduce, 2026-12-12) for V9X_CSQ_SPLASH_LOG_MS, then the dump. At
     * time-critical priority, so 3DMark's redraws do not lap the ring. */
    if (v9x_csq_has_switch("/splashlog")) {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        while (GetTickCount() - start < V9X_CSQ_SPLASH_LOG_MS) {
            v9x_csq_splash_drain(shared, start);
            if (shared != 0 && shared->shadow_hold != 0ul) {
                ++held_moves;
            }
            Sleep(1ul);
        }
        v9x_csq_uint("Splash", "HeldPolls", held_moves);
        v9x_csq_splash_drain(shared, start);
        v9x_csq_dump_left = V9X_CSQ_DUMP_MID_LEFT;
        v9x_csq_dump_top = V9X_CSQ_DUMP_MID_TOP;
        v9x_csq_dump();
        v9x_csq_uint("Splash", "DumpEndMs", GetTickCount() - start);
        v9x_csq_uint("Splash", "LoggedEvents", v9x_csq_splash_count);
        v9x_csq_uint("Splash", "LostEvents", v9x_csq_splash_lost);
        v9x_csq_splash_write();
        v9x_csq_text("Splash", "Result", "DONE");
        MessageBeep(MB_OK);
        return;
    }
    while (GetTickCount() - start < V9X_CSQ_SPLASH_WAIT_MS) {
        v9x_csq_splash_drain(shared, start);
        Sleep(V9X_CSQ_SPLASH_STEP_MS);
    }
    v9x_csq_uint("Splash", "SweepStartMs", GetTickCount() - start);
    for (row = 0ul; row < V9X_CSQ_SPLASH_ROWS; ++row) {
        DWORD y = V9X_CSQ_SPLASH_Y0 + row * V9X_CSQ_SPLASH_ROW_GAP;

        for (x = V9X_CSQ_SPLASH_X0; x <= V9X_CSQ_SPLASH_X1;
             x += V9X_CSQ_SPLASH_STEP) {
            /* /splashmouse: through mouse_event, the path a real mouse's
             * moves take (absolute, 0-65535 across the screen), rather
             * than SetCursorPos. */
            if (use_mouse) {
                mouse_event(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE,
                            (DWORD)((x * 65536ul) / screen_w),
                            (DWORD)((y * 65536ul) / screen_h), 0, 0);
            } else {
                SetCursorPos((int)x, (int)y);
            }
            ++moves;
            /* Whether a process held exclusive mode at this move: the
             * trail's precondition on FS98 (ShadowHold=1). */
            if (shared != 0 && shared->shadow_hold != 0ul) {
                DWORD now = GetTickCount() - start;

                if (held_moves == 0ul) {
                    held_first = now;
                }
                held_last = now;
                ++held_moves;
            }
            v9x_csq_splash_drain(shared, start);
            Sleep(V9X_CSQ_SPLASH_STEP_MS);
            v9x_csq_splash_drain(shared, start);
        }
    }
    v9x_csq_uint("Splash", "SweepEndMs", GetTickCount() - start);
    v9x_csq_uint("Splash", "Moves", moves);
    v9x_csq_uint("Splash", "HeldMoves", held_moves);
    v9x_csq_uint("Splash", "HeldFirstMs", held_first);
    v9x_csq_uint("Splash", "HeldLastMs", held_last);
    if (shared != 0) {
        v9x_csq_uint("Splash", "ShadowEvents",
                     shared->shadow_log_count - log_before);
    }
    v9x_csq_dump_left = V9X_CSQ_DUMP_MID_LEFT;
    v9x_csq_dump_top = V9X_CSQ_DUMP_MID_TOP;
    v9x_csq_splash_drain(shared, start);
    v9x_csq_dump();
    v9x_csq_uint("Splash", "DumpEndMs", GetTickCount() - start);
    v9x_csq_uint("Splash", "LoggedEvents", v9x_csq_splash_count);
    v9x_csq_uint("Splash", "LostEvents", v9x_csq_splash_lost);
    v9x_csq_splash_write();
    v9x_csq_text("Splash", "Result", "DONE");
}

static void v9x_csq_pump(void)
{
    MSG message;

    while (PeekMessageA(&message, 0, 0, 0, PM_REMOVE)) {
        TranslateMessage(&message);
        DispatchMessageA(&message);
    }
}

static LRESULT CALLBACK v9x_csq_proc(HWND window, UINT message, WPARAM w,
                                     LPARAM l)
{
    return DefWindowProcA(window, message, w, l);
}

/* The cursor's place on frame n: a circle of 8 points around the centre. */
static void v9x_csq_cursor_at(DWORD width, DWORD height, DWORD frame,
                              LONG *x, LONG *y)
{
    static const signed char dx[8] = { 12, 8, 0, -8, -12, -8, 0, 8 };
    static const signed char dy[8] = { 0, 8, 12, 8, 0, -8, -12, -8 };

    *x = (LONG)(width / 2ul) + dx[frame & 7ul];
    *y = (LONG)(height / 2ul) + dy[frame & 7ul];
}

static void v9x_csq_fill(LPDIRECTDRAWSURFACE surface, DWORD colour)
{
    DDBLTFX fx;

    v9x_csq_zero(&fx, sizeof(fx));
    fx.dwSize = sizeof(fx);
    fx.dwFillColor = colour;
    IDirectDrawSurface_Blt(surface, 0, 0, 0, DDBLT_COLORFILL | DDBLT_WAIT,
                           &fx);
}

/* The box of a copy as a binary PPM, 5:6:5 or 5:5:5. */
static void v9x_csq_ppm(DWORD width, int is555, LONG left, LONG top,
                        LONG right, LONG bottom)
{
    HANDLE file;
    char path[32];
    char header[48];
    BYTE line[3 * 128 * 8];
    DWORD written;
    LONG x;
    LONG y;
    LONG repeat;
    LONG box_width = right - left;
    int length;

    if (box_width > 128l) {
        box_width = 128l;
    }
    if (bottom - top > 128l) {
        bottom = top + 128l;
    }
    wsprintfA(path, "C:\\V9XDIAG\\V9XCSQ%lu.PPM", v9x_csq_ppm_number);
    file = CreateFileA(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    length = wsprintfA(header, "P6\n%ld %ld\n255\n", box_width * V9X_CSQ_ZOOM,
                       (bottom - top) * V9X_CSQ_ZOOM);
    WriteFile(file, header, (DWORD)length, &written, 0);
    for (y = top; y < bottom; ++y) {
        for (x = 0l; x < box_width; ++x) {
            WORD pixel = v9x_csq_copy[width * (DWORD)y + (DWORD)(left + x)];
            BYTE rgb[3];

            if (is555) {
                rgb[0] = (BYTE)((pixel >> 7) & 0xf8u);
                rgb[1] = (BYTE)((pixel >> 2) & 0xf8u);
            } else {
                rgb[0] = (BYTE)((pixel >> 8) & 0xf8u);
                rgb[1] = (BYTE)((pixel >> 3) & 0xfcu);
            }
            rgb[2] = (BYTE)((pixel << 3) & 0xf8u);
            for (repeat = 0l; repeat < V9X_CSQ_ZOOM; ++repeat) {
                BYTE *to = line + ((x * V9X_CSQ_ZOOM) + repeat) * 3l;

                to[0] = rgb[0];
                to[1] = rgb[1];
                to[2] = rgb[2];
            }
        }
        for (repeat = 0l; repeat < V9X_CSQ_ZOOM; ++repeat) {
            WriteFile(file, line, (DWORD)(box_width * V9X_CSQ_ZOOM * 3l),
                      &written, 0);
        }
    }
    CloseHandle(file);
}

/*
 * Read one buffer back and judge it. Writes <prefix>Differ, Near, Far,
 * Box, FillPercent, Colours (the first three non-fill colours met near the
 * cursor) and Verdict into the case's section.
 */
static void v9x_csq_judge(const char *section, const char *prefix,
                          LPDIRECTDRAWSURFACE surface, DWORD width,
                          DWORD height, DWORD fill, int is555,
                          LONG cursor_x, LONG cursor_y)
{
    DDSURFACEDESC desc;
    HRESULT hr;
    DWORD x;
    DWORD y;
    DWORD near_count = 0ul;
    DWORD far_count = 0ul;
    DWORD area;
    DWORD fill_percent = 0ul;
    DWORD colours[3];
    DWORD colour_count = 0ul;
    LONG left = 0x7fffffffl;
    LONG top = 0x7fffffffl;
    LONG right = -1l;
    LONG bottom = -1l;
    const char *verdict;
    char key[32];
    char text[64];

    v9x_csq_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface_Lock(surface, 0, &desc,
                                 DDLOCK_WAIT | DDLOCK_READONLY, 0);
    wsprintfA(key, "%sLockHr", prefix);
    v9x_csq_hr(section, key, hr);
    if (hr != DD_OK) {
        return;
    }
    for (y = 0ul; y < height; ++y) {
        const WORD *row = (const WORD *)((const BYTE *)desc.lpSurface +
                                         (DWORD)desc.lPitch * y);

        for (x = 0ul; x < width; ++x) {
            v9x_csq_copy[width * y + x] = row[x];
        }
    }
    IDirectDrawSurface_Unlock(surface, 0);

    for (y = 0ul; y < height; ++y) {
        for (x = 0ul; x < width; ++x) {
            DWORD pixel = v9x_csq_copy[width * y + x];
            LONG dx = (LONG)x - cursor_x;
            LONG dy = (LONG)y - cursor_y;

            if (pixel == fill) {
                continue;
            }
            if (dx < -V9X_CSQ_REACH || dx > V9X_CSQ_REACH ||
                dy < -V9X_CSQ_REACH || dy > V9X_CSQ_REACH) {
                ++far_count;
                continue;
            }
            ++near_count;
            if (colour_count < 3ul &&
                (colour_count == 0ul || colours[0] != pixel) &&
                (colour_count < 2ul || colours[1] != pixel)) {
                colours[colour_count++] = pixel;
            }
            if ((LONG)x < left) {
                left = (LONG)x;
            }
            if ((LONG)y < top) {
                top = (LONG)y;
            }
            if ((LONG)x > right) {
                right = (LONG)x;
            }
            if ((LONG)y > bottom) {
                bottom = (LONG)y;
            }
        }
    }
    wsprintfA(key, "%sNear", prefix);
    v9x_csq_uint(section, key, near_count);
    wsprintfA(key, "%sFar", prefix);
    v9x_csq_uint(section, key, far_count);
    if (near_count != 0ul) {
        area = (DWORD)(right - left + 1l) * (DWORD)(bottom - top + 1l);
        fill_percent = near_count * 100ul / area;
        wsprintfA(key, "%sBox", prefix);
        wsprintfA(text, "%ld,%ld,%ld,%ld", left, top, right + 1l,
                  bottom + 1l);
        v9x_csq_text(section, key, text);
        wsprintfA(key, "%sFillPercent", prefix);
        v9x_csq_uint(section, key, fill_percent);
        wsprintfA(key, "%sColours", prefix);
        wsprintfA(text, "%04lX %04lX %04lX", colours[0],
                  colour_count > 1ul ? colours[1] : 0ul,
                  colour_count > 2ul ? colours[2] : 0ul);
        v9x_csq_text(section, key, text);
        ++v9x_csq_ppm_number;
        wsprintfA(key, "%sImage", prefix);
        wsprintfA(text, "V9XCSQ%lu.PPM", v9x_csq_ppm_number);
        v9x_csq_text(section, key, text);
        v9x_csq_ppm(width, is555, left, top, right + 1l, bottom + 1l);
        if (fill_percent >= V9X_CSQ_SQUARE_FILL_PERCENT &&
            area >= V9X_CSQ_SQUARE_AREA) {
            verdict = "SQUARE";
            v9x_csq_square_seen = 1;
        } else {
            verdict = "CURSOR";
        }
    } else {
        verdict = far_count != 0ul ? "FAR" : "CLEAN";
    }
    if (near_count == 0ul && far_count != 0ul) {
        verdict = "FAR";
    }
    wsprintfA(key, "%sVerdict", prefix);
    v9x_csq_text(section, key, verdict);
}

/*
 * After v9x_csq_judge, on the copy it made: the white pixels outside the
 * cursor's last rectangle. In the still cases nothing repaints them, so
 * each is an arrow the cursor left behind. White only: the DIB Engine's
 * software cursor in GDI's buffer also leaves black blocks where it puts
 * back a background saved before the program drew (seen since 2026-11-25,
 * docs\decisions\2026-11-25-1.0-b6-oland-cursor-square.md), and those are
 * not this. Writes <prefix>Trail, <prefix>TrailBox and <prefix>TrailVerdict,
 * TRAIL or NO-TRAIL.
 */
static void v9x_csq_trail(const char *section, const char *prefix,
                          DWORD width, DWORD height, int is555,
                          LONG cursor_x, LONG cursor_y)
{
    DWORD x;
    DWORD y;
    DWORD count = 0ul;
    DWORD white = is555 ? V9X_CSQ_WHITE_555 : V9X_CSQ_WHITE_565;
    LONG left = 0x7fffffffl;
    LONG top = 0x7fffffffl;
    LONG right = -1l;
    LONG bottom = -1l;
    char key[32];
    char text[64];

    for (y = 0ul; y < height; ++y) {
        for (x = 0ul; x < width; ++x) {
            LONG dx = (LONG)x - cursor_x;
            LONG dy = (LONG)y - cursor_y;

            if (v9x_csq_copy[width * y + x] != white) {
                continue;
            }
            if (dx >= -V9X_CSQ_TRAIL_MARGIN &&
                dx < V9X_CSQ_CURSOR_CELL + V9X_CSQ_TRAIL_MARGIN &&
                dy >= -V9X_CSQ_TRAIL_MARGIN &&
                dy < V9X_CSQ_CURSOR_CELL + V9X_CSQ_TRAIL_MARGIN) {
                continue;
            }
            ++count;
            if ((LONG)x < left) {
                left = (LONG)x;
            }
            if ((LONG)y < top) {
                top = (LONG)y;
            }
            if ((LONG)x > right) {
                right = (LONG)x;
            }
            if ((LONG)y > bottom) {
                bottom = (LONG)y;
            }
        }
    }
    wsprintfA(key, "%sTrail", prefix);
    v9x_csq_uint(section, key, count);
    if (count != 0ul) {
        wsprintfA(key, "%sTrailBox", prefix);
        wsprintfA(text, "%ld,%ld,%ld,%ld", left, top, right + 1l,
                  bottom + 1l);
        v9x_csq_text(section, key, text);
        v9x_csq_trail_seen = 1;
    }
    wsprintfA(key, "%sTrailVerdict", prefix);
    v9x_csq_text(section, key, count != 0ul ? "TRAIL" : "NO-TRAIL");
}

/* A row at the bottom written by the CPU through a Lock of the whole
 * primary, as a game that draws into the primary does; same colour, so
 * nothing to see. The Lock is the cursor exclusion. */
static HRESULT v9x_csq_lock_row(LPDIRECTDRAWSURFACE primary, DWORD width,
                                DWORD height, DWORD fill)
{
    DDSURFACEDESC desc;
    HRESULT hr;
    DWORD column;
    WORD *row;

    v9x_csq_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface_Lock(primary, 0, &desc, DDLOCK_WAIT, 0);
    if (hr != DD_OK) {
        return hr;
    }
    row = (WORD *)((BYTE *)desc.lpSurface +
                   (DWORD)desc.lPitch * (height - 1ul));
    for (column = 0ul; column < width; ++column) {
        row[column] = (WORD)fill;
    }
    IDirectDrawSurface_Unlock(primary, 0);
    return DD_OK;
}

/* One mode, one style (V9X_CSQ_STYLE_*). */
static void v9x_csq_case(LPDIRECTDRAW dd, const char *section, DWORD width,
                         DWORD height, int style)
{
    int flip = style == V9X_CSQ_STYLE_FLIP ||
               style == V9X_CSQ_STYLE_STILL_FLIP;
    int still = style == V9X_CSQ_STYLE_STILL ||
                style == V9X_CSQ_STYLE_STILL_FLIP;
    LPDIRECTDRAWSURFACE primary = 0;
    LPDIRECTDRAWSURFACE back = 0;
    DDSURFACEDESC desc;
    DDSCAPS caps;
    DDPIXELFORMAT format;
    HRESULT hr;
    DWORD frame;
    DWORD fill;
    int is555;
    LONG x;
    LONG y;

    WritePrivateProfileStringA(section, 0, 0, V9X_CSQ_PATH);
    hr = IDirectDraw_SetDisplayMode(dd, width, height, 16ul);
    v9x_csq_hr(section, "SetModeHr", hr);
    if (hr != DD_OK) {
        v9x_csq_text(section, "Verdict", "NO-MODE");
        return;
    }
    v9x_csq_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS;
    desc.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    if (flip) {
        desc.dwFlags |= DDSD_BACKBUFFERCOUNT;
        desc.ddsCaps.dwCaps |= DDSCAPS_FLIP | DDSCAPS_COMPLEX;
        desc.dwBackBufferCount = 1ul;
    }
    hr = IDirectDraw_CreateSurface(dd, &desc, &primary, 0);
    v9x_csq_hr(section, "CreateHr", hr);
    if (hr != DD_OK) {
        v9x_csq_text(section, "Verdict", "NO-SURFACE");
        return;
    }
    if (flip) {
        v9x_csq_zero(&caps, sizeof(caps));
        caps.dwCaps = DDSCAPS_BACKBUFFER;
        hr = IDirectDrawSurface_GetAttachedSurface(primary, &caps, &back);
        v9x_csq_hr(section, "BackHr", hr);
        if (hr != DD_OK) {
            IDirectDrawSurface_Release(primary);
            v9x_csq_text(section, "Verdict", "NO-SURFACE");
            return;
        }
    }
    v9x_csq_zero(&format, sizeof(format));
    format.dwSize = sizeof(format);
    IDirectDrawSurface_GetPixelFormat(primary, &format);
    is555 = format.dwGBitMask == 0x03e0ul;
    fill = is555 ? V9X_CSQ_FILL_555 : V9X_CSQ_FILL_565;
    v9x_csq_uint(section, "Green", format.dwGBitMask);

    for (frame = 0ul; frame < V9X_CSQ_FRAMES; ++frame) {
        v9x_csq_pump();
        v9x_csq_cursor_at(width, height, frame, &x, &y);
        SetCursorPos((int)x, (int)y);
        /* The still cases stop filling once the window's repaint after the
         * mode change is over: filled once, at once, on M-P2BQPT the
         * repaint covered 97 % of the screen (2026-12-09). */
        if (flip) {
            if (!still || frame < V9X_CSQ_STILL_SETTLE) {
                v9x_csq_fill(back, fill);
            }
            do {
                hr = IDirectDrawSurface_Flip(primary, 0, DDFLIP_WAIT);
            } while (hr == DDERR_WASSTILLDRAWING);
        } else {
            if (!still || frame < V9X_CSQ_STILL_SETTLE) {
                v9x_csq_fill(primary, fill);
            }
            hr = v9x_csq_lock_row(primary, width, height, fill);
        }
        Sleep(16ul);
    }
    v9x_csq_hr(section, "LastHr", hr);

    /* The still case's last frames as the shadow saw them, and whether the
     * HAL held it: overlap 0001 is a read-back of the cursor's rectangle
     * from the frame buffer (shadow16.c). */
    if (style == V9X_CSQ_STYLE_STILL) {
        const V9X_DD_SHARED *shared = v9x_csq_shared();

        v9x_csq_uint(section, "ShadowHold",
                     shared != 0 ? shared->shadow_hold : 0xfffffffful);
        v9x_csq_log("Case640StillLog");
    }

    /* Hold the cursor still a moment, then read every buffer. */
    v9x_csq_cursor_at(width, height, 0ul, &x, &y);
    SetCursorPos((int)x, (int)y);
    v9x_csq_pump();
    Sleep(250ul);
    /* The HAL draws the cursor into a page only as it is flipped on
     * screen: in the still flip case each page is flipped once more, so
     * both hold the cursor at its last place and not where it was at the
     * loop's last flip (eleven pixels of that arrow read as a trail on
     * M-P2BQPT, 2026-12-09). */
    if (style == V9X_CSQ_STYLE_STILL_FLIP) {
        for (frame = 0ul; frame < 2ul; ++frame) {
            do {
                hr = IDirectDrawSurface_Flip(primary, 0, DDFLIP_WAIT);
            } while (hr == DDERR_WASSTILLDRAWING);
            Sleep(16ul);
        }
    }
    v9x_csq_uint(section, "CursorX", (DWORD)x);
    v9x_csq_uint(section, "CursorY", (DWORD)y);
    v9x_csq_judge(section, "Front", primary, width, height, fill, is555, x,
                  y);
    if (still) {
        v9x_csq_trail(section, "Front", width, height, is555, x, y);
    }
    if (flip) {
        do {
            hr = IDirectDrawSurface_Flip(primary, 0, DDFLIP_WAIT);
        } while (hr == DDERR_WASSTILLDRAWING);
        v9x_csq_pump();
        Sleep(250ul);
        v9x_csq_judge(section, "Other", primary, width, height, fill, is555,
                      x, y);
        if (still) {
            v9x_csq_trail(section, "Other", width, height, is555, x, y);
        }
        IDirectDrawSurface_Release(back);
    }
    IDirectDrawSurface_Release(primary);
}

/*
 * /sample: beside another program, how much of the time the pointer is on
 * the screen. For V9X_CSQ_SAMPLE_MS the frame buffer is read at the
 * cursor's own solid pixels (AND 0: black, or white where XOR is 1), taken
 * from the shape the driver keeps for its flips. Seen when nine in ten are
 * the colour they should be. Reads GDI's page only, so it says nothing of
 * a program that flips. Monochrome cursors at 16 or 32 bpp.
 */
#define V9X_CSQ_SAMPLE_SETTLE_MS 1500ul
#define V9X_CSQ_SAMPLE_MS 8000ul

/* The cursor's solid pixels right in a picture laid out as the visible
 * screen: 2 for nine in ten, 1 for half, 0 for fewer. */
static int v9x_csq_cursor_in(const V9X_DD_SHARED *shared, DWORD base)
{
    const struct v9x_flip_cursor *cursor = &shared->flip_cursor;
    DWORD solid = 0ul;
    DWORD right = 0ul;
    DWORD row;

    for (row = 0ul; row < cursor->height; ++row) {
        LONG at_y = (LONG)cursor->y - (LONG)cursor->hot_y + (LONG)row;
        const BYTE *line = (const BYTE *)base +
                           (DWORD)at_y * shared->fb.pitch;
        DWORD column;

        if (at_y < 0l || at_y >= (LONG)shared->fb.height) {
            continue;
        }
        for (column = 0ul; column < cursor->width; ++column) {
            DWORD byte = row * V9X_FLIP_CURSOR_ROW_BYTES + (column >> 3);
            BYTE bit = (BYTE)(0x80u >> (column & 7ul));
            LONG at_x = (LONG)cursor->x - (LONG)cursor->hot_x +
                        (LONG)column;
            DWORD want;
            DWORD got;

            if ((cursor->and_mask[byte] & bit) != 0u || at_x < 0l ||
                at_x >= (LONG)shared->fb.width) {
                continue;
            }
            ++solid;
            want = (cursor->xor_mask[byte] & bit) != 0u ? 0xfffffffful : 0ul;
            if (shared->fb.bits_per_pixel == 16ul) {
                got = ((const WORD *)line)[at_x];
                want &= 0xfffful;
            } else {
                got = ((const DWORD *)line)[at_x] & 0x00fffffful;
                want &= 0x00fffffful;
            }
            if (got == want) {
                ++right;
            }
        }
    }
    if (solid != 0ul && right * 10ul >= solid * 9ul) {
        return 2;
    }
    return right * 2ul >= solid ? 1 : 0;
}

static void v9x_csq_sample(void)
{
    const V9X_DD_SHARED *shared = v9x_csq_shared();
    const struct v9x_flip_cursor *cursor;
    DWORD started;
    DWORD polls = 0ul;
    DWORD seen = 0ul;
    DWORD partly = 0ul;
    DWORD in_shadow = 0ul;
    DWORD changes = 0ul;
    DWORD moved = 0ul;
    DWORD stale_first;
    int last = -1;
    v9x_s16 last_x = 0;

    WritePrivateProfileStringA("Sample", 0, 0, V9X_CSQ_PATH);
    if (shared == 0 || shared->fb.linear_base == 0ul) {
        v9x_csq_text("Sample", "Result", "NO-SHARED");
        return;
    }
    cursor = &shared->flip_cursor;
    Sleep(V9X_CSQ_SAMPLE_SETTLE_MS);
    if (cursor->shown == 0u || cursor->bits_pixel != 1u ||
        (shared->fb.bits_per_pixel != 16ul &&
         shared->fb.bits_per_pixel != 32ul)) {
        v9x_csq_uint("Sample", "CursorShown", cursor->shown);
        v9x_csq_uint("Sample", "CursorBits", cursor->bits_pixel);
        v9x_csq_text("Sample", "Result", "NO-CURSOR");
        return;
    }
    stale_first = shared->shadow_log_count;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    started = GetTickCount();
    while (GetTickCount() - started < V9X_CSQ_SAMPLE_MS) {
        int found = v9x_csq_cursor_in(shared, shared->fb.linear_base);
        int now = found == 2;

        if (shared->shadow_linear != 0ul &&
            v9x_csq_cursor_in(shared, shared->shadow_linear) == 2) {
            ++in_shadow;
        }
        ++polls;
        if (now) {
            ++seen;
        } else if (found == 1) {
            ++partly;
        }
        if (last >= 0 && now != last) {
            ++changes;
        }
        if (polls > 1ul && cursor->x != last_x) {
            ++moved;
        }
        last = now;
        last_x = cursor->x;
        /* Leave the program its processor. */
        Sleep(1ul);
    }
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
    v9x_csq_uint("Sample", "ShadowHold", shared->shadow_hold);
    v9x_csq_uint("Sample", "Bpp", shared->fb.bits_per_pixel);
    v9x_csq_uint("Sample", "CursorX", (DWORD)(LONG)cursor->x);
    v9x_csq_uint("Sample", "CursorY", (DWORD)(LONG)cursor->y);
    v9x_csq_uint("Sample", "Polls", polls);
    v9x_csq_uint("Sample", "Seen", seen);
    v9x_csq_uint("Sample", "Partly", partly);
    v9x_csq_uint("Sample", "InShadow", in_shadow);
    v9x_csq_uint("Sample", "Changes", changes);
    v9x_csq_uint("Sample", "Moved", moved);
    v9x_csq_uint("Sample", "ShadowEvents",
                 shared->shadow_log_count - stale_first);
    v9x_csq_uint("Sample", "SeenPercent",
                 polls != 0ul ? seen * 100ul / polls : 0ul);
    v9x_csq_log("SampleLog");
    v9x_csq_text("Sample", "Result", "DONE");
}

/* A copy case, with a clipper or without; see the head of this file. */
static void v9x_csq_copy_case(LPDIRECTDRAW dd, const char *section,
                              const char *log_section, int clipped,
                              DWORD fill_count)
{
    static const DWORD waits[4] = { 0ul, 2ul, 6ul, 12ul };
    DWORD on_screen[4];
    DWORD in_shadow[4];
    DWORD step;
    const V9X_DD_SHARED *shared;
    LPDIRECTDRAWSURFACE primary = 0;
    LPDIRECTDRAWSURFACE picture = 0;
    LPDIRECTDRAWCLIPPER clipper = 0;
    DDSURFACEDESC desc;
    DDPIXELFORMAT format;
    HRESULT hr;
    DWORD colours[2];
    DWORD frame;
    DWORD missing = 0ul;
    DWORD stale = 0ul;
    DWORD stale_pixels = 0ul;
    LONG x = 320l;
    LONG y = 240l;

    for (step = 0ul; step < 4ul; ++step) {
        on_screen[step] = 0ul;
        in_shadow[step] = 0ul;
    }
    WritePrivateProfileStringA(section, 0, 0, V9X_CSQ_PATH);
    hr = IDirectDraw_SetDisplayMode(dd, 640ul, 480ul, 16ul);
    v9x_csq_hr(section, "SetModeHr", hr);
    if (hr != DD_OK) {
        v9x_csq_text(section, "Verdict", "NO-MODE");
        return;
    }
    v9x_csq_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS;
    desc.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    hr = IDirectDraw_CreateSurface(dd, &desc, &primary, 0);
    v9x_csq_hr(section, "CreateHr", hr);
    if (hr != DD_OK) {
        v9x_csq_text(section, "Verdict", "NO-SURFACE");
        return;
    }
    v9x_csq_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
    desc.dwWidth = 640ul;
    desc.dwHeight = 480ul;
    hr = IDirectDraw_CreateSurface(dd, &desc, &picture, 0);
    v9x_csq_hr(section, "PictureHr", hr);
    if (hr != DD_OK) {
        IDirectDrawSurface_Release(primary);
        v9x_csq_text(section, "Verdict", "NO-SURFACE");
        return;
    }
    v9x_csq_zero(&format, sizeof(format));
    format.dwSize = sizeof(format);
    IDirectDrawSurface_GetPixelFormat(primary, &format);
    colours[0] = format.dwGBitMask == 0x03e0ul ? V9X_CSQ_FILL_555
                                                : V9X_CSQ_FILL_565;
    colours[1] = V9X_CSQ_COPY_OTHER;

    shared = v9x_csq_shared();
    if (shared == 0 || shared->fb.linear_base == 0ul ||
        shared->fb.bits_per_pixel != 16ul) {
        IDirectDrawSurface_Release(picture);
        IDirectDrawSurface_Release(primary);
        v9x_csq_text(section, "Verdict", "NO-SHARED");
        return;
    }
    if (clipped) {
        hr = IDirectDraw_CreateClipper(dd, 0, &clipper, 0);
        if (hr == DD_OK) {
            IDirectDrawClipper_SetHWnd(clipper, 0, v9x_csq_window);
            hr = IDirectDrawSurface_SetClipper(primary, clipper);
        }
        v9x_csq_hr(section, "ClipperHr", hr);
    }
    SetCursorPos((int)x, (int)y);
    for (frame = 0ul; frame < V9X_CSQ_STILL_SETTLE + V9X_CSQ_COPY_FRAMES;
         ++frame) {
        DWORD fill = colours[frame & 1ul];
        DWORD old = colours[(frame + 1ul) & 1ul];
        DWORD drawn = 0ul;
        DWORD left = 0ul;
        DWORD fills;
        LONG row;
        LONG column;

        v9x_csq_pump();
        for (fills = 0ul; fills < fill_count; ++fills) {
            v9x_csq_fill(picture, fill);
        }
        hr = IDirectDrawSurface_Blt(primary, 0, picture, 0, DDBLT_WAIT, 0);
        /* Straight after the copy, then 2, 8 and 20 ms on: on the screen
         * and in the driver's shadow of it. */
        for (step = 0ul; step < 4ul; ++step) {
            if (waits[step] != 0ul) {
                Sleep(waits[step]);
            }
            if (frame < V9X_CSQ_STILL_SETTLE) {
                continue;
            }
            if (v9x_csq_cursor_in(shared, shared->fb.linear_base) == 2) {
                ++on_screen[step];
            }
            if (shared->shadow_linear != 0ul &&
                v9x_csq_cursor_in(shared, shared->shadow_linear) == 2) {
                ++in_shadow[step];
            }
        }
        if (frame < V9X_CSQ_STILL_SETTLE) {
            continue;
        }
        for (row = y - 8l; row < y + V9X_CSQ_CURSOR_CELL + 8l; ++row) {
            const WORD *from =
                (const WORD *)(shared->fb.linear_base +
                               (DWORD)row * shared->fb.pitch);

            for (column = x - 8l; column < x + V9X_CSQ_CURSOR_CELL + 8l;
                 ++column) {
                DWORD pixel = from[column];

                if (pixel == old) {
                    ++left;
                } else if (pixel != fill) {
                    ++drawn;
                }
            }
        }
        if (drawn == 0ul) {
            ++missing;
        }
        if (left != 0ul) {
            ++stale;
            stale_pixels += left;
        }
    }
    v9x_csq_hr(section, "LastHr", hr);
    v9x_csq_uint(section, "ShadowHold", shared->shadow_hold);
    v9x_csq_uint(section, "CursorShown", shared->flip_cursor.shown);
    v9x_csq_uint(section, "Frames", V9X_CSQ_COPY_FRAMES);
    v9x_csq_uint(section, "FramesWithoutCursor", missing);
    v9x_csq_uint(section, "FramesWithStale", stale);
    v9x_csq_uint(section, "StalePixels", stale_pixels);
    {
        char text[64];

        wsprintfA(text, "%lu %lu %lu %lu", on_screen[0], on_screen[1],
                  on_screen[2], on_screen[3]);
        v9x_csq_text(section, "FramesOnScreenAt0-2-8-20ms", text);
        wsprintfA(text, "%lu %lu %lu %lu", in_shadow[0], in_shadow[1],
                  in_shadow[2], in_shadow[3]);
        v9x_csq_text(section, "FramesInShadowAt0-2-8-20ms", text);
    }
    v9x_csq_log(log_section);
    if (missing * 10ul > V9X_CSQ_COPY_FRAMES) {
        v9x_csq_text(section, "Verdict", "HIDDEN");
        v9x_csq_copy_bad |= clipped;
    } else if (stale * 10ul > V9X_CSQ_COPY_FRAMES) {
        v9x_csq_text(section, "Verdict", "STALE");
        v9x_csq_copy_bad |= clipped;
    } else {
        v9x_csq_text(section, "Verdict", "CURSOR");
    }
    if (clipper != 0) {
        IDirectDrawSurface_SetClipper(primary, 0);
        IDirectDrawClipper_Release(clipper);
    }
    IDirectDrawSurface_Release(picture);
    IDirectDrawSurface_Release(primary);
}

/* Pixels of the field Case640Moves crosses that are not `fill`, in the
 * frame buffer or the shadow at `base`. The field takes in the DIB Engine's
 * block round every place of the pointer. */
static DWORD v9x_csq_moves_other(const V9X_DD_SHARED *shared, DWORD base,
                                 DWORD fill)
{
    LONG right = V9X_CSQ_MOVES_LEFT +
                 V9X_CSQ_MOVES_STEPS * V9X_CSQ_MOVES_STEP +
                 V9X_CSQ_CURSOR_CELL + 16l;
    LONG bottom = V9X_CSQ_MOVES_TOP +
                  V9X_CSQ_MOVES_ROWS * V9X_CSQ_MOVES_ROW_HEIGHT +
                  V9X_CSQ_CURSOR_CELL;
    DWORD other = 0ul;
    LONG row;
    LONG column;

    for (row = V9X_CSQ_MOVES_TOP - 16l; row < bottom; ++row) {
        const WORD *from =
            (const WORD *)(base + (DWORD)row * shared->fb.pitch);

        for (column = V9X_CSQ_MOVES_LEFT - 16l; column < right; ++column) {
            if (from[column] != (WORD)fill) {
                ++other;
            }
        }
    }
    return other;
}

/* Small moves over a picture the shadow has not got; see the head of this
 * file. */
static void v9x_csq_moves_case(LPDIRECTDRAW dd, const char *section)
{
    const V9X_DD_SHARED *shared;
    LPDIRECTDRAWSURFACE primary = 0;
    DDSURFACEDESC desc;
    DDPIXELFORMAT format;
    HRESULT hr;
    DWORD fill;
    DWORD frame;
    DWORD old;
    DWORD before;
    DWORD after;
    LONG row;
    LONG step;

    WritePrivateProfileStringA(section, 0, 0, V9X_CSQ_PATH);
    hr = IDirectDraw_SetDisplayMode(dd, 640ul, 480ul, 16ul);
    v9x_csq_hr(section, "SetModeHr", hr);
    if (hr != DD_OK) {
        v9x_csq_text(section, "Verdict", "NO-MODE");
        return;
    }
    v9x_csq_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS;
    desc.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    hr = IDirectDraw_CreateSurface(dd, &desc, &primary, 0);
    v9x_csq_hr(section, "CreateHr", hr);
    if (hr != DD_OK) {
        v9x_csq_text(section, "Verdict", "NO-SURFACE");
        return;
    }
    v9x_csq_zero(&format, sizeof(format));
    format.dwSize = sizeof(format);
    IDirectDrawSurface_GetPixelFormat(primary, &format);
    fill = format.dwGBitMask == 0x03e0ul ? V9X_CSQ_FILL_555
                                         : V9X_CSQ_FILL_565;
    shared = v9x_csq_shared();
    if (shared == 0 || shared->fb.linear_base == 0ul ||
        shared->fb.bits_per_pixel != 16ul) {
        IDirectDrawSurface_Release(primary);
        v9x_csq_text(section, "Verdict", "NO-SHARED");
        return;
    }

    SetCursorPos((int)V9X_CSQ_MOVES_PARK_X, (int)V9X_CSQ_MOVES_PARK_Y);
    for (frame = 0ul; frame < V9X_CSQ_STILL_SETTLE; ++frame) {
        v9x_csq_pump();
        v9x_csq_fill(primary, fill);
        Sleep(16ul);
    }
    /* A fill may still be queued: the case reads through the flat address. */
    Sleep(250ul);
    before = v9x_csq_moves_other(shared, shared->fb.linear_base, fill);
    old = shared->shadow_linear != 0ul ?
              v9x_csq_moves_other(shared, shared->shadow_linear, fill) : 0ul;

    for (row = 0l; row < V9X_CSQ_MOVES_ROWS; ++row) {
        for (step = 0l; step < V9X_CSQ_MOVES_STEPS; ++step) {
            LONG along = (row & 1l) != 0l ? V9X_CSQ_MOVES_STEPS - step : step;

            SetCursorPos((int)(V9X_CSQ_MOVES_LEFT +
                               along * V9X_CSQ_MOVES_STEP),
                         (int)(V9X_CSQ_MOVES_TOP +
                               row * V9X_CSQ_MOVES_ROW_HEIGHT + step / 3l));
            v9x_csq_pump();
            Sleep(8ul);
        }
    }
    SetCursorPos((int)V9X_CSQ_MOVES_PARK_X, (int)V9X_CSQ_MOVES_PARK_Y);
    v9x_csq_pump();
    Sleep(250ul);
    after = v9x_csq_moves_other(shared, shared->fb.linear_base, fill);

    v9x_csq_uint(section, "ShadowHold", shared->shadow_hold);
    v9x_csq_uint(section, "CursorShown", shared->flip_cursor.shown);
    v9x_csq_uint(section, "Moves",
                 (DWORD)(V9X_CSQ_MOVES_ROWS * V9X_CSQ_MOVES_STEPS));
    v9x_csq_uint(section, "OldInShadow", old);
    v9x_csq_uint(section, "OtherBefore", before);
    v9x_csq_uint(section, "OtherAfter", after);
    if (before != 0ul || old == 0ul) {
        v9x_csq_text(section, "Verdict", "NOT-TESTED");
    } else if (after != 0ul) {
        v9x_csq_text(section, "Verdict", "PATCHES");
        v9x_csq_copy_bad = 1;
    } else {
        v9x_csq_text(section, "Verdict", "CLEAN");
    }
    IDirectDrawSurface_Release(primary);
}

void __stdcall V9xCursorSquareProbeEntry(void)
{
    V9X_CSQ_CREATE create;
    LPDIRECTDRAW dd = 0;
    WNDCLASSA window_class;
    HRESULT hr;

    CreateDirectoryA("C:\\V9XDIAG", 0);
    if (v9x_csq_has_switch("/peek")) {
        v9x_csq_peek();
        ExitProcess(0u);
    }
    if (v9x_csq_has_switch("/splash")) {
        v9x_csq_splash();
        ExitProcess(0u);
    }
    if (v9x_csq_has_switch("/dump")) {
        if (v9x_csq_has_switch("/dumpsky")) {
            v9x_csq_dump_top = 0ul;
        }
        if (v9x_csq_has_switch("/dumpmid")) {
            v9x_csq_dump_left = V9X_CSQ_DUMP_MID_LEFT;
            v9x_csq_dump_top = V9X_CSQ_DUMP_MID_TOP;
        }
        v9x_csq_dump();
        ExitProcess(0u);
    }
    if (v9x_csq_has_switch("/sample")) {
        v9x_csq_sample();
        ExitProcess(0u);
    }
    if (v9x_csq_has_switch("/watch")) {
        v9x_csq_watch();
        ExitProcess(0u);
    }
    WritePrivateProfileStringA("CursorSquare", 0, 0, V9X_CSQ_PATH);
    v9x_csq_text("CursorSquare", "Build", V9X_BUILD_ID);
    v9x_csq_log("ShadowLogBefore");

    v9x_csq_zero(&window_class, sizeof(window_class));
    window_class.lpfnWndProc = v9x_csq_proc;
    window_class.hInstance = GetModuleHandleA(0);
    window_class.hCursor = LoadCursorA(0, IDC_ARROW);
    window_class.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    window_class.lpszClassName = "V9xCursorSquare";
    RegisterClassA(&window_class);
    v9x_csq_window = CreateWindowExA(WS_EX_TOPMOST, "V9xCursorSquare",
                                     "V9XCURSQ", WS_POPUP | WS_VISIBLE, 0, 0,
                                     GetSystemMetrics(SM_CXSCREEN),
                                     GetSystemMetrics(SM_CYSCREEN), 0, 0,
                                     window_class.hInstance, 0);
    if (v9x_csq_window == 0) {
        v9x_csq_text("CursorSquare", "Result", "FAIL-WINDOW");
        ExitProcess(1u);
    }
    SetForegroundWindow(v9x_csq_window);
    v9x_csq_pump();

    create = (V9X_CSQ_CREATE)GetProcAddress(LoadLibraryA("DDRAW.DLL"),
                                            "DirectDrawCreate");
    if (create == 0 || create(0, &dd, 0) != DD_OK) {
        v9x_csq_text("CursorSquare", "Result", "FAIL-DDRAW");
        ExitProcess(1u);
    }
    hr = IDirectDraw_SetCooperativeLevel(dd, v9x_csq_window,
                                         DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN |
                                         DDSCL_ALLOWMODEX);
    v9x_csq_hr("CursorSquare", "CooperativeHr", hr);
    if (hr != DD_OK) {
        IDirectDraw_Release(dd);
        v9x_csq_text("CursorSquare", "Result", "FAIL-COOPERATIVE");
        ExitProcess(1u);
    }

    v9x_csq_moves_case(dd, "Case640Moves");
    v9x_csq_copy_case(dd, "Case640CopyClipOne", "Case640CopyClipOneLog", 1,
                      1ul);
    v9x_csq_copy_case(dd, "Case640CopyClip", "Case640CopyClipLog", 1,
                      V9X_CSQ_COPY_FILLS);
    v9x_csq_copy_case(dd, "Case640Copy", "Case640CopyLog", 0, 1ul);
    v9x_csq_case(dd, "Case320Flip", 320ul, 240ul, V9X_CSQ_STYLE_FLIP);
    v9x_csq_case(dd, "Case320Blit", 320ul, 240ul, V9X_CSQ_STYLE_BLIT);
    v9x_csq_case(dd, "Case640Flip", 640ul, 480ul, V9X_CSQ_STYLE_FLIP);
    v9x_csq_case(dd, "Case640Blit", 640ul, 480ul, V9X_CSQ_STYLE_BLIT);
    v9x_csq_case(dd, "Case640Still", 640ul, 480ul, V9X_CSQ_STYLE_STILL);
    v9x_csq_case(dd, "Case640StillFlip", 640ul, 480ul,
                 V9X_CSQ_STYLE_STILL_FLIP);

    IDirectDraw_RestoreDisplayMode(dd);
    IDirectDraw_SetCooperativeLevel(dd, v9x_csq_window, DDSCL_NORMAL);
    IDirectDraw_Release(dd);
    DestroyWindow(v9x_csq_window);
    v9x_csq_log("ShadowLogAfter");
    v9x_csq_text("CursorSquare", "Result",
                 v9x_csq_square_seen || v9x_csq_trail_seen ||
                         v9x_csq_copy_bad ? "FAIL" : "PASS");
    if (v9x_csq_square_seen) {
        ExitProcess(2u);
    }
    if (v9x_csq_trail_seen) {
        ExitProcess(3u);
    }
    ExitProcess(v9x_csq_copy_bad ? 4u : 0u);
}
