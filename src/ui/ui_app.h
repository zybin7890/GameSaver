#pragma once

#include "sv_agent_ipc.h"
#include "sv_gamedb.h"
#include "sv_types.h"
#include "ui_render.h"

#define WM_APP_WORKER_DONE  ( WM_APP + 10 )
#define WM_APP_STATUS_MSG   ( WM_APP + 11 )
#define WM_APP_POSTER_READY ( WM_APP + 12 )
#define WM_APP_AGENT_STATUS ( WM_APP + 13 )
#define WM_APP_PROGRESS     ( WM_APP + 14 )
#define WM_APP_NAMES_READY  ( WM_APP + 15 )
#define WM_APP_HIDE_TO_TRAY ( WM_APP + 16 )
#define WM_APP_SYNC_TRAY    ( WM_APP + 17 )
#define WM_APP_HISTORY_READY ( WM_APP + 18 )

typedef enum UiTab
{
    TAB_BACKUP   = 0,
    TAB_RESTORE  = 1,
    TAB_CUSTOM   = 2,
    TAB_CLOUD    = 3,
    TAB_LOGS     = 4,
    TAB_SETTINGS = 5,
} UiTab;

bool    ui_app_create ( HWND hwnd );
void    ui_app_destroy ( void );
void    ui_app_on_resize ( UINT px_w, UINT px_h, float dpi_scale );
void    ui_app_on_paint ( void );
void    ui_app_on_mouse_move ( float x, float y );
void    ui_app_on_lbutton_down ( float x, float y, bool double_click );
void    ui_app_on_lbutton_up ( float x, float y );
void    ui_app_on_key_down ( WPARAM vk );
void    ui_app_on_char ( wchar_t ch );
void    ui_app_on_ime_start ( HWND hwnd );
void    ui_app_on_wheel ( float delta );
void    ui_app_on_timer ( UINT_PTR id );
void    ui_app_on_activate ( bool active );
void    ui_app_on_minimized ( void );
void    ui_app_on_nc_hover ( int ht );
LRESULT ui_app_nchittest ( HWND hwnd, LPARAM lParam );
void    ui_app_on_worker_done ( WPARAM wParam, LPARAM lParam );
void    ui_app_on_history_ready ( LPARAM data );
void    ui_app_on_poster_ready ( WPARAM wParam, LPARAM lParam );
void    ui_app_on_agent_status ( WPARAM wParam, LPARAM lParam );
void    ui_app_on_progress ( WPARAM wParam, LPARAM lParam );
void    ui_app_on_names_ready ( void );
bool    ui_app_is_dark ( void );
bool    ui_app_should_close_to_tray ( void );
bool    ui_app_is_tray_icon_hidden ( void );
void    ui_app_reload_tray_config ( void );
