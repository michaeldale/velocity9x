/*
 * V9XDDTR: starts a program with V9XDD.DLL (ddraw_trace_proxy_win32.c) in
 * place of ddraw.dll, so that what it asks of DirectDraw is logged.
 *
 *   V9XDDTR.EXE [/noglide | /sysglide] <full path of the program, no quotes>
 *
 * /noglide: the program is told there is no glide2x.dll. /sysglide: it gets
 * the system folder's, whatever its own folder holds.
 *
 * A ddraw.dll in the program's own folder is not enough on Windows 98: on
 * the 4570 (boot 639, 2026-12-28) V9XD32 got the system's all the same. So
 * the program is started suspended and changed in memory: the name DDRAW.DLL
 * in its image becomes V9XDD.DLL, for a program that calls LoadLibrary, and
 * a jump over its first instruction loads V9XDD.DLL, which then takes the
 * import table's ddraw.dll entries and puts the instruction back. The name
 * alone does nothing for Mortal Kombat 4, which imports ddraw.dll. No file
 * of the program is changed. This folder goes first in its PATH, so
 * V9XDD.DLL stays beside this program.
 *
 * Exit code: 0 when something was changed, 1 when not, 2 when nothing started.
 */
#include <windows.h>

#include "velocity9x/diagpaths.h"
#include "ddraw_trace_shared.h"

#define S_LOG_PATH   V9X_DIAG_PATH("V9XDDTR.LOG")
#define S_NAME_CHARS 9u
#define S_CHUNK      4096u

static const char s_from[S_NAME_CHARS + 1u] = "DDRAW.DLL";
static const char s_to[S_NAME_CHARS + 1u] = "V9XDD.DLL";
/* A chunk and the start of the next, for a name across the two. */
static BYTE s_buffer[S_CHUNK + S_NAME_CHARS];
static char s_path[2048];
static char s_folder[MAX_PATH];

static void s_log(const char *text)
{
    HANDLE file;
    DWORD written;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    file = CreateFileA(S_LOG_PATH, GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    (void)SetFilePointer(file, 0l, 0, FILE_END);
    (void)WriteFile(file, text, (DWORD)lstrlenA(text), &written, 0);
    CloseHandle(file);
}

/* Cut a path after its last backslash. */
static void s_cut(char *path)
{
    char *end = path;
    char *at;

    for (at = path; *at != '\0'; ++at) {
        if (*at == '\\') {
            end = at;
        }
    }
    *end = '\0';
}

static int s_same(const BYTE *at)
{
    unsigned i;

    for (i = 0u; i < S_NAME_CHARS; ++i) {
        BYTE c = at[i];

        if (c >= 'a' && c <= 'z') {
            c = (BYTE)(c - 'a' + 'A');
        }
        if (c != (BYTE)s_from[i]) {
            return 0;
        }
    }
    return 1;
}

static DWORD s_rename(HANDLE process, DWORD base, DWORD bytes)
{
    DWORD changed = 0ul;
    DWORD at;

    for (at = 0ul; at < bytes; at += S_CHUNK) {
        DWORD want = bytes - at < sizeof(s_buffer) ? bytes - at
                                                   : sizeof(s_buffer);
        DWORD got = 0ul;
        DWORD i;

        if (!ReadProcessMemory(process, (void *)(base + at), s_buffer, want,
                               &got) &&
            !ReadProcessMemory(process, (void *)(base + at), s_buffer,
                               want < S_CHUNK ? want : S_CHUNK, &got)) {
            continue;
        }
        for (i = 0ul; i < S_CHUNK && i + S_NAME_CHARS <= got; ++i) {
            void *target = (void *)(base + at + i);
            char line[120];
            DWORD old = 0ul;
            DWORD written = 0ul;
            BOOL done;

            if (!s_same(&s_buffer[i])) {
                continue;
            }
            (void)VirtualProtectEx(process, target, S_NAME_CHARS,
                                   PAGE_READWRITE, &old);
            done = WriteProcessMemory(process, target, (void *)s_to,
                                      S_NAME_CHARS, &written);
            wsprintfA(line, "start: name at %08lX changed=%d error=%lu\r\n",
                      (DWORD)target, done, done ? 0ul : GetLastError());
            s_log(line);
            if (done) {
                ++changed;
            }
        }
    }
    return changed;
}

static FARPROC s_load_library(void)
{
    return GetProcAddress(GetModuleHandleA("KERNEL32.DLL"), "LoadLibraryA");
}

static int s_starts(const char *text, const char *with)
{
    for (; *with != '\0'; ++text, ++with) {
        if (*text != *with) {
            return 0;
        }
    }
    return 1;
}

static BOOL s_put(HANDLE process, DWORD at, const void *bytes, DWORD count)
{
    DWORD old = 0ul;
    DWORD written = 0ul;

    (void)VirtualProtectEx(process, (void *)at, count,
                           PAGE_EXECUTE_READWRITE, &old);
    return WriteProcessMemory(process, (void *)at, (void *)bytes, count,
                              &written) && written == count;
}

static void s_dword(BYTE *at, DWORD value)
{
    at[0] = (BYTE)value;
    at[1] = (BYTE)(value >> 8);
    at[2] = (BYTE)(value >> 16);
    at[3] = (BYTE)(value >> 24);
}

/*
 * The note and its stub: PUSHAD, PUSH the library's name, CALL LoadLibraryA,
 * POPAD, JMP the entry point, whose bytes the library has put back by then.
 * KERNEL32 is at one address in every process on Windows 9x.
 */
static int s_hook_entry(HANDLE process, DWORD base, DWORD entry)
{
    static V9X_DDTRACE_NOTE note;
    DWORD at = base + V9X_DDTRACE_OFFSET;
    DWORD stub = at + (DWORD)(note.stub - (BYTE *)&note);
    BYTE jump[V9X_DDTRACE_JUMP_BYTES];
    DWORD got = 0ul;
    DWORD i;

    /* Another program's bytes there would be lost: only over zeros. */
    if (!ReadProcessMemory(process, (void *)at, &note, sizeof(note), &got) ||
        got != sizeof(note)) {
        s_log("start: the header page could not be read\r\n");
        return 0;
    }
    for (i = 0ul; i < sizeof(note); ++i) {
        if (((BYTE *)&note)[i] != 0u) {
            s_log("start: the header page is in use\r\n");
            return 0;
        }
    }
    if (!ReadProcessMemory(process, (void *)entry, note.covered,
                           V9X_DDTRACE_JUMP_BYTES, &got)) {
        return 0;
    }
    note.magic = V9X_DDTRACE_MAGIC;
    note.entry = entry;
    lstrcpyA(note.library, s_to);
    note.stub[0] = 0x60u;
    note.stub[1] = 0x68u;
    s_dword(&note.stub[2], at + (DWORD)(note.library - (char *)&note));
    note.stub[6] = 0xe8u;
    s_dword(&note.stub[7], (DWORD)s_load_library() - (stub + 11ul));
    note.stub[11] = 0x61u;
    note.stub[12] = 0xe9u;
    s_dword(&note.stub[13], entry - (stub + 17ul));
    jump[0] = 0xe9u;
    s_dword(&jump[1], stub - (entry + 5ul));
    return s_put(process, at, &note, sizeof(note)) &&
           s_put(process, entry, jump, V9X_DDTRACE_JUMP_BYTES);
}

void __stdcall V9xStartEntry(void)
{
    STARTUPINFOA startup;
    PROCESS_INFORMATION process;
    IMAGE_DOS_HEADER dos;
    IMAGE_NT_HEADERS nt;
    HANDLE file;
    const char *command = GetCommandLineA();
    char line[MAX_PATH + 80];
    DWORD got;
    DWORD changed;
    UINT length;
    BYTE *clear = (BYTE *)&startup;

    /* Past this program's own name, quoted or not. */
    if (*command == '"') {
        for (++command; *command != '\0' && *command != '"'; ++command) {
        }
        if (*command == '"') {
            ++command;
        }
    } else {
        for (; *command != '\0' && *command != ' '; ++command) {
        }
    }
    for (; *command == ' '; ++command) {
    }
    (void)SetEnvironmentVariableA("V9XNOGLIDE", 0);
    if (s_starts(command, "/noglide ")) {
        (void)SetEnvironmentVariableA("V9XNOGLIDE", "1");
        command += 9;
    } else if (s_starts(command, "/sysglide ")) {
        (void)SetEnvironmentVariableA("V9XNOGLIDE", "2");
        command += 10;
    }
    if (*command == '\0' || lstrlenA(command) >= MAX_PATH) {
        ExitProcess(2u);
    }
    file = CreateFileA(command, GENERIC_READ, FILE_SHARE_READ, 0,
                       OPEN_EXISTING, 0ul, 0);
    if (file == INVALID_HANDLE_VALUE ||
        !ReadFile(file, &dos, sizeof(dos), &got, 0) || got != sizeof(dos) ||
        SetFilePointer(file, dos.e_lfanew, 0, FILE_BEGIN) == 0xfffffffful ||
        !ReadFile(file, &nt, sizeof(nt), &got, 0) || got != sizeof(nt) ||
        nt.Signature != IMAGE_NT_SIGNATURE) {
        s_log("start: the program could not be read\r\n");
        ExitProcess(2u);
    }
    CloseHandle(file);

    length = GetModuleFileNameA(0, s_path, MAX_PATH);
    s_path[length] = '\0';
    s_cut(s_path);
    lstrcatA(s_path, ";");
    length = (UINT)lstrlenA(s_path);
    (void)GetEnvironmentVariableA("PATH", s_path + length,
                                  (DWORD)sizeof(s_path) - length);
    (void)SetEnvironmentVariableA("PATH", s_path);

    lstrcpyA(s_folder, command);
    s_cut(s_folder);
    for (got = 0ul; got < sizeof(startup); ++got) {
        clear[got] = 0u;
    }
    startup.cb = sizeof(startup);
    if (!CreateProcessA(command, 0, 0, 0, FALSE, CREATE_SUSPENDED, 0,
                        s_folder, &startup, &process)) {
        s_log("start: the program did not start\r\n");
        ExitProcess(2u);
    }
    changed = s_rename(process.hProcess, nt.OptionalHeader.ImageBase,
                       nt.OptionalHeader.SizeOfImage);
    changed += (DWORD)s_hook_entry(process.hProcess,
                                   nt.OptionalHeader.ImageBase,
                                   nt.OptionalHeader.ImageBase +
                                   nt.OptionalHeader.AddressOfEntryPoint);
    wsprintfA(line, "start: %lu changes, %s\r\n", changed, command);
    s_log(line);
    ResumeThread(process.hThread);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    ExitProcess(changed != 0ul ? 0u : 1u);
}
