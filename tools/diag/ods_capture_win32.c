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

/*
 * Where a thread stands: its registers and the top of its stack, for an
 * exception as it is raised and for the thread the program ends in. A game
 * that catches its own fault and ends itself says nothing otherwise
 * (Hitman: Blood Money, 2027-01-01). The modules' bases, below, name the
 * addresses.
 */
#define ODS_THREADS    64u
#define ODS_STACK      48u
/* A program may raise many it handles: C++ throws, a probe's reads. */
#define ODS_FIRST_MAX  60ul

static DWORD ods_thread_id[ODS_THREADS];
static HANDLE ods_thread[ODS_THREADS];

static void ods_thread_add(DWORD id, HANDLE handle)
{
    unsigned i;

    for (i = 0u; i < ODS_THREADS; ++i) {
        if (ods_thread[i] == 0) {
            ods_thread_id[i] = id;
            ods_thread[i] = handle;
            return;
        }
    }
}

static void ods_thread_gone(DWORD id)
{
    unsigned i;

    for (i = 0u; i < ODS_THREADS; ++i) {
        if (ods_thread[i] != 0 && ods_thread_id[i] == id) {
            ods_thread[i] = 0;
        }
    }
}

static void ods_where(HANDLE process, DWORD id)
{
    static CONTEXT context;
    static DWORD stack[ODS_STACK];
    char line[200];
    DWORD got = 0ul;
    unsigned i;

    for (i = 0u; i < ODS_THREADS; ++i) {
        if (ods_thread[i] != 0 && ods_thread_id[i] == id) {
            break;
        }
    }
    context.ContextFlags = CONTEXT_FULL;
    if (i == ODS_THREADS || !GetThreadContext(ods_thread[i], &context)) {
        ods_line("  [no context]");
        return;
    }
    wsprintfA(line, "  eip=%08lX esp=%08lX ebp=%08lX eax=%08lX ebx=%08lX "
              "ecx=%08lX edx=%08lX esi=%08lX edi=%08lX", context.Eip,
              context.Esp, context.Ebp, context.Eax, context.Ebx, context.Ecx,
              context.Edx, context.Esi, context.Edi);
    ods_line(line);
    (void)ReadProcessMemory(process, (const void *)context.Esp, stack,
                            sizeof(stack), &got);
    for (i = 0u; i + 8u <= got / 4ul; i += 8u) {
        wsprintfA(line, "  +%03X %08lX %08lX %08lX %08lX %08lX %08lX %08lX "
                  "%08lX", i * 4u, stack[i], stack[i + 1u], stack[i + 2u],
                  stack[i + 3u], stack[i + 4u], stack[i + 5u], stack[i + 6u],
                  stack[i + 7u]);
        ods_line(line);
    }
}

void __stdcall V9xOdsEntry(void)
{
    STARTUPINFOA startup;
    PROCESS_INFORMATION child;
    DEBUG_EVENT event;
    char line[200];
    char *command;
    DWORD started;
    DWORD exit_code = 2ul;
    DWORD first_chances = 0ul;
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
            if (event.u.Exception.dwFirstChance == 0ul ||
                ++first_chances <= ODS_FIRST_MAX) {
                wsprintfA(line, "[%lu] Exception=%08lX at %08lX (%s chance) "
                          "thread=%08lX args=%lu %08lX %08lX",
                          (unsigned long)(GetTickCount() - started),
                          (unsigned long)record->ExceptionCode,
                          (unsigned long)record->ExceptionAddress,
                          event.u.Exception.dwFirstChance == 0ul ? "second"
                                                                 : "first",
                          (unsigned long)event.dwThreadId,
                          (unsigned long)record->NumberParameters,
                          (unsigned long)record->ExceptionInformation[0],
                          (unsigned long)record->ExceptionInformation[1]);
                ods_line(line);
                ods_where(child.hProcess, event.dwThreadId);
            }
            verdict = DBG_EXCEPTION_NOT_HANDLED;
            break;
        }
        case CREATE_THREAD_DEBUG_EVENT:
            ods_thread_add(event.dwThreadId, event.u.CreateThread.hThread);
            break;
        case EXIT_THREAD_DEBUG_EVENT:
            ods_thread_gone(event.dwThreadId);
            break;
        case CREATE_PROCESS_DEBUG_EVENT:
            ods_thread_add(event.dwThreadId,
                           event.u.CreateProcessInfo.hThread);
            if (event.u.CreateProcessInfo.hFile != 0) {
                CloseHandle(event.u.CreateProcessInfo.hFile);
            }
            break;
        case LOAD_DLL_DEBUG_EVENT:
        {
            /* Named by the export table's own name: Windows 98 gives no
             * lpImageName that can be read. */
            BYTE *base = (BYTE *)event.u.LoadDll.lpBaseOfDll;
            DWORD at = 0ul;
            DWORD got;
            char name[32];

            name[0] = '\0';
            (void)ReadProcessMemory(child.hProcess, base + 0x3cul, &at, 4ul,
                                    &got);
            (void)ReadProcessMemory(child.hProcess, base + at + 0x78ul, &at,
                                    4ul, &got);
            if (at != 0ul) {
                (void)ReadProcessMemory(child.hProcess, base + at + 0xcul,
                                        &at, 4ul, &got);
                (void)ReadProcessMemory(child.hProcess, base + at, name,
                                        sizeof(name) - 1u, &got);
                name[sizeof(name) - 1u] = '\0';
            }
            wsprintfA(line, "Module=%08lX %s", (unsigned long)base, name);
            ods_line(line);
        }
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
            ods_where(child.hProcess, event.dwThreadId);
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
