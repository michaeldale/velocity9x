/*
 * DEADFLT: a program whose exception filter is gone when it crashes, as Need
 * for Speed Porsche on M-VEYK4N. Starts DirectDraw, which loads the HAL and
 * its crash recorder, sets a filter, and reads address 10h. Argument:
 *   /dead   the filter's memory is freed first
 *   /live   it is still there; it must be called, once, and ends the program
 *   /none   no filter
 * C:\V9XDIAG\V9XTRACE.INI must then name this fault: code C0000005 at the
 * address DEADFLT.TXT gives, in one context. SetErrorMode keeps Windows'
 * own message away.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef HRESULT (__stdcall *F2)(void *, DWORD, DWORD);
typedef HRESULT (__stdcall *F3)(void *, DWORD, DWORD, DWORD);
#define VT(o, i) ((*(void ***)(o))[i])
static HANDLE g_out;
static int g_calls;
static void put(const char *s) { DWORD w; WriteFile(g_out, s, lstrlenA(s), &w, 0); WriteFile(g_out, "\r\n", 2, &w, 0); FlushFileBuffers(g_out); }
static LONG WINAPI live(struct _EXCEPTION_POINTERS *e)
{
    char l[100];
    wsprintfA(l, "the program's filter was called, time %d, for %08lX at %08lX", ++g_calls, e->ExceptionRecord->ExceptionCode, (DWORD)e->ExceptionRecord->ExceptionAddress); put(l);
    return EXCEPTION_EXECUTE_HANDLER;
}
static DWORD second(void) { return *(volatile DWORD *)0x20; }
static LONG WINAPI again(struct _EXCEPTION_POINTERS *e)
{
    char l[100];
    wsprintfA(l, "the program's filter was called, time %d, for %08lX at %08lX", ++g_calls, e->ExceptionRecord->ExceptionCode, (DWORD)e->ExceptionRecord->ExceptionAddress); put(l);
    if (g_calls > 1) return EXCEPTION_EXECUTE_HANDLER;
    e->ContextRecord->Eip = (DWORD)second;
    return EXCEPTION_CONTINUE_EXECUTION;
}
/* The faulting read on its own, so that its address can be named. */
static DWORD peek(volatile DWORD *at) { return *at; }
static DWORD (* volatile g_peek)(volatile DWORD *at) = peek;
void __stdcall DeadFltMain(void)
{
    HRESULT (__stdcall *create)(void *, void **, void *) = (HRESULT (__stdcall *)(void *, void **, void *))GetProcAddress(LoadLibraryA("DDRAW.DLL"), "DirectDrawCreate");
    void *dd = 0; char l[160]; const char *c = GetCommandLineA(); BYTE *page; LPTOP_LEVEL_EXCEPTION_FILTER f = 0;
    c += lstrlenA(c) - 5;
    g_out = CreateFileA("C:\\V9XDIAG\\DEADFLT.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    wsprintfA(l, "%s: DirectDrawCreate %08lX", c, create ? (DWORD)create(0, &dd, 0) : 0xfffffffful); put(l);
    { DWORD d[27]; void *s = 0; int i; HRESULT hr; for (i = 0; i < 27; ++i) d[i] = 0; ((F2)VT(dd, 20))(dd, 0, 8); d[0] = 108; d[1] = 7; d[2] = d[3] = 64; d[26] = 0x4040; hr = ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&s, 0); wsprintfA(l, "surface %08lX, the HAL is at %08lX", hr, (DWORD)GetModuleHandleA("V9XHAL.DLL")); put(l); }
    { HANDLE t = CreateFileA("C:\\V9XDIAG\\V9XTRACE.INI", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0); CloseHandle(t); }
    if (lstrcmpiA(c, "/dead") == 0) {
        page = (BYTE *)VirtualAlloc(0, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); page[0] = 0x33; page[1] = 0xc0; page[2] = 0xc2; page[3] = 4; page[4] = 0;
        f = (LPTOP_LEVEL_EXCEPTION_FILTER)page; SetUnhandledExceptionFilter(f); VirtualFree(page, 0, MEM_RELEASE);
    } else if (lstrcmpiA(c, "/twic") == 0) { f = again; SetUnhandledExceptionFilter(f);
    } else if (lstrcmpiA(c, "/live") == 0) { f = live; SetUnhandledExceptionFilter(f); }
    wsprintfA(l, "filter %08lX, the fault will be near %08lX", (DWORD)f, (DWORD)peek); put(l);
    g_peek((volatile DWORD *)0x10);
    put("NO FAULT"); ExitProcess(1);
}
