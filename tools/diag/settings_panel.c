/*
 * The "Velocity9x Panel" tab (velocity9x\panel_controls.h). It stores one
 * profile in SYSTEM.INI and asks the display driver, through V9X_DDPANEL,
 * to apply it and to read back what the hardware shows. The driver alone
 * identifies the chip and touches registers, so this page names no chip:
 * it appears whenever the driver reports an internal panel. Contributed by
 * sdz (GitHub PR 51).
 */
#include <windows.h>
#include <commctrl.h>
#include <prsht.h>

#include "velocity9x/win9x_ddraw_abi.h"
#include "velocity9x/panel_controls.h"
#include "settings_propsheet.h"
#include "settings_panel.h"

#define V9X_PANEL_PAGE_TEXT 48

typedef struct v9x_panel_page {
    V9X_PANEL_READINGS readings;
    /* The page's choice per field; 0 follows the firmware. */
    unsigned char selection[V9X_PANEL_FIELD_COUNT];
    BOOL dirty;
} V9X_PANEL_PAGE;

/* The capability each field's control needs. */
static const unsigned char v9x_panel_required_caps[V9X_PANEL_FIELD_COUNT] = {
    V9X_PANEL_CAP_LCD, V9X_PANEL_CAP_LCD, V9X_PANEL_CAP_LIGHT,
    V9X_PANEL_CAP_CSC, V9X_PANEL_CAP_CSC, V9X_PANEL_CAP_LUT,
    V9X_PANEL_CAP_CSC, V9X_PANEL_CAP_CSC, V9X_PANEL_CAP_CSC
};

/* The index a field starts at when its box is unchecked and the hardware
 * could not say what it shows. */
static const unsigned char v9x_panel_initial[V9X_PANEL_FIELD_COUNT] = {
    V9X_PANEL_FILTER_MEDIUM, V9X_PANEL_SIZE_ASPECT, V9X_PANEL_LIGHT_MAX,
    V9X_PANEL_CONTRAST_NEUTRAL, V9X_PANEL_SATURATION_NEUTRAL,
    V9X_PANEL_GAMMA_NEUTRAL, V9X_PANEL_GAIN_FULL, V9X_PANEL_GAIN_FULL,
    V9X_PANEL_GAIN_FULL
};

/* The DLL links no C runtime, so no memset (and no ZeroMemory, which is
 * memset). */
static void v9x_panel_clear(void *buffer, DWORD bytes)
{
    BYTE *byte = (BYTE *)buffer;

    while (bytes != 0) {
        *byte++ = 0;
        --bytes;
    }
}

static BOOL v9x_panel_request(DWORD operation, void *out, DWORD bytes)
{
    HDC dc = GetDC(NULL);
    V9X_DCICMD command;
    int answered;

    if (dc == NULL) {
        return FALSE;
    }
    v9x_panel_clear(&command, sizeof(command));
    command.dwCommand = V9X_DDPANEL;
    command.dwVersion = V9X_DD_VERSION;
    command.dwParam1 = operation;
    command.dwParam2 = bytes;
    answered = ExtEscape(dc, V9X_DCICOMMAND, sizeof(command), (LPCSTR)&command,
                         (int)bytes, (LPSTR)out);
    ReleaseDC(NULL, dc);
    return answered > 0;
}

/* QUERY or APPLY: the driver's answer, or 0 when it did not understand. */
static DWORD v9x_panel_escape(DWORD operation)
{
    DWORD status = 0;

    if (!v9x_panel_request(operation, &status, sizeof(status))) {
        return 0;
    }
    if ((status & V9X_PANEL_SIGNATURE_MASK) != V9X_PANEL_SIGNATURE) {
        return 0;
    }
    return status;
}

int v9x_panel_present(void)
{
    if ((v9x_panel_escape(V9X_PANEL_OP_QUERY) & V9X_PANEL_CAP_LCD) == 0) {
        return 0;
    }
    InitCommonControls();
    return 1;
}

static const char *v9x_panel_option_text(int field, int index, char *buffer)
{
    static const char *const filters[] = {"Medium", "Sharp", "Soft"};
    static const char *const sizes[] = {
        "Centered 1:1", "Preserve aspect", "Fill panel",
        "Force 4:3 (DOS sizes)", "Centered integer", "Integer 4:3 (DOS sizes)"
    };
    int percent;

    if (index == 0) {
        return "Unavailable";
    }
    switch (field) {
    case V9X_PANEL_FIELD_FILTER:
        return filters[index - 1];
    case V9X_PANEL_FIELD_SIZE:
        return sizes[index - 1];
    case V9X_PANEL_FIELD_LIGHT:
        percent = 5 + index * 5;
        break;
    case V9X_PANEL_FIELD_CONTRAST:
        percent = 65 + index * 5;
        break;
    case V9X_PANEL_FIELD_SATURATION:
        percent = (index - 1) * 10;
        break;
    case V9X_PANEL_FIELD_GAMMA:
        wsprintfA(buffer, "%u.%u", (index + 7) / 10, (index + 7) % 10);
        return buffer;
    default:
        percent = 45 + index * 5;
        break;
    }
    wsprintfA(buffer, "%u %%", percent);
    return buffer;
}

/* A field following the firmware shows one read-only entry, the measured
 * result; a chosen one lists every option, with its profile index as the
 * item data. */
static void v9x_panel_show_choices(HWND combo, int field, int selection,
                                   const char *inherited, unsigned int caps)
{
    static const unsigned char filter_order[] = {3, 1, 2}; /* Soft, Medium, Sharp */
    char label[V9X_PANEL_PAGE_TEXT];
    int option;
    int step;
    int item;

    SendMessageA(combo, CB_RESETCONTENT, 0, 0);
    if (selection == 0) {
        SendMessageA(combo, CB_ADDSTRING, 0, (LPARAM)inherited);
        SendMessageA(combo, CB_SETCURSEL, 0, 0);
        return;
    }
    for (option = 0; option < (int)v9x_panel_field_max((v9x_u16)field); ++option) {
        step = field == V9X_PANEL_FIELD_FILTER ? filter_order[option] : option + 1;
        if (field == V9X_PANEL_FIELD_SIZE && (caps & V9X_PANEL_CAP_AUTO_ONLY) != 0 &&
            !(step == V9X_PANEL_SIZE_CENTRED && (caps & V9X_PANEL_CAP_CENTER)) &&
            step != V9X_PANEL_SIZE_ASPECT && step != V9X_PANEL_SIZE_FILL) {
            continue;
        }
        item = (int)SendMessageA(combo, CB_ADDSTRING, 0,
                                 (LPARAM)v9x_panel_option_text(field, step, label));
        if (item < 0) {
            continue;
        }
        SendMessageA(combo, CB_SETITEMDATA, item, step);
        if (step == selection) {
            SendMessageA(combo, CB_SETCURSEL, item, 0);
        }
    }
}

static void v9x_panel_show_row(HWND dialog, const V9X_PANEL_PAGE *page, int field)
{
    const V9X_PANEL_READINGS *readings = &page->readings;
    HWND control = GetDlgItem(dialog, V9X_IDC_PANEL_FIRST + field);
    int own = page->selection[field];
    int step = own != 0 ? own : readings->steps[field];
    BOOL available = (readings->status & v9x_panel_required_caps[field]) != 0;
    char label[V9X_PANEL_PAGE_TEXT];
    const char *value = v9x_panel_option_text(field, step, label);
    LONG style;

    if ((readings->status & V9X_PANEL_CAP_RGB) &&
        (field == V9X_PANEL_FIELD_CONTRAST || field >= V9X_PANEL_FIELD_RED)) {
        available = TRUE;
    }
    if (field == V9X_PANEL_FIELD_SATURATION) {
        /* Leave a saved override accessible so it can still be cleared. */
        BOOL unsupported = !available && !own &&
                           (readings->status & V9X_PANEL_CAP_AUTO_ONLY);
        int show = unsupported ? SW_HIDE : SW_SHOWNA;

        ShowWindow(control, show);
        ShowWindow(GetDlgItem(dialog, V9X_IDC_SAT_MIN), show);
        ShowWindow(GetDlgItem(dialog, V9X_IDC_SAT_MAX), show);
        ShowWindow(GetDlgItem(dialog, V9X_IDC_PANEL_VALUE + field), show);
        ShowWindow(GetDlgItem(dialog, V9X_IDC_PANEL_CHECK + field), show);
        ShowWindow(GetDlgItem(dialog, V9X_IDC_SAT_NOTE), unsupported ? SW_SHOWNA : SW_HIDE);
        if (unsupported) {
            return;
        }
    }
    if (own == 0 && field == V9X_PANEL_FIELD_SIZE && readings->width != 0 &&
        readings->height != 0) {
        wsprintfA(label, readings->native_size ? "%u x %u (native 1:1)" : "%u x %u",
                  readings->width, readings->height);
        value = label;
    } else if (own == 0 && field == V9X_PANEL_FIELD_LIGHT && step != 0) {
        wsprintfA(label, "%u %%", readings->brightness_percent);
        value = label;
    } else if (own == 0 && field == V9X_PANEL_FIELD_FILTER && readings->native_size &&
               step == 0) {
        value = "Bypassed";
    }

    if (field == V9X_PANEL_FIELD_FILTER || field == V9X_PANEL_FIELD_SIZE) {
        v9x_panel_show_choices(control, field, own, value, readings->status);
    } else {
        style = GetWindowLongA(control, GWL_STYLE);
        SetDlgItemTextA(dialog, V9X_IDC_PANEL_VALUE + field, step ? value : "N/A");
        SetWindowLongA(control, GWL_STYLE,
                       step != 0 ? style & ~TBS_NOTHUMB : style | TBS_NOTHUMB);
        if (step != 0) {
            SendMessageA(control, TBM_SETPOS, TRUE, step);
        }
        InvalidateRect(control, NULL, TRUE);
    }
    CheckDlgButton(dialog, V9X_IDC_PANEL_CHECK + field,
                   own != 0 ? BST_UNCHECKED : BST_CHECKED);
    EnableWindow(GetDlgItem(dialog, V9X_IDC_PANEL_CHECK + field),
                 available || own != 0);
    EnableWindow(control, available && own != 0);
}

static void v9x_panel_refresh(HWND dialog, V9X_PANEL_PAGE *page)
{
    int field;

    v9x_panel_clear(&page->readings, sizeof(page->readings));
    v9x_panel_request(V9X_PANEL_OP_READBACK, &page->readings, sizeof(page->readings));
    for (field = 0; field < (int)V9X_PANEL_FIELD_COUNT; ++field) {
        v9x_panel_show_row(dialog, page, field);
    }
    SetDlgItemTextA(dialog, V9X_IDC_PANEL_STATUS,
                    (page->readings.status & V9X_PANEL_CAP_LCD) != 0
                        ? ""
                        : "Internal panel unavailable.");
}

static BOOL v9x_panel_init(HWND dialog)
{
    V9X_PANEL_PAGE *page = (V9X_PANEL_PAGE *)LocalAlloc(LPTR, sizeof(*page));
    char text[V9X_PANEL_PROFILE_CHARS];
    int field;

    if (page == NULL) {
        return FALSE;
    }
    SetWindowLongA(dialog, DWL_USER, (LONG)page);
    GetPrivateProfileStringA(V9X_PANEL_SECTION, V9X_PANEL_KEY, "", text, sizeof(text),
                             V9X_PANEL_FILE);
    (void)v9x_panel_profile_decode(text, page->selection);
    for (field = V9X_PANEL_FIELD_LIGHT; field < (int)V9X_PANEL_FIELD_COUNT; ++field) {
        SendDlgItemMessageA(dialog, V9X_IDC_PANEL_FIRST + field, TBM_SETRANGE, FALSE,
                            MAKELONG(1, v9x_panel_field_max((v9x_u16)field)));
        SendDlgItemMessageA(dialog, V9X_IDC_PANEL_FIRST + field, TBM_SETPAGESIZE, 0, 1);
    }
    v9x_panel_refresh(dialog, page);
    return TRUE;
}

static void v9x_panel_changed(HWND dialog, V9X_PANEL_PAGE *page)
{
    page->dirty = TRUE;
    SendMessageA(GetParent(dialog), PSM_CHANGED, (WPARAM)dialog, 0);
}

/* Write the profile (or remove the key when every field follows the
 * firmware), then ask the driver to apply it now. */
static BOOL v9x_panel_save(const V9X_PANEL_PAGE *page)
{
    char text[V9X_PANEL_PROFILE_CHARS];
    v9x_u16 any = v9x_panel_profile_encode(page->selection, text);

    if (!WritePrivateProfileStringA(V9X_PANEL_SECTION, V9X_PANEL_KEY,
                                    any ? text : NULL, V9X_PANEL_FILE)) {
        return FALSE;
    }
    return v9x_panel_escape(V9X_PANEL_OP_APPLY) != 0;
}

static BOOL v9x_panel_on_scroll(HWND dialog, V9X_PANEL_PAGE *page, HWND bar)
{
    char label[V9X_PANEL_PAGE_TEXT];
    int field = GetDlgCtrlID(bar) - V9X_IDC_PANEL_FIRST;
    int step;

    if (field < (int)V9X_PANEL_FIELD_LIGHT || field >= (int)V9X_PANEL_FIELD_COUNT ||
        page->selection[field] == 0) {
        return FALSE;
    }
    step = (int)SendMessageA(bar, TBM_GETPOS, 0, 0);
    if (page->selection[field] != step) {
        page->selection[field] = (unsigned char)step;
        SetDlgItemTextA(dialog, V9X_IDC_PANEL_VALUE + field,
                        v9x_panel_option_text(field, step, label));
        v9x_panel_changed(dialog, page);
    }
    return TRUE;
}

static BOOL v9x_panel_on_command(HWND dialog, V9X_PANEL_PAGE *page, WPARAM wp,
                                 LPARAM lp)
{
    int field = LOWORD(wp) - V9X_IDC_PANEL_FIRST;
    int item;
    int step;

    if ((field == (int)V9X_PANEL_FIELD_FILTER || field == (int)V9X_PANEL_FIELD_SIZE) &&
        HIWORD(wp) == CBN_SELCHANGE) {
        item = (int)SendMessageA((HWND)lp, CB_GETCURSEL, 0, 0);
        step = (int)SendMessageA((HWND)lp, CB_GETITEMDATA, item, 0);
        if (page->selection[field] != 0 && step >= 1 &&
            step <= (int)v9x_panel_field_max((v9x_u16)field) &&
            step != page->selection[field]) {
            page->selection[field] = (unsigned char)step;
            v9x_panel_changed(dialog, page);
        }
        return TRUE;
    }
    if (HIWORD(wp) != BN_CLICKED) {
        return FALSE;
    }
    if (LOWORD(wp) == V9X_IDC_PANEL_RESET) {
        v9x_panel_clear(page->selection, sizeof(page->selection));
        v9x_panel_refresh(dialog, page);
        v9x_panel_changed(dialog, page);
        return TRUE;
    }
    field = LOWORD(wp) - V9X_IDC_PANEL_CHECK;
    if (field < 0 || field >= (int)V9X_PANEL_FIELD_COUNT) {
        return FALSE;
    }
    if (IsDlgButtonChecked(dialog, LOWORD(wp))) {
        page->selection[field] = 0;
    } else {
        step = page->readings.steps[field];
        page->selection[field] =
            step != 0 ? (unsigned char)step : v9x_panel_initial[field];
    }
    v9x_panel_show_row(dialog, page, field);
    v9x_panel_changed(dialog, page);
    return TRUE;
}

static BOOL v9x_panel_on_notify(HWND dialog, V9X_PANEL_PAGE *page, const NMHDR *header)
{
    if (header->code == (UINT)PSN_SETACTIVE) {
        v9x_panel_refresh(dialog, page);
        return FALSE;
    }
    if (header->code != (UINT)PSN_APPLY) {
        return FALSE;
    }
    if (page->dirty && !v9x_panel_save(page)) {
        MessageBoxA(dialog, "Could not save or apply panel settings.",
                    "Velocity9x Panel", MB_OK | MB_ICONEXCLAMATION);
        SetWindowLongA(dialog, DWL_MSGRESULT, PSNRET_INVALID_NOCHANGEPAGE);
        return TRUE;
    }
    page->dirty = FALSE;
    v9x_panel_refresh(dialog, page);
    SetWindowLongA(dialog, DWL_MSGRESULT, PSNRET_NOERROR);
    return TRUE;
}

BOOL CALLBACK v9x_panel_dialog_proc(HWND dialog, UINT message, WPARAM wp, LPARAM lp)
{
    V9X_PANEL_PAGE *page = (V9X_PANEL_PAGE *)GetWindowLongA(dialog, DWL_USER);

    if (message == WM_INITDIALOG) {
        return v9x_panel_init(dialog);
    }
    if (page == NULL) {
        return FALSE;
    }
    switch (message) {
    case WM_DEVICECHANGE:
    case WM_DISPLAYCHANGE:
        v9x_panel_refresh(dialog, page);
        return FALSE;
    case WM_HSCROLL:
        if (lp == 0) {
            return FALSE;
        }
        return v9x_panel_on_scroll(dialog, page, (HWND)lp);
    case WM_COMMAND:
        return v9x_panel_on_command(dialog, page, wp, lp);
    case WM_NOTIFY:
        return v9x_panel_on_notify(dialog, page, (const NMHDR *)lp);
    case WM_DESTROY:
        SetWindowLongA(dialog, DWL_USER, 0);
        LocalFree(page);
        return FALSE;
    default:
        return FALSE;
    }
}
