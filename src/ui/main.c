#include "sv_agent_ipc.h"
#include "sv_config.h"
#include "ui_app.h"

// clang-format off
#include <windowsx.h>
#include <dwmapi.h>
#include <imm.h>
#include <shellapi.h>
// clang-format on

#define WM_UI_TRAY           ( WM_APP + 1 )
#define ID_UI_TRAY_OPEN      2101
#define ID_UI_TRAY_HIDE_ICON 2102
#define ID_UI_TRAY_EXIT      2103

static float           g_dpi_scale           = 1.0f;
static UINT            g_msg_activate        = 0;
static UINT            g_msg_hide_main       = 0;
static UINT            g_msg_quit_main       = 0;
static UINT            g_msg_reload_cfg      = 0;
static UINT            g_msg_taskbar_created = 0;
static int             g_nc_pressed          = 0;
static HINSTANCE       g_hinst               = nullptr;
static NOTIFYICONDATAW g_ui_nid              = { 0 };
static bool            g_ui_tray_added       = false;
static bool            g_force_quit          = false;

static bool is_agent_mutex_alive ( void )
{
    char mutex_name[ 128 ];
    sv_agent_scoped_name ( SV_AGENT_MUTEX_NAME, mutex_name, sizeof ( mutex_name ) );
    HANDLE h = OpenMutexA ( SYNCHRONIZE, FALSE, mutex_name );
    if ( h )
    {
        CloseHandle ( h );
        return true;
    }
    return false;
}

static void remove_ui_fallback_tray ( void )
{
    if ( g_ui_tray_added )
    {
        Shell_NotifyIconW ( NIM_DELETE, &g_ui_nid );
        g_ui_tray_added = false;
    }
}

static void sync_ui_fallback_tray ( HWND hwnd )
{
    bool want = !IsWindowVisible ( hwnd ) && !ui_app_is_tray_icon_hidden () && !is_agent_mutex_alive ();
    if ( want )
    {
        if ( !g_ui_tray_added )
        {
            if ( !g_ui_nid.cbSize )
            {
                g_ui_nid.cbSize           = sizeof ( g_ui_nid );
                g_ui_nid.hWnd             = hwnd;
                g_ui_nid.uID              = 1;
                g_ui_nid.uFlags           = NIF_ICON | NIF_MESSAGE | NIF_TIP;
                g_ui_nid.uCallbackMessage = WM_UI_TRAY;
                g_ui_nid.hIcon =
                    (HICON) LoadImageW ( g_hinst, MAKEINTRESOURCEW ( 101 ), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR );
                if ( !g_ui_nid.hIcon )
                    g_ui_nid.hIcon = LoadIconW ( g_hinst, MAKEINTRESOURCEW ( 101 ) );
                if ( !g_ui_nid.hIcon )
                    g_ui_nid.hIcon = LoadIconW ( nullptr, IDI_SHIELD );
                wcscpy ( g_ui_nid.szTip, L"Game Saver" );
            }
            g_ui_nid.hWnd = hwnd;
            if ( Shell_NotifyIconW ( NIM_ADD, &g_ui_nid ) )
            {
                g_ui_tray_added = true;
            }
        }
    }
    else
    {
        remove_ui_fallback_tray ();
    }
}

static void restore_main_window ( HWND hwnd )
{
    remove_ui_fallback_tray ();
    ShowWindow ( hwnd, IsIconic ( hwnd ) ? SW_RESTORE : SW_SHOW );
    BringWindowToTop ( hwnd );
    SetForegroundWindow ( hwnd );
}

static int get_resize_border_y ( HWND hwnd )
{
    UINT dpi = GetDpiForWindow ( hwnd );
    if ( dpi == 0 )
        dpi = 96;
    return GetSystemMetricsForDpi ( SM_CYFRAME, dpi ) + GetSystemMetricsForDpi ( SM_CXPADDEDBORDER, dpi );
}

static LRESULT CALLBACK main_wnd_proc ( HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam )
{
    if ( g_msg_activate != 0 && msg == g_msg_activate )
    {
        restore_main_window ( hwnd );
        return 0;
    }
    if ( g_msg_hide_main != 0 && msg == g_msg_hide_main )
    {
        ShowWindow ( hwnd, SW_HIDE );
        ui_app_on_minimized ();
        sync_ui_fallback_tray ( hwnd );
        return 0;
    }
    if ( g_msg_quit_main != 0 && msg == g_msg_quit_main )
    {
        g_force_quit = true;
        DestroyWindow ( hwnd );
        return 0;
    }
    if ( g_msg_reload_cfg != 0 && msg == g_msg_reload_cfg )
    {
        ui_app_reload_tray_config ();
        sync_ui_fallback_tray ( hwnd );
        return 0;
    }
    if ( g_msg_taskbar_created != 0 && msg == g_msg_taskbar_created )
    {
        g_ui_tray_added = false;
        sync_ui_fallback_tray ( hwnd );
        return 0;
    }
    switch ( msg )
    {
    case WM_CREATE:
        g_dpi_scale = (float) GetDpiForWindow ( hwnd ) / 96.0f;
        if ( !ui_app_create ( hwnd ) )
            return -1;
        return 0;

    case WM_NCACTIVATE:
        ui_app_on_activate ( wParam != FALSE );
        return DefWindowProcW ( hwnd, msg, wParam, -1 );

    case WM_ACTIVATE:
        ui_app_on_activate ( LOWORD ( wParam ) != WA_INACTIVE );
        break;

    case WM_NCCALCSIZE:
        if ( wParam == TRUE )
        {
            NCCALCSIZE_PARAMS* nc = (NCCALCSIZE_PARAMS*) lParam;
            if ( IsZoomed ( hwnd ) )
            {
                HMONITOR    hmon = MonitorFromWindow ( hwnd, MONITOR_DEFAULTTONEAREST );
                MONITORINFO mi   = { .cbSize = sizeof ( mi ) };
                if ( GetMonitorInfoW ( hmon, &mi ) )
                {
                    nc->rgrc[ 0 ]  = mi.rcWork;
                    APPBARDATA abd = { .cbSize = sizeof ( abd ) };
                    if ( SHAppBarMessage ( ABM_GETSTATE, &abd ) & ABS_AUTOHIDE )
                    {
                        nc->rgrc[ 0 ].bottom -= 2;
                    }
                }
                return 0;
            }
            LONG    top0 = nc->rgrc[ 0 ].top;
            LRESULT r    = DefWindowProcW ( hwnd, msg, wParam, lParam );
            if ( r != 0 )
                return r;
            nc->rgrc[ 0 ].top = top0;
            return 0;
        }
        break;

    case WM_NCHITTEST:
    {
        LRESULT lr = ui_app_nchittest ( hwnd, lParam );
        if ( lr != HTCLIENT )
            return lr;
        LRESULT def_hit = DefWindowProcW ( hwnd, msg, wParam, lParam );
        if ( def_hit != HTCLIENT )
            return def_hit;
        if ( !IsZoomed ( hwnd ) )
        {
            POINT pt = { GET_X_LPARAM ( lParam ), GET_Y_LPARAM ( lParam ) };
            ScreenToClient ( hwnd, &pt );
            if ( pt.y < get_resize_border_y ( hwnd ) )
                return HTTOP;
        }
        return HTCLIENT;
    }

    case WM_NCMOUSEMOVE:
    {
        if ( wParam == HTMINBUTTON || wParam == HTMAXBUTTON || wParam == HTCLOSE )
        {
            ui_app_on_nc_hover ( (int) wParam );
            TRACKMOUSEEVENT tme = { .cbSize = sizeof ( tme ), .dwFlags = TME_NONCLIENT | TME_LEAVE, .hwndTrack = hwnd };
            TrackMouseEvent ( &tme );
            return 0;
        }
        ui_app_on_nc_hover ( 0 );
        break;
    }

    case WM_NCMOUSELEAVE:
        ui_app_on_nc_hover ( 0 );
        g_nc_pressed = 0;
        break;

    case WM_NCLBUTTONDOWN:
        if ( wParam == HTMINBUTTON || wParam == HTMAXBUTTON || wParam == HTCLOSE )
        {
            g_nc_pressed = (int) wParam;
            ui_app_on_nc_hover ( (int) wParam );
            return 0;
        }
        break;

    case WM_NCLBUTTONUP:
        if ( wParam == HTMINBUTTON || wParam == HTMAXBUTTON || wParam == HTCLOSE )
        {
            if ( (int) wParam == g_nc_pressed )
            {
                WPARAM sc = ( wParam == HTMINBUTTON ) ? SC_MINIMIZE
                          : ( wParam == HTCLOSE )     ? SC_CLOSE
                                                      : ( IsZoomed ( hwnd ) ? SC_RESTORE : SC_MAXIMIZE );
                PostMessageW ( hwnd, WM_SYSCOMMAND, sc, 0 );
            }
            g_nc_pressed = 0;
            ui_app_on_nc_hover ( 0 );
            return 0;
        }
        g_nc_pressed = 0;
        break;

    case WM_GETMINMAXINFO:
    {
        MINMAXINFO* mmi       = (MINMAXINFO*) lParam;
        mmi->ptMinTrackSize.x = (LONG) ( 960 * g_dpi_scale );
        mmi->ptMinTrackSize.y = (LONG) ( 640 * g_dpi_scale );
        return 0;
    }

    case WM_DPICHANGED:
    {
        UINT dpi              = HIWORD ( wParam );
        g_dpi_scale           = (float) dpi / 96.0f;
        const RECT* suggested = (const RECT*) lParam;
        SetWindowPos (
            hwnd,
            nullptr,
            suggested->left,
            suggested->top,
            suggested->right - suggested->left,
            suggested->bottom - suggested->top,
            SWP_NOZORDER | SWP_NOACTIVATE
        );
        return 0;
    }

    case WM_SIZE:
        if ( wParam == SIZE_MINIMIZED )
        {
            ui_app_on_minimized ();
        }
        else
        {
            UINT w = LOWORD ( lParam ), h = HIWORD ( lParam );
            g_dpi_scale = (float) GetDpiForWindow ( hwnd ) / 96.0f;
            ui_app_on_resize ( w, h, g_dpi_scale );
        }
        return 0;

    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        BeginPaint ( hwnd, &ps );
        ui_app_on_paint ();
        EndPaint ( hwnd, &ps );
        return 0;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_MOUSEMOVE:
        ui_app_on_nc_hover ( 0 );
        ui_app_on_mouse_move (
            (float) GET_X_LPARAM ( lParam ) / g_dpi_scale,
            (float) GET_Y_LPARAM ( lParam ) / g_dpi_scale
        );
        return 0;

    case WM_LBUTTONDBLCLK:
    case WM_LBUTTONDOWN:
        ui_app_on_lbutton_down (
            (float) GET_X_LPARAM ( lParam ) / g_dpi_scale,
            (float) GET_Y_LPARAM ( lParam ) / g_dpi_scale,
            msg == WM_LBUTTONDBLCLK
        );
        return 0;

    case WM_LBUTTONUP:
        ui_app_on_lbutton_up (
            (float) GET_X_LPARAM ( lParam ) / g_dpi_scale,
            (float) GET_Y_LPARAM ( lParam ) / g_dpi_scale
        );
        return 0;

    case WM_MOUSEWHEEL:
    {
        POINT pt = { GET_X_LPARAM ( lParam ), GET_Y_LPARAM ( lParam ) };
        if ( ScreenToClient ( hwnd, &pt ) )
            ui_app_on_mouse_move ( (float) pt.x / g_dpi_scale, (float) pt.y / g_dpi_scale );
        ui_app_on_wheel ( (float) GET_WHEEL_DELTA_WPARAM ( wParam ) );
        return 0;
    }

    case WM_TIMER:
        ui_app_on_timer ( wParam );
        return 0;

    case WM_KEYDOWN:
        ui_app_on_key_down ( wParam );
        return 0;

    case WM_CHAR:
        ui_app_on_char ( (wchar_t) wParam );
        return 0;

    case WM_IME_STARTCOMPOSITION:
        ui_app_on_ime_start ( hwnd );
        break;

    case WM_APP_HISTORY_READY:
        ui_app_on_history_ready ( lParam );
        return 0;

    case WM_APP_WORKER_DONE:
        ui_app_on_worker_done ( wParam, lParam );
        return 0;

    case WM_APP_POSTER_READY:
        ui_app_on_poster_ready ( wParam, lParam );
        return 0;

    case WM_APP_AGENT_STATUS:
        ui_app_on_agent_status ( wParam, lParam );
        return 0;

    case WM_APP_PROGRESS:
        ui_app_on_progress ( wParam, lParam );
        return 0;

    case WM_APP_NAMES_READY:
        ui_app_on_names_ready ();
        return 0;

    case WM_CLOSE:
        if ( !g_force_quit && ui_app_should_close_to_tray () )
        {
            PostMessageW ( hwnd, WM_APP_HIDE_TO_TRAY, 0, 0 );
            return 0;
        }
        break;

    case WM_APP_HIDE_TO_TRAY:
        ShowWindow ( hwnd, SW_HIDE );
        ui_app_on_minimized ();
        sync_ui_fallback_tray ( hwnd );
        return 0;

    case WM_APP_SYNC_TRAY:
        sync_ui_fallback_tray ( hwnd );
        return 0;

    case WM_UI_TRAY:
    {
        UINT ev = LOWORD ( lParam );
        if ( ev == WM_LBUTTONDBLCLK || ev == WM_LBUTTONUP )
        {
            restore_main_window ( hwnd );
        }
        else if ( ev == WM_RBUTTONUP )
        {
            POINT pt;
            GetCursorPos ( &pt );
            HMENU menu = CreatePopupMenu ();
            AppendMenuW ( menu, MF_STRING, ID_UI_TRAY_OPEN, L"打开 Game Saver 主界面" );
            AppendMenuW ( menu, MF_STRING, ID_UI_TRAY_HIDE_ICON, L"隐藏托盘图标" );
            AppendMenuW ( menu, MF_SEPARATOR, 0, nullptr );
            AppendMenuW ( menu, MF_STRING, ID_UI_TRAY_EXIT, L"退出 Game Saver" );
            SetForegroundWindow ( hwnd );
            int cmd = TrackPopupMenu ( menu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr );
            PostMessageW ( hwnd, WM_NULL, 0, 0 );
            DestroyMenu ( menu );
            if ( cmd == ID_UI_TRAY_OPEN )
            {
                restore_main_window ( hwnd );
            }
            else if ( cmd == ID_UI_TRAY_HIDE_ICON )
            {
                SvConfig cfg;
                sv_config_load ( &cfg, nullptr );
                cfg.hide_tray_icon = true;
                sv_config_save ( &cfg, nullptr );
                sv_strlist_free ( &cfg.install_override_ids );
                sv_strlist_free ( &cfg.install_override_paths );
                ui_app_reload_tray_config ();
                sync_ui_fallback_tray ( hwnd );
            }
            else if ( cmd == ID_UI_TRAY_EXIT )
            {
                g_force_quit = true;
                DestroyWindow ( hwnd );
            }
        }
        return 0;
    }

    case WM_DESTROY:
        remove_ui_fallback_tray ();
        ui_app_destroy ();
        PostQuitMessage ( 0 );
        return 0;
    }
    return DefWindowProcW ( hwnd, msg, wParam, lParam );
}

static bool is_flag_match ( const wchar_t* arg, const wchar_t* const* flags, size_t count )
{
    for ( size_t i = 0; i < count; ++i )
    {
        if ( _wcsicmp ( arg, flags[ i ] ) == 0 )
            return true;
    }
    return false;
}

static void detect_startup_mode ( int nShow, bool* out_hidden, bool* out_minimized )
{
    static const wchar_t* const kHiddenFlags[] = {
        L"--hidden",
        L"--tray",
        L"--background",
        L"-silent",
        L"/hidden",
        L"/tray",
    };
    static const wchar_t* const kMinimizedFlags[] = {
        L"--minimized",
        L"-minimized",
        L"/minimized",
    };
    bool hidden    = false;
    bool minimized = false;

    STARTUPINFOW si = { .cb = sizeof ( si ) };
    GetStartupInfoW ( &si );
    if ( si.dwFlags & STARTF_USESHOWWINDOW )
    {
        if ( si.wShowWindow == SW_HIDE )
            hidden = true;
        else if (
            si.wShowWindow == SW_SHOWMINNOACTIVE || si.wShowWindow == SW_SHOWMINIMIZED || si.wShowWindow == SW_MINIMIZE
        )
            minimized = true;
    }
    else if ( nShow == SW_SHOWMINNOACTIVE || nShow == SW_SHOWMINIMIZED || nShow == SW_MINIMIZE )
    {
        minimized = true;
    }

    int     argc = 0;
    LPWSTR* argv = CommandLineToArgvW ( GetCommandLineW (), &argc );
    if ( argv )
    {
        for ( int i = 1; i < argc; ++i )
        {
            if ( is_flag_match ( argv[ i ], kHiddenFlags, sizeof ( kHiddenFlags ) / sizeof ( kHiddenFlags[ 0 ] ) ) )
                hidden = true;
            else if (
                is_flag_match (
                    argv[ i ],
                    kMinimizedFlags,
                    sizeof ( kMinimizedFlags ) / sizeof ( kMinimizedFlags[ 0 ] )
                )
            )
                minimized = true;
        }
        LocalFree ( argv );
    }

    *out_hidden    = hidden;
    *out_minimized = !hidden && minimized;
}

int WINAPI wWinMain ( HINSTANCE hInst, HINSTANCE hPrev, LPWSTR lpCmd, int nShow )
{
    (void) hPrev;
    (void) lpCmd;
    SetProcessDpiAwarenessContext ( DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 );
    CoInitializeEx ( nullptr, COINIT_APARTMENTTHREADED );

    bool start_hidden    = false;
    bool start_minimized = false;
    detect_startup_mode ( nShow, &start_hidden, &start_minimized );

    g_hinst               = hInst;
    g_msg_activate        = RegisterWindowMessageW ( L"GameSaver.ActivateMainWindow" );
    g_msg_hide_main       = RegisterWindowMessageW ( L"GameSaver.HideMainWindow" );
    g_msg_quit_main       = RegisterWindowMessageW ( L"GameSaver.QuitMainWindow" );
    g_msg_reload_cfg      = RegisterWindowMessageW ( L"GameSaver.ReloadUiConfig" );
    g_msg_taskbar_created = RegisterWindowMessageW ( L"TaskbarCreated" );

    char mutex_name[ 160 ];
    sv_agent_scoped_name ( "Local\\GameSaverMainUIMutex", mutex_name, sizeof ( mutex_name ) );
    HANDLE hMutex = CreateMutexA ( nullptr, TRUE, mutex_name );
    DWORD  merr   = GetLastError ();
    if ( merr == ERROR_ALREADY_EXISTS || ( !hMutex && merr == ERROR_ACCESS_DENIED ) )
    {
        if ( !start_hidden && !start_minimized )
        {
            HWND prev = FindWindowW ( L"GameSaverMainWindowClass", nullptr );
            if ( prev )
            {
                DWORD prev_pid = 0;
                GetWindowThreadProcessId ( prev, &prev_pid );
                AllowSetForegroundWindow ( prev_pid ? prev_pid : ASFW_ANY );
                if ( g_msg_activate != 0 )
                {
                    PostMessageW ( prev, g_msg_activate, 0, 0 );
                }
                else
                {
                    if ( IsIconic ( prev ) )
                        ShowWindow ( prev, SW_RESTORE );
                    SetForegroundWindow ( prev );
                }
            }
        }
        if ( hMutex )
            CloseHandle ( hMutex );
        CoUninitialize ();
        return 0;
    }

    HICON h_big = (HICON) LoadImageW ( hInst, MAKEINTRESOURCEW ( 101 ), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR );
    HICON h_sm  = (HICON) LoadImageW ( hInst, MAKEINTRESOURCEW ( 101 ), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR );
    if ( !h_big )
        h_big = LoadIconW ( nullptr, IDI_SHIELD );

    WNDCLASSEXW wc = {
        .cbSize        = sizeof ( wc ),
        .style         = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS,
        .lpfnWndProc   = main_wnd_proc,
        .hInstance     = hInst,
        .hIcon         = h_big,
        .hIconSm       = h_sm ? h_sm : h_big,
        .hCursor       = LoadCursorW ( nullptr, IDC_ARROW ),
        .lpszClassName = L"GameSaverMainWindowClass",
    };
    RegisterClassExW ( &wc );

    float init_scale = (float) GetDpiForSystem () / 96.0f;
    if ( init_scale < 1.0f )
        init_scale = 1.0f;
    g_dpi_scale = init_scale;

    RECT work = { 0, 0, GetSystemMetrics ( SM_CXSCREEN ), GetSystemMetrics ( SM_CYSCREEN ) };
    SystemParametersInfoW ( SPI_GETWORKAREA, 0, &work, 0 );
    int sw = work.right - work.left;
    int sh = work.bottom - work.top;
    int ww = (int) ( 1200.0f * init_scale );
    int wh = (int) ( 912.0f * init_scale );
    if ( ww > sw - 40 )
        ww = sw - 40;
    if ( wh > sh - 60 )
        wh = sh - 60;
    int wx = work.left + ( sw - ww ) / 2, wy = work.top + ( sh - wh ) / 2;

    // Keep WS_OVERLAPPEDWINDOW without WS_SYSMENU so Win11 DWM preserves open/close/minimize/maximize/Snap
    // animations and rounded corners without painting ghost native caption buttons behind our Mica titlebar.
    HWND hwnd = CreateWindowExW (
        WS_EX_NOREDIRECTIONBITMAP,
        wc.lpszClassName,
        L"Game Saver",
        ( WS_OVERLAPPEDWINDOW & ~WS_SYSMENU ) | WS_CLIPSIBLINGS,
        wx,
        wy,
        ww,
        wh,
        nullptr,
        nullptr,
        hInst,
        nullptr
    );

    if ( !hwnd )
    {
        CoUninitialize ();
        return 1;
    }

    SetWindowPos (
        hwnd,
        nullptr,
        0,
        0,
        0,
        0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED
    );
    if ( start_hidden )
    {
        ui_app_on_minimized ();
        sync_ui_fallback_tray ( hwnd );
    }
    else if ( start_minimized )
    {
        ui_app_on_paint ();
        ShowWindow ( hwnd, SW_SHOWMINNOACTIVE );
        ui_app_on_minimized ();
        sync_ui_fallback_tray ( hwnd );
    }
    else
    {
        // Pre-paint the first frame before ShowWindow so DWM open animation shows real content with zero blank flash
        ui_app_on_paint ();
        ShowWindow ( hwnd, nShow ? nShow : SW_SHOWNORMAL );
        UpdateWindow ( hwnd );
    }

    MSG msg;
    while ( GetMessageW ( &msg, nullptr, 0, 0 ) > 0 )
    {
        TranslateMessage ( &msg );
        DispatchMessageW ( &msg );
    }

    if ( hMutex )
        CloseHandle ( hMutex );
    CoUninitialize ();
    return 0;
}
