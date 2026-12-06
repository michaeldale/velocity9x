#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

/*
 * V9XODS.EXE: run a program as its debugger and keep what it writes with
 * OutputDebugString, in C:\V9XDIAG\V9XODS.TXT.
 *
 * On Windows 9x a debug string goes to the debugger attached to its
 * process (or to a kernel debugger), so the DirectX 9 debug runtime's
 * reasons - why it refuses a HAL, which call failed validation - reach
 * nobody unless something is attached. This attaches: CreateProcess with
 * DEBUG_ONLY_THIS_PROCESS, then each OUTPUT_DEBUG_STRING_EVENT read out of
 * the debuggee with ReadProcessMemory. Exceptions are passed back to the
 * program unhandled (its own breakpoint at start is continued), and the
 * text of any second-chance exception is written before the program dies.
 * Step 1 of docs\plans\directx9c-shader-model-3.md.
 *
 *   V9XODS.EXE <program> [arguments]
 *
 * Exit code: the program's, or 2 when it could not be started.
 */

#define ODS_TEXT_PATH "C:\\V9XDIAG\\V9XODS.TXT"
/* Longest debug string kept; the rest is cut. */
#define ODS_STRING_MAX 1024u

static HANDLE ods_file = INVALID_HANDLE_VALUE;

static void ods_write(const char *text, DWORD length)
{
    DWORD written;

    if (ods_file != INVALID_HANDLE_VALUE) {
        WriteFile(ods_file, text, length, &written, 0);
        FlushFileBuffers(ods_file);
    }
}

static void ods_line(const char *text)
{
    ods_write(text, (DWORD)lstrlenA(text));
    ods_write("\r\n", 2ul);
}

/* The program's command line: everything after this program's name. */
static char *ods_tail(char *line)
{
    int quoted = 0;

    if (*line == '"') {
        quoted = 1;
        ++line;
    }
    while (*line != '\0' && (quoted ? *line != '"' : *line != ' ')) {
        ++line;
    }
    if (*line == '"') {
        ++line;
    }
    while (*line == ' ') {
        ++line;
    }
    return line;
}

/* One debug string: the program's ms since start, then its text, with
 * the program's own line ends kept. */
static void ods_string(HANDLE process, const OUTPUT_DEBUG_STRING_INFO *info,
                       DWORD started)
{
    static char text[ODS_STRING_MAX + 1u];
    char stamp[24];
    DWORD length = info->nDebugStringLength;
    DWORD got = 0ul;

    if (info->fUnicode != 0 || length == 0ul) {
        return;
    }
    if (length > ODS_STRING_MAX) {
        length = ODS_STRING_MAX;
    }
    if (!ReadProcessMemory(process, info->lpDebugStringData, text, length,
                           &got)) {
        ods_line("[unreadable debug string]");
        return;
    }
    text[got] = '\0';
    wsprintfA(stamp, "[%lu] ", (unsigned long)(GetTickCount() - started));
    ods_write(stamp, (DWORD)lstrlenA(stamp));
    ods_write(text, (DWORD)lstrlenA(text));
    if (got == 0ul || (text[lstrlenA(text) - 1] != '\n')) {
        ods_write("\r\n", 2ul);
    }
}

void __stdcall V9xOdsEntry(void)
{
    STARTUPINFOA startup;
    PROCESS_INFORMATION child;
    DEBUG_EVENT event;
    char line[160];
    char *command;
    DWORD started;
    DWORD exit_code = 2ul;
    int seen_breakpoint = 0;

    CreateDirectoryA("C:\\V9XDIAG", 0);
    ods_file = CreateFileA(ODS_TEXT_PATH, GENERIC_WRITE, FILE_SHARE_READ, 0,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    ods_line("[V9xOds]Build=" V9X_BUILD_ID);
    command = ods_tail(GetCommandLineA());
    ods_write("Command=", 8ul);
    ods_line(command);
    if (*command == '\0') {
        ods_line("Result=NO-COMMAND");
        ExitProcess(2u);
    }

    {
        BYTE *at = (BYTE *)&startup;
        DWORD i;

        /* No ZeroMemory: it is memset, and this links no C runtime. */
        for (i = 0ul; i < sizeof(startup); ++i) {
            at[i] = 0u;
        }
    }
    startup.cb = sizeof(startup);
    if (!CreateProcessA(0, command, 0, 0, FALSE, DEBUG_ONLY_THIS_PROCESS, 0,
                        0, &startup, &child)) {
        wsprintfA(line, "Result=NO-START error=%lu",
                  (unsigned long)GetLastError());
        ods_line(line);
        ExitProcess(2u);
    }
    started = GetTickCount();

    for (;;) {
        DWORD verdict = DBG_CONTINUE;

        if (!WaitForDebugEvent(&event, INFINITE)) {
            ods_line("Result=WAIT-FAILED");
            break;
        }
        switch (event.dwDebugEventCode) {
        case OUTPUT_DEBUG_STRING_EVENT:
            ods_string(child.hProcess, &event.u.DebugString, started);
            break;
        case EXCEPTION_DEBUG_EVENT:
        {
            const EXCEPTION_RECORD *record =
                &event.u.Exception.ExceptionRecord;

            /* The loader's breakpoint at start is the debugger's own. */
            if (record->ExceptionCode == EXCEPTION_BREAKPOINT &&
                !seen_breakpoint) {
                seen_breakpoint = 1;
                break;
            }
            if (event.u.Exception.dwFirstChance == 0ul) {
                wsprintfA(line, "Exception=%08lX at %08lX (second chance)",
                          (unsigned long)record->ExceptionCode,
                          (unsigned long)record->ExceptionAddress);
                ods_line(line);
            }
            verdict = DBG_EXCEPTION_NOT_HANDLED;
            break;
        }
        case CREATE_PROCESS_DEBUG_EVENT:
            if (event.u.CreateProcessInfo.hFile != 0) {
                CloseHandle(event.u.CreateProcessInfo.hFile);
            }
            break;
        case LOAD_DLL_DEBUG_EVENT:
            if (event.u.LoadDll.hFile != 0) {
                CloseHandle(event.u.LoadDll.hFile);
            }
            break;
        case EXIT_PROCESS_DEBUG_EVENT:
            exit_code = event.u.ExitProcess.dwExitCode;
            wsprintfA(line, "Result=EXITED code=%lu ms=%lu",
                      (unsigned long)exit_code,
                      (unsigned long)(GetTickCount() - started));
            ods_line(line);
            ContinueDebugEvent(event.dwProcessId, event.dwThreadId,
                               DBG_CONTINUE);
            CloseHandle(child.hThread);
            CloseHandle(child.hProcess);
            CloseHandle(ods_file);
            ExitProcess((UINT)exit_code);
        default:
            break;
        }
        ContinueDebugEvent(event.dwProcessId, event.dwThreadId, verdict);
    }
    CloseHandle(ods_file);
    ExitProcess((UINT)exit_code);
}
