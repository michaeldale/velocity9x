/*
 * V9XGAFL.EXE: does the GeForce RTX 3080 (GA102) follow the VGA display
 * start in the modes its VBE sets?
 *
 * Phase 4 of docs\plans\nvidia-ga102-rtx3080.md. This BIOS answers VBE 4F07
 * with 014Fh, so nothing of its own moves the start; the writer the other
 * NVIDIA cards use is still in the image (C000:86AB) with no caller. It puts
 * a dword address in CR0C and CR0D (bits 15:0), CR35 (23:16) and CR34
 * (29:24), with CR3F = 57h as the unlock the int 10h entry writes
 * (C000:1511), the layout measured on the GT218
 * (docs\decisions\2026-11-16-gt218-flips-through-vga-crtc.md).
 *
 * Two moves, each held and then undone, for someone at the monitor: a
 * read-back proves only that the register keeps a value.
 *
 *   low   0C000h dwords in CR0C/CR0D: 48 rows at a 4096-byte pitch;
 *   mid   020000h dwords, by CR35 = 02h: 128 rows.
 *
 * Usage: V9XGAFL [/hold:seconds], 6 by default, 3 between. Nothing is
 * written unless PCI 10DE:2216 is present; /anycard is for a virtual
 * machine, where the run itself is what is tested. Writes
 * C:\V9XDIAG\V9XGAFL.INI before each step, so a hang leaves the step.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "velocity9x/diagpaths.h"
#include "velocity9x/nv50_crtc.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_GAFL_PATH     V9X_DIAG_PATH("V9XGAFL.INI")
#define V9X_GAFL_CARD     0x221610deul
#define V9X_GAFL_LOW      0x0000c000ul
#define V9X_GAFL_MID      0x00020000ul
#define V9X_GAFL_HOLD     6ul
#define V9X_GAFL_HOLD_MAX 60ul
#define V9X_GAFL_GAP_MS   3000ul
#define V9X_GAFL_COUNT_MS 1000ul

#define V9X_PORT_MISC     0x03ccu
#define V9X_PORT_INDEX    0x03d4u
#define V9X_PORT_DATA     0x03d5u
#define V9X_PORT_STATUS   0x03dau
#define V9X_PORT_PCI_ADDR 0x0cf8u
#define V9X_PORT_PCI_DATA 0x0cfcu
#define V9X_MISC_COLOUR   0x01u
#define V9X_VRETRACE      0x08u

static BYTE v9x_inpb(WORD port);
#pragma aux v9x_inpb = "in al,dx" parm [dx] value [al] modify exact [al]

static void v9x_outpb(WORD port, BYTE value);
#pragma aux v9x_outpb = "out dx,al" parm [dx] [al] modify exact []

static DWORD v9x_inpd(WORD port);
#pragma aux v9x_inpd = "in eax,dx" parm [dx] value [eax] modify exact [eax]

static void v9x_outpd(WORD port, DWORD value);
#pragma aux v9x_outpd = "out dx,eax" parm [dx] [eax] modify exact []

static void v9x_text(const char *key, const char *value)
{
    WritePrivateProfileStringA("Start", key, value, V9X_GAFL_PATH);
    WritePrivateProfileStringA(0, 0, 0, V9X_GAFL_PATH);
}

static void v9x_hex(const char *key, DWORD value)
{
    char text[16];

    wsprintfA(text, "%08lX", value);
    v9x_text(key, text);
}

static void v9x_number(const char *key, DWORD value)
{
    char text[16];

    wsprintfA(text, "%lu", value);
    v9x_text(key, text);
}

static BYTE v9x_cr_read(BYTE index)
{
    v9x_outpb(V9X_PORT_INDEX, index);
    return v9x_inpb(V9X_PORT_DATA);
}

static void v9x_cr_write(BYTE index, BYTE value)
{
    v9x_outpb(V9X_PORT_INDEX, index);
    v9x_outpb(V9X_PORT_DATA, value);
}

/* The switch's text after its name in the command line, or null. */
static const char *v9x_switch(const char *name)
{
    const char *line = GetCommandLineA();
    int length = lstrlenA(name);

    while (*line != '\0') {
        if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, line,
                           length, name, length) == CSTR_EQUAL) {
            return line + length;
        }
        ++line;
    }
    return 0;
}

static DWORD v9x_hold_seconds(void)
{
    const char *at = v9x_switch("/hold:");
    DWORD value = 0ul;

    while (at != 0 && *at >= '0' && *at <= '9' &&
           value <= V9X_GAFL_HOLD_MAX) {
        value = value * 10ul + (DWORD)(*at - '0');
        ++at;
    }
    return value == 0ul || value > V9X_GAFL_HOLD_MAX ? V9X_GAFL_HOLD : value;
}

/* Whether PCI function 0 of any slot is the card. */
static int v9x_card_present(void)
{
    DWORD saved = v9x_inpd(V9X_PORT_PCI_ADDR);
    DWORD slot;
    int found = 0;

    for (slot = 0ul; slot < 0x2000ul && !found; ++slot) {
        v9x_outpd(V9X_PORT_PCI_ADDR, 0x80000000ul | (slot << 11));
        found = v9x_inpd(V9X_PORT_PCI_DATA) == V9X_GAFL_CARD;
    }
    v9x_outpd(V9X_PORT_PCI_ADDR, saved);
    return found;
}

/* Vertical retraces in V9X_GAFL_COUNT_MS, by the VGA status port: what a
 * flip would be paced by. */
static DWORD v9x_retraces(void)
{
    DWORD started = GetTickCount();
    DWORD edges = 0ul;
    BYTE was = V9X_VRETRACE;
    BYTE now;

    while (GetTickCount() - started < V9X_GAFL_COUNT_MS) {
        now = (BYTE)(v9x_inpb(V9X_PORT_STATUS) & V9X_VRETRACE);
        if (now != 0u && was == 0u) {
            ++edges;
        }
        was = now;
    }
    return edges;
}

static DWORD v9x_start_read(void)
{
    return ((DWORD)v9x_cr_read(V9X_NV50_CR_START_TOP) << 24) |
           ((DWORD)v9x_cr_read(V9X_NV50_CR_START_MID) << 16) |
           ((DWORD)v9x_cr_read(V9X_NV50_CR_START_HIGH) << 8) |
           (DWORD)v9x_cr_read(V9X_NV50_CR_START_LOW);
}

/* The BIOS's order (C000:86AB): CR0C, CR0D, CR35, CR34. */
static void v9x_start_write(DWORD start)
{
    v9x_cr_write(V9X_NV50_CR_START_HIGH, (BYTE)(start >> 8));
    v9x_cr_write(V9X_NV50_CR_START_LOW, (BYTE)start);
    v9x_cr_write(V9X_NV50_CR_START_MID, (BYTE)(start >> 16));
    v9x_cr_write(V9X_NV50_CR_START_TOP, (BYTE)(start >> 24));
}

/* One move, unlocked around each write so that a program that sets a mode
 * during the hold finds the lock as it left it. */
static void v9x_move(const char *name, DWORD start, DWORD hold_ms)
{
    char key[32];
    DWORD before;
    BYTE index;
    BYTE lock;

    v9x_text("Step", name);
    index = v9x_inpb(V9X_PORT_INDEX);
    lock = v9x_cr_read(V9X_NV50_CR_LOCK);
    v9x_cr_write(V9X_NV50_CR_LOCK, V9X_NV50_CR_UNLOCK);
    before = v9x_start_read();
    v9x_start_write(start);
    wsprintfA(key, "%sBefore", name);
    v9x_hex(key, before);
    wsprintfA(key, "%sWritten", name);
    v9x_hex(key, start);
    wsprintfA(key, "%sReadBack", name);
    v9x_hex(key, v9x_start_read());
    v9x_cr_write(V9X_NV50_CR_LOCK, lock);
    Sleep(hold_ms);

    v9x_cr_write(V9X_NV50_CR_LOCK, V9X_NV50_CR_UNLOCK);
    v9x_start_write(before);
    wsprintfA(key, "%sRestored", name);
    v9x_hex(key, v9x_start_read());
    v9x_cr_write(V9X_NV50_CR_LOCK, lock);
    v9x_outpb(V9X_PORT_INDEX, index);
}

static void v9x_registers(void)
{
    char text[3 * 16 + 1];
    char key[16];
    BYTE index = v9x_inpb(V9X_PORT_INDEX);
    BYTE lock = v9x_cr_read(V9X_NV50_CR_LOCK);
    DWORD at;

    v9x_hex("LockBefore", lock);
    v9x_cr_write(V9X_NV50_CR_LOCK, V9X_NV50_CR_UNLOCK);
    v9x_hex("LockOpen", v9x_cr_read(V9X_NV50_CR_LOCK));
    for (at = 0ul; at < 0x40ul; ++at) {
        wsprintfA(text + (at & 15ul) * 3ul, "%02X ",
                  (DWORD)v9x_cr_read((BYTE)at));
        if ((at & 15ul) == 15ul) {
            wsprintfA(key, "Cr%02lX", at & 0x30ul);
            v9x_text(key, text);
        }
    }
    v9x_cr_write(V9X_NV50_CR_LOCK, lock);
    v9x_outpb(V9X_PORT_INDEX, index);
}

void __stdcall V9xGa102StartEntry(void)
{
    DWORD hold_ms = v9x_hold_seconds() * 1000ul;
    int present;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    WritePrivateProfileStringA("Start", 0, 0, V9X_GAFL_PATH);
    v9x_text("Build", V9X_BUILD_ID);
    v9x_text("Result", "INCOMPLETE");
    present = v9x_card_present();
    v9x_number("CardPresent", (DWORD)present);
    if (!present && v9x_switch("/anycard") == 0) {
        v9x_text("Result", "NO-RTX3080");
        ExitProcess(2u);
    }
    if ((v9x_inpb(V9X_PORT_MISC) & V9X_MISC_COLOUR) == 0u) {
        v9x_text("Result", "MONO-CRTC-NOT-WRITTEN");
        ExitProcess(3u);
    }
    v9x_number("Width", (DWORD)GetSystemMetrics(SM_CXSCREEN));
    v9x_number("Height", (DWORD)GetSystemMetrics(SM_CYSCREEN));
    v9x_number("RetracesASecond", v9x_retraces());
    v9x_registers();

    v9x_move("Low", V9X_GAFL_LOW, hold_ms);
    v9x_text("Step", "gap");
    Sleep(V9X_GAFL_GAP_MS);
    v9x_move("Mid", V9X_GAFL_MID, hold_ms);
    v9x_text("Step", "end");
    v9x_text("Result", "COMPLETE");
    ExitProcess(0u);
}
