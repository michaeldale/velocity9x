/* The display page stores one profile; the active display driver is the only
 * component that identifies hardware, checks routing or writes registers. */
#include <windows.h>
#include <commctrl.h>
#include <prsht.h>
#include "velocity9x/win9x_ddraw_abi.h"
#include "settings_propsheet.h"
#define V9X_PANEL_PARSE
#include "velocity9x/panel_settings.h"
#include "velocity9x/diagpaths.h"

static int panel_request(int operation, void *out, int bytes)
{
    HDC dc = GetDC(NULL);
    V9X_DCICMD command = {0};
    int answered;
    if (!dc)
        return 0;
    command.dwCommand = V9X_DDPANEL;
    command.dwVersion = V9X_DD_VERSION;
    command.dwParam1 = operation;
    command.dwParam2 = bytes;
    answered =
        ExtEscape(dc, V9X_DCICOMMAND, sizeof(command), (LPCSTR)&command, bytes, (LPSTR)out);
    ReleaseDC(NULL, dc);
    return answered > 0;
}

static int panel_escape(int operation)
{
    DWORD status = 0;
    return panel_request(operation, &status, sizeof(status)) &&
                   (status & 0xff00) == V9X_PANEL_SIGNATURE
               ? (int)status
               : 0;
}

int v9x_panel_present(void)
{
    char vendor[8], device[8];
    GetPrivateProfileStringA("Velocity9xHardware", "VendorId", "", vendor, sizeof(vendor),
                             V9X_DIAG_HW_INI);
    GetPrivateProfileStringA("Velocity9xHardware", "DeviceId", "", device, sizeof(device),
                             V9X_DIAG_HW_INI);
    if (lstrcmpA(vendor, "8086") || lstrcmpA(device, "0416") ||
        !(panel_escape(V9X_PANEL_QUERY) & V9X_PANEL_LCD))
        return 0;
    InitCommonControls();
    return 1;
}

static const char *option_text(int field, int index, char *buffer)
{
    static const char *const filters[] = {"Medium", "Sharp", "Soft"};
    static const char *const sizes[] = {"Centered 1:1",     "Preserve aspect",
                                        "Fill panel",       "Force 4:3 (DOS sizes)",
                                        "Centered integer", "Integer 4:3 (DOS sizes)"};
    int percent;
    if (!index)
        return "Unavailable";
    switch (field) {
    case PF_FILTER:
        return filters[index - 1];
    case PF_SIZE:
        return sizes[index - 1];
    case PF_LIGHT:
        percent = 5 + index * 5;
        break;
    case PF_CONTRAST:
        percent = 65 + index * 5;
        break;
    case PF_SATURATION:
        percent = (index - 1) * 10;
        break;
    case PF_GAMMA:
        wsprintfA(buffer, "%u.%u", (index + 7) / 10, (index + 7) % 10);
        return buffer;
    default:
        percent = 45 + index * 5;
        break;
    }
    wsprintfA(buffer, "%u %%", percent);
    return buffer;
}

struct panel_page {
    V9X_PANEL_READINGS readings;
    unsigned char selection[PF_COUNT]; /* Zero follows firmware. */
    BOOL dirty;
};

static const unsigned char required_caps[PF_COUNT] = {
    V9X_PANEL_LCD, V9X_PANEL_LCD, V9X_PANEL_LIGHT, V9X_PANEL_CSC, V9X_PANEL_CSC,
    V9X_PANEL_LUT, V9X_PANEL_CSC, V9X_PANEL_CSC,   V9X_PANEL_CSC};

/* An inherited dropdown has one read-only entry for the measured result.
 * Manual choices carry their original SYSTEM.INI indices as item data. */
static void show_choices(HWND combo, int field, int selection, const char *inherited)
{
    static const unsigned char filter_order[] = {3, 1, 2}; /* Soft, Medium, Sharp */
    char label[48];
    int i, step, item;
    SendMessageA(combo, CB_RESETCONTENT, 0, 0);
    if (!selection) {
        SendMessageA(combo, CB_ADDSTRING, 0, (LPARAM)inherited);
        SendMessageA(combo, CB_SETCURSEL, 0, 0);
        return;
    }
    for (i = 0; i < panel_max[field]; i++) {
        step = field == PF_FILTER ? filter_order[i] : i + 1;
        item = (int)SendMessageA(combo, CB_ADDSTRING, 0,
                                 (LPARAM)option_text(field, step, label));
        if (item < 0)
            continue;
        SendMessageA(combo, CB_SETITEMDATA, item, step);
        if (step == selection)
            SendMessageA(combo, CB_SETCURSEL, item, 0);
    }
}

static void show_row(HWND dialog, const struct panel_page *page, int field)
{
    const V9X_PANEL_READINGS *r = &page->readings;
    HWND control = GetDlgItem(dialog, V9X_IDC_PANEL_FIRST + field);
    int own = page->selection[field];
    int step = own ? own : r->steps[field];
    BOOL available = (r->status & required_caps[field]) != 0;
    char label[48];
    const char *value = option_text(field, step, label);

    if (!own && field == PF_SIZE && r->width && r->height) {
        wsprintfA(label, r->native_size ? "%u x %u (native 1:1)" : "%u x %u", r->width, r->height);
        value = label;
    } else if (!own && field == PF_LIGHT && step) {
        wsprintfA(label, "%u %%", r->brightness_percent);
        value = label;
    } else if (!own && field == PF_FILTER && r->native_size && !step) {
        value = "Bypassed";
    }
    if (field == PF_FILTER || field == PF_SIZE) {
        show_choices(control, field, own, value);
    } else {
        LONG style = GetWindowLongA(control, GWL_STYLE);
        SetDlgItemTextA(dialog, V9X_IDC_PANEL_VALUE + field, value);
        SetWindowLongA(control, GWL_STYLE, step ? style & ~TBS_NOTHUMB : style | TBS_NOTHUMB);
        if (step)
            SendMessageA(control, TBM_SETPOS, TRUE, step);
        InvalidateRect(control, NULL, TRUE);
    }
    CheckDlgButton(dialog, V9X_IDC_PANEL_CHECK + field, own ? BST_UNCHECKED : BST_CHECKED);
    EnableWindow(GetDlgItem(dialog, V9X_IDC_PANEL_CHECK + field), available || own);
    EnableWindow(control, available && own);
}

static void refresh_page(HWND dialog, struct panel_page *page)
{
    int i;
    static const V9X_PANEL_READINGS empty = {0};
    page->readings = empty;
    panel_request(V9X_PANEL_READBACK, &page->readings, sizeof(page->readings));
    for (i = 0; i < PF_COUNT; i++)
        show_row(dialog, page, i);
    SetDlgItemTextA(dialog, V9X_IDC_PANEL_STATUS,
                    page->readings.status & V9X_PANEL_LCD
                        ? ""
                        : "Internal panel unavailable.");
}

static BOOL init_panel(HWND dialog)
{
    struct panel_page *page = LocalAlloc(LPTR, sizeof(*page));
    char text[48];
    int i;
    if (!page)
        return FALSE;
    SetWindowLongA(dialog, DWL_USER, (LONG)page);
    GetPrivateProfileStringA(V9X_PANEL_SECTION, V9X_PANEL_KEY, "", text, sizeof(text),
                             V9X_PANEL_FILE);
    panel_decode(text, page->selection);
    for (i = PF_LIGHT; i < PF_COUNT; i++) {
        SendDlgItemMessageA(dialog, V9X_IDC_PANEL_FIRST + i, TBM_SETRANGE, FALSE,
                            MAKELONG(1, panel_max[i]));
        SendDlgItemMessageA(dialog, V9X_IDC_PANEL_FIRST + i, TBM_SETPAGESIZE, 0, 1);
    }
    refresh_page(dialog, page);
    return TRUE;
}

static void changed(HWND dialog, struct panel_page *page)
{
    page->dirty = TRUE;
    SendMessageA(GetParent(dialog), PSM_CHANGED, (WPARAM)dialog, 0);
}

static BOOL save_panel(const struct panel_page *page)
{
    char text[48], *next = text;
    int i, any = 0;
    for (i = 0; i < PF_COUNT; i++) {
        any |= page->selection[i];
        if (i)
            *next++ = ',';
        next += wsprintfA(next, "%u", (unsigned)page->selection[i]);
    }
    return WritePrivateProfileStringA(V9X_PANEL_SECTION, V9X_PANEL_KEY, any ? text : NULL,
                                      V9X_PANEL_FILE) &&
           panel_escape(V9X_PANEL_APPLY);
}

BOOL CALLBACK v9x_panel_dialog_proc(HWND dialog, UINT msg, WPARAM wp, LPARAM lp)
{
    struct panel_page *page = (struct panel_page *)GetWindowLongA(dialog, DWL_USER);
    static const unsigned char initial[PF_COUNT] = {1, 2, 19, 7, 11, 3, 11, 11, 11};
    int i, step;
    if (msg == WM_INITDIALOG)
        return init_panel(dialog);
    if (!page)
        return FALSE;
    switch (msg) {
    case WM_DEVICECHANGE:
    case WM_DISPLAYCHANGE:
        refresh_page(dialog, page);
        break;
    case WM_HSCROLL:
        if (!lp)
            break;
        i = GetDlgCtrlID((HWND)lp) - V9X_IDC_PANEL_FIRST;
        if (i < PF_LIGHT || i >= PF_COUNT || !page->selection[i])
            break;
        step = (int)SendMessageA((HWND)lp, TBM_GETPOS, 0, 0);
        if (page->selection[i] != step) {
            char label[48];
            page->selection[i] = (unsigned char)step;
            SetDlgItemTextA(dialog, V9X_IDC_PANEL_VALUE + i, option_text(i, step, label));
            changed(dialog, page);
        }
        return TRUE;
    case WM_COMMAND:
        i = LOWORD(wp) - V9X_IDC_PANEL_FIRST;
        if ((i == PF_FILTER || i == PF_SIZE) && HIWORD(wp) == CBN_SELCHANGE) {
            int item = (int)SendMessageA((HWND)lp, CB_GETCURSEL, 0, 0);
            step = (int)SendMessageA((HWND)lp, CB_GETITEMDATA, item, 0);
            if (page->selection[i] && step >= 1 && step <= panel_max[i] &&
                step != page->selection[i]) {
                page->selection[i] = (unsigned char)step;
                changed(dialog, page);
            }
            return TRUE;
        }
        if (HIWORD(wp) != BN_CLICKED)
            break;
        i = LOWORD(wp) - V9X_IDC_PANEL_CHECK;
        if (LOWORD(wp) == V9X_IDC_PANEL_RESET) {
            for (i = 0; i < PF_COUNT; i++)
                page->selection[i] = 0;
            refresh_page(dialog, page);
        } else if (i >= 0 && i < PF_COUNT) {
            step = page->readings.steps[i];
            page->selection[i] = IsDlgButtonChecked(dialog, LOWORD(wp))
                                     ? 0
                                     : (step ? (unsigned char)step : initial[i]);
            show_row(dialog, page, i);
        } else
            break;
        changed(dialog, page);
        return TRUE;
    case WM_NOTIFY:
        if (((NMHDR *)lp)->code == (UINT)PSN_SETACTIVE)
            refresh_page(dialog, page);
        else if (((NMHDR *)lp)->code == (UINT)PSN_APPLY) {
            if (page->dirty && !save_panel(page)) {
                MessageBoxA(dialog, "Could not save or apply panel settings.",
                            "Velocity9x Panel", MB_OK | MB_ICONEXCLAMATION);
                SetWindowLongA(dialog, DWL_MSGRESULT, PSNRET_INVALID_NOCHANGEPAGE);
            } else {
                page->dirty = FALSE;
                refresh_page(dialog, page);
                SetWindowLongA(dialog, DWL_MSGRESULT, PSNRET_NOERROR);
            }
            return TRUE;
        }
        break;
    case WM_DESTROY:
        SetWindowLongA(dialog, DWL_USER, 0);
        LocalFree(page);
        break;
    }
    return FALSE;
}
