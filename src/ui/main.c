#include "ui_app.h"
#include "sv_agent_ipc.h"

#include <windowsx.h>
#include <dwmapi.h>
#include <imm.h>

static float g_dpi_scale = 1.0f;
static UINT g_msg_activate = 0;

static LRESULT CALLBACK main_wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (g_msg_activate != 0 && msg == g_msg_activate) {
        if (IsIconic(hwnd)) {
            ShowWindow(hwnd, SW_RESTORE);
        } else if (!IsWindowVisible(hwnd)) {
            ShowWindow(hwnd, SW_SHOW);
        }
        BringWindowToTop(hwnd);
        SetForegroundWindow(hwnd);
        return 0;
    }
    switch (msg) {
        case WM_CREATE:
            g_dpi_scale = (float)GetDpiForWindow(hwnd) / 96.0f;
            if (!ui_app_create(hwnd)) return -1;
            return 0;

        case WM_NCACTIVATE:
            return DefWindowProcW(hwnd, msg, wParam, -1);

        case WM_NCCALCSIZE:
            if (wParam == TRUE) {
                NCCALCSIZE_PARAMS *nc = (NCCALCSIZE_PARAMS *)lParam;
                if (IsZoomed(hwnd)) {
                    HMONITOR hmon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
                    MONITORINFO mi = { .cbSize = sizeof(mi) };
                    if (GetMonitorInfoW(hmon, &mi)) {
                        nc->rgrc[0] = mi.rcWork;
                    }
                }
                return 0;
            }
            break;

        case WM_NCHITTEST: {
            LRESULT lr = ui_app_nchittest(hwnd, lParam);
            if (lr != HTCLIENT) return lr;
            break;
        }

        case WM_GETMINMAXINFO: {
            MINMAXINFO *mmi = (MINMAXINFO *)lParam;
            mmi->ptMinTrackSize.x = (LONG)(960 * g_dpi_scale);
            mmi->ptMinTrackSize.y = (LONG)(640 * g_dpi_scale);
            return 0;
        }

        case WM_DPICHANGED: {
            UINT dpi = HIWORD(wParam);
            g_dpi_scale = (float)dpi / 96.0f;
            const RECT *suggested = (const RECT *)lParam;
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left, suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }

        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED) {
                UINT w = LOWORD(lParam), h = HIWORD(lParam);
                g_dpi_scale = (float)GetDpiForWindow(hwnd) / 96.0f;
                ui_app_on_resize(w, h, g_dpi_scale);
            }
            return 0;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(hwnd, &ps);
            ui_app_on_paint();
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_MOUSEMOVE:
            ui_app_on_mouse_move((float)GET_X_LPARAM(lParam) / g_dpi_scale,
                                 (float)GET_Y_LPARAM(lParam) / g_dpi_scale);
            return 0;

        case WM_LBUTTONDOWN:
            ui_app_on_lbutton_down((float)GET_X_LPARAM(lParam) / g_dpi_scale,
                                   (float)GET_Y_LPARAM(lParam) / g_dpi_scale);
            return 0;

        case WM_LBUTTONUP:
            ui_app_on_lbutton_up((float)GET_X_LPARAM(lParam) / g_dpi_scale,
                                 (float)GET_Y_LPARAM(lParam) / g_dpi_scale);
            return 0;

        case WM_MOUSEWHEEL:
            ui_app_on_wheel((float)GET_WHEEL_DELTA_WPARAM(wParam));
            return 0;

        case WM_TIMER:
            ui_app_on_timer(wParam);
            return 0;

        case WM_KEYDOWN:
            ui_app_on_key_down(wParam);
            return 0;

        case WM_CHAR:
            ui_app_on_char((wchar_t)wParam);
            return 0;

        case WM_IME_STARTCOMPOSITION:
            ui_app_on_ime_start(hwnd);
            break;

        case WM_APP_WORKER_DONE:
            ui_app_on_worker_done(wParam, lParam);
            return 0;

        case WM_APP_POSTER_READY:
            ui_app_on_poster_ready(wParam, lParam);
            return 0;

        case WM_APP_AGENT_STATUS:
            ui_app_on_agent_status(wParam, lParam);
            return 0;

        case WM_APP_PROGRESS:
            ui_app_on_progress(wParam, lParam);
            return 0;

        case WM_DESTROY:
            ui_app_destroy();
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR lpCmd, int nShow) {
    (void)hPrev; (void)lpCmd;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    g_msg_activate = RegisterWindowMessageW(L"GameSaver.ActivateMainWindow");

    char mutex_name[160];
    sv_agent_scoped_name("Local\\GameSaverMainUIMutex", mutex_name, sizeof(mutex_name));
    HANDLE hMutex = CreateMutexA(nullptr, TRUE, mutex_name);
    DWORD merr = GetLastError();
    if (merr == ERROR_ALREADY_EXISTS || (!hMutex && merr == ERROR_ACCESS_DENIED)) {
        HWND prev = FindWindowW(L"GameSaverMainWindowClass", nullptr);
        if (prev) {
            AllowSetForegroundWindow(ASFW_ANY);
            if (g_msg_activate != 0) {
                PostMessageW(prev, g_msg_activate, 0, 0);
            } else {
                if (IsIconic(prev)) ShowWindow(prev, SW_RESTORE);
                SetForegroundWindow(prev);
            }
        }
        if (hMutex) CloseHandle(hMutex);
        CoUninitialize();
        return 0;
    }

    HICON h_big = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(101), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR);
    HICON h_sm = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(101), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR);
    if (!h_big) h_big = LoadIconW(nullptr, IDI_SHIELD);

    WNDCLASSEXW wc = {
        .cbSize = sizeof(wc),
        .style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS,
        .lpfnWndProc = main_wnd_proc,
        .hInstance = hInst,
        .hIcon = h_big,
        .hIconSm = h_sm ? h_sm : h_big,
        .hCursor = LoadCursorW(nullptr, IDC_ARROW),
        .lpszClassName = L"GameSaverMainWindowClass",
    };
    RegisterClassExW(&wc);

    float init_scale = (float)GetDpiForSystem() / 96.0f;
    if (init_scale < 1.0f) init_scale = 1.0f;
    g_dpi_scale = init_scale;

    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    int ww = (int)(1200.0f * init_scale);
    int wh = (int)(780.0f * init_scale);
    if (ww > sw - 40) ww = sw - 40;
    if (wh > sh - 60) wh = sh - 60;
    int wx = (sw - ww) / 2, wy = (sh - wh) / 2;

    HWND hwnd = CreateWindowExW(
        WS_EX_NOREDIRECTIONBITMAP,
        wc.lpszClassName,
        L"Game Saver - 游戏存档云端管家",
        WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPSIBLINGS,
        wx, wy, ww, wh,
        nullptr, nullptr, hInst, nullptr);

    if (!hwnd) {
        CoUninitialize();
        return 1;
    }

    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    ShowWindow(hwnd, nShow ? nShow : SW_SHOWNORMAL);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (hMutex) CloseHandle(hMutex);
    CoUninitialize();
    return 0;
}
