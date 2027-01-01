/*
 * The window of a full screen Direct3D 9 program, put right where the runtime
 * leaves it with the inside it had under a title bar (velocity9x\window_fit.h
 * says when and why).
 *
 * Asked at the end of V9xD3dContextCreate: the mode is set and the frame is off
 * by then, and the program has not got its device back yet, so it has not
 * looked at its window. Windows is asked for what the mode set's resize brings
 * at every other size: the same window, its frame worked out again. That sends
 * the program WM_NCCALCSIZE and WM_SIZE, as the runtime's own SetWindowPos does
 * moments before in the same call.
 *
 * Only a window of the calling thread is touched: a message to another
 * thread's could wait for a lock this call is made under.
 */
#include "ddhal_internal.h"
#include "velocity9x/window_fit.h"

#define V9X_WINDOW_SET_FLAGS (SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | \
                              SWP_NOACTIVATE | SWP_FRAMECHANGED)

typedef HWND (WINAPI *V9X_WINDOW_ACTIVE_FN)(void);
typedef DWORD (WINAPI *V9X_WINDOW_THREAD_FN)(HWND window, DWORD *pid);
typedef LONG (WINAPI *V9X_WINDOW_LONG_FN)(HWND window, int index);
typedef BOOL (WINAPI *V9X_WINDOW_RECT_FN)(HWND window, RECT *rect);
typedef BOOL (WINAPI *V9X_WINDOW_SET_FN)(HWND window, HWND after, int x,
                                         int y, int width, int height,
                                         UINT flags);

/* USER32 is not among the HAL's imports (ddhal_watch.c): DDHELP loads the
 * HAL too. A program with a window has it. */
void v9x_window_frame_refresh(void)
{
    HMODULE user = GetModuleHandleA("USER32.DLL");
    V9X_WINDOW_ACTIVE_FN active;
    V9X_WINDOW_THREAD_FN thread_of;
    V9X_WINDOW_LONG_FN long_of;
    V9X_WINDOW_RECT_FN outside_of;
    V9X_WINDOW_RECT_FN inside_of;
    V9X_WINDOW_SET_FN set;
    HWND window;
    RECT outside;
    RECT inside;

    if (user == 0 || v9x_hal == 0 || GetModuleHandleA("D3D9.DLL") == 0) {
        return;
    }
    active = (V9X_WINDOW_ACTIVE_FN)GetProcAddress(user, "GetActiveWindow");
    thread_of = (V9X_WINDOW_THREAD_FN)GetProcAddress(
        user, "GetWindowThreadProcessId");
    long_of = (V9X_WINDOW_LONG_FN)GetProcAddress(user, "GetWindowLongA");
    outside_of = (V9X_WINDOW_RECT_FN)GetProcAddress(user, "GetWindowRect");
    inside_of = (V9X_WINDOW_RECT_FN)GetProcAddress(user, "GetClientRect");
    set = (V9X_WINDOW_SET_FN)GetProcAddress(user, "SetWindowPos");
    if (active == 0 || thread_of == 0 || long_of == 0 || outside_of == 0 ||
        inside_of == 0 || set == 0) {
        return;
    }

    window = active();
    if (window == 0 || thread_of(window, 0) != GetCurrentThreadId() ||
        !outside_of(window, &outside) || !inside_of(window, &inside)) {
        return;
    }
    if (v9x_window_inside_stale((v9x_u32)long_of(window, GWL_STYLE),
                                outside.left, outside.top,
                                outside.right - outside.left,
                                outside.bottom - outside.top,
                                inside.right, inside.bottom,
                                (v9x_s32)v9x_hal->fb.width,
                                (v9x_s32)v9x_hal->fb.height) != 0ul) {
        (void)set(window, 0, 0, 0, 0, 0, V9X_WINDOW_SET_FLAGS);
    }
}
