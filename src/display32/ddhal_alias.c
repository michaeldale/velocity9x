/*
 * DirectDraw's own mapping of the frame buffer, write-combined like the
 * driver's (include\velocity9x\heap_alias.h for why and for the policy).
 */
#include "ddhal_internal.h"
#include "velocity9x/heap_alias.h"
#include "velocity9x/pat.h"

/*
 * phaiHeapAliases in DDRAWI_DIRECTDRAW_GBL (DDRAWI.H, 98 DDK), and the
 * HEAPALIASINFO it points to: a reference count, flags, a count of rows and
 * their address. The field is DirectDraw's own. Read the same in the DirectX
 * 9 runtime on Windows 98 SE, where its rows matched the page tables
 * (docs\probe\hd4600-lock-alias-2027-01-01\). A DirectDraw older than
 * DirectX 5 has no such field; what is read there fails the checks below or
 * the mini-VDD's own.
 */
#define V9X_ALIAS_GBL_RECORD 0x5e4ul

typedef struct v9x_alias_info {
    DWORD references;
    DWORD flags;
    DWORD count;
    const struct v9x_heap_alias_row *rows;
} V9X_ALIAS_INFO;

static struct v9x_heap_alias_state v9x_alias_state;

/* A new session may have a new mini-VDD answer: ask again. */
void v9x_alias_new_session(void)
{
    v9x_alias_state.record = 0ul;
    v9x_alias_state.off = 0ul;
}

/* Ring 0's answer, V9X_PAT_DIOC_NO_COVER where there is nobody to ask. */
static DWORD v9x_alias_ask(DWORD linear, DWORD bytes)
{
    DWORD request[2];
    DWORD answer[3];
    DWORD returned = 0ul;
    HANDLE device = CreateFileA("\\\\.\\V9XMINI", 0ul, 0ul, 0,
                                OPEN_EXISTING, 0ul, 0);

    if (device == INVALID_HANDLE_VALUE) {
        return V9X_PAT_DIOC_NO_COVER;
    }
    request[0] = linear;
    request[1] = bytes;
    answer[0] = V9X_PAT_DIOC_NO_COVER;
    if (!DeviceIoControl(device, V9X_PAT_DIOC_ALIAS, request,
                         sizeof(request), answer, sizeof(answer), &returned,
                         0) || returned != sizeof(answer)) {
        answer[0] = V9X_PAT_DIOC_NO_COVER;
    }
    CloseHandle(device);
    return answer[0];
}

void v9x_alias_cover(DWORD direct_draw)
{
    const DWORD *field = (const DWORD *)(direct_draw + V9X_ALIAS_GBL_RECORD);
    const V9X_ALIAS_INFO *info;
    DWORD linear;
    DWORD bytes;

    if (v9x_hal == 0 || direct_draw == 0ul || v9x_alias_state.off != 0ul ||
        IsBadReadPtr(field, sizeof(DWORD))) {
        return;
    }
    if (!v9x_heap_alias_due(&v9x_alias_state, *field, GetCurrentProcessId(),
                            GetTickCount())) {
        return;
    }
    info = (const V9X_ALIAS_INFO *)*field;
    if (IsBadReadPtr(info, sizeof(*info)) ||
        info->count > V9X_HEAP_ALIAS_ROWS_MAX ||
        IsBadReadPtr(info->rows, info->count * sizeof(*info->rows))) {
        return;
    }
    if (!v9x_heap_alias_pick(info->flags, info->rows, info->count,
                             v9x_hal->fb.physical_base, &linear, &bytes)) {
        return;
    }
    /* An MTRR covers both mappings, or nothing is write-combined: either
     * way there is nothing to do until the next session. */
    if (v9x_alias_ask(linear, bytes) == V9X_PAT_DIOC_NO_COVER) {
        v9x_alias_state.off = 1ul;
    }
}
