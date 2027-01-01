/*
 * FIRSTF: every fault of a program, before the program's own handlers see it.
 *
 *   FIRSTF.EXE C:\PATH\GAME.EXE
 *   FIRSTF.EXE /attach GAME.EXE     one that is running already
 *
 * Starts the program as its debugger, which Windows tells of an exception
 * first, and passes each on unhandled, so that the program goes on as without
 * it. For each: code, address, module, registers, the bytes at the address,
 * what the registers point at, the stack, and for an access violation what was
 * read or written where. Then the modules, and the exit code. Writes
 * C:\V9XDIAG\FIRSTF.TXT, flushed line by line. At most 60 exceptions, and
 * 12 of one address.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>

#define MODULES 128
#define THREADS 64

static HANDLE g_out, g_process;
static struct { DWORD base, size; char name[40]; } g_module[MODULES];
static struct { DWORD id; HANDLE handle; } g_thread[THREADS];
static int g_modules, g_threads;

static void put(const char *s)
{
    DWORD w;

    WriteFile(g_out, s, lstrlenA(s), &w, 0);
    WriteFile(g_out, "\r\n", 2, &w, 0);
    FlushFileBuffers(g_out);
}

static int peek(DWORD at, void *to, DWORD bytes)
{
    DWORD got = 0;

    return ReadProcessMemory(g_process, (LPCVOID)at, to, bytes, &got) && got == bytes;
}

static void add_module(DWORD base)
{
    DWORD pe = 0, size = 0, dir = 0, name = 0;
    int i;

    if (g_modules >= MODULES) {
        return;
    }
    g_module[g_modules].base = base;
    lstrcpyA(g_module[g_modules].name, "?");
    if (peek(base + 0x3c, &pe, 4) && pe < 0x1000) {
        peek(base + pe + 80, &size, 4);
        /* The name in the export table; a program has none. */
        if (peek(base + pe + 120, &dir, 4) && dir && peek(base + dir + 12, &name, 4) && name) {
            for (i = 0; i < 39; ++i) {
                if (!peek(base + name + i, &g_module[g_modules].name[i], 1) || !g_module[g_modules].name[i]) {
                    break;
                }
            }
            g_module[g_modules].name[i] = 0;
        }
    }
    g_module[g_modules].size = size;
    ++g_modules;
}

static void where(DWORD at, char *to)
{
    MEMORY_BASIC_INFORMATION m;
    WORD mark = 0;
    int i;

    for (i = g_modules - 1; i >= 0; --i) {
        if (at >= g_module[i].base && at < g_module[i].base + g_module[i].size) {
            wsprintfA(to, "%s+%lX", g_module[i].name, at - g_module[i].base);
            return;
        }
    }
    /* One that was not announced. */
    if (at >= 0x10000ul && VirtualQueryEx(g_process, (LPCVOID)at, &m, sizeof(m)) == sizeof(m) && m.AllocationBase &&
        peek((DWORD)m.AllocationBase, &mark, 2) && mark == 0x5a4d && g_modules < MODULES) {
        add_module((DWORD)m.AllocationBase);
        i = g_modules - 1;
        if (at >= g_module[i].base && at < g_module[i].base + g_module[i].size) {
            wsprintfA(to, "%s+%lX", g_module[i].name, at - g_module[i].base);
            return;
        }
        --g_modules;
    }
    lstrcpyA(to, "no module");
}

static void bytes_at(const char *what, DWORD at)
{
    BYTE b[32];
    char l[200];
    int i, n = 0;

    wsprintfA(l, "  %s %08lX:", what, at);
    for (i = 0; i < 32; ++i) {
        if (peek(at + i, &b[i], 1)) {
            wsprintfA(l + lstrlenA(l), " %02X", b[i]);
            ++n;
        }
    }
    if (!n) {
        lstrcatA(l, " not readable");
    }
    put(l);
}

static void exception(const DEBUG_EVENT *e)
{
    static DWORD seen[60];
    static int count;
    const EXCEPTION_RECORD *r = &e->u.Exception.ExceptionRecord;
    DWORD at = (DWORD)r->ExceptionAddress, stack[96];
    CONTEXT c;
    HANDLE thread = 0;
    char l[400], w[80];
    int i, same = 0;

    for (i = 0; i < count; ++i) {
        same += seen[i] == at;
    }
    if (count >= 60 || same >= 12) {
        return;
    }
    seen[count++] = at;
    where(at, w);
    wsprintfA(l, "[%lu] %s chance %08lX at %08lX %s, thread %08lX, tick %lu", (DWORD)count,
              e->u.Exception.dwFirstChance ? "first" : "SECOND", r->ExceptionCode, at, w, e->dwThreadId, GetTickCount());
    if (r->ExceptionCode == 0xC0000005ul && r->NumberParameters >= 2) {
        wsprintfA(l + lstrlenA(l), ", %s %08lX", r->ExceptionInformation[0] ? "writing" : "reading", r->ExceptionInformation[1]);
    }
    put(l);
    for (i = 0; i < g_threads; ++i) {
        if (g_thread[i].id == e->dwThreadId) {
            thread = g_thread[i].handle;
        }
    }
    c.ContextFlags = CONTEXT_FULL;
    if (!thread || !GetThreadContext(thread, &c)) {
        put("  no registers");
        return;
    }
    wsprintfA(l, "  eax %08lX ebx %08lX ecx %08lX edx %08lX esi %08lX edi %08lX ebp %08lX esp %08lX eip %08lX flags %08lX",
              c.Eax, c.Ebx, c.Ecx, c.Edx, c.Esi, c.Edi, c.Ebp, c.Esp, c.Eip, c.EFlags);
    put(l);
    bytes_at("before", at - 32);
    bytes_at("code", at);
    bytes_at("eax", c.Eax);
    bytes_at("ecx", c.Ecx);
    bytes_at("edx", c.Edx);
    bytes_at("esi", c.Esi);
    bytes_at("edi", c.Edi);
    /* The stack, and which of it points into code. */
    l[0] = 0;
    for (i = 0; i < 96 && peek(c.Esp + i * 4, &stack[i], 4); ++i) {
        wsprintfA(l + lstrlenA(l), "%s%08lX", i % 12 ? " " : "  ", stack[i]);
        if (i % 12 == 11) {
            put(l);
            l[0] = 0;
        }
    }
    if (l[0]) {
        put(l);
    }
    {
        int k = i;

        for (i = 0; i < k; ++i) {
            where(stack[i], w);
            if (lstrcmpA(w, "no module") != 0) {
                wsprintfA(l, "    esp+%03X %08lX %s", i * 4, stack[i], w);
                put(l);
            }
        }
    }
    {
        MEMORYSTATUS m;

        m.dwLength = sizeof(m);
        GlobalMemoryStatus(&m);
        wsprintfA(l, "  memory: %lu MB of %lu MB free, page file %lu MB free", m.dwAvailPhys >> 20, m.dwTotalPhys >> 20, m.dwAvailPageFile >> 20);
        put(l);
    }
}

void __stdcall FirstFMain(void)
{
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    DEBUG_EVENT e;
    char dir[MAX_PATH], l[300];
    char *cmd = GetCommandLineA();
    DWORD how, *z;
    int i, running = 1, breaks = 0;

    g_out = CreateFileA("C:\\V9XDIAG\\FIRSTF.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    /* Past this program's own name. */
    if (*cmd == '"') {
        for (++cmd; *cmd && *cmd != '"'; ++cmd) { }
        if (*cmd) {
            ++cmd;
        }
    } else {
        while (*cmd && *cmd != ' ') {
            ++cmd;
        }
    }
    while (*cmd == ' ') {
        ++cmd;
    }
    lstrcpynA(dir, *cmd == '"' ? cmd + 1 : cmd, MAX_PATH);
    for (i = lstrlenA(dir); i > 0 && dir[i] != '\\'; --i) { }
    dir[i] = 0;
    for (z = (DWORD *)&si, i = 0; i < (int)sizeof(si) / 4; ++i) {
        z[i] = 0;
    }
    si.cb = sizeof(si);
    wsprintfA(l, "program: %s", cmd);
    put(l);
    if (cmd[0] == '/' && cmd[1] == 'a') {
        HMODULE k = GetModuleHandleA("KERNEL32.DLL");
        HANDLE (WINAPI *snap)(DWORD, DWORD) = (HANDLE (WINAPI *)(DWORD, DWORD))GetProcAddress(k, "CreateToolhelp32Snapshot");
        BOOL (WINAPI *first)(HANDLE, PROCESSENTRY32 *) = (BOOL (WINAPI *)(HANDLE, PROCESSENTRY32 *))GetProcAddress(k, "Process32First");
        BOOL (WINAPI *next)(HANDLE, PROCESSENTRY32 *) = (BOOL (WINAPI *)(HANDLE, PROCESSENTRY32 *))GetProcAddress(k, "Process32Next");
        PROCESSENTRY32 p;
        HANDLE s = snap(TH32CS_SNAPPROCESS, 0);
        const char *name = cmd + 8;
        DWORD pid = 0;
        int n;

        p.dwSize = sizeof(p);
        if (first(s, &p)) {
            do {
                n = lstrlenA(p.szExeFile) - lstrlenA(name);
                if (n >= 0 && lstrcmpiA(p.szExeFile + n, name) == 0) {
                    pid = p.th32ProcessID;
                }
            } while (next(s, &p));
        }
        if (!pid || !DebugActiveProcess(pid)) {
            wsprintfA(l, "not attached: process %08lX, error %lu", pid, GetLastError());
            put(l);
            ExitProcess(2);
        }
        put("attached");
    } else if (!CreateProcessA(0, cmd, 0, 0, FALSE, DEBUG_ONLY_THIS_PROCESS, 0, dir[0] ? dir : 0, &si, &pi)) {
        wsprintfA(l, "not started, error %lu", GetLastError());
        put(l);
        ExitProcess(2);
    }
    while (running && WaitForDebugEvent(&e, INFINITE)) {
        how = DBG_CONTINUE;
        switch (e.dwDebugEventCode) {
        case CREATE_PROCESS_DEBUG_EVENT:
            g_process = e.u.CreateProcessInfo.hProcess;
            g_thread[g_threads].id = e.dwThreadId;
            g_thread[g_threads++].handle = e.u.CreateProcessInfo.hThread;
            add_module((DWORD)e.u.CreateProcessInfo.lpBaseOfImage);
            lstrcpyA(g_module[0].name, "program");
            break;
        case CREATE_THREAD_DEBUG_EVENT:
            if (g_threads < THREADS) {
                g_thread[g_threads].id = e.dwThreadId;
                g_thread[g_threads++].handle = e.u.CreateThread.hThread;
            }
            break;
        case LOAD_DLL_DEBUG_EVENT:
            add_module((DWORD)e.u.LoadDll.lpBaseOfDll);
            break;
        case EXCEPTION_DEBUG_EVENT:
            /* The one breakpoint Windows itself sets at the start. */
            if (e.u.Exception.ExceptionRecord.ExceptionCode == EXCEPTION_BREAKPOINT && breaks++ == 0) {
                break;
            }
            exception(&e);
            how = DBG_EXCEPTION_NOT_HANDLED;
            break;
        case EXIT_PROCESS_DEBUG_EVENT:
            wsprintfA(l, "exit code %08lX, tick %lu", e.u.ExitProcess.dwExitCode, GetTickCount());
            put(l);
            running = 0;
            break;
        }
        ContinueDebugEvent(e.dwProcessId, e.dwThreadId, how);
    }
    for (i = 0; i < g_modules; ++i) {
        wsprintfA(l, "module %08lX-%08lX %s", g_module[i].base, g_module[i].base + g_module[i].size, g_module[i].name);
        put(l);
    }
    put("RESULT DONE");
    CloseHandle(g_out);
    ExitProcess(0);
}
