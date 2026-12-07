#include "host_settings.h"
#include "audio_out.h"
#include "controls.h"

#include <psprecomp/render.h>
#include <psprecomp/window.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <commctrl.h>

enum { ENGLISH_CHECK = 100, SYNC_SLIDER, SYNC_RESET, SYNC_VALUE, GUIDE_WIDTH = 350, GUIDE_HEIGHT = 246 };
enum { BIND_ACTION = 110, BIND_KEY, BIND_SECOND, BIND_PAD, BIND_RESET };

static HWND game, settings, guide, english_check;
static HWND sync_slider, sync_value;
static HWND bind_action, bind_status;
static int binding, pad_ready, input_held;
static int english;
static int sync_ms, saved_sync_ms, visual_delay_available;
static char ini[1200];

static const struct { const char *id, *label; } ACTIONS[PSP_BIND_COUNT] = {
    {"up", "D-pad Up"}, {"right", "D-pad Right"}, {"down", "D-pad Down"}, {"left", "D-pad Left"},
    {"cross", "Cross"}, {"circle", "Circle"}, {"square", "Square"}, {"triangle", "Triangle"},
    {"l", "L"}, {"r", "R"}, {"start", "Start"}, {"select", "Select"}
};
static const char *const BIND_FIELDS[] = {"key", "alternate", "controller"};

static const char GUIDE_TEXT[] =
    "HOME\r\n"
    "Rhythm Game / Character Select / DIVA Room / Shop\r\n\r\n"
    "PLAY A SONG\r\n"
    "Rhythm Game > Free Play > Song > Difficulty\r\n"
    "On song preview, Circle starts and Cross returns.\r\n"
    "Stats from top: High Score, Max Combo, Clears.\r\n\r\n"
    "SAVE PROMPTS\r\n"
    "The autosave notice warns against closing the game\r\n"
    "or removing storage while saving. Press Circle.\r\n\r\n"
    "F7 opens Recomp Settings.";

static HWND add_control(HWND parent, const char *kind, const char *label, DWORD style,
                        int x, int y, int width, int height, int id) {
    HWND control = CreateWindowExA(0, kind, label, WS_CHILD | WS_VISIBLE | style,
                                   x, y, width, height, parent, (HMENU)(INT_PTR)id,
                                   GetModuleHandleA(NULL), NULL);
    SendMessageA(control, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
    return control;
}

static int bindable_key(unsigned key) {
    return key >= VK_BACK && key <= 0xFE && key != VK_ESCAPE && key != VK_DELETE &&
           key != VK_F7 && key != VK_F11 && key != VK_LWIN && key != VK_RWIN &&
           key != VK_MENU && key != VK_LMENU && key != VK_RMENU;
}

static void put_binding(int action, int control, uint32_t value) {
    if (control == BIND_PAD) psp_window_set_pad(action, value);
    else if (control == BIND_SECOND) psp_window_set_key2(action, (int)value);
    else psp_window_set_key(action, (int)value);
}

static void binding_key(char *key, size_t size, int action, int control) {
    snprintf(key, size, "%s_%s", ACTIONS[action].id, BIND_FIELDS[control - BIND_KEY]);
}

static void load_bindings(void) {
    if (GetPrivateProfileIntA("controls", "use_defaults", 0, ini)) psp_window_reset_buttons();
    for (int action = 0; action < PSP_BIND_COUNT; action++) {
        for (int control = BIND_KEY; control <= BIND_PAD; control++) {
            char key[40], text[16], *end;
            binding_key(key, sizeof key, action, control);
            if (!GetPrivateProfileStringA("controls", key, "", text, sizeof text, ini)) continue;
            const unsigned long long value = strtoull(text, &end, 10);
            if (*end || end == text || value > UINT32_MAX) continue;
            if (control == BIND_PAD || value == 0 || bindable_key((unsigned)value))
                put_binding(action, control, (uint32_t)value);
        }
    }
}

static void show_bindings(HWND window) {
    const int action = (int)SendMessageA(bind_action, CB_GETCURSEL, 0, 0);
    if (action < 0 || action >= PSP_BIND_COUNT) return;
    wchar_t name[64];
    controls_key_name(psp_window_get_key(action), name, 64);
    SetWindowTextW(GetDlgItem(window, BIND_KEY), name);
    controls_key_name(psp_window_get_key2(action), name, 64);
    SetWindowTextW(GetDlgItem(window, BIND_SECOND), name);
    controls_pad_name(psp_window_get_pad(action), name, 64);
    SetWindowTextW(GetDlgItem(window, BIND_PAD), name);
    SetWindowTextA(bind_status, "Select a binding to change it.");
}

static int save_binding(int action, int control, uint32_t value) {
    uint32_t values[PSP_BIND_COUNT][3];
    char section[PSP_BIND_COUNT * 3 * 56 + 1];
    char *entry = section;
    for (int i = 0; i < PSP_BIND_COUNT; i++) {
        values[i][0] = (uint32_t)psp_window_get_key(i);
        values[i][1] = (uint32_t)psp_window_get_key2(i);
        values[i][2] = psp_window_get_pad(i);
        if (control == BIND_PAD) values[i][2] &= ~value;
        else for (int key = 0; key < 2; key++) {
            if (values[i][key] == value) values[i][key] = 0;
        }
    }
    values[action][control - BIND_KEY] = value;
    for (int i = 0; i < PSP_BIND_COUNT; i++) {
        for (int id = BIND_KEY; id <= BIND_PAD; id++) {
            char key[40];
            binding_key(key, sizeof key, i, id);
            entry += snprintf(entry, 56, "%s=%u", key, values[i][id - BIND_KEY]) + 1;
        }
    }
    *entry = 0;
    if (!WritePrivateProfileSectionA("controls", section, ini)) return 0;
    for (int i = 0; i < PSP_BIND_COUNT; i++)
        for (int id = BIND_KEY; id <= BIND_PAD; id++) put_binding(i, id, values[i][id - BIND_KEY]);
    return 1;
}

static void finish_binding(HWND window, int save, uint32_t value) {
    const int action = (int)SendMessageA(bind_action, CB_GETCURSEL, 0, 0);
    if (save && binding && action >= 0 && action < PSP_BIND_COUNT && !save_binding(action, binding, value))
        MessageBoxA(window, "Could not save the control binding.", "Recomp Settings", MB_OK | MB_ICONWARNING);
    binding = 0;
    show_bindings(window);
}

static int capture_key(const MSG *msg) {
    if (!binding || (msg->message != WM_KEYDOWN && msg->message != WM_SYSKEYDOWN)) return 0;
    const unsigned key = (unsigned)msg->wParam;
    if (key == VK_F7) return 1;
    if (msg->lParam & (1L << 30)) return 1;
    if (key == VK_ESCAPE || key == VK_DELETE) finish_binding(settings, key == VK_DELETE, 0);
    else if (binding != BIND_PAD && bindable_key(key)) finish_binding(settings, 1, key);
    return 1;
}

static void set_sync(int ms) {
    const int max = AUDIO_OUT_MAX_DELAY_MS;
    const int min = visual_delay_available ? -max : 0;
    sync_ms = ms < min ? min : ms > max ? max : ms;
    audio_out_set_delay_ms(sync_ms > 0 ? (unsigned)sync_ms : 0);
    psp_render_gl_set_present_delay_ms(sync_ms < 0 ? (unsigned)-sync_ms : 0);
    char value[80];
    if (sync_ms) snprintf(value, sizeof value, "Delay %s by %d ms", sync_ms < 0 ? "visuals" : "audio",
                          sync_ms < 0 ? -sync_ms : sync_ms);
    else snprintf(value, sizeof value, "0 ms (default)");
    SetWindowTextA(sync_value, value);
}

static void save_sync(HWND window) {
    if (sync_ms == saved_sync_ms) return;
    char value[16];
    snprintf(value, sizeof value, "%d", sync_ms);
    if (WritePrivateProfileStringA("display", "av_sync_ms", value, ini)) {
        saved_sync_ms = sync_ms;
    } else {
        MessageBoxA(window, "Could not save the sync adjustment.", "Recomp Settings", MB_OK | MB_ICONWARNING);
    }
}

static void close_settings(HWND window) {
    finish_binding(window, 0, 0);
    save_sync(window);
    ShowWindow(window, SW_HIDE);
    SetForegroundWindow(game);
}

static LRESULT CALLBACK settings_proc(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CLOSE:
        close_settings(window);
        return 0;
    case WM_HSCROLL:
        if ((HWND)lp == sync_slider) {
            set_sync((int)SendMessageA(sync_slider, TBM_GETPOS, 0, 0));
            if (LOWORD(wp) == TB_ENDTRACK) save_sync(window);
            return 0;
        }
        break;
    case WM_COMMAND:
        if (LOWORD(wp) == BIND_ACTION && HIWORD(wp) == CBN_SELCHANGE) {
            finish_binding(window, 0, 0);
            return 0;
        }
        if (LOWORD(wp) >= BIND_KEY && LOWORD(wp) <= BIND_PAD && HIWORD(wp) == BN_CLICKED) {
            binding = LOWORD(wp);
            pad_ready = 0;
            SetWindowTextA(bind_status, binding == BIND_PAD ? "Press a controller button. Esc cancels, Delete clears."
                                                           : "Press a key. Esc cancels, Delete clears.");
            return 0;
        }
        if (LOWORD(wp) == BIND_RESET && HIWORD(wp) == BN_CLICKED) {
            if (WritePrivateProfileSectionA("controls", "use_defaults=1\0", ini)) psp_window_reset_buttons();
            else MessageBoxA(window, "Could not reset the control bindings.", "Recomp Settings", MB_OK | MB_ICONWARNING);
            finish_binding(window, 0, 0);
            return 0;
        }
        if (LOWORD(wp) == IDCANCEL) {
            close_settings(window);
            return 0;
        }
        if (LOWORD(wp) == SYNC_RESET && HIWORD(wp) == BN_CLICKED) {
            SendMessageA(sync_slider, TBM_SETPOS, TRUE, 0);
            set_sync(0);
            save_sync(window);
            return 0;
        }
        if (LOWORD(wp) == ENGLISH_CHECK && HIWORD(wp) == BN_CLICKED) {
            const int checked = SendMessageA(english_check, BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (WritePrivateProfileStringA("display", "english_guide", checked ? "1" : "0", ini)) {
                english = checked;
            } else {
                SendMessageA(english_check, BM_SETCHECK, english ? BST_CHECKED : BST_UNCHECKED, 0);
                MessageBoxA(window, "Could not save the setting.", "Recomp Settings", MB_OK | MB_ICONWARNING);
            }
            return 0;
        }
        break;
    }
    return DefWindowProcA(window, msg, wp, lp);
}

void host_settings_start(const char *data_dir) {
    game = (HWND)psp_window_handle();
    if (!game) return;
    const DWORD len = GetFullPathNameA(data_dir, sizeof ini, ini, NULL);
    const char suffix[] = "\\recomp-host.ini";
    if (!len || len > sizeof ini - sizeof suffix) return;
    memcpy(ini + len, suffix, sizeof suffix);
    load_bindings();
    english = GetPrivateProfileIntA("display", "english_guide", 0, ini) != 0;
    const psp_render_backend *renderer = psp_render_current();
    visual_delay_available = renderer && strcmp(renderer->name, "gl") == 0;
    const INITCOMMONCONTROLSEX common = {sizeof common, ICC_BAR_CLASSES};
    if (!InitCommonControlsEx(&common)) return;

    HINSTANCE instance = GetModuleHandleA(NULL);
    WNDCLASSA wc = {0};
    wc.hInstance = instance;
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpfnWndProc = settings_proc;
    wc.lpszClassName = "DivaRecompSettings";
    if (!RegisterClassA(&wc)) return;
    settings = CreateWindowExA(WS_EX_TOOLWINDOW | WS_EX_CONTROLPARENT, wc.lpszClassName,
                               "Recomp Settings", WS_POPUP | WS_CAPTION | WS_SYSMENU,
                               CW_USEDEFAULT, CW_USEDEFAULT, 380, 433, game, NULL, instance, NULL);
    if (!settings) return;
    english_check = add_control(settings, "BUTTON", "Show English menu guide", BS_AUTOCHECKBOX | WS_TABSTOP,
                                16, 14, 270, 25, ENGLISH_CHECK);
    SendMessageA(english_check, BM_SETCHECK, english ? BST_CHECKED : BST_UNCHECKED, 0);
    add_control(settings, "STATIC", "Shows English menu labels beside the game.", 0, 16, 43, 275, 22, 0);
    add_control(settings, "STATIC", "Audio / visual sync", 0, 16, 75, 225, 22, 0);
    sync_value = add_control(settings, "STATIC", "", 0, 16, 96, 240, 22, SYNC_VALUE);
    sync_slider = add_control(settings, TRACKBAR_CLASSA, "Audio / visual sync", WS_TABSTOP | TBS_AUTOTICKS,
                              12, 119, 348, 36, SYNC_SLIDER);
    SendMessageA(sync_slider, TBM_SETRANGEMIN, FALSE, visual_delay_available ? -AUDIO_OUT_MAX_DELAY_MS : 0);
    SendMessageA(sync_slider, TBM_SETRANGEMAX, TRUE, AUDIO_OUT_MAX_DELAY_MS);
    SendMessageA(sync_slider, TBM_SETTICFREQ, 50, 0);
    SendMessageA(sync_slider, TBM_SETPAGESIZE, 0, 10);
    set_sync((int)GetPrivateProfileIntA("display", "av_sync_ms", 0, ini));
    saved_sync_ms = sync_ms;
    SendMessageA(sync_slider, TBM_SETPOS, TRUE, sync_ms);
    add_control(settings, "STATIC", visual_delay_available ? "Delay visuals" : "Visual delay requires OpenGL.",
                0, 16, 156, 205, 22, 0);
    add_control(settings, "STATIC", "Delay audio", SS_RIGHT, 244, 156, 106, 22, 0);
    add_control(settings, "BUTTON", "Reset sync", BS_PUSHBUTTON | WS_TABSTOP, 16, 186, 92, 27, SYNC_RESET);
    add_control(settings, "STATIC", "Controls", 0, 16, 232, 74, 22, 0);
    bind_action = add_control(settings, "COMBOBOX", "", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
                              94, 228, 256, 230, BIND_ACTION);
    for (int i = 0; i < PSP_BIND_COUNT; i++) SendMessageA(bind_action, CB_ADDSTRING, 0, (LPARAM)ACTIONS[i].label);
    SendMessageA(bind_action, CB_SETCURSEL, PSP_BIND_CROSS, 0);
    add_control(settings, "STATIC", "Primary key", 0, 16, 264, 103, 20, 0);
    add_control(settings, "STATIC", "Alternate key", 0, 125, 264, 103, 20, 0);
    add_control(settings, "STATIC", "Controller", 0, 234, 264, 116, 20, 0);
    add_control(settings, "BUTTON", "", BS_PUSHBUTTON | WS_TABSTOP, 16, 285, 103, 26, BIND_KEY);
    add_control(settings, "BUTTON", "", BS_PUSHBUTTON | WS_TABSTOP, 125, 285, 103, 26, BIND_SECOND);
    add_control(settings, "BUTTON", "", BS_PUSHBUTTON | WS_TABSTOP, 234, 285, 116, 26, BIND_PAD);
    bind_status = add_control(settings, "STATIC", "", 0, 16, 321, 335, 23, 0);
    add_control(settings, "BUTTON", "Reset controls", BS_PUSHBUTTON | WS_TABSTOP, 16, 351, 105, 27, BIND_RESET);
    add_control(settings, "BUTTON", "Close", BS_PUSHBUTTON | WS_TABSTOP, 268, 351, 82, 27, IDCANCEL);
    show_bindings(settings);

    wc.lpfnWndProc = DefWindowProcA;
    wc.lpszClassName = "DivaEnglishGuide";
    if (!RegisterClassA(&wc)) return;
    guide = CreateWindowExA(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
                            wc.lpszClassName, "English menu guide", WS_POPUP | WS_CAPTION,
                            0, 0, GUIDE_WIDTH, GUIDE_HEIGHT, game, NULL, instance, NULL);
    if (guide) add_control(guide, "STATIC", GUIDE_TEXT, SS_LEFT, 14, 10, GUIDE_WIDTH - 28, GUIDE_HEIGHT - 40, 0);
}

static void update_guide(HWND foreground) {
    if (!guide) return;
    if (!english || foreground != game || IsIconic(game)) {
        if (IsWindowVisible(guide)) ShowWindow(guide, SW_HIDE);
        return;
    }
    RECT bounds, previous;
    MONITORINFO monitor = { .cbSize = sizeof monitor };
    if (!GetWindowRect(game, &bounds) ||
        !GetMonitorInfoA(MonitorFromWindow(game, MONITOR_DEFAULTTONEAREST), &monitor)) return;
    RECT work = monitor.rcWork;
    int x = bounds.right + 8;
    if (x + GUIDE_WIDTH > work.right) x = bounds.left - GUIDE_WIDTH - 8;
    if (x < work.left) x = work.right - GUIDE_WIDTH - 8;
    int y = bounds.top;
    if (y + GUIDE_HEIGHT > work.bottom) y = work.bottom - GUIDE_HEIGHT;
    if (y < work.top) y = work.top;
    GetWindowRect(guide, &previous);
    if (!IsWindowVisible(guide) || x != previous.left || y != previous.top)
        SetWindowPos(guide, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW);
}

void host_settings_poll(void) {
    if (!settings) return;
    MSG msg;
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (capture_key(&msg)) continue;
        if (!IsDialogMessageA(settings, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
    }
    static int was_down;
    const int down = (GetAsyncKeyState(VK_F7) & 0x8000) != 0;
    HWND foreground = GetForegroundWindow();
    if (down && !was_down) {
        if (foreground == settings) close_settings(settings);
        if (foreground == game) {
            RECT game_rect;
            GetWindowRect(game, &game_rect);
            psp_window_suppress_input(1);
            input_held = 1;
            SetWindowPos(settings, HWND_TOP, game_rect.left + 24, game_rect.top + 40, 0, 0,
                         SWP_NOSIZE | SWP_SHOWWINDOW);
            SetForegroundWindow(settings);
            SetFocus(english_check);
        }
        foreground = GetForegroundWindow();
    }
    was_down = down;
    const uint32_t pad = psp_window_pad_raw();
    if (binding == BIND_PAD) {
        if (foreground != settings) pad_ready = 0;
        else if (!pad) pad_ready = 1;
        else if (pad_ready) finish_binding(settings, 1, pad & (0u - pad));
    }
    if (input_held && !IsWindowVisible(settings) && !pad) {
        psp_window_suppress_input(0);
        input_held = 0;
    }
    update_guide(foreground);
}
