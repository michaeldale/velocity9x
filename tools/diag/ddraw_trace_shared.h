/*
 * What V9XDDTR.EXE (ddraw_trace_start_win32.c) leaves in the started
 * program for V9XDD.DLL (ddraw_trace_proxy_win32.c): at the end of the page
 * its PE header is mapped in, past the header itself, which no program uses.
 */
#ifndef V9X_DDRAW_TRACE_SHARED_H
#define V9X_DDRAW_TRACE_SHARED_H

#define V9X_DDTRACE_OFFSET 0x0f80ul
#define V9X_DDTRACE_MAGIC  0x44583956ul   /* "V9XD" */
/* The jump put over the program's first instruction, and what it covers. */
#define V9X_DDTRACE_JUMP_BYTES 5u

typedef struct v9x_ddtrace_note {
    DWORD magic;
    DWORD entry;
    BYTE covered[8];
    char library[16];
    BYTE stub[32];
} V9X_DDTRACE_NOTE;

typedef char v9x_ddtrace_note_fits[
    sizeof(V9X_DDTRACE_NOTE) <= 0x1000ul - V9X_DDTRACE_OFFSET ? 1 : -1];

#endif
