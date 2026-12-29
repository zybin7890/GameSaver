#include "ui_app.h"
#include "ui_guide.h"

#include "sv_backup.h"
#include "sv_cloud.h"
#include "sv_config.h"
#include "sv_http.h"
#include "sv_i18n.h"
#include "sv_launcher.h"
#include "sv_log.h"
#include "sv_names.h"
#include "sv_poster.h"

#include <imm.h>
#include <math.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern bool ui_reveal_file ( const wchar_t* file );
extern bool ui_pick_folder_dialog ( HWND owner, const wchar_t* title, char* out_path, size_t cap );
extern bool ui_pick_file_dialog (
    HWND           owner,
    bool           save_mode,
    const wchar_t* filter,
    const wchar_t* def_ext,
    const char*    init_name,
    char*          out_path,
    size_t         cap
);
extern int sv_compare_version_ids_asc ( const char* a, const char* b );

#define TIMER_AGENT_POLL  1
#define TIMER_TOAST_HIDE  2
#define TIMER_CARET_BLINK 3
#define TIMER_PROG_HIDE   4
#define TIMER_SCHED_POLL  5
#define TIMER_ANIM        6
#define TIMER_POSTERS     7
#define SERVER_SETUP_CMD  "sudo bash GameSaver-Server.run"

typedef enum EditId
{
    EDIT_SEARCH = 2001,
    EDIT_RESTORE_SEARCH,
    EDIT_CUSTOM_TITLE,
    EDIT_CUSTOM_EXE,
    EDIT_CUSTOM_PATH,
    EDIT_CUSTOM_REG,
    EDIT_CUSTOM_POSTER,
    EDIT_WD_URL,
    EDIT_WD_USER,
    EDIT_WD_PASS,
    EDIT_RC_REMOTE,
    EDIT_RC_CONFIG,
    EDIT_OD_CID,
    EDIT_OD_FOLDER,
    EDIT_GD_CID,
    EDIT_GD_SECRET,
    EDIT_GD_FOLDER,
    EDIT_BACKUP_DIR,
    EDIT_MAX_BACKUPS,
    EDIT_SCHED_INTERVAL,
    EDIT_SCHED_HOUR,
    EDIT_SCHED_MIN,
    EDIT_LOCAL_CONC,
    EDIT_UPLOAD_CONC,
    EDIT_DOWNLOAD_CONC,
    EDIT_LOG_DAYS,
    EDIT_LOG_MB,
    EDIT_COUNT_BASE
} EditId;

enum
{
    EDIT_NUM = EDIT_COUNT_BASE - EDIT_SEARCH
};

typedef enum DropdownId
{
    DD_NONE = 0,
    DD_VIEW_MODE,
    DD_SORT_MODE,
    DD_PLATFORM_FILTER,
    DD_SYNC_MODE,
    DD_SCHED_ACTION,
    DD_SCHED_TYPE,
    DD_SCHED_PRESET,
    DD_SCHED_TIME_PRESET,
    DD_LOG_FILTER,
    DD_THEME_MODE,
    DD_LANGUAGE,
    DD_TITLEBAR_LANG,
} DropdownId;

typedef struct DropdownItem
{
    const char* label;
    int         value;
} DropdownItem;

typedef enum HitAction
{
    ACT_NONE = 0,
    ACT_NAV_TAB,
    ACT_CAPTION_MIN,
    ACT_CAPTION_MAX,
    ACT_CAPTION_CLOSE,
    ACT_THEME_TOGGLE,
    ACT_SCAN_FAST,
    ACT_SCAN_DEEP,
    ACT_UPDATE_DB,
    ACT_BACKUP_ALL,
    ACT_BACKUP_ONE,
    ACT_EXPORT_LIVE_GAME_ZIP,
    ACT_OPEN_SAVE_DIR,
    ACT_JUMP_RESTORE_GAME,
    ACT_SELECT_RESTORE_GAME,
    ACT_SELECT_RESTORE_VER,
    ACT_RESTORE_VERSION,
    ACT_RESTORE_SELECTED,
    ACT_EXPORT_GAME_BACKUPS_ZIP,
    ACT_EXPORT_VERSION_ZIP,
    ACT_PIN_VERSION,
    ACT_DEL_VERSION,
    ACT_OPEN_BACKUP_DIR,
    ACT_SYNC_ONE_GAME,
    ACT_ADD_CUSTOM_GAME,
    ACT_DEL_CUSTOM_GAME,
    ACT_BROWSE_CUSTOM_DIR,
    ACT_BROWSE_CUSTOM_FILE,
    ACT_BROWSE_CUSTOM_POSTER,
    ACT_INSERT_PLACEHOLDER,
    ACT_EXPORT_ARCHIVE,
    ACT_IMPORT_ARCHIVE,
    ACT_TOGGLE_EXPORT_CFG,
    ACT_TOGGLE_EXPORT_SEC,
    ACT_TOGGLE_REDUNDANT_CLOUD,
    ACT_SET_SYNC_MODE,
    ACT_TOGGLE_AUTO_BACKUP,
    ACT_SET_AUTO_BACKUP_MODE,
    ACT_SET_GD_MODE,
    ACT_SET_OD_MODE,
    ACT_WEBDAV_PRESET,
    ACT_WD_REVERT,
    ACT_TOGGLE_WD_PASS_VIS,
    ACT_TOGGLE_SCHED_ENABLED,
    ACT_SET_SCHED_TYPE,
    ACT_RUN_SCHED_NOW,
    ACT_TOGGLE_INSTALLED_ONLY,
    ACT_SYNC_ALL_NOW,
    ACT_TOGGLE_WD,
    ACT_PAIR_WD,
    ACT_WD_SERVER_PACKAGE,
    ACT_COPY_SERVER_COMMAND,
    ACT_TEST_WD,
    ACT_SYNC_WD,
    ACT_TOGGLE_RC,
    ACT_TEST_RC,
    ACT_SYNC_RC,
    ACT_DOWNLOAD_RC,
    ACT_RCLONE_PRESET,
    ACT_REFRESH_RC_REMOTES,
    ACT_PICK_RC_CONFIG,
    ACT_TOGGLE_OD,
    ACT_QUICK_OD,
    ACT_PICK_OD_DIR,
    ACT_OPEN_OD_DIR,
    ACT_TOGGLE_OD_FORCE_API,
    ACT_DISCONNECT_OD,
    ACT_AUTH_OD,
    ACT_TEST_OD,
    ACT_SYNC_OD,
    ACT_DOWNLOAD_OD,
    ACT_TOGGLE_OD_ADV,
    ACT_TOGGLE_GD,
    ACT_QUICK_GD,
    ACT_PICK_GD_DIR,
    ACT_OPEN_GD_DIR,
    ACT_TOGGLE_GD_FORCE_API,
    ACT_DISCONNECT_GD,
    ACT_IMPORT_GD_JSON,
    ACT_AUTH_GD,
    ACT_TEST_GD,
    ACT_SYNC_GD,
    ACT_DOWNLOAD_GD,
    ACT_TOGGLE_GD_ADV,
    ACT_AGENT_START_STOP,
    ACT_AGENT_PAUSE_RESUME,
    ACT_TOGGLE_AUTOSTART,
    ACT_TOGGLE_AUTOSYNC,
    ACT_TOGGLE_NOTIFY,
    ACT_TOGGLE_ALL_ACCOUNTS,
    ACT_BROWSE_BACKUP_DIR,
    ACT_OPEN_GLOBAL_BACKUP_DIR,
    ACT_LOG_REFRESH,
    ACT_LOG_COPY_ALL,
    ACT_LOG_OPEN_FILE,
    ACT_LOG_CLEAR,
    ACT_FOCUS_EDIT,
    ACT_TOGGLE_DROPDOWN,
    ACT_SELECT_DROPDOWN,
    ACT_CLOSE_DROPDOWN,
    ACT_CLEAR_SEARCH,
    ACT_HIDE_TO_TRAY,
    ACT_TOGGLE_CLOSE_TO_TRAY,
    ACT_TOGGLE_HIDE_TRAY,
    ACT_TOGGLE_CONFIRM_DELETE_VERSION,
    ACT_MODAL_TOGGLE_DELETE_SKIP,
    ACT_TOGGLE_RESTORE_POPOVER,
    ACT_CLOSE_RESTORE_POPOVER,
    ACT_RESTORE_POPOVER_NOOP,
    ACT_SET_RESTORE_SORT_CAT,
    ACT_SET_RESTORE_VIEW,
    ACT_OPEN_GAME_DETAILS,
    ACT_MODAL_BACKDROP_CLOSE,
    ACT_MODAL_CLOSE,
    ACT_MODAL_NOOP,
    ACT_MODAL_CONFIRM,
    ACT_MODAL_CHANGE_INSTALL_DIR,
    ACT_MODAL_RESET_INSTALL_DIR,
    ACT_MODAL_TOGGLE_GAME_AUTO_BACKUP,
    ACT_DOWNLOAD_WD,
    ACT_STEP_NUM_EDIT,
    ACT_OPEN_CONFIG_DIR,
    ACT_GUIDE_OPEN,
    ACT_GUIDE_PAGE,
} HitAction;

typedef enum ModalKind
{
    MODAL_NONE = 0,
    MODAL_CONFIRM_RESTORE,
    MODAL_CONFIRM_DELETE_VER,
    MODAL_CONFIRM_DISCONNECT,
    MODAL_CONFIRM_WD_PAIR,
    MODAL_WD_SERVER_GUIDE,
    MODAL_GETTING_STARTED,
    MODAL_CONFIRM_CLEAR_LOGS,
    MODAL_GAME_DETAILS,
} ModalKind;

typedef struct ModalState
{
    ModalKind       kind;
    int             guide_page, guide_previous;
    float           guide_from, guide_t;
    double          guide_started;
    char            game_id[ SV_MAX_ID ];
    char            game_title[ SV_MAX_NAME ];
    char            version_id[ 32 ];
    char            version_disp[ 32 ];
    char            size_str[ 32 ];
    bool            local_is_newer;
    SvBackupVersion restore_ver;
    bool            has_restore_ver;
    bool            skip_delete_prompt;
    SvCloudProvider provider;
    wchar_t         server_package[ SV_MAX_PATH ];
    bool            copied_command;
    char            pair_link[ 600 ];
    char            pair_address[ 512 ];
    char            provider_name[ 64 ];
} ModalState;

typedef struct HitBox
{
    float     x, y, w, h;
    HitAction act;
    int       idx;
    char      str_arg[ 64 ];
} HitBox;

typedef enum WorkerTask
{
    WTASK_NONE = 0,
    WTASK_SCAN_FAST,
    WTASK_SCAN_DEEP,
    WTASK_UPDATE_DB,
    WTASK_BACKUP_ONE,
    WTASK_BACKUP_ALL,
    WTASK_RESTORE_ONE,
    WTASK_SYNC_ONE,
    WTASK_SYNC_ALL,
    WTASK_SCHEDULED_RUN,
    WTASK_EXPORT_ARCHIVE,
    WTASK_EXPORT_LIVE_ZIP,
    WTASK_EXPORT_GAME_ZIP,
    WTASK_EXPORT_VERSION_ZIP,
    WTASK_IMPORT_ARCHIVE,
    WTASK_QUICK_OD,
    WTASK_AUTH_OD,
    WTASK_TEST_OD,
    WTASK_QUICK_GD,
    WTASK_AUTH_GD,
    WTASK_TEST_GD,
    WTASK_PAIR_WD,
    WTASK_TEST_WD,
    WTASK_TEST_RC,
    WTASK_AGENT_START,
    WTASK_AGENT_STOP,
    WTASK_AGENT_PAUSE_RESUME,
    WTASK_RECYCLE_VERSION,
} WorkerTask;

typedef struct PosterSlot
{
    char     game_id[ SV_MAX_ID ];
    char     img_path[ SV_MAX_PATH ];
    UiBitmap poster_bmp;
    UiBitmap icon_bmp;
    bool     has_poster;
    bool     pending, visible;
    FILETIME modified;
    bool     has_icon;
    uint32_t hash_color;
} PosterSlot;

typedef struct PosterFetchJob
{
    char game_id[ SV_MAX_ID ];
    char steam_id[ 32 ];
    char title[ SV_MAX_NAME ];
} PosterFetchJob;

typedef struct PosterReadyMsg
{
    char game_id[ SV_MAX_ID ];
    char img_path[ SV_MAX_PATH ];
} PosterReadyMsg;

typedef struct LibraryId
{
    char               id[ SV_MAX_ID ];
    const SvGameEntry* entry;
} LibraryId;

typedef struct AppState
{
    HWND       hwnd;
    UiRenderer ren;
    UiBitmap   app_icon_bmp;
    UiBitmap   guide_backdrop;
    bool       has_app_icon;
    UiTab      tab;
    float      win_w;
    float      win_h;
    float      scroll_y[ 6 ];
    float      scroll_restore_left;
    float      content_h[ 6 ];
    float      tab_viewport_h[ 6 ];
    float      backup_viewport_h;
    int        platform_filter;
    int        log_filter;
    char*      log_cache;
    float      mouse_x;
    float      mouse_y;
    bool       mouse_down;
    HitAction  last_press;

    HitBox hits[ 1536 ];
    int    hit_count;

    int         focused_edit; // -1 when unfocused, else 0..EDIT_NUM-1
    bool        caret_visible;
    char        edit_bufs[ EDIT_NUM ][ SV_MAX_PATH ];
    bool        edit_vis[ EDIT_NUM ];
    D2D1_RECT_F edit_d2d_rect[ EDIT_NUM ];

    DropdownId   open_dd;
    bool         open_dd_seen;
    float        open_dd_x, open_dd_y, open_dd_w, open_dd_h;
    DropdownItem open_dd_items[ 12 ];
    int          open_dd_count;
    int          open_dd_cur_val;

    SvConfig           cfg;
    SvLauncherInfo     launcher;
    SvGameDb           db;
    LibraryId*         library_ids;
    SvGameEntry*       custom_games;
    size_t             custom_count;
    SvDetectedGame*    detected;
    size_t             detected_count;
    size_t*            display_order;
    size_t             display_order_count;
    PosterSlot*        posters;
    size_t             poster_count;
    PosterFetchJob*    poster_jobs;
    size_t             poster_job_count;
    SvBackupGameGroup* backups;
    size_t             backup_group_count;
    char               history_target[ SV_MAX_ID ]; // A game can have no versions yet.
    unsigned           history_serial;
    bool               history_loading;
    size_t*            restore_order;
    size_t             restore_order_count;
    float              restore_left_x;
    float              restore_left_w;
    float              restore_left_list_h;
    float              restore_left_content_h;
    bool               restore_popover_open;
    float              restore_pop_anchor_r;
    float              restore_pop_anchor_y;
    int                selected_restore_group;
    int                selected_restore_version;
    char               selected_restore_ver_id[ 64 ];
    char               restore_hits_game_id[ SV_MAX_ID ];
    bool               deleting_version;
    SvAgentStatus      agent_status;

    char      search_query[ 128 ];
    char      restore_search_query[ 128 ];
    char      custom_title[ SV_MAX_NAME ];
    char      custom_exe[ SV_MAX_NAME ];
    char      custom_path[ SV_MAX_PATH ];
    char      custom_reg[ SV_MAX_PATH ];
    char      custom_poster[ SV_MAX_PATH ];
    bool      export_include_cfg;
    bool      export_include_sec;
    bool      od_show_advanced;
    bool      gd_show_advanced;
    bool      local_od_available;
    bool      local_od_installed;
    char      local_od_dir[ SV_MAX_PATH ];
    char      local_od_email[ 128 ];
    bool      local_gd_available;
    bool      local_gd_installed;
    char      local_gd_dir[ SV_MAX_PATH ];
    bool      rclone_bin_available;
    SvStrList rclone_remotes;

    volatile LONG  active_workers;
    volatile LONG  deep_scan_busy;
    volatile LONG  update_db_busy;
    volatile LONG  poster_gen;
    volatile LONG  scan_seq;
    volatile LONG  agent_poll_busy;
    volatile LONG  sched_worker_busy;
    volatile LONG  names_fetch_busy;
    volatile LONG  prog_task_active;
    volatile LONG  batch_sync_active;
    LONG           applied_scan_seq;
    SRWLOCK        db_lock;
    SRWLOCK        prog_lock;
    SvProgressInfo prog_live;
    SvProgressInfo prog_cloud[ SV_CLOUD_RCLONE + 1 ];
    bool           prog_visible;
    char           toast_msg[ 256 ];
    int            toast_level; // 0=info, 1=success, 2=error
    bool           toast_visible;
    bool           pairing_webdav;
    bool           wd_pass_revealed;
    SvWebDavConfig wd_draft;
    bool           wd_setup, wd_testing;
    unsigned       wd_revision;
    ULONGLONG      wd_retry_after;
    bool           win_active;
    int            nc_hover_ht;
    ModalState     modal;

    // On-demand 60fps Direct2D animation state (0% CPU when settled)
    struct
    {
        bool   timer_running;
        double last_tick_s;
        double qpc_freq;

        float theme_dark_t;
        float theme_dark_target;

        float  win_focus_t;
        float  win_focus_target;
        float  open_enter_t;
        double open_enter_t0;
        bool   open_enter_active;

        float  nav_top;
        float  nav_bot;
        float  nav_top_from;
        float  nav_top_to;
        float  nav_bot_from;
        float  nav_bot_to;
        double nav_t0;
        bool   nav_active;

        float  tab_enter_t;
        double tab_enter_t0;
        bool   tab_enter_active;

        float seg_pos;
        float seg_vel;
        float seg_target;

        float  hero_ring;
        float  hero_ring_from;
        float  hero_ring_to;
        double hero_ring_t0;
        bool   hero_ring_active;

        float card_en[ 4 ];
        float card_en_vel[ 4 ];
        float card_en_target[ 4 ];

        float sched_en;
        float sched_en_vel;
        float sched_en_target;

        float auto_bk_en;
        float auto_bk_en_vel;
        float auto_bk_en_target;

        float auto_mode_pos;
        float auto_mode_vel;
        float auto_mode_target;

        float sched_seg_pos;
        float sched_seg_vel;
        float sched_seg_target;

        float card_adv[ 2 ];
        float card_adv_vel[ 2 ];
        float card_adv_target[ 2 ];

        float card_hov[ 4 ];
        float card_hov_target[ 4 ];

        float toggle_pos[ 19 ];
        float toggle_vel[ 19 ];
        float toggle_target[ 19 ];
        bool  toggle_init[ 19 ];

        float modal_t;
        float modal_target;

        float  focus_line_t;
        double focus_t0;
        bool   focus_active;

        float toast_t;
        float toast_target;

        float sync_spin_deg;

        float restore_sel_y;
        float restore_sel_vel;
        float restore_sel_target;
        bool  restore_sel_init;
        bool  restore_sel_snap;

        double restore_ver_enter_t0;
        bool   restore_ver_enter_active;

        int   hov_card_idx;
        float hov_card_t;
        float hov_card_target;
    } anim;
} AppState;

static AppState    g_app;
static void        sync_edits_from_state ( void );
static void        rebuild_display_order ( void );
static void        rebuild_restore_order ( void );
static int         find_detected_idx_by_id ( const char* game_id );
static int         history_group_for_id ( const char* game_id );
static const char* backup_group_display_name ( const SvBackupGameGroup* g, char* buf, size_t cap );
static bool        restore_group_matches_search ( const SvBackupGameGroup* g, const char* disp_name );
static void        notify_agent_reload_async ( void );
static void        add_hit ( float x, float y, float w, float h, HitAction act, int idx, const char* sarg );
static bool        is_hovered ( float x, float y, float w, float h );
static void        set_focused_edit ( int next_idx );
static void        draw_modal_overlay ( const UiPalette* pal );

// ======================================================================
// On-demand 60fps Direct2D Animation Engine (QPC + Spring + Ease)
// ======================================================================
static double anim_now_s ( void )
{
    if ( g_app.anim.qpc_freq <= 0.0 )
    {
        LARGE_INTEGER f;
        QueryPerformanceFrequency ( &f );
        g_app.anim.qpc_freq = ( f.QuadPart > 0 ) ? (double) f.QuadPart : 10000000.0;
    }
    LARGE_INTEGER c;
    QueryPerformanceCounter ( &c );
    return (double) c.QuadPart / g_app.anim.qpc_freq;
}

static bool anim_system_enabled ( void )
{
    BOOL en = TRUE;
    SystemParametersInfoW ( SPI_GETCLIENTAREAANIMATION, 0, &en, 0 );
    return en != FALSE;
}

static float ui_btn_w ( IDWriteTextFormat* tf, const char* text, float pad, float min_w )
{
    float tw = ui_measure_text_width ( &g_app.ren, tf ? tf : g_app.ren.tf_body, text );
    float w  = ceilf ( tw ) + pad;
    return w < min_w ? min_w : w;
}

static float ui_icon_btn_w ( IDWriteTextFormat* tf, const char* label, float min_w )
{
    return ui_btn_w ( tf, label, 46.0f, min_w );
}

static void apply_language_live ( SvLang lang, bool save_cfg )
{
    sv_i18n_set_lang ( lang );
    sv_strlcpy ( g_app.cfg.language, sv_i18n_code ( lang ), sizeof ( g_app.cfg.language ) );
    const wchar_t* font = L"Microsoft YaHei UI";
    if ( lang == SV_LANG_JA )
        font = L"Yu Gothic UI";
    else if ( lang == SV_LANG_KO )
        font = L"Malgun Gothic";
    else if ( lang == SV_LANG_EN || lang == SV_LANG_ES || lang == SV_LANG_RU )
        font = L"Segoe UI Variable";
    ui_renderer_set_locale ( &g_app.ren, sv_i18n_locale_w ( lang ), font );
    if ( save_cfg )
    {
        sv_config_save ( &g_app.cfg, nullptr );
    }
    rebuild_display_order ();
    rebuild_restore_order ();
    if ( g_app.hwnd )
        InvalidateRect ( g_app.hwnd, nullptr, FALSE );
}

static float anim_ease_out_cubic ( float t )
{
    if ( t <= 0.0f )
        return 0.0f;
    if ( t >= 1.0f )
        return 1.0f;
    float u = 1.0f - t;
    return 1.0f - u * u * u;
}

static float anim_ease_out_quint ( float t )
{
    if ( t <= 0.0f )
        return 0.0f;
    if ( t >= 1.0f )
        return 1.0f;
    float u = 1.0f - t;
    return 1.0f - u * u * u * u * u;
}

static void anim_kick ( void )
{
    if ( !g_app.hwnd )
        return;
    if ( !g_app.anim.timer_running )
    {
        g_app.anim.last_tick_s = anim_now_s ();
        // A 16 ms timer can round up to two 15.6 ms ticks. Ask for the
        // shorter interval for short transitions without changing system timers.
        UINT interval = g_app.modal.kind == MODAL_GETTING_STARTED || g_app.tab == TAB_RESTORE
                            ? USER_TIMER_MINIMUM : 16;
        SetTimer ( g_app.hwnd, TIMER_ANIM, interval, nullptr );
        g_app.anim.timer_running = true;
    }
}

static int anim_enabled_cloud_count ( void )
{
    return ( g_app.cfg.gdrive.enabled ? 1 : 0 ) + ( g_app.cfg.onedrive.enabled ? 1 : 0 )
         + ( g_app.cfg.webdav.enabled ? 1 : 0 ) + ( g_app.cfg.rclone.enabled ? 1 : 0 );
}

static const struct
{
    UiTab   tab;
    SvStrId str_id;
    wchar_t icon;
} k_nav_order[ 6 ] = {
    { TAB_BACKUP, STR_NAV_LIBRARY, 0xE7FC },
    { TAB_RESTORE, STR_NAV_HISTORY, 0xE81C },
    { TAB_CLOUD, STR_NAV_CLOUD, 0xE753 },
    { TAB_SETTINGS, STR_NAV_SETTINGS, 0xE713 },
    { TAB_LOGS, STR_NAV_LOGS, 0xE9F9 },
    { TAB_CUSTOM, STR_NAV_CUSTOM, 0xE8EC },
};

static int nav_visual_slot ( int tab_idx )
{
    for ( int s = 0; s < 6; ++s )
    {
        if ( (int) k_nav_order[ s ].tab == tab_idx )
            return s;
    }
    return 0;
}

static float anim_nav_item_y ( int tab_idx )
{
    return 52.0f + (float) nav_visual_slot ( tab_idx ) * 40.0f;
}

static void anim_init_from_state ( void )
{
    g_app.anim.last_tick_s       = anim_now_s ();
    bool dark                    = ui_app_is_dark ();
    g_app.anim.theme_dark_t      = dark ? 1.0f : 0.0f;
    g_app.anim.theme_dark_target = g_app.anim.theme_dark_t;

    float ny              = anim_nav_item_y ( (int) g_app.tab );
    g_app.anim.nav_top    = ny + 10.0f;
    g_app.anim.nav_bot    = ny + 26.0f;
    g_app.anim.nav_active = false;

    g_app.anim.tab_enter_t      = 1.0f;
    g_app.anim.tab_enter_active = false;

    g_app.anim.seg_pos    = ( g_app.cfg.sync_mode == SV_SYNC_BIDIRECTIONAL )
                              ? 2.0f
                              : ( ( g_app.cfg.sync_mode == SV_SYNC_DOWNLOAD_ONLY ) ? 1.0f : 0.0f );
    g_app.anim.seg_target = g_app.anim.seg_pos;
    g_app.anim.seg_vel    = 0.0f;

    float ring                  = (float) anim_enabled_cloud_count () / 4.0f;
    g_app.anim.hero_ring        = ring;
    g_app.anim.hero_ring_from   = ring;
    g_app.anim.hero_ring_to     = ring;
    g_app.anim.hero_ring_active = false;

    g_app.anim.card_en[ 0 ] = g_app.anim.card_en_target[ 0 ] = g_app.cfg.gdrive.enabled ? 1.0f : 0.0f;
    g_app.anim.card_en[ 1 ] = g_app.anim.card_en_target[ 1 ] = g_app.cfg.onedrive.enabled ? 1.0f : 0.0f;
    g_app.anim.card_en[ 2 ] = g_app.anim.card_en_target[ 2 ] = g_app.cfg.webdav.enabled ? 1.0f : 0.0f;
    g_app.anim.card_en[ 3 ] = g_app.anim.card_en_target[ 3 ] = g_app.cfg.rclone.enabled ? 1.0f : 0.0f;
    g_app.anim.auto_bk_en = g_app.anim.auto_bk_en_target = g_app.cfg.auto_backup_enabled ? 1.0f : 0.0f;
    g_app.anim.auto_bk_en_vel                            = 0.0f;
    g_app.anim.auto_mode_pos                             = g_app.anim.auto_mode_target =
        ( g_app.cfg.auto_backup_mode == SV_AUTO_BACKUP_SCHEDULED ) ? 1.0f : 0.0f;
    g_app.anim.auto_mode_vel = 0.0f;
    g_app.anim.sched_en      = g_app.anim.sched_en_target =
        ( g_app.cfg.auto_backup_enabled && g_app.cfg.auto_backup_mode == SV_AUTO_BACKUP_SCHEDULED ) ? 1.0f : 0.0f;
    g_app.anim.sched_en_vel  = 0.0f;
    g_app.anim.sched_seg_pos = g_app.anim.sched_seg_target =
        ( g_app.cfg.scheduled_type == SV_SCHED_TYPE_DAILY_AT ) ? 1.0f : 0.0f;
    g_app.anim.sched_seg_vel = 0.0f;
    g_app.anim.card_adv[ 0 ] = g_app.anim.card_adv_target[ 0 ] = g_app.gd_show_advanced ? 1.0f : 0.0f;
    g_app.anim.card_adv[ 1 ] = g_app.anim.card_adv_target[ 1 ] = g_app.od_show_advanced ? 1.0f : 0.0f;

    g_app.anim.focus_line_t             = 1.0f;
    g_app.anim.toast_t                  = 0.0f;
    g_app.anim.toast_target             = 0.0f;
    g_app.anim.modal_t                  = 0.0f;
    g_app.anim.modal_target             = 0.0f;
    g_app.anim.hov_card_idx             = -1;
    g_app.anim.hov_card_t               = 0.0f;
    g_app.anim.hov_card_target          = 0.0f;
    g_app.anim.restore_sel_init         = false;
    g_app.anim.restore_sel_snap         = true;
    g_app.anim.restore_ver_enter_active = false;
}

static void anim_sync_cloud_targets ( void )
{
    float next_ring = (float) anim_enabled_cloud_count () / 4.0f;
    if ( fabsf ( next_ring - g_app.anim.hero_ring_to ) > 0.001f )
    {
        if ( !anim_system_enabled () )
        {
            g_app.anim.hero_ring = g_app.anim.hero_ring_to = next_ring;
            g_app.anim.hero_ring_active                    = false;
        }
        else
        {
            g_app.anim.hero_ring_from   = g_app.anim.hero_ring;
            g_app.anim.hero_ring_to     = next_ring;
            g_app.anim.hero_ring_t0     = anim_now_s ();
            g_app.anim.hero_ring_active = true;
            anim_kick ();
        }
    }
    float en_t[ 4 ] = {
        g_app.cfg.gdrive.enabled ? 1.0f : 0.0f,
        g_app.cfg.onedrive.enabled ? 1.0f : 0.0f,
        ( g_app.cfg.webdav.enabled || g_app.wd_setup ) ? 1.0f : 0.0f,
        g_app.cfg.rclone.enabled ? 1.0f : 0.0f,
    };
    for ( int i = 0; i < 4; ++i )
    {
        if ( fabsf ( en_t[ i ] - g_app.anim.card_en_target[ i ] ) > 0.001f )
        {
            g_app.anim.card_en_target[ i ] = en_t[ i ];
            if ( !anim_system_enabled () )
            {
                g_app.anim.card_en[ i ]     = en_t[ i ];
                g_app.anim.card_en_vel[ i ] = 0.0f;
            }
            else
            {
                anim_kick ();
            }
        }
    }
    float adv_t[ 2 ] = {
        g_app.gd_show_advanced ? 1.0f : 0.0f,
        g_app.od_show_advanced ? 1.0f : 0.0f,
    };
    for ( int i = 0; i < 2; ++i )
    {
        if ( fabsf ( adv_t[ i ] - g_app.anim.card_adv_target[ i ] ) > 0.001f )
        {
            g_app.anim.card_adv_target[ i ] = adv_t[ i ];
            if ( !anim_system_enabled () )
            {
                g_app.anim.card_adv[ i ]     = adv_t[ i ];
                g_app.anim.card_adv_vel[ i ] = 0.0f;
            }
            else
            {
                anim_kick ();
            }
        }
    }
    float seg_t = ( g_app.cfg.sync_mode == SV_SYNC_BIDIRECTIONAL )
                    ? 2.0f
                    : ( ( g_app.cfg.sync_mode == SV_SYNC_DOWNLOAD_ONLY ) ? 1.0f : 0.0f );
    if ( fabsf ( seg_t - g_app.anim.seg_target ) > 0.001f )
    {
        g_app.anim.seg_target = seg_t;
        if ( !anim_system_enabled () )
        {
            g_app.anim.seg_pos = seg_t;
            g_app.anim.seg_vel = 0.0f;
        }
        else
        {
            anim_kick ();
        }
    }
    float abk_t = g_app.cfg.auto_backup_enabled ? 1.0f : 0.0f;
    if ( fabsf ( abk_t - g_app.anim.auto_bk_en_target ) > 0.001f )
    {
        g_app.anim.auto_bk_en_target = abk_t;
        if ( !anim_system_enabled () )
        {
            g_app.anim.auto_bk_en     = abk_t;
            g_app.anim.auto_bk_en_vel = 0.0f;
        }
        else
        {
            anim_kick ();
        }
    }
    float amode_t = ( g_app.cfg.auto_backup_mode == SV_AUTO_BACKUP_SCHEDULED ) ? 1.0f : 0.0f;
    if ( fabsf ( amode_t - g_app.anim.auto_mode_target ) > 0.001f )
    {
        g_app.anim.auto_mode_target = amode_t;
        if ( !anim_system_enabled () )
        {
            g_app.anim.auto_mode_pos = amode_t;
            g_app.anim.auto_mode_vel = 0.0f;
        }
        else
        {
            anim_kick ();
        }
    }
    float sch_t =
        ( g_app.cfg.auto_backup_enabled && g_app.cfg.auto_backup_mode == SV_AUTO_BACKUP_SCHEDULED ) ? 1.0f : 0.0f;
    if ( fabsf ( sch_t - g_app.anim.sched_en_target ) > 0.001f )
    {
        g_app.anim.sched_en_target = sch_t;
        if ( !anim_system_enabled () )
        {
            g_app.anim.sched_en     = sch_t;
            g_app.anim.sched_en_vel = 0.0f;
        }
        else
        {
            anim_kick ();
        }
    }
    float sseg_t = ( g_app.cfg.scheduled_type == SV_SCHED_TYPE_DAILY_AT ) ? 1.0f : 0.0f;
    if ( fabsf ( sseg_t - g_app.anim.sched_seg_target ) > 0.001f )
    {
        g_app.anim.sched_seg_target = sseg_t;
        if ( !anim_system_enabled () )
        {
            g_app.anim.sched_seg_pos = sseg_t;
            g_app.anim.sched_seg_vel = 0.0f;
        }
        else
        {
            anim_kick ();
        }
    }
}

static void anim_start_nav_transition ( int next_tab )
{
    float ny     = anim_nav_item_y ( next_tab );
    float to_top = ny + 10.0f;
    float to_bot = ny + 26.0f;
    if ( !anim_system_enabled () )
    {
        g_app.anim.nav_top          = to_top;
        g_app.anim.nav_bot          = to_bot;
        g_app.anim.nav_active       = false;
        g_app.anim.tab_enter_t      = 1.0f;
        g_app.anim.tab_enter_active = false;
        return;
    }
    g_app.anim.nav_top_from = g_app.anim.nav_top;
    g_app.anim.nav_bot_from = g_app.anim.nav_bot;
    g_app.anim.nav_top_to   = to_top;
    g_app.anim.nav_bot_to   = to_bot;
    g_app.anim.nav_t0       = anim_now_s ();
    g_app.anim.nav_active   = true;

    g_app.anim.tab_enter_t      = 0.0f;
    g_app.anim.tab_enter_t0     = g_app.anim.nav_t0;
    g_app.anim.tab_enter_active = true;
    anim_kick ();
}

static void anim_start_restore_ver_entrance ( void )
{
    if ( !anim_system_enabled () )
    {
        g_app.anim.restore_ver_enter_active = false;
        return;
    }
    g_app.anim.restore_ver_enter_t0     = anim_now_s ();
    g_app.anim.restore_ver_enter_active = true;
    anim_kick ();
}

static int anim_toggle_slot_for_action ( HitAction act )
{
    switch ( act )
    {
    case ACT_TOGGLE_REDUNDANT_CLOUD:
        return 0;
    case ACT_TOGGLE_GD:
        return 1;
    case ACT_TOGGLE_OD:
        return 2;
    case ACT_TOGGLE_WD:
        return 3;
    case ACT_TOGGLE_RC:
        return 17;
    case ACT_TOGGLE_GD_FORCE_API:
        return 4;
    case ACT_TOGGLE_OD_FORCE_API:
        return 5;
    case ACT_TOGGLE_AUTOSTART:
        return 6;
    case ACT_TOGGLE_AUTOSYNC:
        return 7;
    case ACT_TOGGLE_NOTIFY:
        return 8;
    case ACT_TOGGLE_ALL_ACCOUNTS:
        return 9;
    case ACT_TOGGLE_SCHED_ENABLED:
        return 10;
    case ACT_TOGGLE_EXPORT_CFG:
        return 11;
    case ACT_TOGGLE_EXPORT_SEC:
        return 12;
    case ACT_TOGGLE_CLOSE_TO_TRAY:
        return 13;
    case ACT_TOGGLE_HIDE_TRAY:
        return 14;
    case ACT_TOGGLE_AUTO_BACKUP:
        return 15;
    case ACT_MODAL_TOGGLE_GAME_AUTO_BACKUP:
        return 16;
    case ACT_TOGGLE_CONFIRM_DELETE_VERSION:
        return 18;
    default:
        return 17;
    }
}

static bool anim_step_spring ( float* val, float* vel, float target, float omega, float zeta, float dt )
{
    float x = *val - target;
    float a = -omega * omega * x - 2.0f * zeta * omega * ( *vel );
    *vel += a * dt;
    *val += ( *vel ) * dt;
    if ( fabsf ( *val - target ) < 0.001f && fabsf ( *vel ) < 0.008f )
    {
        *val = target;
        *vel = 0.0f;
        return false;
    }
    return true;
}

static bool anim_step_linear ( float* val, float target, float speed, float dt )
{
    float diff = target - *val;
    if ( fabsf ( diff ) <= 0.002f )
    {
        *val = target;
        return false;
    }
    float step = speed * dt;
    if ( fabsf ( diff ) <= step )
    {
        *val = target;
        return false;
    }
    *val += ( diff > 0.0f ? step : -step );
    return true;
}

static void anim_tick ( void )
{
    double now             = anim_now_s ();
    float  dt              = (float) ( now - g_app.anim.last_tick_s );
    g_app.anim.last_tick_s = now;
    if ( dt <= 0.0f || dt > 0.05f )
        dt = 1.0f / 60.0f;

    bool any = false;

    // 1. Theme crossfade (200ms) + Window focus/blur transition (150ms) + Cold-start open entrance (220ms)
    if ( anim_step_linear ( &g_app.anim.theme_dark_t, g_app.anim.theme_dark_target, 5.0f, dt ) )
        any = true;
    if ( anim_step_linear ( &g_app.anim.win_focus_t, g_app.anim.win_focus_target, 6.7f, dt ) )
        any = true;
    if ( g_app.anim.open_enter_active )
    {
        double el = now - g_app.anim.open_enter_t0;
        float  p  = (float) ( el / 0.22 );
        if ( p >= 1.0f )
        {
            g_app.anim.open_enter_t      = 1.0f;
            g_app.anim.open_enter_active = false;
        }
        else
        {
            g_app.anim.open_enter_t = anim_ease_out_cubic ( p );
            any                     = true;
        }
    }

    // 2. Nav indicator "stretch-slide" (leading 167ms, trailing delayed 83ms + 167ms)
    if ( g_app.anim.nav_active )
    {
        double el          = now - g_app.anim.nav_t0;
        bool   moving_down = ( g_app.anim.nav_top_to >= g_app.anim.nav_top_from );
        float  p_lead      = anim_ease_out_cubic ( (float) ( el / 0.167 ) );
        float  p_trail     = anim_ease_out_cubic ( (float) ( ( el - 0.083 ) / 0.167 ) );
        if ( moving_down )
        {
            g_app.anim.nav_bot = g_app.anim.nav_bot_from + ( g_app.anim.nav_bot_to - g_app.anim.nav_bot_from ) * p_lead;
            g_app.anim.nav_top =
                g_app.anim.nav_top_from + ( g_app.anim.nav_top_to - g_app.anim.nav_top_from ) * p_trail;
        }
        else
        {
            g_app.anim.nav_top = g_app.anim.nav_top_from + ( g_app.anim.nav_top_to - g_app.anim.nav_top_from ) * p_lead;
            g_app.anim.nav_bot =
                g_app.anim.nav_bot_from + ( g_app.anim.nav_bot_to - g_app.anim.nav_bot_from ) * p_trail;
        }
        if ( el >= 0.255 )
        {
            g_app.anim.nav_top    = g_app.anim.nav_top_to;
            g_app.anim.nav_bot    = g_app.anim.nav_bot_to;
            g_app.anim.nav_active = false;
        }
        else
        {
            any = true;
        }
    }

    // 3. Tab entrance lift (220ms ease_out_cubic)
    if ( g_app.anim.tab_enter_active )
    {
        double el = now - g_app.anim.tab_enter_t0;
        float  p  = (float) ( el / 0.22 );
        if ( p >= 1.0f )
        {
            g_app.anim.tab_enter_t      = 1.0f;
            g_app.anim.tab_enter_active = false;
        }
        else
        {
            g_app.anim.tab_enter_t = anim_ease_out_cubic ( p );
            any                    = true;
        }
    }

    // 4. Segmented control spring (omega=26, zeta=1.0)
    if ( anim_step_spring ( &g_app.anim.seg_pos, &g_app.anim.seg_vel, g_app.anim.seg_target, 26.0f, 1.0f, dt ) )
        any = true;

    // 5. Hero ring progress sweep (400ms ease_out_quint)
    if ( g_app.anim.hero_ring_active )
    {
        double el = now - g_app.anim.hero_ring_t0;
        float  p  = (float) ( el / 0.40 );
        if ( p >= 1.0f )
        {
            g_app.anim.hero_ring        = g_app.anim.hero_ring_to;
            g_app.anim.hero_ring_active = false;
        }
        else
        {
            g_app.anim.hero_ring = g_app.anim.hero_ring_from
                                 + ( g_app.anim.hero_ring_to - g_app.anim.hero_ring_from ) * anim_ease_out_quint ( p );
            any                  = true;
        }
    }

    // 6. Card enable/collapse & advanced accordion springs (omega=22, zeta=1.0)
    if ( anim_step_spring (
             &g_app.anim.auto_bk_en,
             &g_app.anim.auto_bk_en_vel,
             g_app.anim.auto_bk_en_target,
             22.0f,
             1.0f,
             dt
         ) )
        any = true;
    if ( anim_step_spring (
             &g_app.anim.auto_mode_pos,
             &g_app.anim.auto_mode_vel,
             g_app.anim.auto_mode_target,
             26.0f,
             1.0f,
             dt
         ) )
        any = true;
    if ( anim_step_spring (
             &g_app.anim.sched_en,
             &g_app.anim.sched_en_vel,
             g_app.anim.sched_en_target,
             22.0f,
             1.0f,
             dt
         ) )
        any = true;
    if ( anim_step_spring (
             &g_app.anim.sched_seg_pos,
             &g_app.anim.sched_seg_vel,
             g_app.anim.sched_seg_target,
             26.0f,
             1.0f,
             dt
         ) )
        any = true;
    for ( int i = 0; i < 4; ++i )
    {
        if ( anim_step_spring (
                 &g_app.anim.card_en[ i ],
                 &g_app.anim.card_en_vel[ i ],
                 g_app.anim.card_en_target[ i ],
                 22.0f,
                 1.0f,
                 dt
             ) )
            any = true;
        float spd = ( g_app.anim.card_hov_target[ i ] > g_app.anim.card_hov[ i ] ) ? 10.0f : 6.0f;
        if ( anim_step_linear ( &g_app.anim.card_hov[ i ], g_app.anim.card_hov_target[ i ], spd, dt ) )
            any = true;
    }
    for ( int i = 0; i < 2; ++i )
    {
        if ( anim_step_spring (
                 &g_app.anim.card_adv[ i ],
                 &g_app.anim.card_adv_vel[ i ],
                 g_app.anim.card_adv_target[ i ],
                 22.0f,
                 1.0f,
                 dt
             ) )
            any = true;
    }

    // 7. Toggle switch springs (omega=30, zeta=0.82 -> crisp ~2% overshoot)
    for ( size_t i = 0; i < _countof ( g_app.anim.toggle_init ); ++i )
    {
        if ( g_app.anim.toggle_init[ i ] )
        {
            if ( anim_step_spring (
                     &g_app.anim.toggle_pos[ i ],
                     &g_app.anim.toggle_vel[ i ],
                     g_app.anim.toggle_target[ i ],
                     30.0f,
                     0.82f,
                     dt
                 ) )
            {
                any = true;
            }
        }
    }

    // Time-based so late frames cannot stretch a page transition.
    if ( g_app.modal.kind == MODAL_GETTING_STARTED && g_app.modal.guide_t < 1.0f )
    {
        g_app.modal.guide_t = fminf ( 1.0f, (float) ( ( now - g_app.modal.guide_started ) / 0.240 ) );
        any = true;
    }

    // 7b. Modal dialog 160ms fade + scale transition
    if ( anim_step_linear ( &g_app.anim.modal_t, g_app.anim.modal_target, 6.25f, dt ) )
        any = true;
    if ( g_app.anim.modal_target <= 0.0f && g_app.anim.modal_t <= 0.005f && g_app.modal.kind != MODAL_NONE )
    {
        if ( g_app.modal.has_restore_ver )
        {
            free ( g_app.modal.restore_ver.paths );
            g_app.modal.restore_ver.paths = nullptr;
            g_app.modal.has_restore_ver   = false;
        }
        g_app.modal.kind = MODAL_NONE;
    }

    // 8. Focused textbox accent underline expand (167ms ease_out_cubic)
    if ( g_app.anim.focus_active )
    {
        double el = now - g_app.anim.focus_t0;
        float  p  = (float) ( el / 0.167 );
        if ( p >= 1.0f )
        {
            g_app.anim.focus_line_t = 1.0f;
            g_app.anim.focus_active = false;
        }
        else
        {
            g_app.anim.focus_line_t = anim_ease_out_cubic ( p );
            any                     = true;
        }
    }

    // 9. Toast slide-in / fade-out
    if ( anim_step_linear ( &g_app.anim.toast_t, g_app.anim.toast_target, 6.5f, dt ) )
        any = true;
    if ( g_app.anim.toast_target <= 0.0f && g_app.anim.toast_t <= 0.01f )
    {
        g_app.toast_visible = false;
    }

    // 10. Rotate the batch action icon while a batch is running.
    if ( InterlockedCompareExchange ( &g_app.batch_sync_active, 0, 0 ) > 0 )
    {
        g_app.anim.sync_spin_deg = fmodf ( g_app.anim.sync_spin_deg + 360.0f * dt, 360.0f );
        any                      = true;
    }

    // 11. Restore left active pill spring (omega=28, zeta=0.92)
    if ( g_app.anim.restore_sel_init )
    {
        if ( anim_step_spring (
                 &g_app.anim.restore_sel_y,
                 &g_app.anim.restore_sel_vel,
                 g_app.anim.restore_sel_target,
                 28.0f,
                 0.92f,
                 dt
             ) )
        {
            any = true;
        }
    }

    // 12. All version rows are interactive from the first frame.
    if ( g_app.anim.restore_ver_enter_active )
    {
        double el = now - g_app.anim.restore_ver_enter_t0;
        if ( el >= 0.14 )
        {
            g_app.anim.restore_ver_enter_active = false;
        }
        else
        {
            any = true;
        }
    }

    // 13. Library card hover lift & cursor spotlight
    float hspd = ( g_app.anim.hov_card_target > g_app.anim.hov_card_t ) ? 10.0f : 7.0f;
    if ( anim_step_linear ( &g_app.anim.hov_card_t, g_app.anim.hov_card_target, hspd, dt ) )
        any = true;
    if ( g_app.anim.hov_card_target <= 0.0f && g_app.anim.hov_card_t <= 0.002f )
    {
        g_app.anim.hov_card_idx = -1;
    }

    if ( g_app.hwnd )
        InvalidateRect ( g_app.hwnd, nullptr, FALSE );

    if ( !any && g_app.anim.timer_running )
    {
        KillTimer ( g_app.hwnd, TIMER_ANIM );
        g_app.anim.timer_running = false;
    }
}

// ======================================================================
// Deep-copy helpers for safe multi-threaded worker snapshots
// ======================================================================
static SvDetectedGame clone_detected_game ( const SvDetectedGame* src )
{
    SvDetectedGame d = *src;
    sv_strlist_init ( &d.entry.win_templates );
    sv_strlist_init ( &d.entry.reg_templates );
    sv_strlist_init ( &d.entry.exe_names );
    for ( size_t i = 0; i < src->entry.win_templates.count; ++i )
        sv_strlist_push ( &d.entry.win_templates, src->entry.win_templates.items[ i ] );
    for ( size_t i = 0; i < src->entry.reg_templates.count; ++i )
        sv_strlist_push ( &d.entry.reg_templates, src->entry.reg_templates.items[ i ] );
    for ( size_t i = 0; i < src->entry.exe_names.count; ++i )
        sv_strlist_push ( &d.entry.exe_names, src->entry.exe_names.items[ i ] );
    if ( src->path_count > 0 && src->paths )
    {
        d.paths = (SvResolvedPath*) calloc ( src->path_count, sizeof ( SvResolvedPath ) );
        if ( d.paths )
        {
            memcpy ( d.paths, src->paths, src->path_count * sizeof ( SvResolvedPath ) );
            d.path_count = src->path_count;
        }
        else
        {
            d.path_count = 0;
        }
    }
    else
    {
        d.paths      = nullptr;
        d.path_count = 0;
    }
    return d;
}

static void free_cloned_detected_game ( SvDetectedGame* d )
{
    if ( !d )
        return;
    sv_game_entry_free ( &d->entry );
    free ( d->paths );
    d->paths      = nullptr;
    d->path_count = 0;
}

static SvGameEntry* clone_game_entries ( const SvGameEntry* src, size_t count )
{
    if ( !src || count == 0 )
        return nullptr;
    SvGameEntry* arr = (SvGameEntry*) calloc ( count, sizeof ( SvGameEntry ) );
    if ( !arr )
        return nullptr;
    for ( size_t i = 0; i < count; ++i )
    {
        arr[ i ] = src[ i ];
        sv_strlist_init ( &arr[ i ].win_templates );
        sv_strlist_init ( &arr[ i ].reg_templates );
        sv_strlist_init ( &arr[ i ].exe_names );
        for ( size_t k = 0; k < src[ i ].win_templates.count; ++k )
            sv_strlist_push ( &arr[ i ].win_templates, src[ i ].win_templates.items[ k ] );
        for ( size_t k = 0; k < src[ i ].reg_templates.count; ++k )
            sv_strlist_push ( &arr[ i ].reg_templates, src[ i ].reg_templates.items[ k ] );
        for ( size_t k = 0; k < src[ i ].exe_names.count; ++k )
            sv_strlist_push ( &arr[ i ].exe_names, src[ i ].exe_names.items[ k ] );
    }
    return arr;
}

static SvBackupVersion clone_backup_version ( const SvBackupVersion* src )
{
    SvBackupVersion v = *src;
    if ( src->path_count > 0 && src->paths )
    {
        v.paths = (SvBackupPathMeta*) calloc ( src->path_count, sizeof ( SvBackupPathMeta ) );
        if ( v.paths )
            memcpy ( v.paths, src->paths, src->path_count * sizeof ( SvBackupPathMeta ) );
        else
            v.path_count = 0;
    }
    else
    {
        v.paths      = nullptr;
        v.path_count = 0;
    }
    return v;
}

static void clone_strlist ( const SvStrList* src, SvStrList* dst )
{
    sv_strlist_init ( dst );
    for ( size_t i = 0; i < src->count; ++i )
        sv_strlist_push ( dst, src->items[ i ] );
}

static void clone_launcher_info ( const SvLauncherInfo* src, SvLauncherInfo* dst )
{
    *dst = *src;
    clone_strlist ( &src->install_roots, &dst->install_roots );
    clone_strlist ( &src->installed_folders, &dst->installed_folders );
    clone_strlist ( &src->installed_paths, &dst->installed_paths );
    clone_strlist ( &src->install_subdirs, &dst->install_subdirs );
    clone_strlist ( &src->steam_app_ids, &dst->steam_app_ids );
    clone_strlist ( &src->steam_app_names, &dst->steam_app_names );
    clone_strlist ( &src->steam_app_dirs, &dst->steam_app_dirs );
    clone_strlist ( &src->epic_app_names, &dst->epic_app_names );
    clone_strlist ( &src->epic_app_dirs, &dst->epic_app_dirs );
    clone_strlist ( &src->epic_app_titles, &dst->epic_app_titles );
    clone_strlist ( &src->ea_app_dirs, &dst->ea_app_dirs );
    clone_strlist ( &src->ubisoft_app_dirs, &dst->ubisoft_app_dirs );
    clone_strlist ( &src->rockstar_app_dirs, &dst->rockstar_app_dirs );
    clone_strlist ( &src->xbox_app_dirs, &dst->xbox_app_dirs );
    clone_strlist ( &src->xbox_packages, &dst->xbox_packages );
    clone_strlist ( &src->gog_app_dirs, &dst->gog_app_dirs );
}

// ======================================================================
// Helpers, Toast, Edits, Sorting
// ======================================================================
static uint32_t hash_str_u32 ( const char* s )
{
    uint32_t h = 2166136261u;
    for ( size_t i = 0; s && s[ i ]; ++i )
    {
        h ^= (uint8_t) s[ i ];
        h *= 16777619u;
    }
    return h;
}

static void show_toast ( int level, const char* msg )
{
    g_app.toast_level = level;
    sv_strlcpy ( g_app.toast_msg, msg ? msg : "", sizeof ( g_app.toast_msg ) );
    g_app.toast_visible     = true;
    g_app.anim.toast_target = 1.0f;
    if ( !anim_system_enabled () )
        g_app.anim.toast_t = 1.0f;
    else
        anim_kick ();
    SetTimer ( g_app.hwnd, TIMER_TOAST_HIDE, 4500, nullptr );
    InvalidateRect ( g_app.hwnd, nullptr, FALSE );
}

static void reload_log_cache ( void )
{
    free ( g_app.log_cache );
    g_app.log_cache = sv_log_read_tail ( 65536 );
}

static bool platform_matches_filter ( const char* plat, int filter )
{
    if ( filter == 0 )
        return true;
    const char* p = ( plat && plat[ 0 ] ) ? plat : "PC";
    switch ( filter )
    {
    case 1:
        return sv_strcasecmp ( p, "Steam" ) == 0;
    case 2:
        return sv_strcasecmp ( p, "Epic" ) == 0;
    case 3:
        return sv_strcasecmp ( p, "EA" ) == 0;
    case 4:
        return sv_strcasecmp ( p, "Ubisoft" ) == 0;
    case 5:
        return sv_strcasecmp ( p, "Rockstar" ) == 0;
    case 6:
        return sv_strcasecmp ( p, "Xbox" ) == 0;
    case 7:
        return sv_strcasecmp ( p, "Steam" ) != 0 && sv_strcasecmp ( p, "Epic" ) != 0 && sv_strcasecmp ( p, "EA" ) != 0
            && sv_strcasecmp ( p, "Ubisoft" ) != 0 && sv_strcasecmp ( p, "Rockstar" ) != 0
            && sv_strcasecmp ( p, "Xbox" ) != 0;
    default:
        return true;
    }
}

bool ui_app_is_dark ( void )
{
    if ( g_app.cfg.theme == SV_THEME_DARK )
        return true;
    if ( g_app.cfg.theme == SV_THEME_LIGHT )
        return false;
    char val[ 16 ] = "0";
    sv_reg_read_str (
        "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        "AppsUseLightTheme",
        val,
        sizeof ( val )
    );
    return atoi ( val ) == 0;
}

bool ui_app_should_close_to_tray ( void )
{
    return g_app.cfg.close_to_tray;
}

bool ui_app_is_tray_icon_hidden ( void )
{
    return g_app.cfg.hide_tray_icon;
}

void ui_app_reload_tray_config ( void )
{
    SvConfig fresh = { 0 };
    if ( sv_config_load ( &fresh, nullptr ) )
    {
        g_app.cfg.close_to_tray  = fresh.close_to_tray;
        g_app.cfg.hide_tray_icon = fresh.hide_tray_icon;
        if ( g_app.hwnd )
            InvalidateRect ( g_app.hwnd, nullptr, FALSE );
    }
}

static void set_edit_text_utf8 ( EditId id, const char* text )
{
    int idx = (int) ( id - EDIT_SEARCH );
    if ( idx < 0 || idx >= EDIT_NUM )
        return;
    sv_strlcpy ( g_app.edit_bufs[ idx ], text ? text : "", sizeof ( g_app.edit_bufs[ idx ] ) );
}

static void get_edit_text_utf8 ( EditId id, char* out, size_t cap )
{
    int idx = (int) ( id - EDIT_SEARCH );
    if ( idx < 0 || idx >= EDIT_NUM || !out || cap == 0 )
    {
        if ( out && cap > 0 )
            out[ 0 ] = '\0';
        return;
    }
    sv_strlcpy ( out, g_app.edit_bufs[ idx ], cap );
}

static int clamp_conc_ui ( int v )
{
    return ( v < 1 ) ? 1 : ( v > 32 ? 32 : v );
}

static bool is_numeric_edit ( EditId id )
{
    return id == EDIT_MAX_BACKUPS || id == EDIT_SCHED_INTERVAL || id == EDIT_SCHED_HOUR || id == EDIT_SCHED_MIN
        || id == EDIT_LOCAL_CONC || id == EDIT_UPLOAD_CONC || id == EDIT_DOWNLOAD_CONC || id == EDIT_LOG_DAYS
        || id == EDIT_LOG_MB;
}

static void format_numeric_edit_from_cfg ( EditId id )
{
    char buf[ 16 ];
    int  v = 0;
    switch ( id )
    {
    case EDIT_MAX_BACKUPS:
        v = g_app.cfg.max_backups;
        break;
    case EDIT_SCHED_INTERVAL:
        v = g_app.cfg.scheduled_interval_min;
        break;
    case EDIT_SCHED_HOUR:
    {
        int hr = g_app.cfg.scheduled_hour;
        if ( hr < 0 )
            hr = 0;
        if ( hr > 23 )
            hr = 23;
        snprintf ( buf, sizeof ( buf ), "%02d", hr );
        set_edit_text_utf8 ( id, buf );
        return;
    }
    case EDIT_SCHED_MIN:
    {
        int mn = g_app.cfg.scheduled_minute;
        if ( mn < 0 )
            mn = 0;
        if ( mn > 59 )
            mn = 59;
        snprintf ( buf, sizeof ( buf ), "%02d", mn );
        set_edit_text_utf8 ( id, buf );
        return;
    }
    case EDIT_LOCAL_CONC:
        v = clamp_conc_ui ( g_app.cfg.local_backup_concurrency );
        break;
    case EDIT_UPLOAD_CONC:
        v = clamp_conc_ui ( g_app.cfg.cloud_upload_concurrency );
        break;
    case EDIT_DOWNLOAD_CONC:
        v = clamp_conc_ui ( g_app.cfg.cloud_download_concurrency );
        break;
    case EDIT_LOG_DAYS:
        v = g_app.cfg.log_max_days < 1 ? 7 : g_app.cfg.log_max_days;
        break;
    case EDIT_LOG_MB:
        v = g_app.cfg.log_max_total_mb < 1 ? 10 : g_app.cfg.log_max_total_mb;
        break;
    default:
        return;
    }
    snprintf ( buf, sizeof ( buf ), "%d", v );
    set_edit_text_utf8 ( id, buf );
}

// Only the last verified connection belongs in cfg. The agent and unrelated
// settings saves must never see a half-entered URL or an untested preset.
static bool webdav_changed ( void )
{
    const SvWebDavConfig *d = &g_app.wd_draft, *c = &g_app.cfg.webdav;
    return strcmp ( d->url, c->url ) || strcmp ( d->username, c->username ) || strcmp ( d->password, c->password );
}

static void reset_webdav_edits ( void )
{
    g_app.wd_draft         = g_app.cfg.webdav;
    g_app.wd_pass_revealed = false;
    g_app.wd_retry_after   = 0;
    ++g_app.wd_revision;
    set_edit_text_utf8 ( EDIT_WD_URL, g_app.wd_draft.url );
    set_edit_text_utf8 ( EDIT_WD_USER, g_app.wd_draft.username );
    set_edit_text_utf8 ( EDIT_WD_PASS, g_app.wd_draft.password );
}

static void edit_webdav ( EditId id, const char* value )
{
    SvWebDavConfig* d = &g_app.wd_draft;
    bool changed_server = id == EDIT_WD_URL && d->url[ 0 ] && strcmp ( d->url, value )
                       && !sv_webdav_same_origin ( d->url, value );
    if ( changed_server || ( id == EDIT_WD_USER && strcmp ( d->username, value ) ) )
    {
        if ( changed_server )
        {
            SecureZeroMemory ( d->username, sizeof ( d->username ) );
            set_edit_text_utf8 ( EDIT_WD_USER, "" );
        }
        SecureZeroMemory ( d->password, sizeof ( d->password ) );
        SecureZeroMemory ( g_app.edit_bufs[ EDIT_WD_PASS - EDIT_SEARCH ], sizeof ( g_app.edit_bufs[ 0 ] ) );
        g_app.wd_pass_revealed = false;
    }
    if ( id == EDIT_WD_URL )
        sv_strlcpy ( d->url, value, sizeof ( d->url ) );
    else if ( id == EDIT_WD_USER )
        sv_strlcpy ( d->username, value, sizeof ( d->username ) );
    else
        sv_strlcpy ( d->password, value, sizeof ( d->password ) );
    ++g_app.wd_revision;
    g_app.wd_retry_after = 0;
}

static void apply_edit_change ( EditId id )
{
    int idx = (int) ( id - EDIT_SEARCH );
    if ( idx < 0 || idx >= EDIT_NUM )
        return;
    const char* val = g_app.edit_bufs[ idx ];
    switch ( id )
    {
    case EDIT_SEARCH:
        sv_strlcpy ( g_app.search_query, val, sizeof ( g_app.search_query ) );
        g_app.scroll_y[ TAB_BACKUP ] = 0;
        break;
    case EDIT_RESTORE_SEARCH:
        g_app.history_target[ 0 ] = '\0';
        sv_strlcpy ( g_app.restore_search_query, val, sizeof ( g_app.restore_search_query ) );
        g_app.scroll_restore_left   = 0;
        g_app.anim.restore_sel_snap = true;
        if ( g_app.restore_search_query[ 0 ] )
        {
            bool cur_ok = false;
            if ( g_app.selected_restore_group >= 0 && g_app.selected_restore_group < (int) g_app.backup_group_count )
            {
                char gdisp[ SV_MAX_NAME ];
                backup_group_display_name ( &g_app.backups[ g_app.selected_restore_group ], gdisp, sizeof ( gdisp ) );
                cur_ok = restore_group_matches_search ( &g_app.backups[ g_app.selected_restore_group ], gdisp );
            }
            if ( !cur_ok )
            {
                int first_match = -1;
                for ( size_t k = 0; k < g_app.restore_order_count; ++k )
                {
                    size_t gi = g_app.restore_order[ k ];
                    if ( gi >= g_app.backup_group_count )
                        continue;
                    char gdisp[ SV_MAX_NAME ];
                    backup_group_display_name ( &g_app.backups[ gi ], gdisp, sizeof ( gdisp ) );
                    if ( restore_group_matches_search ( &g_app.backups[ gi ], gdisp ) )
                    {
                        first_match = (int) gi;
                        break;
                    }
                }
                g_app.selected_restore_group = first_match;
                g_app.selected_restore_version =
                    ( first_match >= 0 && g_app.backups[ first_match ].version_count > 0 ) ? 0 : -1;
                if ( g_app.selected_restore_version >= 0 )
                {
                    sv_strlcpy (
                        g_app.selected_restore_ver_id,
                        g_app.backups[ first_match ].versions[ 0 ].version_id,
                        sizeof ( g_app.selected_restore_ver_id )
                    );
                }
                else
                {
                    g_app.selected_restore_ver_id[ 0 ] = '\0';
                }
                g_app.scroll_y[ TAB_RESTORE ] = 0;
                if ( first_match >= 0 )
                    anim_start_restore_ver_entrance ();
            }
        }
        break;
    case EDIT_CUSTOM_TITLE:
        sv_strlcpy ( g_app.custom_title, val, sizeof ( g_app.custom_title ) );
        break;
    case EDIT_CUSTOM_EXE:
        sv_strlcpy ( g_app.custom_exe, val, sizeof ( g_app.custom_exe ) );
        break;
    case EDIT_CUSTOM_PATH:
        sv_strlcpy ( g_app.custom_path, val, sizeof ( g_app.custom_path ) );
        break;
    case EDIT_CUSTOM_REG:
        sv_strlcpy ( g_app.custom_reg, val, sizeof ( g_app.custom_reg ) );
        break;
    case EDIT_CUSTOM_POSTER:
        sv_strlcpy ( g_app.custom_poster, val, sizeof ( g_app.custom_poster ) );
        break;
    case EDIT_WD_URL:
    case EDIT_WD_USER:
    case EDIT_WD_PASS:
        edit_webdav ( id, val );
        break;
    case EDIT_RC_REMOTE:
        sv_strlcpy ( g_app.cfg.rclone.remote, val, sizeof ( g_app.cfg.rclone.remote ) );
        break;
    case EDIT_RC_CONFIG:
        sv_strlcpy ( g_app.cfg.rclone.config_path, val, sizeof ( g_app.cfg.rclone.config_path ) );
        break;
    case EDIT_OD_CID:
        sv_strlcpy ( g_app.cfg.onedrive.client_id, val, sizeof ( g_app.cfg.onedrive.client_id ) );
        break;
    case EDIT_OD_FOLDER:
        sv_strlcpy ( g_app.cfg.onedrive.remote_folder, val, sizeof ( g_app.cfg.onedrive.remote_folder ) );
        break;
    case EDIT_GD_CID:
        sv_strlcpy ( g_app.cfg.gdrive.client_id, val, sizeof ( g_app.cfg.gdrive.client_id ) );
        break;
    case EDIT_GD_SECRET:
        sv_strlcpy ( g_app.cfg.gdrive.client_secret, val, sizeof ( g_app.cfg.gdrive.client_secret ) );
        break;
    case EDIT_GD_FOLDER:
        sv_strlcpy ( g_app.cfg.gdrive.remote_folder, val, sizeof ( g_app.cfg.gdrive.remote_folder ) );
        break;
    case EDIT_MAX_BACKUPS:
        if ( val[ 0 ] )
        {
            int v = atoi ( val );
            if ( v < 1 )
                v = 1;
            if ( v > 999 )
                v = 999;
            if ( v != g_app.cfg.max_backups )
            {
                g_app.cfg.max_backups = v;
                sv_config_save ( &g_app.cfg, nullptr );
                notify_agent_reload_async ();
            }
        }
        break;
    case EDIT_SCHED_INTERVAL:
        if ( val[ 0 ] )
        {
            int v = atoi ( val );
            if ( v < 1 )
                v = 1;
            if ( v > 1440 )
                v = 1440;
            if ( v != g_app.cfg.scheduled_interval_min )
            {
                g_app.cfg.scheduled_interval_min = v;
                g_app.cfg.scheduled_anchor_unix  = sv_now_unix_sec ();
                sv_config_save ( &g_app.cfg, nullptr );
                notify_agent_reload_async ();
            }
        }
        break;
    case EDIT_SCHED_HOUR:
        if ( val[ 0 ] )
        {
            int v = atoi ( val );
            if ( v < 0 )
                v = 0;
            if ( v > 23 )
                v = 23;
            if ( v != g_app.cfg.scheduled_hour )
            {
                g_app.cfg.scheduled_hour        = v;
                g_app.cfg.scheduled_anchor_unix = sv_now_unix_sec ();
                sv_config_save ( &g_app.cfg, nullptr );
                notify_agent_reload_async ();
            }
        }
        break;
    case EDIT_SCHED_MIN:
        if ( val[ 0 ] )
        {
            int v = atoi ( val );
            if ( v < 0 )
                v = 0;
            if ( v > 59 )
                v = 59;
            if ( v != g_app.cfg.scheduled_minute )
            {
                g_app.cfg.scheduled_minute      = v;
                g_app.cfg.scheduled_anchor_unix = sv_now_unix_sec ();
                sv_config_save ( &g_app.cfg, nullptr );
                notify_agent_reload_async ();
            }
        }
        break;
    case EDIT_LOCAL_CONC:
    case EDIT_UPLOAD_CONC:
    case EDIT_DOWNLOAD_CONC:
        if ( val[ 0 ] )
        {
            int  v      = clamp_conc_ui ( atoi ( val ) );
            int* target = ( id == EDIT_LOCAL_CONC )
                            ? &g_app.cfg.local_backup_concurrency
                            : ( ( id == EDIT_UPLOAD_CONC ) ? &g_app.cfg.cloud_upload_concurrency
                                                           : &g_app.cfg.cloud_download_concurrency );
            if ( v != *target )
            {
                *target = v;
                sv_config_save ( &g_app.cfg, nullptr );
                notify_agent_reload_async ();
            }
        }
        break;
    case EDIT_LOG_DAYS:
        if ( val[ 0 ] )
        {
            int v = atoi ( val );
            if ( v < 1 )
                v = 1;
            if ( v > 90 )
                v = 90;
            if ( v != g_app.cfg.log_max_days )
            {
                g_app.cfg.log_max_days = v;
                sv_log_set_retention ( g_app.cfg.log_max_days, g_app.cfg.log_max_total_mb );
                sv_config_save ( &g_app.cfg, nullptr );
                notify_agent_reload_async ();
            }
        }
        break;
    case EDIT_LOG_MB:
        if ( val[ 0 ] )
        {
            int v = atoi ( val );
            if ( v < 1 )
                v = 1;
            if ( v > 100 )
                v = 100;
            if ( v != g_app.cfg.log_max_total_mb )
            {
                g_app.cfg.log_max_total_mb = v;
                sv_log_set_retention ( g_app.cfg.log_max_days, g_app.cfg.log_max_total_mb );
                sv_config_save ( &g_app.cfg, nullptr );
                notify_agent_reload_async ();
            }
        }
        break;
    default:
        break;
    }
}

static size_t edit_field_max_bytes ( EditId id )
{
    switch ( id )
    {
    case EDIT_SEARCH:
        return sizeof ( g_app.search_query ) - 1;
    case EDIT_RESTORE_SEARCH:
        return sizeof ( g_app.restore_search_query ) - 1;
    case EDIT_CUSTOM_TITLE:
    case EDIT_CUSTOM_EXE:
        return SV_MAX_NAME - 1;
    case EDIT_WD_URL:
        return sizeof ( g_app.cfg.webdav.url ) - 1;
    case EDIT_WD_USER:
        return sizeof ( g_app.cfg.webdav.username ) - 1;
    case EDIT_WD_PASS:
        return sizeof ( g_app.cfg.webdav.password ) - 1;
    case EDIT_RC_REMOTE:
        return sizeof ( g_app.cfg.rclone.remote ) - 1;
    case EDIT_RC_CONFIG:
        return sizeof ( g_app.cfg.rclone.config_path ) - 1;
    case EDIT_OD_CID:
        return sizeof ( g_app.cfg.onedrive.client_id ) - 1;
    case EDIT_OD_FOLDER:
        return sizeof ( g_app.cfg.onedrive.remote_folder ) - 1;
    case EDIT_GD_CID:
        return sizeof ( g_app.cfg.gdrive.client_id ) - 1;
    case EDIT_GD_SECRET:
        return sizeof ( g_app.cfg.gdrive.client_secret ) - 1;
    case EDIT_GD_FOLDER:
        return sizeof ( g_app.cfg.gdrive.remote_folder ) - 1;
    case EDIT_MAX_BACKUPS:
        return 3;
    case EDIT_SCHED_INTERVAL:
        return 4;
    case EDIT_SCHED_HOUR:
    case EDIT_SCHED_MIN:
    case EDIT_LOCAL_CONC:
    case EDIT_UPLOAD_CONC:
    case EDIT_DOWNLOAD_CONC:
    case EDIT_LOG_DAYS:
        return 2;
    case EDIT_LOG_MB:
        return 3;
    default:
        return SV_MAX_PATH - 1;
    }
}

static void format_masked_utf8 ( const char* src, char* out, size_t cap )
{
    size_t               w = 0;
    const unsigned char* p = (const unsigned char*) src;
    while ( *p && w + 4 < cap )
    {
        if ( ( *p & 0x80 ) == 0 )
            ++p;
        else
        {
            ++p;
            while ( ( *p & 0xC0 ) == 0x80 )
                ++p;
        }
        out[ w++ ] = (char) 0xE2;
        out[ w++ ] = (char) 0x97;
        out[ w++ ] = (char) 0x8F; // U+25CF black circle
    }
    out[ w ] = '\0';
}

static void draw_textbox (
    const UiPalette* pal,
    EditId           id,
    float            x,
    float            y,
    float            w,
    float            h,
    const char*      placeholder,
    bool             visible
)
{
    int idx = (int) ( id - EDIT_SEARCH );
    if ( idx < 0 || idx >= EDIT_NUM )
        return;
    if ( !visible )
        return;

    g_app.edit_vis[ idx ]      = true;
    g_app.edit_d2d_rect[ idx ] = (D2D1_RECT_F) { x, y, x + w, y + h };

    bool         focused = ( g_app.focused_edit == idx );
    bool         hov     = is_hovered ( x, y, w, h );
    D2D1_COLOR_F bg      = focused ? pal->card_hover : ( hov ? pal->ctrl_hover : pal->ctrl_bg );
    ui_fill_round_rect ( &g_app.ren, x, y, w, h, 4.0f, bg );
    ui_draw_round_rect ( &g_app.ren, x, y, w, h, 4.0f, pal->ctrl_border, 1.0f );
    // Win11 Fluent bottom accent bar (subtle at rest, center-expanding 2px Accent when focused)
    D2D1_COLOR_F rest_line = pal->is_dark ? (D2D1_COLOR_F) { 1, 1, 1, 0.38f } : (D2D1_COLOR_F) { 0, 0, 0, 0.36f };
    ui_draw_line ( &g_app.ren, x + 2.0f, y + h - 0.8f, x + w - 2.0f, y + h - 0.8f, rest_line, 1.0f );
    if ( focused )
    {
        float t    = g_app.anim.focus_line_t;
        float half = ( w - 4.0f ) * 0.5f * t;
        float mid  = x + w * 0.5f;
        if ( half > 1.0f )
        {
            ui_fill_round_rect ( &g_app.ren, mid - half, y + h - 2.0f, half * 2.0f, 2.0f, 1.0f, pal->accent );
        }
    }

    const char*           raw           = g_app.edit_bufs[ idx ];
    bool                  is_wd_pass    = ( id == EDIT_WD_PASS );
    bool                  is_pwd        = ( is_wd_pass && !g_app.wd_pass_revealed ) || ( id == EDIT_GD_SECRET );
    bool                  is_search     = ( id == EDIT_SEARCH || id == EDIT_RESTORE_SEARCH );
    bool                  has_clear     = is_search && raw[ 0 ] != '\0';
    bool                  is_num        = is_numeric_edit ( id );
    DWRITE_TEXT_ALIGNMENT align         = is_num ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_LEADING;
    IDWriteTextFormat*    tf            = is_num ? g_app.ren.tf_body_bold : g_app.ren.tf_body;
    float                 pad_x         = is_num ? 4.0f : 10.0f;
    float                 right_reserve = is_wd_pass ? 30.0f : ( has_clear ? 28.0f : 0.0f );

    if ( !raw[ 0 ] && !focused )
    {
        if ( placeholder && placeholder[ 0 ] )
        {
            ui_draw_text (
                &g_app.ren,
                tf,
                placeholder,
                x + pad_x,
                y,
                w - pad_x * 2.0f - right_reserve,
                h,
                pal->text_tertiary,
                align,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );
        }
    }
    else
    {
        char disp[ SV_MAX_PATH * 2 ];
        if ( is_pwd )
        {
            format_masked_utf8 ( raw, disp, sizeof ( disp ) - 4 );
        }
        else
        {
            sv_strlcpy ( disp, raw, sizeof ( disp ) - 4 );
        }
        // Keep trailing chars visible in narrow inputs when focused and long
        const char* view          = disp;
        size_t      max_chars_est = (size_t) ( ( w - right_reserve ) / 7.5f );
        size_t      dlen          = strlen ( disp );
        if ( focused && !is_num && max_chars_est > 8 && dlen > max_chars_est )
        {
            size_t tail = dlen - max_chars_est;
            while ( tail < dlen && ( (unsigned char) disp[ tail ] & 0xC0 ) == 0x80 )
                ++tail;
            view = disp + tail;
        }
        char with_caret[ SV_MAX_PATH * 2 + 2 ];
        if ( focused && g_app.caret_visible )
        {
            snprintf ( with_caret, sizeof ( with_caret ), "%s|", view );
            view = with_caret;
        }
        ui_draw_text (
            &g_app.ren,
            tf,
            view,
            x + pad_x,
            y,
            w - pad_x * 2.0f - right_reserve,
            h,
            pal->text_primary,
            align,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
    }

    add_hit ( x, y, w - right_reserve, h, ACT_FOCUS_EDIT, (int) id, nullptr );
    if ( is_wd_pass )
    {
        float ex = x + w - 28.0f, ey = y + ( h - 24.0f ) * 0.5f;
        bool  ehov = is_hovered ( ex, ey, 24.0f, 24.0f );
        if ( ehov )
            ui_fill_round_rect ( &g_app.ren, ex, ey, 24.0f, 24.0f, 4.0f, pal->nav_hover );
        ui_draw_icon (
            &g_app.ren,
            g_app.wd_pass_revealed ? 0xED1A : 0xE7B3,
            ex,
            ey,
            24.0f,
            24.0f,
            ehov ? pal->text_primary : pal->text_secondary
        );
        add_hit ( ex, ey, 24.0f, 24.0f, ACT_TOGGLE_WD_PASS_VIS, 0, nullptr );
    }
    if ( has_clear )
    {
        float cx_btn = x + w - 25.0f, cy_btn = y + ( h - 22.0f ) * 0.5f;
        bool  chov = is_hovered ( cx_btn, cy_btn, 22.0f, 22.0f );
        if ( chov )
            ui_fill_round_rect ( &g_app.ren, cx_btn, cy_btn, 22.0f, 22.0f, 4.0f, pal->nav_hover );
        ui_draw_icon (
            &g_app.ren,
            0xE711,
            cx_btn,
            cy_btn,
            22.0f,
            22.0f,
            chov ? pal->text_primary : pal->text_tertiary
        );
        add_hit ( cx_btn, cy_btn, 22.0f, 22.0f, ACT_CLEAR_SEARCH, (int) id, nullptr );
    }
}

static void refresh_local_cloud_detection ( void )
{
    g_app.local_od_available = sv_detect_local_onedrive (
        g_app.local_od_dir,
        sizeof ( g_app.local_od_dir ),
        g_app.local_od_email,
        sizeof ( g_app.local_od_email ),
        &g_app.local_od_installed
    );
    g_app.local_gd_available =
        sv_detect_local_gdrive ( g_app.local_gd_dir, sizeof ( g_app.local_gd_dir ), &g_app.local_gd_installed );
    g_app.rclone_bin_available = sv_find_rclone_exe ( nullptr, 0 );
    sv_strlist_free ( &g_app.rclone_remotes );
    sv_rclone_list_remotes ( g_app.cfg.rclone.config_path, &g_app.rclone_remotes );
}

static int cmp_display_indices ( const void* a, const void* b )
{
    size_t                ia = *(const size_t*) a;
    size_t                ib = *(const size_t*) b;
    const SvDetectedGame* ga = &g_app.detected[ ia ];
    const SvDetectedGame* gb = &g_app.detected[ ib ];
    return sv_compare_detected_games ( ga, gb, g_app.cfg.sort_mode );
}

static void rebuild_display_order ( void )
{
    free ( g_app.display_order );
    g_app.display_order       = nullptr;
    g_app.display_order_count = 0;
    if ( g_app.detected_count == 0 )
        return;

    g_app.display_order = (size_t*) malloc ( g_app.detected_count * sizeof ( size_t ) );
    if ( !g_app.display_order )
        return;
    for ( size_t i = 0; i < g_app.detected_count; ++i )
        g_app.display_order[ i ] = i;
    g_app.display_order_count = g_app.detected_count;
    if ( g_app.display_order_count > 1 )
    {
        qsort ( g_app.display_order, g_app.display_order_count, sizeof ( size_t ), cmp_display_indices );
    }
}

// ======================================================================
// Parallel Poster Cache & Fetching (4 concurrent workers)
// ======================================================================
static void free_poster_cache ( void )
{
    KillTimer ( g_app.hwnd, TIMER_POSTERS );
    free ( g_app.poster_jobs );
    g_app.poster_jobs = nullptr;
    g_app.poster_job_count = 0;
    InterlockedIncrement ( &g_app.poster_gen );
    if ( g_app.posters )
    {
        for ( size_t i = 0; i < g_app.poster_count; ++i )
        {
            ui_bitmap_free ( &g_app.posters[ i ].poster_bmp );
            ui_bitmap_free ( &g_app.posters[ i ].icon_bmp );
        }
        free ( g_app.posters );
        g_app.posters = nullptr;
    }
    g_app.poster_count = 0;
}

typedef struct PosterBatchCtx
{
    PosterFetchJob* jobs;
    size_t          count;
    volatile LONG   next_idx;
    LONG            gen;
} PosterBatchCtx;

static DWORD WINAPI poster_worker_thread ( LPVOID param )
{
    PosterBatchCtx* ctx = (PosterBatchCtx*) param;
    for ( ;; )
    {
        if ( InterlockedCompareExchange ( &g_app.poster_gen, 0, 0 ) != ctx->gen )
            break;
        LONG idx = InterlockedIncrement ( &ctx->next_idx ) - 1;
        if ( idx < 0 || (size_t) idx >= ctx->count )
            break;

        const PosterFetchJob* job                 = &ctx->jobs[ idx ];
        char                  path[ SV_MAX_PATH ] = "";
        bool                  got                 = false;
        if ( job->steam_id[ 0 ] )
        {
            got = sv_poster_download_steam ( job->steam_id, path, sizeof ( path ) );
        }
        if ( !got && job->title[ 0 ] )
        {
            got = sv_poster_download_by_title ( job->game_id, job->title, path, sizeof ( path ) );
        }
        if ( got && InterlockedCompareExchange ( &g_app.poster_gen, 0, 0 ) == ctx->gen && g_app.hwnd )
        {
            PosterReadyMsg* msg = (PosterReadyMsg*) calloc ( 1, sizeof ( PosterReadyMsg ) );
            if ( msg )
            {
                sv_strlcpy ( msg->game_id, job->game_id, sizeof ( msg->game_id ) );
                sv_strlcpy ( msg->img_path, path, sizeof ( msg->img_path ) );
                PostMessageW ( g_app.hwnd, WM_APP_POSTER_READY, (WPARAM) ctx->gen, (LPARAM) msg );
            }
        }
    }
    return 0;
}

static DWORD WINAPI poster_coordinator_thread ( LPVOID param )
{
    PosterBatchCtx* ctx = (PosterBatchCtx*) param;
    if ( !ctx )
        return 0;
    size_t nworkers = ctx->count < 4 ? ctx->count : 4;
    if ( nworkers == 0 )
        nworkers = 1;
    HANDLE hs[ 4 ] = { 0 };
    for ( size_t i = 0; i < nworkers; ++i )
    {
        hs[ i ] = CreateThread ( nullptr, 0, poster_worker_thread, ctx, 0, nullptr );
    }
    for ( size_t i = 0; i < nworkers; ++i )
    {
        if ( hs[ i ] )
        {
            WaitForSingleObject ( hs[ i ], INFINITE );
            CloseHandle ( hs[ i ] );
        }
    }
    free ( ctx->jobs );
    free ( ctx );
    return 0;
}

static bool find_any_exe_for_game ( const SvGameEntry* e, char* out_exe, size_t cap )
{
    if ( !e || !e->install_path[ 0 ] || !sv_dir_exists ( e->install_path ) )
        return false;
    for ( size_t k = 0; k < e->exe_names.count; ++k )
    {
        char cand[ SV_MAX_PATH ];
        sv_path_join ( cand, sizeof ( cand ), e->install_path, e->exe_names.items[ k ] );
        if ( sv_file_exists ( cand ) )
        {
            sv_strlcpy ( out_exe, cand, cap );
            return true;
        }
    }
    SvStrList discovered;
    sv_strlist_init ( &discovered );
    sv_discover_game_exes ( e->install_path, &discovered );
    bool found = false;
    for ( size_t k = 0; k < discovered.count && !found; ++k )
    {
        char cand[ SV_MAX_PATH ];
        sv_path_join ( cand, sizeof ( cand ), e->install_path, discovered.items[ k ] );
        if ( sv_file_exists ( cand ) )
        {
            sv_strlcpy ( out_exe, cand, cap );
            found = true;
        }
    }
    sv_strlist_free ( &discovered );
    return found;
}

static void normalize_poster_id ( const char* id, char* out, size_t cap )
{
    sv_strlcpy ( out, id ? id : "", cap );
    for ( char* p = out; *p; ++p )
    {
        if ( *p == ':' )
            *p = '_';
    }
}

// The manifest is replaced only by the UI thread. Index it once, so drawing
// or searching a history row never walks all the games in the manifest.
static int compare_library_ids ( const void* a, const void* b )
{
    return sv_strcasecmp ( ( (const LibraryId*) a )->id, ( (const LibraryId*) b )->id );
}

static void index_library_ids ( void )
{
    free ( g_app.library_ids );
    g_app.library_ids = (LibraryId*) calloc ( g_app.db.count, sizeof ( LibraryId ) );
    if ( !g_app.library_ids )
        return;
    for ( size_t i = 0; i < g_app.db.count; ++i )
    {
        LibraryId* item = &g_app.library_ids[ i ];
        item->entry = &g_app.db.entries[ i ];
        normalize_poster_id ( item->entry->id, item->id, sizeof ( item->id ) );
    }
    qsort ( g_app.library_ids, g_app.db.count, sizeof ( LibraryId ), compare_library_ids );
}

static const SvGameEntry* library_entry ( const char* normalized_id )
{
    if ( !g_app.library_ids )
        return nullptr;
    LibraryId key;
    sv_strlcpy ( key.id, normalized_id, sizeof ( key.id ) );
    const LibraryId* found = bsearch ( &key, g_app.library_ids, g_app.db.count, sizeof ( key ), compare_library_ids );
    return found ? found->entry : nullptr;
}

static PosterSlot* poster_slot ( PosterSlot* slots, size_t count, const char* id )
{
    if ( !id || !id[ 0 ] )
        return nullptr;
    char key[ SV_MAX_ID ];
    normalize_poster_id ( id, key, sizeof ( key ) );
    for ( size_t i = 0; i < count; ++i )
        if ( sv_strcasecmp ( slots[ i ].game_id, key ) == 0 )
            return &slots[ i ];
    return nullptr;
}

static PosterSlot* find_poster_slot_mut_by_id ( const char* game_id )
{
    return poster_slot ( g_app.posters, g_app.poster_count, game_id );
}

static const PosterSlot* visible_poster ( const char* game_id )
{
    PosterSlot* slot = find_poster_slot_mut_by_id ( game_id );
    if ( slot && slot->pending )
        slot->visible = true;
    return slot;
}

static void build_entry_for_backup_group ( const SvBackupGameGroup* g, SvGameEntry* out )
{
    memset ( out, 0, sizeof ( *out ) );
    sv_strlist_init ( &out->win_templates );
    sv_strlist_init ( &out->reg_templates );
    sv_strlist_init ( &out->exe_names );
    if ( !g )
        return;

    sv_strlcpy ( out->id, g->game_id, sizeof ( out->id ) );
    sv_strlcpy ( out->title, g->game_title, sizeof ( out->title ) );

    char target_norm[ SV_MAX_ID ];
    normalize_poster_id ( g->game_id, target_norm, sizeof ( target_norm ) );

    for ( size_t i = 0; i < g_app.custom_count; ++i )
    {
        char norm[ SV_MAX_ID ];
        normalize_poster_id ( g_app.custom_games[ i ].id, norm, sizeof ( norm ) );
        if ( sv_strcasecmp ( norm, target_norm ) == 0 )
        {
            sv_strlcpy ( out->poster_path, g_app.custom_games[ i ].poster_path, sizeof ( out->poster_path ) );
            sv_strlcpy ( out->install_path, g_app.custom_games[ i ].install_path, sizeof ( out->install_path ) );
            sv_strlcpy ( out->steam_id, g_app.custom_games[ i ].steam_id, sizeof ( out->steam_id ) );
            if ( g_app.custom_games[ i ].title[ 0 ] )
                sv_strlcpy ( out->title, g_app.custom_games[ i ].title, sizeof ( out->title ) );
            return;
        }
    }

    const SvGameEntry* entry = library_entry ( target_norm );
    if ( entry )
    {
        sv_strlcpy ( out->steam_id, entry->steam_id, sizeof ( out->steam_id ) );
        sv_strlcpy ( out->gog_id, entry->gog_id, sizeof ( out->gog_id ) );
        if ( entry->title[ 0 ] )
            sv_strlcpy ( out->title, entry->title, sizeof ( out->title ) );
        if ( !out->install_path[ 0 ] )
            sv_launcher_find_install (
                &g_app.launcher, entry->install_folder, out->steam_id, out->install_path, sizeof ( out->install_path )
            );
    }

    if ( !out->steam_id[ 0 ] && sv_strncasecmp ( target_norm, "steam_", 6 ) == 0 && target_norm[ 6 ] != '\0' )
    {
        bool all_digits = true;
        for ( const char* p = target_norm + 6; *p; ++p )
        {
            if ( *p < '0' || *p > '9' )
            {
                all_digits = false;
                break;
            }
        }
        if ( all_digits )
        {
            sv_strlcpy ( out->steam_id, target_norm + 6, sizeof ( out->steam_id ) );
        }
    }
}

static FILETIME poster_modified ( const char* path )
{
    WIN32_FILE_ATTRIBUTE_DATA attr = { 0 };
    wchar_t* wide = sv_utf8_to_wide ( path );
    if ( wide )
    {
        GetFileAttributesExW ( wide, GetFileExInfoStandard, &attr );
        free ( wide );
    }
    return attr.ftLastWriteTime;
}

static void populate_poster_slot ( PosterSlot* ps, const SvGameEntry* e )
{
    char path[ SV_MAX_PATH ];
    bool local = sv_poster_find_local ( e, &g_app.launcher, &g_app.cfg, path, sizeof ( path ) );
    FILETIME modified = local ? poster_modified ( path ) : (FILETIME) { 0 };
    if ( !local || !ps->has_poster || strcmp ( path, ps->img_path )
         || !( modified.dwHighDateTime || modified.dwLowDateTime ) || CompareFileTime ( &modified, &ps->modified ) )
    {
        ui_bitmap_free ( &ps->poster_bmp );
        ps->has_poster = local && ui_load_bitmap_file ( &g_app.ren, path, &ps->poster_bmp );
        sv_strlcpy ( ps->img_path, local ? path : "", sizeof ( ps->img_path ) );
        ps->modified = modified;
    }
    ui_bitmap_free ( &ps->icon_bmp );
    ps->has_icon = false;
    const char* eff_steam_id = e->steam_id;
    if ( !eff_steam_id[ 0 ] && sv_strncasecmp ( e->id, "steam_", 6 ) == 0 && e->id[ 6 ] >= '0' && e->id[ 6 ] <= '9' )
    {
        eff_steam_id = e->id + 6;
    }
    bool landscape_upgrade = ps->has_poster && !e->is_custom && ( eff_steam_id[ 0 ] || e->title[ 0 ] )
                          && ps->poster_bmp.w > ps->poster_bmp.h * 1.15f;
    if ( ( !ps->has_poster || landscape_upgrade ) && g_app.poster_jobs && ( eff_steam_id[ 0 ] || e->title[ 0 ] ) )
    {
        PosterFetchJob* job = &g_app.poster_jobs[ g_app.poster_job_count++ ];
        sv_strlcpy ( job->game_id, e->id, sizeof ( job->game_id ) );
        sv_strlcpy ( job->steam_id, eff_steam_id, sizeof ( job->steam_id ) );
        sv_strlcpy ( job->title, e->title, sizeof ( job->title ) );
    }

    if ( !ps->has_poster )
    {
        char exe_full[ SV_MAX_PATH ] = "";
        if ( find_any_exe_for_game ( e, exe_full, sizeof ( exe_full ) ) )
        {
            ps->has_icon = ui_load_exe_icon_bitmap ( &g_app.ren, exe_full, &ps->icon_bmp );
        }
    }
}

static void start_poster_fetch_batch ( PosterFetchJob* jobs, size_t job_cnt )
{
    if ( job_cnt > 0 && jobs )
    {
        PosterBatchCtx* ctx = (PosterBatchCtx*) calloc ( 1, sizeof ( PosterBatchCtx ) );
        if ( ctx )
        {
            ctx->jobs     = jobs;
            ctx->count    = job_cnt;
            ctx->next_idx = 0;
            ctx->gen      = InterlockedCompareExchange ( &g_app.poster_gen, 0, 0 );
            HANDLE ht     = CreateThread ( nullptr, 0, poster_coordinator_thread, ctx, 0, nullptr );
            if ( ht )
            {
                CloseHandle ( ht );
                return;
            }
            free ( ctx );
        }
    }
    free ( jobs );
}

// WIC uploads use the UI render target. Yield between short batches so that
// input and paint messages get priority even with a large on-disk cover cache.
static void load_pending_posters ( void )
{
    double deadline = anim_now_s () + 0.004;
    bool repaint = false;
    for ( int pass = 0; pass < 2; ++pass )
    {
        for ( size_t i = 0; i < g_app.poster_count; ++i )
        {
            PosterSlot* ps = &g_app.posters[ i ];
            if ( !ps->pending || ( pass == 0 && !ps->visible ) )
                continue;
            ps->pending = false;
            int di = find_detected_idx_by_id ( ps->game_id );
            if ( di >= 0 )
                populate_poster_slot ( ps, &g_app.detected[ di ].entry );
            else
            {
                int gi = history_group_for_id ( ps->game_id );
                if ( gi >= 0 )
                {
                    SvGameEntry tmp;
                    build_entry_for_backup_group ( &g_app.backups[ gi ], &tmp );
                    populate_poster_slot ( ps, &tmp );
                    sv_game_entry_free ( &tmp );
                }
            }
            repaint |= ps->visible;
            if ( anim_now_s () >= deadline )
            {
                if ( repaint )
                    InvalidateRect ( g_app.hwnd, nullptr, FALSE );
                return;
            }
        }
    }
    KillTimer ( g_app.hwnd, TIMER_POSTERS );
    start_poster_fetch_batch ( g_app.poster_jobs, g_app.poster_job_count );
    g_app.poster_jobs = nullptr;
    g_app.poster_job_count = 0;
    if ( repaint )
        InvalidateRect ( g_app.hwnd, nullptr, FALSE );
}

static void rebuild_poster_cache ( void )
{
    size_t total = g_app.detected_count + g_app.backup_group_count;
    if ( !total )
    {
        free_poster_cache ();
        return;
    }
    PosterSlot* next = (PosterSlot*) calloc ( total, sizeof ( PosterSlot ) );
    if ( !next )
        return;
    size_t count = 0;
    for ( size_t i = 0; i < total; ++i )
    {
        const char* id = i < g_app.detected_count ? g_app.detected[ i ].entry.id
                                                   : g_app.backups[ i - g_app.detected_count ].game_id;
        if ( poster_slot ( next, count, id ) )
            continue;
        PosterSlot* ps  = &next[ count++ ];
        PosterSlot* old = find_poster_slot_mut_by_id ( id );
        if ( old )
        {
            // Transfer bitmap ownership before releasing only the obsolete entries.
            *ps = *old;
            memset ( old, 0, sizeof ( *old ) );
        }
        normalize_poster_id ( id, ps->game_id, sizeof ( ps->game_id ) );
        ps->hash_color = hash_str_u32 ( id );
        ps->pending = true;
        ps->visible = false;
    }
    free_poster_cache ();
    g_app.posters = next;
    g_app.poster_count = count;
    g_app.poster_jobs = (PosterFetchJob*) calloc ( count, sizeof ( PosterFetchJob ) );
    SetTimer ( g_app.hwnd, TIMER_POSTERS, USER_TIMER_MINIMUM, nullptr );
}

static void ensure_backup_posters ( void )
{
    for ( size_t i = 0; i < g_app.backup_group_count; ++i )
    {
        if ( !find_poster_slot_mut_by_id ( g_app.backups[ i ].game_id ) )
        {
            rebuild_poster_cache ();
            break;
        }
    }
}

static const char* backup_group_display_name ( const SvBackupGameGroup* g, char* buf, size_t cap )
{
    if ( !g || !buf || cap == 0 )
        return "";
    char target_norm[ SV_MAX_ID ];
    normalize_poster_id ( g->game_id, target_norm, sizeof ( target_norm ) );
    for ( size_t i = 0; i < g_app.detected_count; ++i )
    {
        char norm[ SV_MAX_ID ];
        normalize_poster_id ( g_app.detected[ i ].entry.id, norm, sizeof ( norm ) );
        if ( sv_strcasecmp ( norm, target_norm ) == 0 )
        {
            const char* dn = sv_game_display_name ( &g_app.detected[ i ].entry );
            if ( dn && dn[ 0 ] )
            {
                sv_strlcpy ( buf, dn, cap );
                return buf;
            }
        }
    }
    const SvGameEntry* entry = library_entry ( target_norm );
    if ( entry )
    {
        const char* dn = sv_game_display_name ( entry );
        if ( dn && dn[ 0 ] )
        {
            sv_strlcpy ( buf, dn, cap );
            return buf;
        }
    }
    sv_names_resolve_id ( g->game_id, g->game_title, buf, cap );
    if ( !buf[ 0 ] )
        sv_strlcpy ( buf, g->game_title[ 0 ] ? g->game_title : g->game_id, cap );
    return buf;
}

typedef struct NamesFetchJob
{
    char ( *ids )[ 32 ];
    size_t count;
    char ( *titles )[ SV_MAX_NAME ];
    size_t title_count;
} NamesFetchJob;

static DWORD WINAPI names_fetch_thread ( LPVOID param )
{
    NamesFetchJob* job = (NamesFetchJob*) param;
    bool           any = false;
    if ( job->count > 0 && job->ids && g_app.hwnd )
    {
        if ( sv_names_fetch_batch ( job->ids, job->count ) > 0 )
        {
            any = true;
            if ( g_app.hwnd )
                PostMessageW ( g_app.hwnd, WM_APP_NAMES_READY, 0, 0 );
        }
    }
    for ( size_t i = 0; i < job->title_count && g_app.hwnd; ++i )
    {
        if ( sv_names_fetch_title_zh ( job->titles[ i ] ) )
        {
            any = true;
            if ( g_app.hwnd )
                PostMessageW ( g_app.hwnd, WM_APP_NAMES_READY, 0, 0 );
        }
        Sleep ( 80 );
    }
    free ( job->ids );
    free ( job->titles );
    free ( job );
    InterlockedExchange ( &g_app.names_fetch_busy, 0 );
    if ( any && g_app.hwnd )
        PostMessageW ( g_app.hwnd, WM_APP_NAMES_READY, 0, 0 );
    return 0;
}

static void start_async_names_fetch ( void )
{
    if ( g_app.detected_count == 0 )
        return;
    if ( InterlockedCompareExchange ( &g_app.names_fetch_busy, 1, 0 ) != 0 )
        return;
    NamesFetchJob* job = (NamesFetchJob*) calloc ( 1, sizeof ( NamesFetchJob ) );
    if ( !job )
    {
        InterlockedExchange ( &g_app.names_fetch_busy, 0 );
        return;
    }
    size_t cap  = g_app.detected_count;
    job->ids    = (char ( * )[ 32 ]) calloc ( cap, 32 );
    job->titles = (char ( * )[ SV_MAX_NAME ]) calloc ( cap, SV_MAX_NAME );
    if ( job->ids )
    {
        job->count = sv_names_missing ( g_app.detected, g_app.detected_count, job->ids, cap );
    }
    if ( job->titles )
    {
        job->title_count = sv_names_missing_titles ( g_app.detected, g_app.detected_count, job->titles, cap );
    }
    if ( job->count == 0 && job->title_count == 0 )
    {
        free ( job->ids );
        free ( job->titles );
        free ( job );
        InterlockedExchange ( &g_app.names_fetch_busy, 0 );
        return;
    }
    HANDLE ht = CreateThread ( nullptr, 0, names_fetch_thread, job, 0, nullptr );
    if ( ht )
    {
        CloseHandle ( ht );
    }
    else
    {
        free ( job->ids );
        free ( job->titles );
        free ( job );
        InterlockedExchange ( &g_app.names_fetch_busy, 0 );
    }
}

void ui_app_on_names_ready ( void )
{
    size_t pruned        = sv_names_prune_excluded ( g_app.detected, g_app.detected_count );
    bool   removed_any   = ( pruned != g_app.detected_count );
    g_app.detected_count = pruned;
    sv_names_apply ( g_app.detected, g_app.detected_count );
    rebuild_display_order ();
    rebuild_restore_order ();
    if ( removed_any )
    {
        rebuild_poster_cache ();
    }
    if ( g_app.hwnd )
        InvalidateRect ( g_app.hwnd, nullptr, FALSE );
}

void ui_app_on_poster_ready ( WPARAM wParam, LPARAM lParam )
{
    PosterReadyMsg* msg = (PosterReadyMsg*) lParam;
    if ( !msg )
        return;
    if ( (LONG) wParam == InterlockedCompareExchange ( &g_app.poster_gen, 0, 0 ) )
    {
        PosterSlot* ps = find_poster_slot_mut_by_id ( msg->game_id );
        if ( ps && ( !ps->has_poster || ps->poster_bmp.w > ps->poster_bmp.h * 1.15f ) )
        {
            UiBitmap next_bmp = { 0 };
            if ( ui_load_bitmap_file ( &g_app.ren, msg->img_path, &next_bmp ) )
            {
                ui_bitmap_free ( &ps->poster_bmp );
                ps->poster_bmp = next_bmp;
                sv_strlcpy ( ps->img_path, msg->img_path, sizeof ( ps->img_path ) );
                ps->has_poster = true;
                ps->modified = poster_modified ( msg->img_path );
                InvalidateRect ( g_app.hwnd, nullptr, FALSE );
            }
        }
    }
    free ( msg );
}

static int compare_names_locale_asc ( const char* a, const char* b )
{
    wchar_t* wa  = sv_utf8_to_wide ( a ? a : "" );
    wchar_t* wb  = sv_utf8_to_wide ( b ? b : "" );
    int      cmp = 0;
    if ( wa && wb )
    {
        int rc =
            CompareStringEx ( L"zh-CN", NORM_IGNORECASE | SORT_DIGITSASNUMBERS, wa, -1, wb, -1, nullptr, nullptr, 0 );
        if ( rc == CSTR_LESS_THAN )
            cmp = -1;
        else if ( rc == CSTR_GREATER_THAN )
            cmp = 1;
    }
    else
    {
        cmp = sv_strcasecmp ( a ? a : "", b ? b : "" );
    }
    free ( wa );
    free ( wb );
    return cmp;
}

static int cmp_restore_indices ( const void* a, const void* b )
{
    size_t                   ia  = *(const size_t*) a;
    size_t                   ib  = *(const size_t*) b;
    const SvBackupGameGroup* ga  = &g_app.backups[ ia ];
    const SvBackupGameGroup* gb  = &g_app.backups[ ib ];
    const char*              va  = ( ga->version_count > 0 ) ? ga->versions[ 0 ].version_id : "";
    const char*              vb  = ( gb->version_count > 0 ) ? gb->versions[ 0 ].version_id : "";
    int                      cmp = 0;
    char                     na[ SV_MAX_NAME ], nb[ SV_MAX_NAME ];
    bool                     names_ready = false;

    switch ( g_app.cfg.restore_sort_mode )
    {
    case SV_RSORT_BACKUP_NEW:
        cmp = sv_compare_version_ids_asc ( vb, va );
        break;
    case SV_RSORT_BACKUP_OLD:
        cmp = sv_compare_version_ids_asc ( va, vb );
        break;
    case SV_RSORT_NAME_ASC:
        backup_group_display_name ( ga, na, sizeof ( na ) );
        backup_group_display_name ( gb, nb, sizeof ( nb ) );
        names_ready = true;
        cmp         = compare_names_locale_asc ( na, nb );
        break;
    case SV_RSORT_NAME_DESC:
        backup_group_display_name ( ga, na, sizeof ( na ) );
        backup_group_display_name ( gb, nb, sizeof ( nb ) );
        names_ready = true;
        cmp         = compare_names_locale_asc ( nb, na );
        break;
    case SV_RSORT_SIZE_DESC:
        if ( ga->total_size > gb->total_size )
            cmp = -1;
        else if ( ga->total_size < gb->total_size )
            cmp = 1;
        break;
    case SV_RSORT_SIZE_ASC:
        if ( ga->total_size < gb->total_size )
            cmp = -1;
        else if ( ga->total_size > gb->total_size )
            cmp = 1;
        break;
    case SV_RSORT_COUNT_DESC:
        if ( ga->version_count > gb->version_count )
            cmp = -1;
        else if ( ga->version_count < gb->version_count )
            cmp = 1;
        break;
    case SV_RSORT_COUNT_ASC:
        if ( ga->version_count < gb->version_count )
            cmp = -1;
        else if ( ga->version_count > gb->version_count )
            cmp = 1;
        break;
    }
    if ( cmp != 0 )
        return cmp;
    if ( !names_ready )
    {
        backup_group_display_name ( ga, na, sizeof ( na ) );
        backup_group_display_name ( gb, nb, sizeof ( nb ) );
    }
    cmp = compare_names_locale_asc ( na, nb );
    if ( cmp != 0 )
        return cmp;
    return strcmp ( ga->game_id, gb->game_id );
}

static void rebuild_restore_order ( void )
{
    free ( g_app.restore_order );
    g_app.restore_order       = nullptr;
    g_app.restore_order_count = 0;
    if ( g_app.backup_group_count == 0 )
        return;

    g_app.restore_order = (size_t*) malloc ( g_app.backup_group_count * sizeof ( size_t ) );
    if ( !g_app.restore_order )
        return;
    for ( size_t i = 0; i < g_app.backup_group_count; ++i )
        g_app.restore_order[ i ] = i;
    g_app.restore_order_count = g_app.backup_group_count;
    if ( g_app.restore_order_count > 1 )
    {
        qsort ( g_app.restore_order, g_app.restore_order_count, sizeof ( size_t ), cmp_restore_indices );
    }
    g_app.anim.restore_sel_snap = true;
}

static bool restore_group_matches_search ( const SvBackupGameGroup* g, const char* disp_name )
{
    if ( !g_app.restore_search_query[ 0 ] )
        return true;
    if ( !g )
        return false;
    const char* q = g_app.restore_search_query;
    if ( disp_name && disp_name[ 0 ] && sv_strcasestr ( disp_name, q ) )
        return true;
    if ( g->game_title[ 0 ] && sv_strcasestr ( g->game_title, q ) )
        return true;
    if ( g->game_id[ 0 ] && sv_strcasestr ( g->game_id, q ) )
        return true;

    char target_norm[ SV_MAX_ID ];
    normalize_poster_id ( g->game_id, target_norm, sizeof ( target_norm ) );
    for ( size_t i = 0; i < g_app.detected_count; ++i )
    {
        char norm[ SV_MAX_ID ];
        normalize_poster_id ( g_app.detected[ i ].entry.id, norm, sizeof ( norm ) );
        if ( sv_strcasecmp ( norm, target_norm ) == 0 )
        {
            if ( g_app.detected[ i ].entry.title[ 0 ] && sv_strcasestr ( g_app.detected[ i ].entry.title, q ) )
                return true;
            if ( g_app.detected[ i ].entry.zh_cn[ 0 ] && sv_strcasestr ( g_app.detected[ i ].entry.zh_cn, q ) )
                return true;
            break;
        }
    }
    const SvGameEntry* entry = library_entry ( target_norm );
    return entry && ( sv_strcasestr ( entry->title, q ) || sv_strcasestr ( entry->zh_cn, q ) );
}

typedef struct RestoreLeftMetrics
{
    int   cols;
    float pad_x;
    float gap_x;
    float gap_y;
    float cell_w;
    float cell_h;
    float row_stride;
    float poster_w;
    float poster_h;
} RestoreLeftMetrics;

static const float restore_three_col_min = 420.0f;

static RestoreLeftMetrics get_restore_left_metrics ( float left_w )
{
    RestoreLeftMetrics m = { 0 };
    switch ( g_app.cfg.restore_view_mode )
    {
    case SV_RVIEW_COMPACT_LIST:
        m.cols       = 1;
        m.pad_x      = 6.0f;
        m.cell_w     = left_w - 12.0f;
        m.cell_h     = 34.0f;
        m.row_stride = 36.0f;
        break;
    case SV_RVIEW_SMALL_GRID:
        m.cols       = 3;
        m.pad_x      = 10.0f;
        m.gap_x      = 8.0f;
        m.gap_y      = 10.0f;
        m.cell_w     = floorf ( ( left_w - 20.0f - 16.0f ) / 3.0f );
        m.poster_w   = m.cell_w - 4.0f;
        m.poster_h   = floorf ( m.poster_w * 1.45f );
        m.cell_h     = m.poster_h + 26.0f;
        m.row_stride = m.cell_h + m.gap_y;
        break;
    case SV_RVIEW_LARGE_GRID:
        m.cols       = left_w >= restore_three_col_min ? 3 : 2;
        m.pad_x      = 10.0f;
        m.gap_x      = 10.0f;
        m.gap_y      = 12.0f;
        m.cell_w     = floorf ( ( left_w - 2 * m.pad_x - ( m.cols - 1 ) * m.gap_x ) / m.cols );
        m.poster_w   = m.cell_w - 6.0f;
        m.poster_h   = floorf ( m.poster_w * 1.45f );
        m.cell_h     = m.poster_h + 46.0f;
        m.row_stride = m.cell_h + m.gap_y;
        break;
    case SV_RVIEW_LIST:
    default:
        m.cols       = 1;
        m.pad_x      = 6.0f;
        m.cell_w     = left_w - 12.0f;
        m.cell_h     = 72.0f;
        m.row_stride = 76.0f;
        m.poster_w   = 44.0f;
        m.poster_h   = 64.0f;
        break;
    }
    return m;
}

static int restore_sort_category ( SvRestoreSortMode mode )
{
    switch ( mode )
    {
    case SV_RSORT_BACKUP_NEW:
    case SV_RSORT_BACKUP_OLD:
        return 0;
    case SV_RSORT_NAME_ASC:
    case SV_RSORT_NAME_DESC:
        return 1;
    case SV_RSORT_SIZE_DESC:
    case SV_RSORT_SIZE_ASC:
        return 2;
    case SV_RSORT_COUNT_DESC:
    case SV_RSORT_COUNT_ASC:
        return 3;
    default:
        return 0;
    }
}

static bool restore_sort_is_asc_arrow ( SvRestoreSortMode mode )
{
    return mode == SV_RSORT_BACKUP_OLD || mode == SV_RSORT_NAME_DESC || mode == SV_RSORT_SIZE_ASC
        || mode == SV_RSORT_COUNT_ASC;
}

static const char* restore_sort_cat_label ( int cat )
{
    switch ( cat )
    {
    case 0:
        return sv_tr ( STR_HIST_SORT_RECENT );
    case 1:
        return sv_tr ( STR_HIST_SORT_ALPHA );
    case 2:
        return sv_tr ( STR_HIST_SORT_SIZE );
    case 3:
        return sv_tr ( STR_HIST_SORT_COUNT );
    default:
        return sv_tr ( STR_HIST_SORT_RECENT );
    }
}

static void draw_restore_view_icon ( int mode, float x, float y, float w, float h, D2D1_COLOR_F col )
{
    float cx = x + w * 0.5f;
    float cy = y + h * 0.5f;
    switch ( mode )
    {
    case SV_RVIEW_COMPACT_LIST:
        ui_draw_line ( &g_app.ren, cx - 7.0f, cy - 4.5f, cx + 7.0f, cy - 4.5f, col, 1.5f );
        ui_draw_line ( &g_app.ren, cx - 7.0f, cy, cx + 7.0f, cy, col, 1.5f );
        ui_draw_line ( &g_app.ren, cx - 7.0f, cy + 4.5f, cx + 7.0f, cy + 4.5f, col, 1.5f );
        break;
    case SV_RVIEW_LIST:
        for ( int r = -1; r <= 1; ++r )
        {
            float ry = cy + (float) r * 4.5f;
            ui_fill_circle ( &g_app.ren, cx - 6.0f, ry, 1.2f, col );
            ui_draw_line ( &g_app.ren, cx - 2.5f, ry, cx + 7.0f, ry, col, 1.5f );
        }
        break;
    case SV_RVIEW_SMALL_GRID:
        for ( int r = -1; r <= 1; ++r )
        {
            for ( int c = -1; c <= 1; ++c )
            {
                ui_fill_circle ( &g_app.ren, cx + (float) c * 4.5f, cy + (float) r * 4.5f, 1.4f, col );
            }
        }
        break;
    case SV_RVIEW_LARGE_GRID:
    default:
        ui_draw_round_rect ( &g_app.ren, cx - 6.0f, cy - 6.0f, 5.0f, 5.0f, 1.0f, col, 1.3f );
        ui_draw_round_rect ( &g_app.ren, cx + 1.0f, cy - 6.0f, 5.0f, 5.0f, 1.0f, col, 1.3f );
        ui_draw_round_rect ( &g_app.ren, cx - 6.0f, cy + 1.0f, 5.0f, 5.0f, 1.0f, col, 1.3f );
        ui_draw_round_rect ( &g_app.ren, cx + 1.0f, cy + 1.0f, 5.0f, 5.0f, 1.0f, col, 1.3f );
        break;
    }
}

static void draw_restore_sort_arrow ( float cx, float cy, bool up, D2D1_COLOR_F col )
{
    ui_draw_line ( &g_app.ren, cx, cy - 5.0f, cx, cy + 5.0f, col, 1.5f );
    if ( up )
    {
        ui_draw_line ( &g_app.ren, cx - 3.5f, cy - 1.5f, cx, cy - 5.0f, col, 1.5f );
        ui_draw_line ( &g_app.ren, cx + 3.5f, cy - 1.5f, cx, cy - 5.0f, col, 1.5f );
    }
    else
    {
        ui_draw_line ( &g_app.ren, cx - 3.5f, cy + 1.5f, cx, cy + 5.0f, col, 1.5f );
        ui_draw_line ( &g_app.ren, cx + 3.5f, cy + 1.5f, cx, cy + 5.0f, col, 1.5f );
    }
}

static void scroll_restore_group_into_view ( int group_idx )
{
    if ( group_idx < 0 || group_idx >= (int) g_app.backup_group_count )
    {
        g_app.scroll_restore_left = 0.0f;
        return;
    }
    int visual_rank = -1;
    int total_shown = 0;
    for ( size_t k = 0; k < g_app.restore_order_count; ++k )
    {
        size_t gi = g_app.restore_order[ k ];
        if ( gi >= g_app.backup_group_count )
            continue;
        const SvBackupGameGroup* g = &g_app.backups[ gi ];
        char                     gdisp[ SV_MAX_NAME ];
        backup_group_display_name ( g, gdisp, sizeof ( gdisp ) );
        if ( !restore_group_matches_search ( g, gdisp ) )
            continue;
        if ( (int) gi == group_idx )
            visual_rank = total_shown;
        ++total_shown;
    }
    if ( visual_rank < 0 )
    {
        g_app.scroll_restore_left = 0.0f;
        return;
    }
    float              left_w     = g_app.restore_left_w > 0.0f ? g_app.restore_left_w : 312.0f;
    RestoreLeftMetrics m          = get_restore_left_metrics ( left_w );
    int                row_idx    = visual_rank / m.cols;
    int                total_rows = ( total_shown + m.cols - 1 ) / m.cols;
    float              list_h = g_app.restore_left_list_h > 0.0f ? g_app.restore_left_list_h : ( g_app.win_h - 200.0f );
    float              row_top = (float) row_idx * m.row_stride;
    float              row_bot = row_top + m.cell_h;
    if ( row_top < g_app.scroll_restore_left )
    {
        g_app.scroll_restore_left = row_top;
    }
    else if ( row_bot > g_app.scroll_restore_left + list_h - 12.0f )
    {
        g_app.scroll_restore_left = row_bot - list_h + 12.0f;
    }
    float content_h = (float) total_rows * m.row_stride + 12.0f;
    float max_l     = content_h - list_h;
    if ( max_l < 0.0f )
        max_l = 0.0f;
    if ( g_app.scroll_restore_left < 0.0f )
        g_app.scroll_restore_left = 0.0f;
    if ( g_app.scroll_restore_left > max_l )
        g_app.scroll_restore_left = max_l;
}

static int history_group_for_id ( const char* game_id )
{
    if ( !game_id || !game_id[ 0 ] )
        return -1;
    char key[ SV_MAX_ID ];
    normalize_poster_id ( game_id, key, sizeof ( key ) );
    for ( size_t i = 0; i < g_app.backup_group_count; ++i )
        if ( sv_strcasecmp ( g_app.backups[ i ].game_id, key ) == 0 )
            return (int) i;
    return -1;
}

static size_t count_game_backups_in_state ( const char* game_id )
{
    int i = history_group_for_id ( game_id );
    return i >= 0 ? g_app.backups[ i ].version_count : 0;
}

static int find_version_idx_by_id ( const SvBackupGameGroup* g, const char* ver_id, int fallback_idx )
{
    if ( !g || g->version_count == 0 )
        return -1;
    if ( ver_id && ver_id[ 0 ] )
    {
        for ( size_t k = 0; k < g->version_count; ++k )
        {
            if ( strcmp ( g->versions[ k ].version_id, ver_id ) == 0 )
                return (int) k;
        }
        return -1;
    }
    if ( fallback_idx >= 0 && fallback_idx < (int) g->version_count )
        return fallback_idx;
    return -1;
}

static void update_library_backup_dates ( void )
{
    for ( size_t i = 0; i < g_app.detected_count; ++i )
    {
        SvDetectedGame* dg = &g_app.detected[ i ];
        int gi = history_group_for_id ( dg->entry.id );
        const SvBackupGameGroup* group = gi >= 0 ? &g_app.backups[ gi ] : nullptr;
        const char* latest = group && group->version_count ? group->versions[ 0 ].version_id : "";
        sv_strlcpy ( dg->latest_backup_str, latest, sizeof ( dg->latest_backup_str ) );
    }
    rebuild_display_order ();
}

static void select_history_group ( int gi, const char* version_id )
{
    const SvBackupGameGroup* group = gi >= 0 && gi < (int) g_app.backup_group_count ? &g_app.backups[ gi ] : nullptr;
    int vi = find_version_idx_by_id ( group, version_id, 0 );
    if ( vi < 0 && group && group->version_count )
        vi = 0;
    g_app.selected_restore_group   = group ? gi : -1;
    g_app.selected_restore_version = vi;
    sv_strlcpy ( g_app.selected_restore_ver_id, vi >= 0 ? group->versions[ vi ].version_id : "",
                 sizeof ( g_app.selected_restore_ver_id ) );
    if ( group )
        g_app.history_target[ 0 ] = '\0';
    g_app.hit_count = 0;
}

static void apply_history ( SvBackupGameGroup* groups, size_t count )
{
    // Reconcile the selection that is current *now*, not the one that started the read.
    char gid[ SV_MAX_ID ], version[ 64 ];
    bool pending = g_app.history_target[ 0 ] != '\0';
    int selected = g_app.selected_restore_group;
    const char* current = selected >= 0 && selected < (int) g_app.backup_group_count
                            ? g_app.backups[ selected ].game_id : g_app.history_target;
    sv_strlcpy ( gid, current, sizeof ( gid ) );
    // Follow the latest backup at the top, but keep a manually selected older version.
    sv_strlcpy ( version, g_app.selected_restore_version > 0 ? g_app.selected_restore_ver_id : "", sizeof ( version ) );
    sv_backup_groups_free ( g_app.backups, g_app.backup_group_count );
    g_app.backups            = groups;
    g_app.backup_group_count = count;
    rebuild_restore_order ();

    int gi = history_group_for_id ( gid );
    if ( gi < 0 && gid[ 0 ] && find_detected_idx_by_id ( gid ) >= 0 )
        sv_strlcpy ( g_app.history_target, gid, sizeof ( g_app.history_target ) );
    if ( gi < 0 && !g_app.history_target[ 0 ] )
    {
        for ( size_t k = 0; k < g_app.restore_order_count; ++k )
        {
            int candidate = (int) g_app.restore_order[ k ];
            char name[ SV_MAX_NAME ];
            const SvBackupGameGroup* g = &groups[ candidate ];
            if ( !g_app.restore_search_query[ 0 ]
                 || restore_group_matches_search ( g, backup_group_display_name ( g, name, sizeof ( name ) ) ) )
            {
                gi = candidate;
                version[ 0 ] = '\0';
                break;
            }
        }
    }
    select_history_group ( gi, version );
    if ( gi >= 0 && g_app.tab == TAB_RESTORE && ( pending || selected != gi ) )
    {
        scroll_restore_group_into_view ( gi );
        if ( pending )
            anim_start_restore_ver_entrance ();
    }
    update_library_backup_dates ();
    ensure_backup_posters ();
}

typedef struct HistoryRead
{
    HWND               hwnd;
    unsigned           serial;
    SvConfig           cfg;
    SvBackupGameGroup* groups;
    size_t             count;
    bool               ok;
} HistoryRead;

static DWORD WINAPI history_read_thread ( LPVOID param )
{
    HistoryRead* read = (HistoryRead*) param;
    read->ok = sv_list_backups ( &read->cfg, &read->groups, &read->count );
    if ( !PostMessageW ( read->hwnd, WM_APP_HISTORY_READY, 0, (LPARAM) read ) )
    {
        sv_backup_groups_free ( read->groups, read->count );
        free ( read );
    }
    return 0;
}

// At most one directory walk at a time. A newer request invalidates the
// pending result and schedules a single follow-up for the current directory.
static void reload_backups_and_sync_state ( void )
{
    ++g_app.history_serial;
    if ( g_app.history_loading )
        return;
    HistoryRead* read = (HistoryRead*) calloc ( 1, sizeof ( HistoryRead ) );
    if ( !read )
        return;
    read->hwnd = g_app.hwnd;
    read->serial = g_app.history_serial;
    sv_strlcpy ( read->cfg.backup_dir, g_app.cfg.backup_dir, sizeof ( read->cfg.backup_dir ) );
    HANDLE thread = CreateThread ( nullptr, 0, history_read_thread, read, 0, nullptr );
    if ( !thread )
    {
        free ( read );
        return;
    }
    g_app.history_loading = true;
    CloseHandle ( thread );
}

void ui_app_on_history_ready ( LPARAM data )
{
    HistoryRead* read = (HistoryRead*) data;
    if ( !read )
        return;
    g_app.history_loading = false;
    if ( read->serial != g_app.history_serial || strcmp ( read->cfg.backup_dir, g_app.cfg.backup_dir ) )
    {
        sv_backup_groups_free ( read->groups, read->count );
        reload_backups_and_sync_state ();
    }
    else if ( read->ok )
        apply_history ( read->groups, read->count );
    else
        sv_backup_groups_free ( read->groups, read->count );
    free ( read );
    InvalidateRect ( g_app.hwnd, nullptr, FALSE );
}

static bool pick_folder_dialog ( HWND owner, const wchar_t* title, char* out_path, size_t cap )
{
    return ui_pick_folder_dialog ( owner, title, out_path, cap );
}

static bool pick_file_dialog (
    HWND           owner,
    bool           save_mode,
    const wchar_t* filter,
    const wchar_t* def_ext,
    const char*    init_name,
    char*          out_path,
    size_t         cap
)
{
    return ui_pick_file_dialog ( owner, save_mode, filter, def_ext, init_name, out_path, cap );
}

// ======================================================================
// Concurrent Async Task Workers (True Multi-Tasking, Never Freeze UI)
// ======================================================================
typedef struct WorkerJob
{
    WorkerTask      task;
    SvConfig        cfg;
    unsigned        wd_revision;
    SvSyncMode      sync_mode;
    SvCloudProvider sync_provider;
    char            str_arg[ SV_MAX_PATH ];
    char            game_id_arg[ SV_MAX_ID ];
    bool            bool_arg1;
    bool            bool_arg2;
    SvDetectedGame  single_game;
    bool            has_single_game;
    SvDetectedGame* batch_games;
    size_t          batch_count;
    SvBackupVersion restore_ver;
    bool            has_restore_ver;
    SvLauncherInfo  launcher_copy;
    bool            has_launcher_copy;
    SvGameEntry*    custom_copy;
    size_t          custom_copy_cnt;
    LONG            scan_seq;
    bool            silent;
} WorkerJob;

typedef struct WorkerResult
{
    WorkerTask         task;
    bool               ok;
    bool               silent;
    char               msg[ 256 ];
    SvDetectedGame*    new_det;
    size_t             new_det_cnt;
    SvLauncherInfo     new_launcher;
    bool               has_new_launcher;
    LONG               scan_seq;
    SvGameDb           new_db;
    bool               has_new_db;
    SvOAuthCloudConfig updated_oauth;
    SvWebDavConfig     previous_wd, paired_wd;
    unsigned           wd_revision;
    bool               wd_auth_error;
    SvCloudProvider    previous_primary;
    bool               previous_redundant;
    bool               has_oauth;
    uint64_t           updated_last_sched_unix;
    bool               reload_custom_games;
    bool               reload_backups;
    bool               skip_delete_prompt;
    bool               rescan_live;
    bool               refresh_sort;
} WorkerResult;

static DWORD WINAPI agent_poll_thread ( LPVOID param )
{
    (void) param;
    SvAgentStatus* st = (SvAgentStatus*) calloc ( 1, sizeof ( SvAgentStatus ) );
    if ( st )
    {
        sv_agent_query_status ( st );
        if ( g_app.hwnd )
        {
            PostMessageW ( g_app.hwnd, WM_APP_AGENT_STATUS, 0, (LPARAM) st );
        }
        else
        {
            free ( st );
        }
    }
    InterlockedExchange ( &g_app.agent_poll_busy, 0 );
    return 0;
}

static void poll_agent_status_async ( void )
{
    if ( InterlockedCompareExchange ( &g_app.agent_poll_busy, 1, 0 ) != 0 )
        return;
    HANDLE ht = CreateThread ( nullptr, 0, agent_poll_thread, nullptr, 0, nullptr );
    if ( ht )
    {
        CloseHandle ( ht );
    }
    else
    {
        InterlockedExchange ( &g_app.agent_poll_busy, 0 );
    }
}

static DWORD WINAPI agent_reload_thread ( LPVOID param )
{
    (void) param;
    sv_agent_send_cmd ( "RELOAD", nullptr, 0 );
    return 0;
}

static void notify_agent_reload_async ( void )
{
    HANDLE ht = CreateThread ( nullptr, 0, agent_reload_thread, nullptr, 0, nullptr );
    if ( ht )
        CloseHandle ( ht );
}

static bool sync_dir_conflicts_with_backup_dir (
    const SvOAuthCloudConfig* base,
    const char*               candidate_dir,
    const char*               backup_dir
)
{
    if ( !base || !candidate_dir || !candidate_dir[ 0 ] || !backup_dir || !backup_dir[ 0 ] )
        return false;
    SvOAuthCloudConfig probe = *base;
    probe.use_local_sync     = true;
    probe.force_api_mode     = false;
    sv_strlcpy ( probe.local_sync_dir, candidate_dir, sizeof ( probe.local_sync_dir ) );
    sv_path_normalize_win ( probe.local_sync_dir );
    if ( !probe.remote_folder[ 0 ] )
        sv_strlcpy ( probe.remote_folder, "game_saver", sizeof ( probe.remote_folder ) );
    char sync_root[ SV_MAX_PATH ], library[ SV_MAX_PATH ];
    sv_local_cloud_root ( &probe, sync_root, sizeof ( sync_root ) );
    sv_strlcpy ( library, backup_dir, sizeof ( library ) );
    sv_path_normalize_win ( library );
    return sv_strcasecmp ( sync_root, library ) == 0;
}

static void commit_backup_directory ( char* path )
{
    sv_path_normalize_win ( path );
    if ( strcmp ( path, g_app.cfg.backup_dir ) == 0 )
        return;
    bool drive = ( ( path[ 0 ] >= 'A' && path[ 0 ] <= 'Z' ) || ( path[ 0 ] >= 'a' && path[ 0 ] <= 'z' ) )
              && path[ 1 ] == ':' && path[ 2 ] == '\\';
    bool unc   = path[ 0 ] == '\\' && path[ 1 ] == '\\' && path[ 2 ];
    if ( !( drive || unc ) || !sv_ensure_dir ( path ) || !sv_dir_exists ( path ) )
    {
        set_edit_text_utf8 ( EDIT_BACKUP_DIR, g_app.cfg.backup_dir );
        show_toast ( 2, "备份位置未更改。请输入可访问的完整文件夹路径。" );
        return;
    }
    if ( ( g_app.cfg.onedrive.use_local_sync && g_app.cfg.onedrive.local_sync_dir[ 0 ]
             && sync_dir_conflicts_with_backup_dir ( &g_app.cfg.onedrive, g_app.cfg.onedrive.local_sync_dir, path ) )
         || ( g_app.cfg.gdrive.use_local_sync && g_app.cfg.gdrive.local_sync_dir[ 0 ]
              && sync_dir_conflicts_with_backup_dir ( &g_app.cfg.gdrive, g_app.cfg.gdrive.local_sync_dir, path ) ) )
    {
        set_edit_text_utf8 ( EDIT_BACKUP_DIR, g_app.cfg.backup_dir );
        show_toast (
            2,
            sv_i18n_get_lang () == SV_LANG_EN
                ? "Backup library cannot be the same folder as your desktop cloud sync directory."
                : "本地备份库不能与云盘桌面同步目录相同，请选择独立的文件夹。"
        );
        return;
    }
    char previous[ SV_MAX_PATH ];
    sv_strlcpy ( previous, g_app.cfg.backup_dir, sizeof ( previous ) );
    sv_strlcpy ( g_app.cfg.backup_dir, path, sizeof ( g_app.cfg.backup_dir ) );
    if ( !sv_config_save ( &g_app.cfg, nullptr ) )
    {
        sv_strlcpy ( g_app.cfg.backup_dir, previous, sizeof ( g_app.cfg.backup_dir ) );
        set_edit_text_utf8 ( EDIT_BACKUP_DIR, previous );
        show_toast ( 2, "无法保存设置，仍使用原备份位置。" );
        return;
    }
    set_edit_text_utf8 ( EDIT_BACKUP_DIR, path );
    g_app.selected_restore_group       = -1;
    g_app.selected_restore_version     = -1;
    g_app.selected_restore_ver_id[ 0 ] = '\0';
    g_app.history_target[ 0 ]          = '\0';
    apply_history ( nullptr, 0 );
    reload_backups_and_sync_state ();
    notify_agent_reload_async ();
    show_toast ( 1, "已更改本机备份位置" );
}

void ui_app_on_agent_status ( WPARAM wParam, LPARAM lParam )
{
    (void) wParam;
    SvAgentStatus* st = (SvAgentStatus*) lParam;
    if ( !st )
        return;
    g_app.agent_status = *st;
    free ( st );
    if ( g_app.agent_status.last_scheduled_run_unix > g_app.cfg.last_scheduled_run_unix )
    {
        g_app.cfg.last_scheduled_run_unix = g_app.agent_status.last_scheduled_run_unix;
    }
    if ( g_app.agent_status.connected && g_app.agent_status.ready )
    {
        SetTimer ( g_app.hwnd, TIMER_AGENT_POLL, 2000, nullptr );
    }
    InvalidateRect ( g_app.hwnd, nullptr, FALSE );
}

void ui_app_on_progress ( WPARAM wParam, LPARAM lParam )
{
    (void) wParam;
    (void) lParam;
    InvalidateRect ( g_app.hwnd, nullptr, FALSE );
}

static void ui_worker_progress_cb ( void* ctx, const SvProgressInfo* info )
{
    (void) ctx;
    if ( !info )
        return;
    AcquireSRWLockExclusive ( &g_app.prog_lock );
    // Keep the current provider in view while it has work. Other workers still
    // update their own snapshots, so a handoff never borrows another cloud's count.
    if ( info->provider != SV_CLOUD_NONE )
    {
        g_app.prog_cloud[ info->provider ] = *info;
        SvCloudProvider focus              = g_app.prog_live.provider;
        if ( !g_app.prog_cloud[ focus ].provider_active )
        {
            focus = info->provider;
            for ( int i = SV_CLOUD_NONE + 1; i <= SV_CLOUD_RCLONE; ++i )
            {
                if ( g_app.prog_cloud[ i ].provider_active )
                {
                    focus = (SvCloudProvider) i;
                    break;
                }
            }
        }
        g_app.prog_live = g_app.prog_cloud[ focus ];
        // Independent jobs can run at the same time. Never combine their denominators.
        if ( InterlockedCompareExchange ( &g_app.prog_task_active, 0, 0 ) == 1 )
        {
            g_app.prog_live.overall_games_done  = info->overall_games_done;
            g_app.prog_live.overall_games_total = info->overall_games_total;
            g_app.prog_live.overall_items_done  = info->overall_items_done;
            g_app.prog_live.overall_items_total = info->overall_items_total;
        }
    }
    else
        g_app.prog_live = *info;
    ReleaseSRWLockExclusive ( &g_app.prog_lock );
    if ( g_app.hwnd )
    {
        PostMessageW ( g_app.hwnd, WM_APP_PROGRESS, 0, 0 );
    }
}

typedef struct ParallelBackupCtx
{
    const SvConfig*       cfg;
    const SvDetectedGame* games;
    size_t                count;
    volatile LONG         next_idx;
    volatile LONG         ok_count;
    volatile LONG         created_count;
    volatile LONG         done_count;
} ParallelBackupCtx;

static void parallel_backup_prog_adapter ( void* raw_ctx, const SvProgressInfo* info )
{
    ParallelBackupCtx* ctx = (ParallelBackupCtx*) raw_ctx;
    if ( !ctx || !info )
        return;
    SvProgressInfo adj       = *info;
    LONG           live_done = InterlockedCompareExchange ( &ctx->done_count, 0, 0 );
    if ( live_done > adj.overall_games_done )
        adj.overall_games_done = (int) live_done;
    if ( adj.overall_games_done > (int) ctx->count )
        adj.overall_games_done = (int) ctx->count;
    adj.overall_games_total = (int) ctx->count;
    adj.overall_items_done  = adj.overall_games_done;
    adj.overall_items_total = (int) ctx->count;
    sv_strlcpy ( adj.mode_label, "本地并行备份", sizeof ( adj.mode_label ) );
    ui_worker_progress_cb ( nullptr, &adj );
}

static DWORD WINAPI parallel_backup_worker ( LPVOID param )
{
    ParallelBackupCtx* ctx = (ParallelBackupCtx*) param;
    for ( ;; )
    {
        LONG idx = InterlockedIncrement ( &ctx->next_idx ) - 1;
        if ( idx < 0 || (size_t) idx >= ctx->count )
            break;
        LONG prev_done = InterlockedCompareExchange ( &ctx->done_count, 0, 0 );
        char ver[ 32 ] = "", err[ 256 ] = "";
        bool created = false;
        if ( sv_backup_game_ex2 (
                 ctx->cfg,
                 &ctx->games[ idx ],
                 ver,
                 sizeof ( ver ),
                 parallel_backup_prog_adapter,
                 ctx,
                 (int) prev_done,
                 (int) ctx->count,
                 &created,
                 true,
                 err,
                 sizeof ( err )
             )
             == SV_OK )
        {
            InterlockedIncrement ( &ctx->ok_count );
            if ( created )
                InterlockedIncrement ( &ctx->created_count );
        }
        LONG               done  = InterlockedIncrement ( &ctx->done_count );
        const SvGameEntry* e     = &ctx->games[ idx ].entry;
        SvProgressInfo     pinfo = { 0 };
        pinfo.phase              = SV_PROG_LOCAL_BACKUP;
        sv_strlcpy ( pinfo.mode_label, "本地并行备份", sizeof ( pinfo.mode_label ) );
        sv_strlcpy ( pinfo.cur_game_title, sv_game_display_name ( e ), sizeof ( pinfo.cur_game_title ) );
        sv_strlcpy ( pinfo.cur_provider, "本地存储", sizeof ( pinfo.cur_provider ) );
        pinfo.cur_done            = (int) ctx->games[ idx ].path_count;
        pinfo.cur_total           = (int) ctx->games[ idx ].path_count;
        pinfo.overall_games_done  = (int) done;
        pinfo.overall_games_total = (int) ctx->count;
        pinfo.overall_items_done  = (int) done;
        pinfo.overall_items_total = (int) ctx->count;
        ui_worker_progress_cb ( nullptr, &pinfo );
    }
    return 0;
}

static bool recycle_backup_version ( const char* path );
static bool set_delete_confirmation ( bool enabled );

static DWORD WINAPI async_worker_thread ( LPVOID param )
{
    WorkerJob*    job = (WorkerJob*) param;
    WorkerResult* res = (WorkerResult*) calloc ( 1, sizeof ( WorkerResult ) );
    if ( !res )
    {
        if ( job->has_single_game )
            free_cloned_detected_game ( &job->single_game );
        if ( job->batch_games )
            sv_detected_games_free ( job->batch_games, job->batch_count );
        if ( job->has_restore_ver )
            free ( job->restore_ver.paths );
        if ( job->has_launcher_copy )
            sv_launcher_free ( &job->launcher_copy );
        if ( job->custom_copy )
            sv_game_entries_free ( job->custom_copy, job->custom_copy_cnt );
        if ( job->task == WTASK_PAIR_WD || job->task == WTASK_TEST_WD )
            SecureZeroMemory ( job, sizeof ( *job ) );
        WorkerTask task = job->task;
        free ( job );
        if ( task != WTASK_RECYCLE_VERSION || !PostMessageW ( g_app.hwnd, WM_APP_WORKER_DONE, task, 0 ) )
            InterlockedDecrement ( &g_app.active_workers );
        return 0;
    }

    res->task   = job->task;
    res->silent = job->silent;

    if ( job->task == WTASK_RECYCLE_VERSION )
    {
        HRESULT hr = CoInitializeEx ( nullptr, COINIT_APARTMENTTHREADED );
        if ( SUCCEEDED ( hr ) )
        {
            res->ok = sv_dir_exists ( job->str_arg ) && recycle_backup_version ( job->str_arg );
            CoUninitialize ();
        }
        res->skip_delete_prompt = job->bool_arg1;
        res->reload_backups     = true;
    }
    else if ( job->task == WTASK_SCAN_FAST || job->task == WTASK_SCAN_DEEP )
    {
        bool deep = ( job->task == WTASK_SCAN_DEEP );
        sv_launcher_init ( &res->new_launcher );
        sv_launcher_detect ( &res->new_launcher );
        res->has_new_launcher = true;
        res->scan_seq         = job->scan_seq;
        AcquireSRWLockShared ( &g_app.db_lock );
        sv_scan_games (
            &g_app.db,
            &res->new_launcher,
            &job->cfg,
            job->custom_copy,
            job->custom_copy_cnt,
            deep,
            &res->new_det,
            &res->new_det_cnt
        );
        ReleaseSRWLockShared ( &g_app.db_lock );
        // Pre-resolve local poster paths on worker thread so UI thread never stalls on disk I/O
        for ( size_t i = 0; i < res->new_det_cnt; ++i )
        {
            SvGameEntry* e = &res->new_det[ i ].entry;
            if ( !e->poster_path[ 0 ] )
            {
                char pbuf[ SV_MAX_PATH ] = "";
                if ( sv_poster_find_local ( e, &res->new_launcher, &job->cfg, pbuf, sizeof ( pbuf ) ) )
                {
                    sv_strlcpy ( e->poster_path, pbuf, sizeof ( e->poster_path ) );
                }
            }
        }
        res->ok             = true;
        res->reload_backups = true;
        int n_steam = 0, n_epic = 0, n_ea = 0, n_ubi = 0, n_rsg = 0, n_xbox = 0, n_other = 0;
        for ( size_t i = 0; i < res->new_det_cnt; ++i )
        {
            const char* pl = res->new_det[ i ].entry.platform;
            if ( sv_strcasecmp ( pl, "Steam" ) == 0 )
                ++n_steam;
            else if ( sv_strcasecmp ( pl, "Epic" ) == 0 )
                ++n_epic;
            else if ( sv_strcasecmp ( pl, "EA" ) == 0 )
                ++n_ea;
            else if ( sv_strcasecmp ( pl, "Ubisoft" ) == 0 )
                ++n_ubi;
            else if ( sv_strcasecmp ( pl, "Rockstar" ) == 0 )
                ++n_rsg;
            else if ( sv_strcasecmp ( pl, "Xbox" ) == 0 )
                ++n_xbox;
            else
                ++n_other;
        }
        SV_LOG_INFO (
            "扫描",
            "扫描完成: 检测到 %zu 款 (Steam=%d, Epic=%d, EA=%d, Ubisoft=%d, Rockstar=%d, Xbox=%d, 其他=%d)",
            res->new_det_cnt,
            n_steam,
            n_epic,
            n_ea,
            n_ubi,
            n_rsg,
            n_xbox,
            n_other
        );
        snprintf ( res->msg, sizeof ( res->msg ), "扫描完成，检测到 %zu 款游戏存档", res->new_det_cnt );
    }
    else if ( job->task == WTASK_UPDATE_DB )
    {
        size_t sources_ok  = 0;
        size_t merged_dups = 0;
        char   err[ 256 ]  = "";
        sv_gamedb_init ( &res->new_db );
        if ( sv_gamedb_update_multi_source (
                 &res->new_db,
                 job->cfg.db_path,
                 &sources_ok,
                 &merged_dups,
                 err,
                 sizeof ( err )
             ) )
        {
            res->has_new_db = true;
            res->ok         = true;
            snprintf (
                res->msg,
                sizeof ( res->msg ),
                "多源游戏库更新成功（%zu 个数据源，合并去重 %zu 条），共收录 %zu 款游戏",
                sources_ok,
                merged_dups,
                res->new_db.count
            );
        }
        else
        {
            sv_gamedb_free ( &res->new_db );
            snprintf ( res->msg, sizeof ( res->msg ), "更新游戏库失败: %s", err[ 0 ] ? err : "网络或解析失败" );
        }
    }
    else if ( job->task == WTASK_BACKUP_ONE && job->has_single_game )
    {
        char     ver[ 32 ] = "", err[ 256 ] = "";
        bool     created = false;
        SvStatus st      = sv_backup_game_ex2 (
            &job->cfg,
            &job->single_game,
            ver,
            sizeof ( ver ),
            ui_worker_progress_cb,
            nullptr,
            0,
            1,
            &created,
            false,
            err,
            sizeof ( err )
        );
        if ( st == SV_OK )
        {
            if ( !created )
            {
                res->ok = true;
                sv_strlcpy ( res->msg, "存档无变化，已跳过重复备份", sizeof ( res->msg ) );
            }
            else
            {
                int      up = 0, down = 0;
                SvStatus sync_st = SV_OK;
                if ( job->cfg.auto_sync_after_backup
                     && ( job->cfg.webdav.enabled || job->cfg.onedrive.enabled || job->cfg.gdrive.enabled ) )
                {
                    AcquireSRWLockShared ( &g_app.db_lock );
                    sync_st = sv_cloud_sync_game_with_db (
                        &job->cfg,
                        &g_app.db,
                        job->has_launcher_copy ? &job->launcher_copy : nullptr,
                        job->custom_copy,
                        job->custom_copy_cnt,
                        SV_CLOUD_NONE,
                        job->cfg.sync_mode,
                        job->single_game.entry.id,
                        ui_worker_progress_cb,
                        nullptr,
                        &up,
                        &down,
                        err,
                        sizeof ( err )
                    );
                    ReleaseSRWLockShared ( &g_app.db_lock );
                }
                char disp_ver[ 32 ];
                sv_format_version_display ( ver, disp_ver, sizeof ( disp_ver ) );
                res->ok             = ( sync_st == SV_OK );
                res->reload_backups = true;
                res->rescan_live    = ( down > 0 || job->cfg.sync_mode == SV_SYNC_BIDIRECTIONAL );
                if ( sync_st != SV_OK )
                    snprintf ( res->msg, sizeof ( res->msg ), "本地备份完成 (%s)，云同步失败：%.150s", disp_ver, err );
                else if ( up > 0 || down > 0 )
                    snprintf (
                        res->msg,
                        sizeof ( res->msg ),
                        "备份完成 (%s)，上传 %d 个，下载 %d 个",
                        disp_ver,
                        up,
                        down
                    );
                else
                    snprintf ( res->msg, sizeof ( res->msg ), "备份完成: %s", disp_ver );
            }
        }
        else
        {
            sv_strlcpy ( res->msg, err[ 0 ] ? err : "备份失败", sizeof ( res->msg ) );
        }
    }
    else if ( job->task == WTASK_BACKUP_ALL )
    {
        ParallelBackupCtx bctx = {
            .cfg           = &job->cfg,
            .games         = job->batch_games,
            .count         = job->batch_count,
            .next_idx      = 0,
            .ok_count      = 0,
            .created_count = 0,
            .done_count    = 0,
        };
        int conc = job->cfg.local_backup_concurrency;
        if ( conc < 1 )
            conc = 1;
        if ( conc > 32 )
            conc = 32;
        size_t nw = job->batch_count < (size_t) conc ? job->batch_count : (size_t) conc;
        if ( nw == 1 )
        {
            parallel_backup_worker ( &bctx );
        }
        else if ( nw > 1 )
        {
            HANDLE hs[ 32 ] = { 0 };
            for ( size_t i = 0; i < nw; ++i )
                hs[ i ] = CreateThread ( nullptr, 0, parallel_backup_worker, &bctx, 0, nullptr );
            for ( size_t i = 0; i < nw; ++i )
            {
                if ( hs[ i ] )
                {
                    WaitForSingleObject ( hs[ i ], INFINITE );
                    CloseHandle ( hs[ i ] );
                }
            }
        }
        LONG skipped_count = bctx.ok_count - bctx.created_count;
        if ( skipped_count < 0 )
            skipped_count = 0;
        SV_LOG_INFO (
            "备份",
            "批量并行备份完成: 新建 %ld 款, 无变化跳过 %ld 款 (总计 %zu 款, 并发=%zu)",
            bctx.created_count,
            skipped_count,
            job->batch_count,
            nw
        );
        int      up = 0, down = 0;
        SvStatus sync_st         = SV_OK;
        char     sync_err[ 256 ] = "";
        bool     has_cloud       = bctx.created_count > 0 && job->cfg.auto_sync_after_backup
                                && ( job->cfg.webdav.enabled || job->cfg.onedrive.enabled || job->cfg.gdrive.enabled );
        if ( has_cloud )
        {
            AcquireSRWLockShared ( &g_app.db_lock );
            sync_st = sv_cloud_sync_all_with_db (
                &job->cfg,
                &g_app.db,
                job->has_launcher_copy ? &job->launcher_copy : nullptr,
                job->custom_copy,
                job->custom_copy_cnt,
                SV_CLOUD_NONE,
                job->cfg.sync_mode,
                ui_worker_progress_cb,
                nullptr,
                &up,
                &down,
                sync_err,
                sizeof ( sync_err )
            );
            ReleaseSRWLockShared ( &g_app.db_lock );
        }
        res->ok             = bctx.ok_count > 0 && ( !has_cloud || sync_st == SV_OK );
        res->reload_backups = ( bctx.created_count > 0 || down > 0 );
        res->rescan_live    = ( down > 0 || ( has_cloud && job->cfg.sync_mode == SV_SYNC_BIDIRECTIONAL ) );
        if ( bctx.created_count == 0 )
        {
            snprintf ( res->msg, sizeof ( res->msg ), "检查完成：%ld 款游戏存档均无变化，无需重复备份", skipped_count );
        }
        else if ( has_cloud && sync_st != SV_OK )
        {
            snprintf (
                res->msg,
                sizeof ( res->msg ),
                "新建 %ld 款备份（跳过 %ld 款无变化），但云同步异常: %.110s",
                bctx.created_count,
                skipped_count,
                sync_err[ 0 ] ? sync_err : "请检查云端设置"
            );
        }
        else if ( has_cloud )
        {
            snprintf (
                res->msg,
                sizeof ( res->msg ),
                "并行备份完成：新建 %ld 款（跳过 %ld 款），云同步上传 %d",
                bctx.created_count,
                skipped_count,
                up
            );
        }
        else
        {
            snprintf (
                res->msg,
                sizeof ( res->msg ),
                "并行备份完成：新建 %ld 款（跳过 %ld 款，并发 %zu）",
                bctx.created_count,
                skipped_count,
                nw
            );
        }
    }
    else if ( job->task == WTASK_RESTORE_ONE && job->has_restore_ver )
    {
        bool     conflict   = false;
        char     err[ 256 ] = "";
        SvStatus st         = sv_restore_game (
            &job->cfg,
            &job->launcher_copy,
            &job->restore_ver,
            job->bool_arg1,
            &conflict,
            err,
            sizeof ( err )
        );
        res->ok = ( st == SV_OK );
        if ( res->ok )
        {
            char disp_ver[ 32 ];
            res->rescan_live = true;
            sv_format_version_display ( job->restore_ver.version_id, disp_ver, sizeof ( disp_ver ) );
            snprintf ( res->msg, sizeof ( res->msg ), "已成功还原版本 %s", disp_ver );
        }
        else
        {
            sv_strlcpy ( res->msg, err[ 0 ] ? err : "还原失败", sizeof ( res->msg ) );
        }
    }
    else if ( job->task == WTASK_SYNC_ONE )
    {
        int  up = 0, down = 0;
        char err[ 256 ] = "";
        AcquireSRWLockShared ( &g_app.db_lock );
        SvStatus st = sv_cloud_sync_game_with_db (
            &job->cfg,
            &g_app.db,
            job->has_launcher_copy ? &job->launcher_copy : nullptr,
            job->custom_copy,
            job->custom_copy_cnt,
            SV_CLOUD_NONE,
            job->sync_mode,
            job->str_arg,
            ui_worker_progress_cb,
            nullptr,
            &up,
            &down,
            err,
            sizeof ( err )
        );
        ReleaseSRWLockShared ( &g_app.db_lock );
        res->ok             = ( st == SV_OK );
        res->reload_backups = true;
        res->rescan_live    = ( down > 0 || job->sync_mode == SV_SYNC_BIDIRECTIONAL );
        if ( res->ok )
            snprintf ( res->msg, sizeof ( res->msg ), "云同步完成: 上传 %d, 下载 %d", up, down );
        else
            sv_strlcpy ( res->msg, err[ 0 ] ? err : "同步失败，请先启用云同步", sizeof ( res->msg ) );
    }
    else if ( job->task == WTASK_SYNC_ALL )
    {
        int  up = 0, down = 0;
        char err[ 256 ] = "";
        bool batch      = job->sync_provider == SV_CLOUD_NONE;
        if ( batch )
            InterlockedIncrement ( &g_app.batch_sync_active );
        AcquireSRWLockShared ( &g_app.db_lock );
        SvStatus st = sv_cloud_sync_all_with_db (
            &job->cfg,
            &g_app.db,
            job->has_launcher_copy ? &job->launcher_copy : nullptr,
            job->custom_copy,
            job->custom_copy_cnt,
            job->sync_provider,
            job->sync_mode,
            ui_worker_progress_cb,
            nullptr,
            &up,
            &down,
            err,
            sizeof ( err )
        );
        ReleaseSRWLockShared ( &g_app.db_lock );
        if ( batch )
            InterlockedDecrement ( &g_app.batch_sync_active );
        res->ok             = ( st == SV_OK );
        res->reload_backups = true;
        res->rescan_live    = ( down > 0 || job->sync_mode == SV_SYNC_BIDIRECTIONAL );
        const char* mname   = ( job->sync_mode == SV_SYNC_INCREMENTAL ) ? "备份 (仅上传)" : "同步 (双向)";
        if ( job->sync_mode == SV_SYNC_DOWNLOAD_ONLY )
        {
            bool        en     = sv_i18n_get_lang () == SV_LANG_EN;
            const char* source = en ? "Cloud" : "云端存储";
            if ( job->sync_provider == SV_CLOUD_WEBDAV )
            {
                source = "WebDAV";
            }
            else if ( job->sync_provider == SV_CLOUD_RCLONE )
            {
                source = "rclone";
            }
            else if ( job->sync_provider == SV_CLOUD_GDRIVE || job->sync_provider == SV_CLOUD_ONEDRIVE )
            {
                bool                      google = job->sync_provider == SV_CLOUD_GDRIVE;
                const SvOAuthCloudConfig* cloud  = google ? &job->cfg.gdrive : &job->cfg.onedrive;
                bool web = !cloud->use_local_sync && ( cloud->access_token[ 0 ] || cloud->refresh_token[ 0 ] );
                source = web ? ( google ? "Google Drive" : "OneDrive" ) : ( en ? "Local sync folder" : "本地同步目录" );
            }
            if ( res->ok )
                snprintf (
                    res->msg,
                    sizeof ( res->msg ),
                    en ? "%s · Downloaded %d new backups" : "%s · 已下载 %d 个新备份",
                    source,
                    down
                );
            else
                snprintf (
                    res->msg,
                    sizeof ( res->msg ),
                    en ? "%s · Download failed (%d saved) · %s" : "%s · 下载失败（已保存 %d 个）· %s",
                    source,
                    down,
                    err
                );
        }
        else if ( res->ok )
            snprintf ( res->msg, sizeof ( res->msg ), "%s完成: 上传 %d 个，下载 %d 个", mname, up, down );
        else
            snprintf ( res->msg, sizeof ( res->msg ), "%s提示: %s", mname, err[ 0 ] ? err : "请检查网络/凭证" );
    }
    else if ( job->task == WTASK_SCHEDULED_RUN )
    {
        SvScheduleResult sres       = { 0 };
        char             err[ 256 ] = "";
        AcquireSRWLockShared ( &g_app.db_lock );
        SvStatus st = sv_run_scheduled_task (
            &job->cfg,
            &g_app.db,
            job->has_launcher_copy ? &job->launcher_copy : nullptr,
            job->custom_copy,
            job->custom_copy_cnt,
            ui_worker_progress_cb,
            nullptr,
            &sres,
            err,
            sizeof ( err )
        );
        ReleaseSRWLockShared ( &g_app.db_lock );
        res->ok             = ( st == SV_OK );
        res->reload_backups = true;
        res->rescan_live    = ( sres.downloaded > 0 || job->cfg.scheduled_action == SV_SCHED_CLOUD_SYNC_BIDIR );
        res->updated_last_sched_unix = job->cfg.last_scheduled_run_unix;
        if ( st == SV_OK )
        {
            if ( job->cfg.scheduled_action == SV_SCHED_BACKUP_AND_UPLOAD )
            {
                snprintf (
                    res->msg,
                    sizeof ( res->msg ),
                    "定时备份上传完成: 新建 %d 款（检查 %d 款），上传 %d 个%s",
                    sres.games_created,
                    sres.games_backed_up,
                    sres.uploaded,
                    sres.cloud_skipped ? "（未启用网盘）" : ""
                );
            }
            else
            {
                const char* sname =
                    job->cfg.scheduled_action == SV_SCHED_CLOUD_SYNC_BIDIR
                        ? "双向同步"
                        : ( job->cfg.scheduled_action == SV_SCHED_CLOUD_DOWNLOAD_ONLY ? "仅下载" : "仅上传" );
                snprintf (
                    res->msg,
                    sizeof ( res->msg ),
                    "定时%s完成: 上传 %d 个，下载 %d 个",
                    sname,
                    sres.uploaded,
                    sres.downloaded
                );
            }
        }
        else
        {
            snprintf ( res->msg, sizeof ( res->msg ), "定时任务提示: %s", err[ 0 ] ? err : "请检查云端设置" );
        }
        InterlockedExchange ( &g_app.sched_worker_busy, 0 );
    }
    else if ( job->task == WTASK_EXPORT_ARCHIVE )
    {
        char     err[ 256 ] = "";
        SvStatus st         = sv_export_archive (
            &job->cfg,
            nullptr,
            0,
            job->cfg.max_backups,
            job->bool_arg1,
            job->bool_arg2,
            job->str_arg,
            err,
            sizeof ( err )
        );
        res->ok = ( st == SV_OK );
        sv_strlcpy (
            res->msg,
            res->ok ? "全部存档压缩包导出成功" : ( err[ 0 ] ? err : "导出失败" ),
            sizeof ( res->msg )
        );
    }
    else if ( job->task == WTASK_EXPORT_LIVE_ZIP && job->has_single_game )
    {
        char     err[ 256 ] = "";
        SvStatus st = sv_export_live_game_zip ( &job->cfg, &job->single_game, job->str_arg, err, sizeof ( err ) );
        res->ok     = ( st == SV_OK );
        sv_strlcpy (
            res->msg,
            res->ok ? "游戏存档压缩包导出成功" : ( err[ 0 ] ? err : "导出压缩包失败" ),
            sizeof ( res->msg )
        );
    }
    else if ( job->task == WTASK_EXPORT_GAME_ZIP )
    {
        char        err[ 256 ] = "";
        const char* gid        = job->game_id_arg;
        SvStatus    st = sv_export_archive ( &job->cfg, &gid, 1, 0, false, false, job->str_arg, err, sizeof ( err ) );
        res->ok        = ( st == SV_OK );
        sv_strlcpy (
            res->msg,
            res->ok ? "该游戏历史备份压缩包导出成功" : ( err[ 0 ] ? err : "导出失败" ),
            sizeof ( res->msg )
        );
    }
    else if ( job->task == WTASK_EXPORT_VERSION_ZIP && job->has_restore_ver )
    {
        char     err[ 256 ] = "";
        SvStatus st         = sv_export_version_zip ( &job->restore_ver, job->str_arg, err, sizeof ( err ) );
        res->ok             = ( st == SV_OK );
        sv_strlcpy (
            res->msg,
            res->ok ? "所选版本 ZIP 压缩包导出成功" : ( err[ 0 ] ? err : "导出失败" ),
            sizeof ( res->msg )
        );
    }
    else if ( job->task == WTASK_IMPORT_ARCHIVE )
    {
        int      cnt             = 0;
        char     err[ 256 ]      = "";
        SvStatus st              = sv_import_archive ( &job->cfg, job->str_arg, true, &cnt, err, sizeof ( err ) );
        res->ok                  = ( st == SV_OK );
        res->reload_custom_games = res->ok;
        res->reload_backups      = res->ok;
        if ( res->ok )
            snprintf ( res->msg, sizeof ( res->msg ), "导入完成: 新增 %d 个备份版本", cnt );
        else
            sv_strlcpy ( res->msg, err[ 0 ] ? err : "导入失败", sizeof ( res->msg ) );
    }
    else if ( job->task == WTASK_PAIR_WD )
    {
        res->wd_revision        = job->wd_revision;
        res->previous_wd        = job->cfg.webdav;
        res->previous_primary   = job->cfg.active_cloud;
        res->previous_redundant = job->cfg.redundant_cloud_backup;
        res->ok = sv_webdav_pair ( job->str_arg, &res->paired_wd, res->msg, sizeof ( res->msg ) ) == SV_OK;
    }
    else if ( job->task == WTASK_TEST_WD )
    {
        res->wd_revision        = job->wd_revision;
        res->previous_primary   = job->cfg.active_cloud;
        res->previous_redundant = job->cfg.redundant_cloud_backup;
        SvStatus status = sv_webdav_test ( &job->cfg.webdav, res->msg, sizeof ( res->msg ) );
        res->ok            = status == SV_OK;
        res->wd_auth_error = status == SV_ERR_AUTH;
    }
    else if ( job->task == WTASK_TEST_RC )
    {
        res->ok = ( sv_rclone_test ( &job->cfg.rclone, res->msg, sizeof ( res->msg ) ) == SV_OK );
    }
    else if ( job->task == WTASK_QUICK_OD )
    {
        SvOAuthCloudConfig od = job->cfg.onedrive;
        res->ok               = ( sv_onedrive_quick_connect ( &od, res->msg, sizeof ( res->msg ) ) == SV_OK );
        res->updated_oauth    = od;
        res->has_oauth        = true;
    }
    else if ( job->task == WTASK_AUTH_OD )
    {
        SvOAuthCloudConfig od = job->cfg.onedrive;
        res->ok               = ( sv_onedrive_authorize ( &od, res->msg, sizeof ( res->msg ) ) == SV_OK );
        res->updated_oauth    = od;
        res->has_oauth        = true;
    }
    else if ( job->task == WTASK_TEST_OD )
    {
        SvOAuthCloudConfig od = job->cfg.onedrive;
        res->ok               = ( sv_onedrive_test ( &od, res->msg, sizeof ( res->msg ) ) == SV_OK );
        res->updated_oauth    = od;
        res->has_oauth        = true;
    }
    else if ( job->task == WTASK_QUICK_GD )
    {
        SvOAuthCloudConfig gd = job->cfg.gdrive;
        res->ok               = ( sv_gdrive_quick_connect ( &gd, res->msg, sizeof ( res->msg ) ) == SV_OK );
        res->updated_oauth    = gd;
        res->has_oauth        = true;
    }
    else if ( job->task == WTASK_AUTH_GD )
    {
        SvOAuthCloudConfig gd        = job->cfg.gdrive;
        bool               importing = job->str_arg[ 0 ] != '\0';
        res->ok = ( !importing || sv_gdrive_import_oauth_json ( job->str_arg, &gd, res->msg, sizeof ( res->msg ) ) )
               && sv_gdrive_authorize ( &gd, res->msg, sizeof ( res->msg ) ) == SV_OK;
        if ( res->ok && importing && !gd.refresh_token[ 0 ] )
        {
            res->ok = false;
            sv_strlcpy ( res->msg, "Google 未返回刷新令牌，已保留原有连接", sizeof ( res->msg ) );
        }
        if ( res->ok )
        {
            res->updated_oauth = gd;
            res->has_oauth     = true;
        }
        SecureZeroMemory ( &gd, sizeof ( gd ) );
    }
    else if ( job->task == WTASK_TEST_GD )
    {
        SvOAuthCloudConfig gd = job->cfg.gdrive;
        res->ok               = ( sv_gdrive_test ( &gd, res->msg, sizeof ( res->msg ) ) == SV_OK );
        res->updated_oauth    = gd;
        res->has_oauth        = true;
    }
    else if ( job->task == WTASK_AGENT_START )
    {
        res->ok = sv_agent_launch_if_needed ();
        if ( res->ok )
        {
            for ( int i = 0; i < 15; ++i )
            {
                SvAgentStatus tmp = { 0 };
                if ( sv_agent_query_status ( &tmp ) && tmp.connected )
                    break;
                Sleep ( 150 );
            }
            poll_agent_status_async ();
            sv_strlcpy ( res->msg, "后台自动运行已启动", sizeof ( res->msg ) );
        }
        else
        {
            sv_strlcpy ( res->msg, "未找到 gs.exe", sizeof ( res->msg ) );
        }
        res->silent = !res->ok;
    }
    else if ( job->task == WTASK_AGENT_STOP )
    {
        res->ok = sv_agent_send_cmd ( "QUIT", nullptr, 0 );
        Sleep ( 200 );
        poll_agent_status_async ();
        res->silent = true;
    }
    else if ( job->task == WTASK_AGENT_PAUSE_RESUME )
    {
        res->ok = sv_agent_send_cmd ( job->bool_arg1 ? "RESUME" : "PAUSE", nullptr, 0 );
        poll_agent_status_async ();
        res->silent = true;
    }

    if ( job->task == WTASK_SCAN_DEEP )
        InterlockedExchange ( &g_app.deep_scan_busy, 0 );
    if ( job->task == WTASK_UPDATE_DB )
        InterlockedExchange ( &g_app.update_db_busy, 0 );

    if ( job->has_single_game )
        free_cloned_detected_game ( &job->single_game );
    if ( job->batch_games )
        sv_detected_games_free ( job->batch_games, job->batch_count );
    if ( job->has_restore_ver )
        free ( job->restore_ver.paths );
    if ( job->has_launcher_copy )
        sv_launcher_free ( &job->launcher_copy );
    if ( job->custom_copy )
        sv_game_entries_free ( job->custom_copy, job->custom_copy_cnt );
    if ( job->task == WTASK_PAIR_WD || job->task == WTASK_TEST_WD )
        SecureZeroMemory ( job, sizeof ( *job ) );
    free ( job );

    PostMessageW ( g_app.hwnd, WM_APP_WORKER_DONE, 0, (LPARAM) res );
    return 0;
}

static bool is_progress_task ( WorkerTask t )
{
    return t == WTASK_BACKUP_ONE || t == WTASK_BACKUP_ALL || t == WTASK_SYNC_ONE || t == WTASK_SYNC_ALL
        || t == WTASK_SCHEDULED_RUN;
}

static bool spawn_worker_job ( WorkerJob* job, const char* toast_msg )
{
    if ( !job )
        return false;
    if ( job->task == WTASK_SCAN_DEEP && InterlockedCompareExchange ( &g_app.deep_scan_busy, 1, 0 ) != 0 )
    {
        show_toast ( 0, "全库深度扫描正在进行中..." );
        if ( job->custom_copy )
            sv_game_entries_free ( job->custom_copy, job->custom_copy_cnt );
        free ( job );
        return false;
    }
    if ( job->task == WTASK_UPDATE_DB && InterlockedCompareExchange ( &g_app.update_db_busy, 1, 0 ) != 0 )
    {
        show_toast ( 0, "游戏库更新正在进行中..." );
        free ( job );
        return false;
    }
    if ( is_progress_task ( job->task ) )
    {
        if ( job->task == WTASK_SYNC_ONE || job->task == WTASK_SYNC_ALL || job->task == WTASK_BACKUP_ONE
             || job->task == WTASK_BACKUP_ALL )
        {
            if ( !job->has_launcher_copy )
            {
                clone_launcher_info ( &g_app.launcher, &job->launcher_copy );
                job->has_launcher_copy = true;
            }
            if ( !job->custom_copy && g_app.custom_count > 0 )
            {
                job->custom_copy     = clone_game_entries ( g_app.custom_games, g_app.custom_count );
                job->custom_copy_cnt = g_app.custom_count;
            }
        }
        InterlockedIncrement ( &g_app.prog_task_active );
        KillTimer ( g_app.hwnd, TIMER_PROG_HIDE );
        AcquireSRWLockExclusive ( &g_app.prog_lock );
        memset ( &g_app.prog_live, 0, sizeof ( g_app.prog_live ) );
        memset ( g_app.prog_cloud, 0, sizeof ( g_app.prog_cloud ) );
        g_app.prog_live.provider = job->sync_provider;
        g_app.prog_live.phase    = ( job->task == WTASK_BACKUP_ONE || job->task == WTASK_BACKUP_ALL )
                                     ? SV_PROG_LOCAL_BACKUP
                                     : SV_PROG_CLOUD_SCAN;
        const char* init_mode    = "本地存档备份";
        if ( job->task == WTASK_SCHEDULED_RUN )
        {
            init_mode = job->cfg.scheduled_action == SV_SCHED_BACKUP_AND_UPLOAD
                          ? "定时备份并上传"
                          : ( job->cfg.scheduled_action == SV_SCHED_CLOUD_UPLOAD_ONLY
                                    ? "定时仅上传备份"
                                    : ( job->cfg.scheduled_action == SV_SCHED_CLOUD_DOWNLOAD_ONLY ? "定时仅下载云端"
                                                                                                  : "定时双向同步" ) );
        }
        else if ( job->task != WTASK_BACKUP_ONE && job->task != WTASK_BACKUP_ALL )
        {
            init_mode = job->sync_mode == SV_SYNC_DOWNLOAD_ONLY   ? sv_tr ( STR_CLOUD_DOWNLOAD_NOW )
                      : ( job->sync_mode == SV_SYNC_INCREMENTAL ) ? "云端备份 (仅上传)"
                                                                  : "云端同步 (双向)";
        }
        sv_strlcpy ( g_app.prog_live.mode_label, init_mode, sizeof ( g_app.prog_live.mode_label ) );
        sv_strlcpy (
            g_app.prog_live.cur_game_title,
            sv_i18n_get_lang () == SV_LANG_EN ? "Preparing" : "正在准备任务…",
            sizeof ( g_app.prog_live.cur_game_title )
        );
        g_app.prog_live.overall_games_total = ( job->task == WTASK_BACKUP_ALL ) ? (int) job->batch_count : 1;
        g_app.prog_visible                  = true;
        ReleaseSRWLockExclusive ( &g_app.prog_lock );
    }
    InterlockedIncrement ( &g_app.active_workers );
    if ( toast_msg && toast_msg[ 0 ] )
        show_toast ( 0, toast_msg );
    if ( anim_system_enabled () )
        anim_kick ();
    HANDLE ht = CreateThread ( nullptr, 0, async_worker_thread, job, 0, nullptr );
    if ( !ht )
    {
        if ( is_progress_task ( job->task ) )
        {
            if ( InterlockedDecrement ( &g_app.prog_task_active ) <= 0 )
            {
                g_app.prog_visible = false;
            }
        }
        if ( job->task == WTASK_SCHEDULED_RUN )
            InterlockedExchange ( &g_app.sched_worker_busy, 0 );
        if ( job->task == WTASK_SCAN_DEEP )
            InterlockedExchange ( &g_app.deep_scan_busy, 0 );
        if ( job->task == WTASK_UPDATE_DB )
            InterlockedExchange ( &g_app.update_db_busy, 0 );
        InterlockedDecrement ( &g_app.active_workers );
        if ( job->has_single_game )
            free_cloned_detected_game ( &job->single_game );
        if ( job->batch_games )
            sv_detected_games_free ( job->batch_games, job->batch_count );
        if ( job->has_restore_ver )
            free ( job->restore_ver.paths );
        if ( job->has_launcher_copy )
            sv_launcher_free ( &job->launcher_copy );
        if ( job->custom_copy )
            sv_game_entries_free ( job->custom_copy, job->custom_copy_cnt );
        if ( job->task == WTASK_PAIR_WD || job->task == WTASK_TEST_WD )
            SecureZeroMemory ( job, sizeof ( *job ) );
        free ( job );
        return false;
    }
    CloseHandle ( ht );
    InvalidateRect ( g_app.hwnd, nullptr, FALSE );
    return true;
}

static void start_async_scan ( bool deep, bool silent, const char* toast_msg )
{
    WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
    if ( !job )
        return;
    job->task            = deep ? WTASK_SCAN_DEEP : WTASK_SCAN_FAST;
    job->cfg             = g_app.cfg;
    job->silent          = silent;
    job->scan_seq        = InterlockedIncrement ( &g_app.scan_seq );
    job->custom_copy     = clone_game_entries ( g_app.custom_games, g_app.custom_count );
    job->custom_copy_cnt = g_app.custom_count;
    spawn_worker_job ( job, toast_msg );
}

static void start_simple_task ( WorkerTask task, const char* busy_msg )
{
    WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
    if ( !job )
        return;
    job->task      = task;
    job->cfg       = g_app.cfg;
    job->sync_mode = g_app.cfg.sync_mode;
    spawn_worker_job ( job, busy_msg );
}

[[maybe_unused]] static const char* active_cloud_label ( const SvConfig* cfg )
{
    if ( !cfg )
        return "未启用";
    static const SvCloudProvider kAll[ 4 ] = { SV_CLOUD_WEBDAV, SV_CLOUD_ONEDRIVE, SV_CLOUD_GDRIVE, SV_CLOUD_RCLONE };
    SvCloudProvider              chosen    = SV_CLOUD_NONE;
    if ( cfg->active_cloud == SV_CLOUD_WEBDAV && cfg->webdav.enabled )
        chosen = SV_CLOUD_WEBDAV;
    else if ( cfg->active_cloud == SV_CLOUD_ONEDRIVE && cfg->onedrive.enabled )
        chosen = SV_CLOUD_ONEDRIVE;
    else if ( cfg->active_cloud == SV_CLOUD_GDRIVE && cfg->gdrive.enabled )
        chosen = SV_CLOUD_GDRIVE;
    else if ( cfg->active_cloud == SV_CLOUD_RCLONE && cfg->rclone.enabled )
        chosen = SV_CLOUD_RCLONE;
    else
    {
        for ( int i = 0; i < 4; ++i )
        {
            if ( ( kAll[ i ] == SV_CLOUD_WEBDAV && cfg->webdav.enabled )
                 || ( kAll[ i ] == SV_CLOUD_ONEDRIVE && cfg->onedrive.enabled )
                 || ( kAll[ i ] == SV_CLOUD_GDRIVE && cfg->gdrive.enabled )
                 || ( kAll[ i ] == SV_CLOUD_RCLONE && cfg->rclone.enabled ) )
            {
                chosen = kAll[ i ];
                break;
            }
        }
    }
    switch ( chosen )
    {
    case SV_CLOUD_WEBDAV:
        return "WebDAV";
    case SV_CLOUD_ONEDRIVE:
        return "OneDrive";
    case SV_CLOUD_GDRIVE:
        return "Google Drive";
    case SV_CLOUD_RCLONE:
        return "rclone";
    default:
        return "未启用";
    }
}

static void sync_active_cloud_fallback ( SvConfig* cfg )
{
    if ( !cfg )
        return;
    if ( ( cfg->active_cloud == SV_CLOUD_WEBDAV && cfg->webdav.enabled )
         || ( cfg->active_cloud == SV_CLOUD_ONEDRIVE && cfg->onedrive.enabled )
         || ( cfg->active_cloud == SV_CLOUD_GDRIVE && cfg->gdrive.enabled )
         || ( cfg->active_cloud == SV_CLOUD_RCLONE && cfg->rclone.enabled ) )
    {
        return;
    }
    if ( cfg->webdav.enabled )
        cfg->active_cloud = SV_CLOUD_WEBDAV;
    else if ( cfg->onedrive.enabled )
        cfg->active_cloud = SV_CLOUD_ONEDRIVE;
    else if ( cfg->gdrive.enabled )
        cfg->active_cloud = SV_CLOUD_GDRIVE;
    else if ( cfg->rclone.enabled )
        cfg->active_cloud = SV_CLOUD_RCLONE;
    else
        cfg->active_cloud = SV_CLOUD_NONE;
}

static void set_cloud_provider_enabled ( SvCloudProvider p, bool on )
{
    if ( on )
    {
        g_app.cfg.active_cloud = p;
        if ( p == SV_CLOUD_WEBDAV )
            g_app.cfg.webdav.enabled = true;
        else if ( p == SV_CLOUD_ONEDRIVE )
            g_app.cfg.onedrive.enabled = true;
        else if ( p == SV_CLOUD_GDRIVE )
            g_app.cfg.gdrive.enabled = true;
        else if ( p == SV_CLOUD_RCLONE )
            g_app.cfg.rclone.enabled = true;
        if ( !g_app.cfg.redundant_cloud_backup )
        {
            if ( p != SV_CLOUD_WEBDAV )
            {
                // A collapsed provider must not leave an invisible draft blocking sync.
                g_app.wd_setup = false;
                reset_webdav_edits ();
                g_app.cfg.webdav.enabled = false;
            }
            if ( p != SV_CLOUD_ONEDRIVE )
                g_app.cfg.onedrive.enabled = false;
            if ( p != SV_CLOUD_GDRIVE )
                g_app.cfg.gdrive.enabled = false;
            if ( p != SV_CLOUD_RCLONE )
                g_app.cfg.rclone.enabled = false;
        }
    }
    else
    {
        if ( p == SV_CLOUD_WEBDAV )
            g_app.cfg.webdav.enabled = false;
        else if ( p == SV_CLOUD_ONEDRIVE )
            g_app.cfg.onedrive.enabled = false;
        else if ( p == SV_CLOUD_GDRIVE )
            g_app.cfg.gdrive.enabled = false;
        else if ( p == SV_CLOUD_RCLONE )
            g_app.cfg.rclone.enabled = false;
        sync_active_cloud_fallback ( &g_app.cfg );
    }
}

void ui_app_on_worker_done ( WPARAM wParam, LPARAM lParam )
{
    WorkerResult* res = (WorkerResult*) lParam;
    InterlockedDecrement ( &g_app.active_workers );
    if ( ( res ? res->task : (WorkerTask) wParam ) == WTASK_RECYCLE_VERSION )
    {
        g_app.deleting_version = false;
        if ( !res || !res->ok )
            show_toast ( 2, sv_tr ( STR_DELETE_VERSION_FAILED ) );
        else if ( !res->skip_delete_prompt || set_delete_confirmation ( false ) )
            show_toast ( 0, sv_tr ( STR_DELETE_VERSION_OK ) );
    }
    if ( !res )
        return;

    if ( ( res->task == WTASK_SCAN_FAST || res->task == WTASK_SCAN_DEEP ) && res->has_new_launcher )
    {
        if ( res->scan_seq < g_app.applied_scan_seq )
        {
            sv_launcher_free ( &res->new_launcher );
            sv_detected_games_free ( res->new_det, res->new_det_cnt );
            res->reload_backups = false;
            res->silent = true;
        }
        else
        {
            g_app.applied_scan_seq = res->scan_seq;
            sv_launcher_free ( &g_app.launcher );
            g_app.launcher = res->new_launcher;
            sv_detected_games_free ( g_app.detected, g_app.detected_count );
            g_app.detected       = res->new_det;
            g_app.detected_count = res->new_det_cnt;
            update_library_backup_dates ();
            rebuild_restore_order ();
            rebuild_poster_cache ();
            start_async_names_fetch ();
        }
    }
    else if ( res->task == WTASK_UPDATE_DB && res->has_new_db )
    {
        AcquireSRWLockExclusive ( &g_app.db_lock );
        sv_gamedb_free ( &g_app.db );
        g_app.db = res->new_db;
        ReleaseSRWLockExclusive ( &g_app.db_lock );
        index_library_ids ();
        start_async_scan ( false, false, nullptr );
    }
    else if ( res->task == WTASK_TEST_WD )
    {
        bool en = sv_i18n_get_lang () == SV_LANG_EN;
        g_app.wd_testing = false;
        if ( res->wd_revision != g_app.wd_revision || res->previous_primary != g_app.cfg.active_cloud
             || res->previous_redundant != g_app.cfg.redundant_cloud_backup )
        {
            res->ok = false;
            sv_strlcpy ( res->msg, en ? "Settings changed. Test again to save." : "设置已变更，请重新测试。", sizeof ( res->msg ) );
        }
        else if ( res->wd_auth_error )
            g_app.wd_retry_after = GetTickCount64 () + 5000;
        else if ( res->ok && ( webdav_changed () || g_app.wd_setup ) )
        {
            if ( sv_webdav_save_pair ( &g_app.cfg, &g_app.wd_draft, nullptr ) )
            {
                g_app.wd_setup = false;
                reset_webdav_edits ();
                anim_sync_cloud_targets ();
                notify_agent_reload_async ();
                sv_strlcpy ( res->msg, en ? "WebDAV verified and saved." : "WebDAV 已验证并保存。", sizeof ( res->msg ) );
            }
            else
            {
                res->ok = false;
                sv_strlcpy ( res->msg, en ? "Could not save. Previous connection kept." : "保存失败，已保留原连接。", sizeof ( res->msg ) );
            }
        }
    }
    else if ( res->task == WTASK_PAIR_WD )
    {
        bool en              = sv_i18n_get_lang () == SV_LANG_EN;
        g_app.pairing_webdav = false;
        if ( res->ok
             && ( res->wd_revision != g_app.wd_revision
                  || memcmp ( &g_app.cfg.webdav, &res->previous_wd, sizeof ( res->previous_wd ) )
                  || res->previous_primary != g_app.cfg.active_cloud
                  || res->previous_redundant != g_app.cfg.redundant_cloud_backup ) )
        {
            res->ok = false;
            sv_strlcpy (
                res->msg,
                en ? "Cloud settings changed. Request a new link and try again."
                   : "云盘设置已变更，未覆盖。请使用新链接重试。",
                sizeof ( res->msg )
            );
        }
        if ( res->ok && !sv_webdav_save_pair ( &g_app.cfg, &res->paired_wd, nullptr ) )
        {
            res->ok = false;
            sv_strlcpy (
                res->msg,
                en ? "Could not save device credentials. Your previous settings are unchanged."
                   : "设备凭证保存失败，已保留原有设置。",
                sizeof ( res->msg )
            );
        }
        if ( res->ok )
        {
            g_app.wd_setup = false;
            reset_webdav_edits ();
            anim_sync_cloud_targets ();
            notify_agent_reload_async ();
        }
        SecureZeroMemory ( &res->previous_wd, sizeof ( res->previous_wd ) );
        SecureZeroMemory ( &res->paired_wd, sizeof ( res->paired_wd ) );
    }
    else if (
        ( res->task == WTASK_QUICK_OD || res->task == WTASK_AUTH_OD || res->task == WTASK_TEST_OD ) && res->has_oauth
    )
    {
        g_app.cfg.onedrive = res->updated_oauth;
        if ( g_app.cfg.onedrive.enabled )
            set_cloud_provider_enabled ( SV_CLOUD_ONEDRIVE, true );
        sv_config_save ( &g_app.cfg, nullptr );
        notify_agent_reload_async ();
        sync_edits_from_state ();
        refresh_local_cloud_detection ();
    }
    else if (
        ( res->task == WTASK_QUICK_GD || res->task == WTASK_AUTH_GD || res->task == WTASK_TEST_GD ) && res->has_oauth
    )
    {
        SvConfig previous = g_app.cfg;
        g_app.cfg.gdrive  = res->updated_oauth;
        if ( g_app.cfg.gdrive.enabled )
            set_cloud_provider_enabled ( SV_CLOUD_GDRIVE, true );
        if ( sv_config_save ( &g_app.cfg, nullptr ) )
        {
            notify_agent_reload_async ();
        }
        else
        {
            g_app.cfg = previous;
            res->ok   = false;
            sv_strlcpy ( res->msg, "无法保存 Google Drive 配置，已保留原有连接", sizeof ( res->msg ) );
        }
        SecureZeroMemory ( &previous, sizeof ( previous ) );
        sync_edits_from_state ();
        refresh_local_cloud_detection ();
    }

    if ( res->updated_last_sched_unix > g_app.cfg.last_scheduled_run_unix )
    {
        g_app.cfg.last_scheduled_run_unix = res->updated_last_sched_unix;
        sv_config_save ( &g_app.cfg, nullptr );
        notify_agent_reload_async ();
    }
    if ( is_progress_task ( res->task ) )
    {
        if ( InterlockedDecrement ( &g_app.prog_task_active ) <= 0 )
        {
            InterlockedExchange ( &g_app.prog_task_active, 0 );
            AcquireSRWLockExclusive ( &g_app.prog_lock );
            if ( res->ok && g_app.prog_live.phase == SV_PROG_LOCAL_BACKUP )
            {
                if ( g_app.prog_live.overall_games_total > 0 )
                {
                    g_app.prog_live.overall_games_done = g_app.prog_live.overall_games_total;
                }
                if ( g_app.prog_live.overall_items_total > 0 )
                {
                    g_app.prog_live.overall_items_done = g_app.prog_live.overall_items_total;
                }
                if ( g_app.prog_live.cur_total > 0 )
                {
                    g_app.prog_live.cur_done = g_app.prog_live.cur_total;
                }
            }
            ReleaseSRWLockExclusive ( &g_app.prog_lock );
            SetTimer ( g_app.hwnd, TIMER_PROG_HIDE, 2600, nullptr );
        }
    }

    if ( res->reload_custom_games )
    {
        sv_game_entries_free ( g_app.custom_games, g_app.custom_count );
        g_app.custom_games = nullptr;
        g_app.custom_count = 0;
        sv_custom_games_load ( nullptr, &g_app.custom_games, &g_app.custom_count );
        start_async_scan ( false, true, nullptr );
    }
    if ( res->reload_backups )
    {
        reload_backups_and_sync_state ();
    }
    if ( res->rescan_live && !res->reload_custom_games )
    {
        start_async_scan ( false, true, nullptr );
    }
    if ( g_app.tab == TAB_LOGS )
    {
        reload_log_cache ();
    }

    if ( !res->silent && res->msg[ 0 ] )
    {
        show_toast ( res->ok ? 1 : 2, res->msg );
    }
    free ( res );
    InvalidateRect ( g_app.hwnd, nullptr, FALSE );
}

// ======================================================================
// UI Drawing Primitives & Controls
// ======================================================================
static void add_hit ( float x, float y, float w, float h, HitAction act, int idx, const char* sarg )
{
    if ( g_app.hit_count >= 1536 )
        return;
    HitBox* hb = &g_app.hits[ g_app.hit_count++ ];
    hb->x      = x;
    hb->y      = y;
    hb->w      = w;
    hb->h      = h;
    hb->act    = act;
    hb->idx    = idx;
    sv_strlcpy ( hb->str_arg, sarg ? sarg : "", sizeof ( hb->str_arg ) );
}

static void clip_hits_range ( int start_idx, float rx, float ry, float rw, float rh )
{
    int write = start_idx;
    for ( int i = start_idx; i < g_app.hit_count; ++i )
    {
        HitBox hb     = g_app.hits[ i ];
        float  left   = fmaxf ( hb.x, rx );
        float  top    = fmaxf ( hb.y, ry );
        float  right  = fminf ( hb.x + hb.w, rx + rw );
        float  bottom = fminf ( hb.y + hb.h, ry + rh );
        if ( right > left && bottom > top )
        {
            hb.x                  = left;
            hb.y                  = top;
            hb.w                  = right - left;
            hb.h                  = bottom - top;
            g_app.hits[ write++ ] = hb;
        }
    }
    g_app.hit_count = write;
}

static bool is_hovered_raw ( float x, float y, float w, float h )
{
    return g_app.mouse_x >= x && g_app.mouse_x <= x + w && g_app.mouse_y >= y && g_app.mouse_y <= y + h;
}

static bool g_rendering_modal_layer = false;

static bool is_hovered ( float x, float y, float w, float h )
{
    if ( g_app.modal.kind != MODAL_NONE && !g_rendering_modal_layer )
        return false;
    return is_hovered_raw ( x, y, w, h );
}

static void draw_button_ex (
    const UiPalette* pal,
    float            x,
    float            y,
    float            w,
    float            h,
    const char*      label,
    wchar_t          icon,
    float            spin_deg,
    float            accent_blend,
    bool             subtle,
    bool             danger,
    HitAction        act,
    int              idx,
    const char*      sarg
)
{
    bool hov   = is_hovered ( x, y, w, h );
    bool press = hov && g_app.mouse_down;

    D2D1_COLOR_F std_bg = subtle
                            ? ( press ? pal->ctrl_press : ( hov ? pal->nav_hover : (D2D1_COLOR_F) { 0, 0, 0, 0 } ) )
                            : ( press ? pal->ctrl_press : ( hov ? pal->ctrl_hover : pal->ctrl_bg ) );
    D2D1_COLOR_F acc_bg = press ? pal->accent : ( hov ? pal->accent_hover : pal->accent );
    D2D1_COLOR_F bg     = ui_lerp_color ( std_bg, acc_bg, accent_blend );
    if ( danger && accent_blend < 0.5f && hov )
    {
        bg = pal->danger_bg;
    }

    D2D1_COLOR_F std_fg = danger ? pal->danger : pal->text_primary;
    D2D1_COLOR_F fg     = ui_lerp_color ( std_fg, pal->accent_text, accent_blend );

    float bx = x, by = y, bw = w, bh = h;
    if ( press )
    {
        bx += 0.8f;
        by += 0.6f;
        bw -= 1.6f;
        bh -= 1.2f;
    }
    if ( bg.a > 0.001f )
    {
        ui_fill_round_rect ( &g_app.ren, bx, by, bw, bh, 4.0f, bg );
    }
    if ( !subtle && accent_blend < 0.95f )
    {
        D2D1_COLOR_F brd = pal->ctrl_border;
        brd.a *= ( 1.0f - accent_blend );
        if ( brd.a > 0.005f )
        {
            ui_draw_round_rect ( &g_app.ren, bx, by, bw, bh, 4.0f, brd, 1.0f );
        }
    }
    if ( icon != 0 )
    {
        IDWriteTextFormat* tf       = accent_blend > 0.5f ? g_app.ren.tf_body_bold : g_app.ren.tf_body;
        float              icon_w   = 16.0f;
        float              gap      = 6.0f;
        float              tw       = ui_measure_text_width ( &g_app.ren, tf, label );
        float              total_w  = icon_w + gap + tw;
        float              side_pad = fmaxf ( 7.0f, floorf ( ( bw - total_w ) * 0.5f ) );
        float              start_x  = bx + side_pad;
        float              text_x   = start_x + icon_w + gap;
        ui_draw_icon_ex ( &g_app.ren, g_app.ren.tf_icon, icon, start_x, by, icon_w, bh, fg, spin_deg );
        ui_draw_text (
            &g_app.ren,
            tf,
            label,
            text_x,
            by,
            fmaxf ( 10.0f, bx + bw - text_x - 4.0f ),
            bh,
            fg,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
    }
    else
    {
        ui_draw_text (
            &g_app.ren,
            accent_blend > 0.5f ? g_app.ren.tf_body_bold : g_app.ren.tf_body,
            label,
            bx + 6.0f,
            by,
            bw - 12.0f,
            bh,
            fg,
            DWRITE_TEXT_ALIGNMENT_CENTER,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
    }
    add_hit ( x, y, w, h, act, idx, sarg );
}

static void draw_button (
    const UiPalette* pal,
    float            x,
    float            y,
    float            w,
    float            h,
    const char*      label,
    bool             accent,
    bool             danger,
    HitAction        act,
    int              idx,
    const char*      sarg
)
{
    draw_button_ex ( pal, x, y, w, h, label, 0, 0.0f, accent ? 1.0f : 0.0f, false, danger, act, idx, sarg );
}

static void draw_toggle ( const UiPalette* pal, float x, float y, bool on, HitAction act, int idx, const char* sarg )
{
    float w = 40.0f, h = 20.0f;
    int   slot   = anim_toggle_slot_for_action ( act );
    float target = on ? 1.0f : 0.0f;
    if ( !g_app.anim.toggle_init[ slot ] )
    {
        g_app.anim.toggle_pos[ slot ]    = target;
        g_app.anim.toggle_target[ slot ] = target;
        g_app.anim.toggle_vel[ slot ]    = 0.0f;
        g_app.anim.toggle_init[ slot ]   = true;
    }
    else if ( fabsf ( g_app.anim.toggle_target[ slot ] - target ) > 0.001f )
    {
        g_app.anim.toggle_target[ slot ] = target;
        if ( !anim_system_enabled () )
        {
            g_app.anim.toggle_pos[ slot ] = target;
            g_app.anim.toggle_vel[ slot ] = 0.0f;
        }
        else
        {
            anim_kick ();
        }
    }
    float t   = g_app.anim.toggle_pos[ slot ];
    float tc  = t < 0.0f ? 0.0f : ( t > 1.0f ? 1.0f : t );
    bool  hov = is_hovered ( x, y, w, h );

    D2D1_COLOR_F off_bg = hov ? pal->ctrl_hover : pal->ctrl_bg;
    D2D1_COLOR_F on_bg  = hov ? pal->accent_hover : pal->accent;
    D2D1_COLOR_F bg     = ui_lerp_color ( off_bg, on_bg, tc );
    ui_fill_round_rect ( &g_app.ren, x, y, w, h, 10.0f, bg );
    if ( tc < 0.95f )
    {
        D2D1_COLOR_F brd = pal->ctrl_border;
        brd.a *= ( 1.0f - tc );
        ui_draw_round_rect ( &g_app.ren, x, y, w, h, 10.0f, brd, 1.1f );
    }
    float        knob_x = ( x + 10.0f ) + ( w - 20.0f ) * t;
    float        knob_r = hov ? 6.6f : 5.8f;
    D2D1_COLOR_F knob   = ui_lerp_color ( pal->text_secondary, pal->accent_text, tc );
    ui_fill_circle ( &g_app.ren, knob_x, y + 10.0f, knob_r, knob );
    add_hit ( x, y, w, h, act, idx, sarg );
}

static void draw_badge (
    const UiPalette* pal,
    float            x,
    float            y,
    float            w,
    float            h,
    const char*      text,
    D2D1_COLOR_F     fg,
    D2D1_COLOR_F     bg
)
{
    (void) pal;
    ui_fill_round_rect ( &g_app.ren, x, y, w, h, h * 0.5f, bg );
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_caption_bold,
        text,
        x + 6,
        y,
        w - 12,
        h,
        fg,
        DWRITE_TEXT_ALIGNMENT_CENTER,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
}

static void draw_status_pill (
    const UiPalette* pal,
    float            x,
    float            y,
    float            w,
    float            h,
    const char*      text,
    D2D1_COLOR_F     dot_col,
    D2D1_COLOR_F     fg,
    D2D1_COLOR_F     bg
)
{
    (void) pal;
    ui_fill_round_rect ( &g_app.ren, x, y, w, h, h * 0.5f, bg );
    ui_fill_circle ( &g_app.ren, x + 10.0f, y + h * 0.5f, 3.0f, dot_col );
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_caption_bold,
        text,
        x + 17.0f,
        y,
        w - 23.0f,
        h,
        fg,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
}

static void draw_numeric_stepper (
    const UiPalette* pal,
    EditId           edit_id,
    float            x,
    float            y,
    float            w,
    float            h,
    int              min_v,
    int              max_v,
    bool             visible
)
{
    int idx = (int) ( edit_id - EDIT_SEARCH );
    if ( idx < 0 || idx >= EDIT_NUM )
        return;
    if ( !visible )
        return;

    g_app.edit_vis[ idx ]      = true;
    float btn_w                = 28.0f;
    float mid_x                = x + btn_w;
    float mid_w                = w - btn_w * 2.0f;
    g_app.edit_d2d_rect[ idx ] = (D2D1_RECT_F) { mid_x, y, mid_x + mid_w, y + h };

    bool         focused = ( g_app.focused_edit == idx );
    bool         hov_box = is_hovered ( x, y, w, h );
    D2D1_COLOR_F bg      = focused ? pal->card_hover : pal->ctrl_bg;
    ui_fill_round_rect ( &g_app.ren, x, y, w, h, 6.0f, bg );
    ui_draw_round_rect (
        &g_app.ren,
        x,
        y,
        w,
        h,
        6.0f,
        focused ? pal->accent : ( hov_box ? pal->ctrl_border : pal->card_border ),
        focused ? 1.2f : 1.0f
    );

    int cur_val = atoi ( g_app.edit_bufs[ idx ] );

    // Left [-] button (28x28 inside 30px height)
    float lbx     = x + 1.0f;
    float lby     = y + ( h - 28.0f ) * 0.5f;
    bool  can_dec = ( cur_val > min_v );
    bool  hov_dec = can_dec && is_hovered ( lbx, lby, btn_w - 1.0f, 28.0f );
    bool  prs_dec = hov_dec && g_app.mouse_down;
    if ( hov_dec )
    {
        ui_fill_round_rect (
            &g_app.ren,
            lbx,
            lby,
            btn_w - 1.0f,
            28.0f,
            5.0f,
            prs_dec ? pal->ctrl_press : pal->ctrl_hover
        );
    }
    ui_draw_icon (
        &g_app.ren,
        0xE738,
        lbx,
        lby,
        btn_w - 1.0f,
        28.0f,
        !can_dec ? pal->text_tertiary : ( hov_dec ? pal->text_primary : pal->text_secondary )
    );
    char step_arg_dec[ 64 ];
    snprintf ( step_arg_dec, sizeof ( step_arg_dec ), "-1,%d,%d", min_v, max_v );
    add_hit ( x, y, btn_w, h, ACT_STEP_NUM_EDIT, (int) edit_id, step_arg_dec );

    // Right [+] button (28x28 inside 30px height)
    float rbx     = x + w - btn_w;
    float rby     = y + ( h - 28.0f ) * 0.5f;
    bool  can_inc = ( cur_val < max_v );
    bool  hov_inc = can_inc && is_hovered ( rbx, rby, btn_w - 1.0f, 28.0f );
    bool  prs_inc = hov_inc && g_app.mouse_down;
    if ( hov_inc )
    {
        ui_fill_round_rect (
            &g_app.ren,
            rbx,
            rby,
            btn_w - 1.0f,
            28.0f,
            5.0f,
            prs_inc ? pal->ctrl_press : pal->ctrl_hover
        );
    }
    ui_draw_icon (
        &g_app.ren,
        0xE710,
        rbx,
        rby,
        btn_w - 1.0f,
        28.0f,
        !can_inc ? pal->text_tertiary : ( hov_inc ? pal->text_primary : pal->text_secondary )
    );
    char step_arg_inc[ 64 ];
    snprintf ( step_arg_inc, sizeof ( step_arg_inc ), "1,%d,%d", min_v, max_v );
    add_hit ( x + w - btn_w, y, btn_w, h, ACT_STEP_NUM_EDIT, (int) edit_id, step_arg_inc );

    // Subtle vertical dividers
    ui_draw_line ( &g_app.ren, mid_x, y + 6.0f, mid_x, y + h - 6.0f, pal->divider, 1.0f );
    ui_draw_line ( &g_app.ren, mid_x + mid_w, y + 6.0f, mid_x + mid_w, y + h - 6.0f, pal->divider, 1.0f );

    // Center bold editable value
    bool hov_mid = is_hovered ( mid_x, y, mid_w, h );
    if ( hov_mid && !focused )
    {
        ui_fill_round_rect ( &g_app.ren, mid_x + 1.0f, y + 2.0f, mid_w - 2.0f, h - 4.0f, 3.0f, pal->nav_hover );
    }
    if ( focused )
    {
        float t    = g_app.anim.focus_line_t;
        float half = ( mid_w - 8.0f ) * 0.5f * t;
        float mid  = mid_x + mid_w * 0.5f;
        if ( half > 1.0f )
        {
            ui_fill_round_rect ( &g_app.ren, mid - half, y + h - 2.0f, half * 2.0f, 2.0f, 1.0f, pal->accent );
        }
    }

    const char* raw = g_app.edit_bufs[ idx ];
    char        with_caret[ 32 ];
    const char* view = raw;
    if ( focused && g_app.caret_visible )
    {
        snprintf ( with_caret, sizeof ( with_caret ), "%s|", raw );
        view = with_caret;
    }
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_body_bold,
        view,
        mid_x + 2.0f,
        y,
        mid_w - 4.0f,
        h,
        pal->text_primary,
        DWRITE_TEXT_ALIGNMENT_CENTER,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    add_hit ( mid_x, y, mid_w, h, ACT_FOCUS_EDIT, (int) edit_id, nullptr );
}

static void draw_dropdown (
    const UiPalette*    pal,
    DropdownId          dd_id,
    float               x,
    float               y,
    float               w,
    float               h,
    const char*         cur_label,
    const DropdownItem* items,
    int                 item_count,
    int                 cur_val,
    bool                visible
)
{
    if ( !visible )
    {
        if ( g_app.open_dd == dd_id )
            g_app.open_dd = DD_NONE;
        return;
    }

    const char* disp = cur_label;
    if ( !disp || !disp[ 0 ] )
    {
        for ( int i = 0; i < item_count; ++i )
        {
            if ( items[ i ].value == cur_val )
            {
                disp = items[ i ].label;
                break;
            }
        }
        if ( !disp && item_count > 0 )
            disp = items[ 0 ].label;
    }

    bool         is_open = ( g_app.open_dd == dd_id );
    bool         hov     = ( g_app.open_dd == DD_NONE ) && is_hovered ( x, y, w, h );
    D2D1_COLOR_F bg      = is_open ? pal->card_hover : ( hov ? pal->ctrl_hover : pal->ctrl_bg );
    D2D1_COLOR_F brd     = is_open ? pal->accent : pal->ctrl_border;

    ui_fill_round_rect ( &g_app.ren, x, y, w, h, 5.0f, bg );
    ui_draw_round_rect ( &g_app.ren, x, y, w, h, 5.0f, brd, is_open ? 1.2f : 1.0f );
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_body_bold,
        disp ? disp : "",
        x + 10.0f,
        y,
        w - 28.0f,
        h,
        pal->text_primary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );

    // Crisp vector chevron ('v' when closed, '^' when open)
    float        cx       = x + w - 13.0f;
    float        cy       = y + h * 0.5f;
    D2D1_COLOR_F chev_col = is_open ? pal->accent : pal->text_secondary;
    if ( is_open )
    {
        ui_draw_line ( &g_app.ren, cx - 4.0f, cy + 2.0f, cx, cy - 2.5f, chev_col, 1.5f );
        ui_draw_line ( &g_app.ren, cx, cy - 2.5f, cx + 4.0f, cy + 2.0f, chev_col, 1.5f );
    }
    else
    {
        ui_draw_line ( &g_app.ren, cx - 4.0f, cy - 2.0f, cx, cy + 2.5f, chev_col, 1.5f );
        ui_draw_line ( &g_app.ren, cx, cy + 2.5f, cx + 4.0f, cy - 2.0f, chev_col, 1.5f );
    }

    add_hit ( x, y, w, h, ACT_TOGGLE_DROPDOWN, (int) dd_id, nullptr );

    if ( is_open )
    {
        g_app.open_dd_seen  = true;
        g_app.open_dd_x     = x;
        g_app.open_dd_y     = y;
        g_app.open_dd_w     = w;
        g_app.open_dd_h     = h;
        int n               = item_count < 12 ? item_count : 12;
        g_app.open_dd_count = n;
        for ( int i = 0; i < n; ++i )
            g_app.open_dd_items[ i ] = items[ i ];
        g_app.open_dd_cur_val = cur_val;
    }
}

static void draw_dropdown_overlay ( const UiPalette* pal )
{
    if ( g_app.open_dd == DD_NONE || g_app.open_dd_count <= 0 )
        return;

    float item_h = 30.0f;
    float pad    = 4.0f;
    float pop_w  = fmaxf ( g_app.open_dd_w, 136.0f );
    float pop_h  = pad * 2.0f + (float) g_app.open_dd_count * item_h;

    float pop_x = g_app.open_dd_x;
    if ( pop_x + pop_w > g_app.win_w - 12.0f )
        pop_x = g_app.win_w - 12.0f - pop_w;
    if ( pop_x < 12.0f )
        pop_x = 12.0f;

    float pop_y = g_app.open_dd_y + g_app.open_dd_h + 4.0f;
    if ( pop_y + pop_h > g_app.win_h - 12.0f )
    {
        float above_y = g_app.open_dd_y - pop_h - 4.0f;
        if ( above_y >= 42.0f )
            pop_y = above_y;
        else
            pop_y = g_app.win_h - 12.0f - pop_h;
    }

    // Full-window dismiss layer pushed first so item hits sit above it
    add_hit ( 0.0f, 0.0f, g_app.win_w, g_app.win_h, ACT_CLOSE_DROPDOWN, 0, nullptr );

    D2D1_COLOR_F sh_col = { 0.0f, 0.0f, 0.0f, pal->is_dark ? 0.42f : 0.16f };
    ui_fill_round_rect ( &g_app.ren, pop_x + 2.0f, pop_y + 3.0f, pop_w, pop_h, 7.0f, sh_col );

    D2D1_COLOR_F pop_bg =
        pal->is_dark ? (D2D1_COLOR_F) { 0.15f, 0.16f, 0.19f, 0.99f } : (D2D1_COLOR_F) { 0.99f, 0.99f, 1.00f, 0.99f };
    ui_fill_round_rect ( &g_app.ren, pop_x, pop_y, pop_w, pop_h, 7.0f, pop_bg );
    ui_draw_round_rect ( &g_app.ren, pop_x, pop_y, pop_w, pop_h, 7.0f, pal->ctrl_border, 1.0f );

    for ( int i = 0; i < g_app.open_dd_count; ++i )
    {
        float ix       = pop_x + pad;
        float iy       = pop_y + pad + (float) i * item_h;
        float iw       = pop_w - pad * 2.0f;
        bool  selected = ( g_app.open_dd_items[ i ].value == g_app.open_dd_cur_val );
        bool  hov      = is_hovered ( ix, iy, iw, item_h );

        if ( hov || selected )
        {
            ui_fill_round_rect ( &g_app.ren, ix, iy, iw, item_h, 5.0f, hov ? pal->ctrl_hover : pal->nav_active );
        }
        if ( selected )
        {
            ui_fill_round_rect ( &g_app.ren, ix + 3.0f, iy + 7.0f, 3.0f, item_h - 14.0f, 1.5f, pal->accent );
        }
        ui_draw_text (
            &g_app.ren,
            selected ? g_app.ren.tf_body_bold : g_app.ren.tf_body,
            g_app.open_dd_items[ i ].label ? g_app.open_dd_items[ i ].label : "",
            ix + 12.0f,
            iy,
            iw - 18.0f,
            item_h,
            selected ? pal->text_primary : pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        add_hit ( ix, iy, iw, item_h, ACT_SELECT_DROPDOWN, g_app.open_dd_items[ i ].value, nullptr );
    }
}

static void draw_platform_badge (
    const UiPalette* pal,
    float            x,
    float            y,
    float            w,
    float            h,
    const char*      plat,
    bool             on_poster
)
{
    const char*  label = ( plat && plat[ 0 ] ) ? plat : "PC";
    D2D1_COLOR_F bg    = on_poster ? (D2D1_COLOR_F) { 0.08f, 0.10f, 0.14f, 0.78f } : pal->badge_bg;
    D2D1_COLOR_F fg    = on_poster ? (D2D1_COLOR_F) { 1.0f, 1.0f, 1.0f, 0.96f } : pal->accent;
    if ( sv_strcasecmp ( label, "Steam" ) == 0 )
    {
        bg = on_poster ? (D2D1_COLOR_F) { 0.09f, 0.34f, 0.56f, 0.88f } : (D2D1_COLOR_F) { 0.11f, 0.50f, 0.77f, 0.16f };
        if ( !on_poster )
            fg = (D2D1_COLOR_F) { 0.26f, 0.67f, 0.95f, 1.0f };
    }
    else if ( sv_strcasecmp ( label, "Epic" ) == 0 )
    {
        bg = on_poster ? (D2D1_COLOR_F) { 0.17f, 0.19f, 0.24f, 0.88f } : (D2D1_COLOR_F) { 0.42f, 0.45f, 0.52f, 0.18f };
        if ( !on_poster )
            fg = pal->text_primary;
    }
    else if ( sv_strcasecmp ( label, "EA" ) == 0 )
    {
        bg = on_poster ? (D2D1_COLOR_F) { 0.74f, 0.17f, 0.17f, 0.88f } : (D2D1_COLOR_F) { 0.82f, 0.22f, 0.22f, 0.16f };
        if ( !on_poster )
            fg = (D2D1_COLOR_F) { 0.92f, 0.35f, 0.35f, 1.0f };
    }
    else if ( sv_strcasecmp ( label, "Ubisoft" ) == 0 )
    {
        bg = on_poster ? (D2D1_COLOR_F) { 0.24f, 0.30f, 0.72f, 0.88f } : (D2D1_COLOR_F) { 0.30f, 0.38f, 0.85f, 0.16f };
        if ( !on_poster )
            fg = (D2D1_COLOR_F) { 0.48f, 0.56f, 0.98f, 1.0f };
    }
    else if ( sv_strcasecmp ( label, "Rockstar" ) == 0 )
    {
        bg = on_poster ? (D2D1_COLOR_F) { 0.70f, 0.46f, 0.06f, 0.90f } : (D2D1_COLOR_F) { 0.85f, 0.58f, 0.10f, 0.18f };
        if ( !on_poster )
            fg = (D2D1_COLOR_F) { 0.95f, 0.68f, 0.16f, 1.0f };
    }
    else if ( sv_strcasecmp ( label, "Xbox" ) == 0 )
    {
        bg = on_poster ? (D2D1_COLOR_F) { 0.06f, 0.49f, 0.06f, 0.88f } : (D2D1_COLOR_F) { 0.08f, 0.58f, 0.08f, 0.16f };
        if ( !on_poster )
            fg = (D2D1_COLOR_F) { 0.24f, 0.78f, 0.24f, 1.0f };
    }
    else if ( sv_strcasecmp ( label, "GOG" ) == 0 )
    {
        bg = on_poster ? (D2D1_COLOR_F) { 0.46f, 0.20f, 0.62f, 0.88f } : (D2D1_COLOR_F) { 0.56f, 0.28f, 0.74f, 0.16f };
        if ( !on_poster )
            fg = (D2D1_COLOR_F) { 0.74f, 0.48f, 0.92f, 1.0f };
    }
    else if ( sv_strcasecmp ( label, "Custom" ) == 0 )
    {
        bg = on_poster ? (D2D1_COLOR_F) { 0.05f, 0.48f, 0.44f, 0.88f } : (D2D1_COLOR_F) { 0.08f, 0.58f, 0.54f, 0.16f };
        if ( !on_poster )
            fg = (D2D1_COLOR_F) { 0.22f, 0.80f, 0.74f, 1.0f };
    }
    draw_badge ( pal, x, y, w, h, label, fg, bg );
}

static void draw_stylized_poster_fallback (
    const PosterSlot* ps,
    const char*       title,
    float             x,
    float             y,
    float             w,
    float             h,
    float             rad
)
{
    static const struct
    {
        D2D1_COLOR_F top;
        D2D1_COLOR_F bot;
    } palettes[ 6 ] = {
        { { 0.14f, 0.24f, 0.44f, 1.0f }, { 0.06f, 0.09f, 0.17f, 1.0f } },
        { { 0.28f, 0.16f, 0.39f, 1.0f }, { 0.09f, 0.06f, 0.15f, 1.0f } },
        { { 0.11f, 0.30f, 0.29f, 1.0f }, { 0.05f, 0.11f, 0.12f, 1.0f } },
        { { 0.36f, 0.18f, 0.20f, 1.0f }, { 0.13f, 0.07f, 0.09f, 1.0f } },
        { { 0.24f, 0.24f, 0.32f, 1.0f }, { 0.09f, 0.09f, 0.13f, 1.0f } },
        { { 0.13f, 0.28f, 0.38f, 1.0f }, { 0.06f, 0.11f, 0.16f, 1.0f } },
    };
    uint32_t idx = ( ps ? ps->hash_color : 0u ) % 6u;
    ui_fill_gradient_round_rect ( &g_app.ren, x, y, w, h, rad, palettes[ idx ].top, palettes[ idx ].bot );

    D2D1_COLOR_F glow = { 1.0f, 1.0f, 1.0f, 0.06f };
    ui_fill_circle ( &g_app.ren, x + w * 0.5f, y + h * 0.42f, w * 0.30f, glow );

    if ( ps && ps->has_icon && ps->icon_bmp.bmp )
    {
        float ico_sz = w < 64.0f ? w * 0.72f : 64.0f;
        ui_draw_bitmap_round (
            &g_app.ren,
            &ps->icon_bmp,
            x + ( w - ico_sz ) * 0.5f,
            y + ( w < 64.0f ? ( h - ico_sz ) * 0.5f : h * 0.38f - ico_sz * 0.5f ),
            ico_sz,
            ico_sz,
            10.0f,
            0.96f,
            false
        );
    }
    else
    {
        float gsz = w < 64.0f ? 20.0f : 40.0f;
        ui_draw_icon (
            &g_app.ren,
            0xE7FC,
            x + ( w - gsz ) * 0.5f,
            y + ( w < 64.0f ? ( h - gsz ) * 0.5f : h * 0.36f - 20.0f ),
            gsz,
            gsz,
            (D2D1_COLOR_F) { 1.0f, 1.0f, 1.0f, 0.78f }
        );
    }

    if ( w >= 80.0f )
    {
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_heading,
            title,
            x + 12.0f,
            y + h * 0.58f,
            w - 24.0f,
            46.0f,
            (D2D1_COLOR_F) { 1.0f, 1.0f, 1.0f, 0.90f },
            DWRITE_TEXT_ALIGNMENT_CENTER,
            DWRITE_PARAGRAPH_ALIGNMENT_NEAR
        );
    }
}

static void draw_poster_artwork (
    const PosterSlot* ps,
    const char*       title,
    float             x,
    float             y,
    float             w,
    float             h,
    float             rad
)
{
    if ( ps && ps->has_poster && ps->poster_bmp.bmp )
    {
        ui_draw_bitmap_round ( &g_app.ren, &ps->poster_bmp, x, y, w, h, rad, 1.0f, true );
        if ( w >= 80.0f )
        {
            ui_fill_gradient_round_rect (
                &g_app.ren,
                x,
                y + h * 0.58f,
                w,
                h * 0.42f,
                rad,
                (D2D1_COLOR_F) { 0.0f, 0.0f, 0.0f, 0.0f },
                (D2D1_COLOR_F) { 0.0f, 0.0f, 0.0f, 0.52f }
            );
        }
    }
    else
    {
        draw_stylized_poster_fallback ( ps, title, x, y, w, h, rad );
    }
}

// ======================================================================
// 5 Pages Rendering
// ======================================================================
static bool is_game_active_in_list ( const char* active_list, const char* disp_name )
{
    if ( !active_list || !active_list[ 0 ] || !disp_name || !disp_name[ 0 ] )
        return false;
    size_t      dlen = strlen ( disp_name );
    const char* p    = active_list;
    while ( *p )
    {
        while ( *p == ' ' || *p == ',' )
            ++p;
        if ( !*p )
            break;
        const char* comma = strchr ( p, ',' );
        size_t      tlen  = comma ? (size_t) ( comma - p ) : strlen ( p );
        while ( tlen > 0 && p[ tlen - 1 ] == ' ' )
            --tlen;
        if ( tlen == dlen && sv_strncasecmp ( p, disp_name, dlen ) == 0 )
            return true;
        if ( !comma )
            break;
        p = comma + 1;
    }
    return false;
}

static void draw_card_spotlight_and_spec (
    const UiPalette* pal,
    float            x,
    float            y,
    float            w,
    float            h,
    float            rad,
    float            hov_t
)
{
    if ( hov_t <= 0.005f )
        return;
    ui_push_clip ( &g_app.ren, x + 1.0f, y + 1.0f, w - 2.0f, h - 2.0f );
    float mx = g_app.mouse_x;
    float my = g_app.mouse_y;
    if ( mx < x )
        mx = x;
    if ( mx > x + w )
        mx = x + w;
    if ( my < y )
        my = y;
    if ( my > y + h )
        my = y + h;
    D2D1_COLOR_F       glow        = pal->accent;
    static const float kRadii[ 5 ] = { 130.0f, 98.0f, 70.0f, 46.0f, 26.0f };
    for ( int s = 0; s < 5; ++s )
    {
        glow.a = 0.014f * hov_t;
        ui_fill_circle ( &g_app.ren, mx, my, kRadii[ s ], glow );
    }
    D2D1_COLOR_F spec = pal->is_dark ? (D2D1_COLOR_F) { 1.0f, 1.0f, 1.0f, 0.26f * hov_t }
                                     : (D2D1_COLOR_F) { 1.0f, 1.0f, 1.0f, 0.72f * hov_t };
    ui_draw_line ( &g_app.ren, x + rad, y + 1.0f, x + w - rad, y + 1.0f, spec, 1.2f );
    ui_pop_clip ( &g_app.ren );
}

static void draw_tab_backup ( const UiPalette* pal, float cx, float cy, float cw, float ch )
{
    const char* title   = sv_tr ( STR_LIB_TITLE );
    float       title_w = ui_btn_w ( g_app.ren.tf_title, title, 12.0f, 80.0f );
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_title,
        title,
        cx,
        cy,
        title_w,
        32,
        pal->text_primary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );

    float  rx          = cx + cw;
    size_t matched_cnt = 0;
    for ( size_t k = 0; k < g_app.display_order_count; ++k )
    {
        const SvDetectedGame* dg = &g_app.detected[ g_app.display_order[ k ] ];
        const char*           dn = sv_game_display_name ( &dg->entry );
        if ( g_app.cfg.installed_only && !dg->entry.is_installed )
            continue;
        if ( !platform_matches_filter ( dg->entry.platform, g_app.platform_filter ) )
            continue;
        if ( g_app.search_query[ 0 ] && !sv_strcasestr ( dn, g_app.search_query )
             && !sv_strcasestr ( dg->entry.title, g_app.search_query )
             && !sv_strcasestr ( dg->entry.zh_cn, g_app.search_query ) )
        {
            continue;
        }
        ++matched_cnt;
    }
    char stat[ 128 ];
    if ( matched_cnt != g_app.detected_count )
        snprintf ( stat, sizeof ( stat ), "%zu / %zu", matched_cnt, g_app.detected_count );
    else
        snprintf ( stat, sizeof ( stat ), "%zu", g_app.detected_count );
    float stat_w = ui_btn_w ( g_app.ren.tf_caption_bold, stat, 16.0f, 44.0f );
    draw_badge ( pal, cx + title_w + 4.0f, cy + 7.0f, stat_w, 18.0f, stat, pal->accent, pal->badge_bg );

    const char*  vlbl            = sv_tr ( STR_LIB_VIEW_LABEL );
    float        vlbl_w          = ui_btn_w ( g_app.ren.tf_caption, vlbl, 8.0f, 38.0f );
    DropdownItem kViewItems[ 2 ] = {
        { sv_tr ( STR_LIB_VIEW_GRID ), SV_VIEW_GRID },
        { sv_tr ( STR_LIB_VIEW_LIST ), SV_VIEW_LIST },
    };
    float vdd_w = fmaxf (
        ui_btn_w ( g_app.ren.tf_body, kViewItems[ 0 ].label, 38.0f, 108.0f ),
        ui_btn_w ( g_app.ren.tf_body, kViewItems[ 1 ].label, 38.0f, 108.0f )
    );
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_caption,
        vlbl,
        rx - vdd_w - vlbl_w - 4.0f,
        cy + 2,
        vlbl_w,
        28,
        pal->text_secondary,
        DWRITE_TEXT_ALIGNMENT_TRAILING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    draw_dropdown (
        pal,
        DD_VIEW_MODE,
        rx - vdd_w,
        cy + 2,
        vdd_w,
        28,
        nullptr,
        kViewItems,
        2,
        (int) g_app.cfg.view_mode,
        true
    );

    float left_hdr_end    = cx + title_w + 4.0f + stat_w;
    float right_hdr_start = rx - vdd_w - vlbl_w - 4.0f;
    float s_min_x         = left_hdr_end + 28.0f;
    float s_max_r         = right_hdr_start - 24.0f;
    float avail_sw        = s_max_r - s_min_x;
    float search_w        = fminf ( 540.0f, fmaxf ( 180.0f, avail_sw ) );
    float search_x        = s_min_x + fmaxf ( 0.0f, ( avail_sw - search_w ) * 0.35f );
    draw_textbox ( pal, EDIT_SEARCH, search_x, cy + 1.0f, search_w, 30.0f, sv_tr ( STR_LIB_SEARCH_HINT ), true );

    const char* slbl      = sv_tr ( STR_LIB_SORT_LABEL );
    float       slbl_w    = ui_btn_w ( g_app.ren.tf_body, slbl, 8.0f, 48.0f );
    const char* plbl      = sv_tr ( STR_LIB_PLATFORM_LABEL );
    float       plbl_w    = ui_btn_w ( g_app.ren.tf_body, plbl, 8.0f, 56.0f );
    const char* inst_lbl  = sv_tr ( STR_LIB_INSTALLED_ONLY );
    float       w_inst    = ui_icon_btn_w ( g_app.ren.tf_body_bold, inst_lbl, 102.0f );
    float       filters_w = slbl_w + 4.0f + 164.0f + 12.0f + plbl_w + 4.0f + 134.0f + 10.0f + w_inst;

    float w_scan    = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_LIB_RESCAN ), 24.0f, 84.0f );
    float w_db      = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_LIB_UPDATE_DB ), 24.0f, 88.0f );
    float w_dir     = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_LIB_OPEN_BACKUP_DIR ), 24.0f, 92.0f );
    float w_all     = ui_btn_w ( g_app.ren.tf_body_bold, sv_tr ( STR_LIB_BACKUP_ALL ), 28.0f, 106.0f );
    float actions_w = w_scan + 6.0f + w_db + 6.0f + w_dir + 8.0f + w_all;

    float ty       = cy + 42.0f;
    bool  one_row  = ( filters_w + 16.0f + actions_w <= cw );
    float filter_y = one_row ? ty : ( ty + 38.0f );
    float ctrl_h   = one_row ? 30.0f : 28.0f;

    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_body,
        slbl,
        cx,
        filter_y,
        slbl_w,
        ctrl_h,
        pal->text_primary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    DropdownItem kSortItems[ 8 ] = {
        { sv_tr ( STR_SORT_NAME_ASC ), SV_SORT_NAME_ASC },
        { sv_tr ( STR_SORT_NAME_DESC ), SV_SORT_NAME_DESC },
        { sv_tr ( STR_SORT_SAVE_NEW ), SV_SORT_SAVE_TIME },
        { sv_tr ( STR_SORT_SAVE_OLD ), SV_SORT_SAVE_TIME_ASC },
        { sv_tr ( STR_SORT_BACKUP_NEW ), SV_SORT_BACKUP_TIME },
        { sv_tr ( STR_SORT_BACKUP_OLD ), SV_SORT_BACKUP_TIME_ASC },
        { sv_tr ( STR_SORT_SIZE_DESC ), SV_SORT_SIZE_DESC },
        { sv_tr ( STR_SORT_SIZE_ASC ), SV_SORT_SIZE_ASC },
    };
    float sort_x = cx + slbl_w + 4.0f;
    draw_dropdown (
        pal,
        DD_SORT_MODE,
        sort_x,
        filter_y,
        164.0f,
        ctrl_h,
        nullptr,
        kSortItems,
        (int) ( sizeof ( kSortItems ) / sizeof ( kSortItems[ 0 ] ) ),
        (int) g_app.cfg.sort_mode,
        true
    );

    float plat_lbl_x = sort_x + 164.0f + 12.0f;
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_body,
        plbl,
        plat_lbl_x,
        filter_y,
        plbl_w,
        ctrl_h,
        pal->text_primary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    DropdownItem kPlatItems[ 8 ] = {
        { sv_tr ( STR_LIB_ALL_PLATFORMS ), 0 },
        { "Steam", 1 },
        { "Epic", 2 },
        { "EA", 3 },
        { "Ubisoft", 4 },
        { "Rockstar", 5 },
        { "Xbox", 6 },
        { "Other", 7 },
    };
    float plat_dd_x = plat_lbl_x + plbl_w + 4.0f;
    draw_dropdown (
        pal,
        DD_PLATFORM_FILTER,
        plat_dd_x,
        filter_y,
        134.0f,
        ctrl_h,
        nullptr,
        kPlatItems,
        8,
        g_app.platform_filter,
        true
    );

    draw_button_ex (
        pal,
        plat_dd_x + 134.0f + 10.0f,
        filter_y,
        w_inst,
        ctrl_h,
        inst_lbl,
        g_app.cfg.installed_only ? 0xE73E : 0xE71C,
        0.0f,
        g_app.cfg.installed_only ? 1.0f : 0.0f,
        false,
        false,
        ACT_TOGGLE_INSTALLED_ONLY,
        0,
        nullptr
    );

    float bx = one_row ? ( rx - actions_w ) : cx;
    draw_button ( pal, bx, ty, w_scan, 30.0f, sv_tr ( STR_LIB_RESCAN ), false, false, ACT_SCAN_FAST, 0, nullptr );
    bx += w_scan + 6.0f;
    draw_button ( pal, bx, ty, w_db, 30.0f, sv_tr ( STR_LIB_UPDATE_DB ), false, false, ACT_UPDATE_DB, 0, nullptr );
    bx += w_db + 6.0f;
    draw_button (
        pal,
        bx,
        ty,
        w_dir,
        30.0f,
        sv_tr ( STR_LIB_OPEN_BACKUP_DIR ),
        false,
        false,
        ACT_OPEN_GLOBAL_BACKUP_DIR,
        0,
        nullptr
    );
    draw_button (
        pal,
        one_row ? ( bx + w_dir + 8.0f ) : ( rx - w_all ),
        ty,
        w_all,
        30.0f,
        sv_tr ( STR_LIB_BACKUP_ALL ),
        true,
        false,
        ACT_BACKUP_ALL,
        0,
        nullptr
    );

    float list_y                       = one_row ? ( ty + 40.0f ) : ( filter_y + 38.0f );
    float list_h                       = ch - ( list_y - cy );
    g_app.backup_viewport_h            = list_h;
    g_app.tab_viewport_h[ TAB_BACKUP ] = list_h;
    int list_hit_start                 = g_app.hit_count;
    ui_push_clip ( &g_app.ren, cx - 2.0f, list_y, cw + 4.0f, list_h );

    int  shown       = 0;
    int  cur_hov_idx = -1;
    bool in_list_y =
        ( g_app.open_dd == DD_NONE ) && ( g_app.mouse_y >= list_y ) && ( g_app.mouse_y <= list_y + list_h );
    size_t count = g_app.display_order_count;

    if ( g_app.cfg.view_mode == SV_VIEW_LIST )
    {
        // List View Mode
        float row_h   = 66.0f;
        float row_gap = 8.0f;
        float row_w   = cw - 10.0f;

        for ( size_t k = 0; k < count; ++k )
        {
            size_t                i         = g_app.display_order[ k ];
            const SvDetectedGame* dg        = &g_app.detected[ i ];
            const char*           disp_name = sv_game_display_name ( &dg->entry );
            if ( g_app.cfg.installed_only && !dg->entry.is_installed )
                continue;
            if ( !platform_matches_filter ( dg->entry.platform, g_app.platform_filter ) )
                continue;
            if ( g_app.search_query[ 0 ] && !sv_strcasestr ( disp_name, g_app.search_query )
                 && !sv_strcasestr ( dg->entry.title, g_app.search_query )
                 && !sv_strcasestr ( dg->entry.zh_cn, g_app.search_query ) )
            {
                continue;
            }

            float y = list_y + 4.0f + (float) shown * ( row_h + row_gap ) - g_app.scroll_y[ TAB_BACKUP ];
            ++shown;
            if ( y + row_h < list_y || y > list_y + list_h )
                continue;

            bool hov = in_list_y && is_hovered ( cx, y, row_w, row_h );
            if ( hov )
                cur_hov_idx = (int) i;
            float hov_t = ( g_app.anim.hov_card_idx == (int) i ) ? g_app.anim.hov_card_t : 0.0f;
            float ry    = y - 2.0f * hov_t;

            ui_fill_round_rect ( &g_app.ren, cx, ry, row_w, row_h, 8.0f, hov ? pal->card_hover : pal->card_bg );
            draw_card_spotlight_and_spec ( pal, cx, ry, row_w, row_h, 8.0f, hov_t );
            ui_draw_round_rect (
                &g_app.ren,
                cx,
                ry,
                row_w,
                row_h,
                8.0f,
                hov ? pal->accent : pal->card_border,
                hov ? 1.2f : 1.0f
            );
            add_hit ( cx, y, row_w, row_h, ACT_JUMP_RESTORE_GAME, (int) i, dg->entry.id );

            const PosterSlot* ps = visible_poster ( dg->entry.id );
            draw_poster_artwork ( ps, disp_name, cx + 10, ry + 7, 38, 52, 5.0f );

            const char* bak_lbl      = sv_tr ( STR_LIB_BACKUP_NOW );
            const char* ops_lbl      = sv_tr ( STR_LIB_DETAIL_SETTINGS );
            float       w_bak        = ui_btn_w ( g_app.ren.tf_body_bold, bak_lbl, 22.0f, 88.0f );
            float       w_ops        = ui_btn_w ( g_app.ren.tf_body, ops_lbl, 22.0f, 88.0f );
            float       right_btns_w = 30.0f + 8.0f + w_bak + 8.0f + w_ops + 12.0f;

            float info_x = cx + 60.0f;
            float info_w = row_w - 60.0f - right_btns_w - 12.0f;

            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_body_bold,
                disp_name,
                info_x,
                ry + 10,
                info_w - 72,
                22,
                pal->text_primary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );

            draw_platform_badge ( pal, info_x + info_w - 66, ry + 11, 62, 20, dg->entry.platform, false );

            bool is_running =
                g_app.agent_status.connected && is_game_active_in_list ( g_app.agent_status.active_list, disp_name );
            if ( is_running )
            {
                const char* run_txt = sv_tr ( STR_BADGE_RUNNING );
                float       rw      = ui_btn_w ( g_app.ren.tf_caption_bold, run_txt, 14.0f, 54.0f );
                draw_badge (
                    pal,
                    info_x + info_w - 72.0f - rw,
                    ry + 11,
                    rw,
                    20,
                    run_txt,
                    (D2D1_COLOR_F) { 1, 1, 1, 1 },
                    (D2D1_COLOR_F) { 0.12f, 0.62f, 0.28f, 0.90f }
                );
            }

            char sz_str[ 32 ], mt_str[ 32 ], bak_disp[ 32 ], sub[ 192 ];
            sv_format_size ( dg->save_size, sz_str, sizeof ( sz_str ) );
            sv_format_time_ms ( dg->latest_mtime_ms, mt_str, sizeof ( mt_str ) );
            sv_format_version_display ( dg->latest_backup_str, bak_disp, sizeof ( bak_disp ) );
            snprintf (
                sub,
                sizeof ( sub ),
                "%s: %s · %s %s   |   %s: %s",
                sv_tr ( sv_game_has_mixed_progress ( dg ) ? STR_MIXED_SAVE : STR_LIB_SAVE_LBL ),
                sz_str,
                sv_tr ( STR_LIB_UPDATED_LBL ),
                mt_str,
                sv_tr ( STR_LIB_LATEST_BACKUP_LBL ),
                bak_disp[ 0 ] ? bak_disp : sv_tr ( STR_LIB_NONE )
            );
            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_caption,
                sub,
                info_x,
                ry + 36,
                info_w,
                20,
                pal->text_secondary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );

            float act_x = cx + row_w - right_btns_w;
            // Open folder icon button
            bool fhov = is_hovered ( act_x, ry + 18, 30, 30 );
            ui_fill_round_rect ( &g_app.ren, act_x, ry + 18, 30, 30, 5.0f, fhov ? pal->ctrl_hover : pal->ctrl_bg );
            ui_draw_round_rect ( &g_app.ren, act_x, ry + 18, 30, 30, 5.0f, pal->ctrl_border, 1.0f );
            ui_draw_icon ( &g_app.ren, 0xE8B7, act_x, ry + 18, 30, 30, pal->text_primary );
            add_hit ( act_x, ry + 18, 30, 30, ACT_OPEN_SAVE_DIR, (int) i, dg->entry.id );

            draw_button (
                pal,
                act_x + 38.0f,
                ry + 18,
                w_bak,
                30,
                bak_lbl,
                true,
                false,
                ACT_BACKUP_ONE,
                (int) i,
                dg->entry.id
            );
            draw_button (
                pal,
                act_x + 38.0f + w_bak + 8.0f,
                ry + 18,
                w_ops,
                30,
                ops_lbl,
                false,
                false,
                ACT_OPEN_GAME_DETAILS,
                (int) i,
                dg->entry.id
            );
        }
        g_app.content_h[ TAB_BACKUP ] = (float) shown * ( row_h + row_gap ) + 24.0f;
    }
    else
    {
        // Poster Grid View Mode
        float avail_w = cw - 12.0f;
        float gap_x   = 12.0f;
        float gap_y   = 12.0f;
        int   cols    = (int) floorf ( ( avail_w + gap_x ) / ( 180.0f + gap_x ) );
        if ( cols < 2 )
            cols = 2;
        if ( cols > 6 )
            cols = 6;
        float card_w     = ( avail_w - gap_x * (float) ( cols - 1 ) ) / (float) cols;
        float poster_pad = 3.0f;
        // Keep the 2:3 artwork intact. Short windows shrink the frame, then scroll.
        float text_area_h = 92.0f;
        float row_budget  = floorf ( ( list_h - 8.0f - gap_y ) * 0.5f );
        float cover_width = ( row_budget - poster_pad - text_area_h ) * ( 2.0f / 3.0f );
        float inner_w     = fminf ( card_w - 2.0f * poster_pad, fmaxf ( 136.0f, cover_width ) );
        float poster_h    = inner_w * 1.5f;
        float card_h      = poster_pad + poster_h + text_area_h;

        for ( size_t k = 0; k < count; ++k )
        {
            size_t                i         = g_app.display_order[ k ];
            const SvDetectedGame* dg        = &g_app.detected[ i ];
            const char*           disp_name = sv_game_display_name ( &dg->entry );
            if ( g_app.cfg.installed_only && !dg->entry.is_installed )
                continue;
            if ( !platform_matches_filter ( dg->entry.platform, g_app.platform_filter ) )
                continue;
            if ( g_app.search_query[ 0 ] && !sv_strcasestr ( disp_name, g_app.search_query )
                 && !sv_strcasestr ( dg->entry.title, g_app.search_query )
                 && !sv_strcasestr ( dg->entry.zh_cn, g_app.search_query ) )
            {
                continue;
            }

            int col = shown % cols;
            int row = shown / cols;
            ++shown;

            float x = cx + (float) col * ( card_w + gap_x );
            float y = list_y + 4.0f + (float) row * ( card_h + gap_y ) - g_app.scroll_y[ TAB_BACKUP ];
            if ( y + card_h < list_y || y > list_y + list_h )
                continue;

            bool hov = in_list_y && is_hovered ( x, y, card_w, card_h );
            if ( hov )
                cur_hov_idx = (int) i;
            float hov_t   = ( g_app.anim.hov_card_idx == (int) i ) ? g_app.anim.hov_card_t : 0.0f;
            float cy_card = y - 2.0f * hov_t;

            ui_fill_round_rect ( &g_app.ren, x, cy_card, card_w, card_h, 10.0f, hov ? pal->card_hover : pal->card_bg );
            draw_card_spotlight_and_spec ( pal, x, cy_card, card_w, card_h, 10.0f, hov_t );
            ui_draw_round_rect (
                &g_app.ren,
                x,
                cy_card,
                card_w,
                card_h,
                10.0f,
                hov ? pal->accent : pal->card_border,
                hov ? 1.4f : 1.0f
            );
            add_hit ( x, y, card_w, card_h, ACT_JUMP_RESTORE_GAME, (int) i, dg->entry.id );

            float             px    = x + ( card_w - inner_w ) * 0.5f;
            float             py    = cy_card + poster_pad;
            const PosterSlot* ps    = visible_poster ( dg->entry.id );
            float             art_w = inner_w, art_h = poster_h;
            if ( ps && ps->has_poster && ps->poster_bmp.w > 0 && ps->poster_bmp.h > 0 )
            {
                float fit = fminf ( inner_w / ps->poster_bmp.w, poster_h / ps->poster_bmp.h );
                art_w     = ps->poster_bmp.w * fit;
                art_h     = ps->poster_bmp.h * fit;
            }
            draw_poster_artwork (
                ps,
                disp_name,
                px + ( inner_w - art_w ) * 0.5f,
                py + ( poster_h - art_h ) * 0.5f,
                art_w,
                art_h,
                7.0f
            );
            ui_draw_round_rect (
                &g_app.ren,
                px,
                py,
                inner_w,
                poster_h,
                7.0f,
                (D2D1_COLOR_F) { 1.0f, 1.0f, 1.0f, 0.10f },
                1.0f
            );

            // Top-left platform badge
            draw_platform_badge ( pal, px + 8, py + 8, 62, 20, dg->entry.platform, true );

            // Top-right: show "运行中" ONLY when actively running (only active running badge)
            bool is_running =
                g_app.agent_status.connected && is_game_active_in_list ( g_app.agent_status.active_list, disp_name );
            if ( is_running )
            {
                const char* run_txt = sv_tr ( STR_BADGE_RUNNING );
                float       rw      = ui_btn_w ( g_app.ren.tf_caption_bold, run_txt, 14.0f, 56.0f );
                draw_badge (
                    pal,
                    px + inner_w - rw - 8.0f,
                    py + 8,
                    rw,
                    20,
                    run_txt,
                    (D2D1_COLOR_F) { 1.0f, 1.0f, 1.0f, 1.0f },
                    (D2D1_COLOR_F) { 0.12f, 0.62f, 0.28f, 0.90f }
                );
            }

            if ( sv_game_has_mixed_progress ( dg ) )
            {
                const char* label = sv_tr ( STR_MIXED_SAVE );
                float       w     = ui_btn_w ( g_app.ren.tf_caption_bold, label, 16.0f, 52.0f );
                draw_badge (
                    pal,
                    px + 8,
                    py + poster_h - 30,
                    w,
                    20,
                    label,
                    (D2D1_COLOR_F) { 1, 1, 1, 1 },
                    (D2D1_COLOR_F) { 0.46f, 0.27f, 0.06f, 0.95f }
                );
            }

            // Bottom-right quick folder button on poster
            float fbx = px + inner_w - 32, fby = py + poster_h - 32;
            bool  fhov = is_hovered ( fbx, fby, 24, 24 );
            ui_fill_round_rect (
                &g_app.ren,
                fbx,
                fby,
                24,
                24,
                6.0f,
                fhov ? (D2D1_COLOR_F) { 0.12f, 0.14f, 0.18f, 0.90f } : (D2D1_COLOR_F) { 0.08f, 0.09f, 0.12f, 0.65f }
            );
            ui_draw_icon ( &g_app.ren, 0xE8B7, fbx, fby, 24, 24, (D2D1_COLOR_F) { 1.0f, 1.0f, 1.0f, 0.92f } );
            add_hit ( fbx, fby, 24, 24, ACT_OPEN_SAVE_DIR, (int) i, dg->entry.id );

            // Text Below Poster
            float tx  = x + 8.0f;
            float tw  = card_w - 16.0f;
            float ty0 = py + poster_h + 4.0f;

            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_body_bold,
                disp_name,
                tx,
                ty0,
                tw,
                20,
                pal->text_primary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );

            char sz_str[ 32 ], mt_str[ 32 ], bak_disp[ 32 ], line1[ 96 ], line2[ 96 ];
            sv_format_size ( dg->save_size, sz_str, sizeof ( sz_str ) );
            sv_format_time_ms ( dg->latest_mtime_ms, mt_str, sizeof ( mt_str ) );
            snprintf ( line1, sizeof ( line1 ), "%s · %s", sz_str, mt_str );
            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_caption,
                line1,
                tx,
                ty0 + 20,
                tw,
                16,
                pal->text_secondary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );

            sv_format_version_display ( dg->latest_backup_str, bak_disp, sizeof ( bak_disp ) );
            snprintf (
                line2,
                sizeof ( line2 ),
                "%s: %s",
                sv_tr ( STR_LIB_BACKUP_SHORT ),
                bak_disp[ 0 ] ? bak_disp : sv_tr ( STR_LIB_NONE )
            );
            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_caption,
                line2,
                tx,
                ty0 + 36,
                tw,
                16,
                bak_disp[ 0 ] ? pal->accent : pal->text_tertiary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );

            const char* ops_lbl = sv_tr ( STR_LIB_DETAIL_SETTINGS );
            float       by      = ty0 + 54.0f;
            float       ops_w   = fminf ( tw * 0.56f, ui_btn_w ( g_app.ren.tf_body, ops_lbl, 16.0f, 64.0f ) );
            float       pri_w   = tw - ops_w - 6.0f;
            draw_button (
                pal,
                tx,
                by,
                pri_w,
                28,
                sv_tr ( STR_LIB_BACKUP_NOW ),
                true,
                false,
                ACT_BACKUP_ONE,
                (int) i,
                dg->entry.id
            );
            draw_button (
                pal,
                tx + pri_w + 6.0f,
                by,
                ops_w,
                28,
                ops_lbl,
                false,
                false,
                ACT_OPEN_GAME_DETAILS,
                (int) i,
                dg->entry.id
            );
        }
        int rows                      = ( shown + cols - 1 ) / cols;
        g_app.content_h[ TAB_BACKUP ] = rows > 0 ? (float) rows * ( card_h + gap_y ) - gap_y + 8.0f : 0.0f;
    }

    if ( cur_hov_idx >= 0 )
    {
        if ( g_app.anim.hov_card_idx != cur_hov_idx )
        {
            g_app.anim.hov_card_idx = cur_hov_idx;
            g_app.anim.hov_card_t   = anim_system_enabled () ? 0.0f : 1.0f;
        }
        if ( fabsf ( g_app.anim.hov_card_target - 1.0f ) > 0.001f )
        {
            g_app.anim.hov_card_target = 1.0f;
            if ( anim_system_enabled () )
                anim_kick ();
            else
                g_app.anim.hov_card_t = 1.0f;
        }
    }
    else if ( g_app.anim.hov_card_target > 0.0f )
    {
        g_app.anim.hov_card_target = 0.0f;
        if ( anim_system_enabled () )
            anim_kick ();
        else
        {
            g_app.anim.hov_card_t   = 0.0f;
            g_app.anim.hov_card_idx = -1;
        }
    }

    if ( shown == 0 )
    {
        const char* empty_msg =
            ( InterlockedCompareExchange ( &g_app.active_workers, 0, 0 ) > 0 && g_app.detected_count == 0 )
                ? sv_tr ( STR_LIB_SCANNING )
                : sv_tr ( STR_LIB_NO_GAMES );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_body,
            empty_msg,
            cx,
            list_y + 40,
            cw,
            40,
            pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_CENTER,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
    }

    ui_pop_clip ( &g_app.ren );
    // Keep partially scrolled cards from intercepting the fixed toolbar.
    clip_hits_range ( list_hit_start, cx - 2.0f, list_y, cw + 4.0f, list_h );
}

static void draw_tab_restore ( const UiPalette* pal, float cx, float cy, float cw, float ch )
{
    const char* title   = sv_tr ( STR_HIST_TITLE );
    float       title_w = ui_btn_w ( g_app.ren.tf_title, title, 12.0f, 80.0f );
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_title,
        title,
        cx,
        cy,
        title_w,
        32,
        pal->text_primary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );

    size_t matched_cnt     = 0;
    int    sel_visual_rank = -1;
    for ( size_t k = 0; k < g_app.restore_order_count; ++k )
    {
        size_t gi = g_app.restore_order[ k ];
        if ( gi >= g_app.backup_group_count )
            continue;
        char gdisp[ SV_MAX_NAME ];
        backup_group_display_name ( &g_app.backups[ gi ], gdisp, sizeof ( gdisp ) );
        if ( restore_group_matches_search ( &g_app.backups[ gi ], gdisp ) )
        {
            if ( (int) gi == g_app.selected_restore_group )
                sel_visual_rank = (int) matched_cnt;
            ++matched_cnt;
        }
    }
    char stat[ 64 ];
    if ( matched_cnt != g_app.backup_group_count )
        snprintf ( stat, sizeof ( stat ), "%zu / %zu", matched_cnt, g_app.backup_group_count );
    else
        snprintf ( stat, sizeof ( stat ), "%zu", g_app.backup_group_count );
    float stat_w = ui_btn_w ( g_app.ren.tf_caption_bold, stat, 16.0f, 44.0f );
    draw_badge ( pal, cx + title_w + 4.0f, cy + 7.0f, stat_w, 18.0f, stat, pal->accent, pal->badge_bg );

    // A1: Top header search bar aligned horizontally with Library tab
    float s_min_x  = cx + title_w + 4.0f + stat_w + 28.0f;
    float s_max_r  = cx + cw;
    float avail_sw = s_max_r - s_min_x;
    float search_w = fminf ( 540.0f, fmaxf ( 180.0f, avail_sw ) );
    float search_x = s_min_x + fmaxf ( 0.0f, ( avail_sw - search_w ) * 0.25f );
    if ( search_x + search_w > s_max_r )
        search_w = fmaxf ( 120.0f, s_max_r - search_x );
    draw_textbox (
        pal,
        EDIT_RESTORE_SEARCH,
        search_x,
        cy + 1.0f,
        search_w,
        30.0f,
        sv_tr ( STR_LIB_SEARCH_HINT ),
        true
    );

    float top_y  = cy + 44.0f;
    float left_w = fminf ( 336.0f, fmaxf ( 288.0f, floorf ( cw * 0.35f ) ) );
    if ( g_app.cfg.restore_view_mode == SV_RVIEW_LARGE_GRID )
    {
        // Reserve space for the timestamp and all five version actions.
        float available = floorf ( cw - 16.0f - 520.0f );
        if ( available >= restore_three_col_min )
            left_w = fminf ( 500.0f, available );
    }
    float right_x = cx + left_w + 16.0f;
    float right_w = cw - left_w - 16.0f;
    float body_h  = ch - 44.0f;

    ui_fill_round_rect ( &g_app.ren, cx, top_y, left_w, body_h, 8.0f, pal->card_bg );
    ui_draw_round_rect ( &g_app.ren, cx, top_y, left_w, body_h, 8.0f, pal->card_border, 1.0f );

    // A2: Compact 38px left panel header — inline 4-icon view switcher + sort-only trigger
    float        seg_x  = cx + 8.0f;
    float        seg_y  = top_y + 5.0f;
    float        seg_h  = 28.0f;
    float        ib_w   = 30.0f;
    float        ib_h   = 24.0f;
    float        ib_gap = 2.0f;
    float        seg_w  = 4.0f + 4.0f * ib_w + 3.0f * ib_gap;
    D2D1_COLOR_F seg_bg = pal->is_dark ? (D2D1_COLOR_F) { 1, 1, 1, 0.04f } : (D2D1_COLOR_F) { 0, 0, 0, 0.04f };
    ui_fill_round_rect ( &g_app.ren, seg_x, seg_y, seg_w, seg_h, 6.0f, seg_bg );
    ui_draw_round_rect ( &g_app.ren, seg_x, seg_y, seg_w, seg_h, 6.0f, pal->layer_border, 1.0f );
    for ( int mode = 0; mode < 4; ++mode )
    {
        float bx_m     = seg_x + 2.0f + (float) mode * ( ib_w + ib_gap );
        float by_m     = seg_y + 2.0f;
        bool  active_m = ( (int) g_app.cfg.restore_view_mode == mode );
        bool  hov_m    = is_hovered ( bx_m, by_m, ib_w, ib_h );
        if ( active_m )
        {
            ui_fill_round_rect ( &g_app.ren, bx_m, by_m, ib_w, ib_h, 4.5f, pal->nav_active );
            ui_draw_round_rect ( &g_app.ren, bx_m, by_m, ib_w, ib_h, 4.5f, pal->accent, 1.0f );
        }
        else if ( hov_m )
        {
            ui_fill_round_rect ( &g_app.ren, bx_m, by_m, ib_w, ib_h, 4.5f, pal->ctrl_hover );
        }
        D2D1_COLOR_F ic_m = active_m ? pal->accent : ( hov_m ? pal->text_primary : pal->text_secondary );
        draw_restore_view_icon ( mode, bx_m, by_m, ib_w, ib_h, ic_m );
        add_hit ( bx_m, by_m, ib_w, ib_h, ACT_SET_RESTORE_VIEW, mode, nullptr );
    }

    int         cur_cat    = restore_sort_category ( g_app.cfg.restore_sort_mode );
    bool        is_up      = restore_sort_is_asc_arrow ( g_app.cfg.restore_sort_mode );
    const char* cat_lbl    = restore_sort_cat_label ( cur_cat );
    float       trig_tw    = ui_measure_text_width ( &g_app.ren, g_app.ren.tf_caption_bold, cat_lbl );
    float       max_trig_w = fmaxf ( 80.0f, left_w - ( 8.0f + seg_w + 10.0f + 8.0f ) );
    float       trig_w     = fminf ( max_trig_w, ceilf ( trig_tw ) + 32.0f );
    float       trig_x     = cx + left_w - trig_w - 8.0f;
    float       trig_y     = top_y + 5.0f;
    float       trig_h     = 28.0f;
    bool        trig_hov   = !g_app.restore_popover_open && is_hovered ( trig_x, trig_y, trig_w, trig_h );
    if ( g_app.restore_popover_open || trig_hov )
    {
        ui_fill_round_rect (
            &g_app.ren,
            trig_x,
            trig_y,
            trig_w,
            trig_h,
            5.5f,
            g_app.restore_popover_open ? pal->nav_active : pal->nav_hover
        );
    }
    if ( g_app.restore_popover_open )
    {
        ui_draw_round_rect ( &g_app.ren, trig_x, trig_y, trig_w, trig_h, 5.5f, pal->accent, 1.0f );
    }
    D2D1_COLOR_F trig_fg =
        g_app.restore_popover_open ? pal->accent : ( trig_hov ? pal->text_primary : pal->text_secondary );
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_caption_bold,
        cat_lbl,
        trig_x + 8.0f,
        trig_y,
        fmaxf ( 20.0f, trig_w - 26.0f ),
        trig_h,
        trig_fg,
        DWRITE_TEXT_ALIGNMENT_TRAILING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    draw_restore_sort_arrow (
        trig_x + trig_w - 11.0f,
        trig_y + trig_h * 0.5f,
        is_up,
        g_app.restore_popover_open ? pal->accent : trig_fg
    );
    add_hit ( trig_x, trig_y, trig_w, trig_h, ACT_TOGGLE_RESTORE_POPOVER, 0, nullptr );
    g_app.restore_pop_anchor_r = cx + left_w - 8.0f;
    g_app.restore_pop_anchor_y = top_y + 38.0f;

    ui_draw_line ( &g_app.ren, cx + 1.0f, top_y + 38.0f, cx + left_w - 1.0f, top_y + 38.0f, pal->divider, 1.0f );

    float list_top = top_y + 40.0f;
    float list_h   = body_h - 44.0f;
    if ( list_h < 0.0f )
        list_h = 0.0f;
    RestoreLeftMetrics m = get_restore_left_metrics ( left_w );
    int   total_rows     = ( matched_cnt > 0 ) ? (int) ( ( matched_cnt + (size_t) m.cols - 1 ) / (size_t) m.cols ) : 0;
    float left_content_h = (float) total_rows * m.row_stride + 12.0f;
    g_app.restore_left_x = cx;
    bool resized         = g_app.restore_left_w != left_w;
    g_app.restore_left_w = left_w;
    g_app.restore_left_list_h    = list_h;
    g_app.restore_left_content_h = left_content_h;
    if ( resized && g_app.selected_restore_group >= 0 )
        scroll_restore_group_into_view ( g_app.selected_restore_group );
    float max_l = left_content_h - list_h;
    if ( max_l < 0.0f )
        max_l = 0.0f;
    if ( g_app.scroll_restore_left < 0.0f )
        g_app.scroll_restore_left = 0.0f;
    if ( g_app.scroll_restore_left > max_l )
        g_app.scroll_restore_left = max_l;

    if ( g_app.backup_group_count == 0 )
    {
        g_app.anim.restore_sel_init = false;
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_body,
            sv_tr ( STR_HIST_EMPTY ),
            cx + 12.0f,
            list_top + 26.0f,
            left_w - 24.0f,
            36.0f,
            pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_CENTER,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
    }
    else if ( matched_cnt == 0 )
    {
        g_app.anim.restore_sel_init = false;
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_body,
            sv_tr ( STR_HIST_NO_MATCH ),
            cx + 12.0f,
            list_top + 26.0f,
            left_w - 24.0f,
            36.0f,
            pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_CENTER,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
    }
    else
    {
        int left_hit_start = g_app.hit_count;
        ui_push_clip ( &g_app.ren, cx + 2.0f, list_top, left_w - 4.0f, list_h );

        // Spring-sliding active pill for list modes
        if ( m.cols == 1 && sel_visual_rank >= 0 )
        {
            float target_y = (float) sel_visual_rank * m.row_stride;
            if ( !g_app.anim.restore_sel_init || g_app.anim.restore_sel_snap || !anim_system_enabled () )
            {
                g_app.anim.restore_sel_y      = target_y;
                g_app.anim.restore_sel_target = target_y;
                g_app.anim.restore_sel_vel    = 0.0f;
                g_app.anim.restore_sel_init   = true;
                g_app.anim.restore_sel_snap   = false;
            }
            else if ( fabsf ( g_app.anim.restore_sel_target - target_y ) > 0.5f )
            {
                g_app.anim.restore_sel_target = target_y;
                anim_kick ();
            }
            float pill_y = list_top + 6.0f + g_app.anim.restore_sel_y - g_app.scroll_restore_left;
            if ( pill_y + m.cell_h >= list_top && pill_y <= list_top + list_h )
            {
                bool  compact = ( g_app.cfg.restore_view_mode == SV_RVIEW_COMPACT_LIST );
                float bar_w   = compact ? 3.0f : 3.5f;
                float bar_h   = compact ? 18.0f : 36.0f;
                float bar_y   = pill_y + ( m.cell_h - bar_h ) * 0.5f;
                ui_fill_round_rect ( &g_app.ren, cx + 6.0f, pill_y, left_w - 12.0f, m.cell_h, 6.0f, pal->nav_active );
                ui_fill_round_rect ( &g_app.ren, cx + 8.0f, bar_y, bar_w, bar_h, bar_w * 0.5f, pal->accent );
            }
        }
        else
        {
            g_app.anim.restore_sel_init = false;
        }

        int shown_idx = 0;
        for ( size_t k = 0; k < g_app.restore_order_count; ++k )
        {
            size_t i = g_app.restore_order[ k ];
            if ( i >= g_app.backup_group_count )
                continue;
            const SvBackupGameGroup* g = &g_app.backups[ i ];
            char                     gdisp[ SV_MAX_NAME ];
            backup_group_display_name ( g, gdisp, sizeof ( gdisp ) );
            if ( !restore_group_matches_search ( g, gdisp ) )
                continue;

            int row_i = shown_idx / m.cols;
            int col_i = shown_idx % m.cols;
            ++shown_idx;

            float gx = cx + m.pad_x + (float) col_i * ( m.cell_w + m.gap_x );
            float gy = list_top + 6.0f + (float) row_i * m.row_stride - g_app.scroll_restore_left;
            if ( gy + m.cell_h < list_top || gy > list_top + list_h )
                continue;

            bool sel = ( (int) i == g_app.selected_restore_group );
            bool hov = !g_app.restore_popover_open && is_hovered ( gx, gy, m.cell_w, m.cell_h );

            if ( g_app.cfg.restore_view_mode == SV_RVIEW_COMPACT_LIST )
            {
                if ( !sel && hov )
                {
                    ui_fill_round_rect ( &g_app.ren, gx, gy, m.cell_w, m.cell_h, 6.0f, pal->nav_hover );
                }
                char vcnt[ 16 ];
                snprintf ( vcnt, sizeof ( vcnt ), "%zu", g->version_count );
                float vw = ui_measure_text_width ( &g_app.ren, g_app.ren.tf_caption, vcnt ) + 12.0f;
                if ( vw < 28.0f )
                    vw = 28.0f;
                ui_draw_text (
                    &g_app.ren,
                    sel ? g_app.ren.tf_body_bold : g_app.ren.tf_body,
                    gdisp,
                    gx + 12.0f,
                    gy,
                    m.cell_w - vw - 20.0f,
                    m.cell_h,
                    sel ? pal->text_primary : pal->text_secondary,
                    DWRITE_TEXT_ALIGNMENT_LEADING,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                );
                ui_draw_text (
                    &g_app.ren,
                    g_app.ren.tf_caption,
                    vcnt,
                    gx + m.cell_w - vw - 6.0f,
                    gy,
                    vw,
                    m.cell_h,
                    pal->text_tertiary,
                    DWRITE_TEXT_ALIGNMENT_TRAILING,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                );
            }
            else if (
                g_app.cfg.restore_view_mode == SV_RVIEW_SMALL_GRID || g_app.cfg.restore_view_mode == SV_RVIEW_LARGE_GRID
            )
            {
                bool  is_large = ( g_app.cfg.restore_view_mode == SV_RVIEW_LARGE_GRID );
                float pad_p    = is_large ? 3.0f : 2.0f;
                if ( sel || hov )
                {
                    ui_fill_round_rect (
                        &g_app.ren,
                        gx,
                        gy,
                        m.cell_w,
                        m.cell_h,
                        7.0f,
                        sel ? pal->nav_active : pal->nav_hover
                    );
                }
                if ( sel )
                {
                    ui_draw_round_rect ( &g_app.ren, gx, gy, m.cell_w, m.cell_h, 7.0f, pal->accent, 1.8f );
                }
                const PosterSlot* ps = visible_poster ( g->game_id );
                draw_poster_artwork ( ps, gdisp, gx + pad_p, gy + pad_p, m.poster_w, m.poster_h, 5.0f );
                ui_draw_round_rect (
                    &g_app.ren,
                    gx + pad_p,
                    gy + pad_p,
                    m.poster_w,
                    m.poster_h,
                    5.0f,
                    (D2D1_COLOR_F) { 1.0f, 1.0f, 1.0f, 0.10f },
                    1.0f
                );
                if ( is_large )
                {
                    ui_draw_text (
                        &g_app.ren,
                        g_app.ren.tf_body_bold,
                        gdisp,
                        gx + 6.0f,
                        gy + pad_p + m.poster_h + 4.0f,
                        m.cell_w - 12.0f,
                        20.0f,
                        pal->text_primary,
                        DWRITE_TEXT_ALIGNMENT_LEADING,
                        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                    );
                    char meta[ 64 ], sz[ 32 ];
                    sv_format_size ( g->total_size, sz, sizeof ( sz ) );
                    snprintf ( meta, sizeof ( meta ), "%zu · %s", g->version_count, sz );
                    ui_draw_text (
                        &g_app.ren,
                        g_app.ren.tf_caption,
                        meta,
                        gx + 6.0f,
                        gy + pad_p + m.poster_h + 24.0f,
                        m.cell_w - 12.0f,
                        16.0f,
                        pal->text_secondary,
                        DWRITE_TEXT_ALIGNMENT_LEADING,
                        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                    );
                }
                else
                {
                    ui_draw_text (
                        &g_app.ren,
                        sel ? g_app.ren.tf_caption_bold : g_app.ren.tf_caption,
                        gdisp,
                        gx + 5.0f,
                        gy + pad_p + m.poster_h + 3.0f,
                        m.cell_w - 10.0f,
                        19.0f,
                        sel ? pal->text_primary : pal->text_secondary,
                        DWRITE_TEXT_ALIGNMENT_CENTER,
                        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                    );
                }
            }
            else
            {
                // SV_RVIEW_LIST: 72px row with 44x64 poster
                if ( !sel && hov )
                {
                    ui_fill_round_rect ( &g_app.ren, gx, gy, m.cell_w, m.cell_h, 6.0f, pal->nav_hover );
                }
                const PosterSlot* ps = visible_poster ( g->game_id );
                draw_poster_artwork ( ps, gdisp, cx + 14.0f, gy + 4.0f, 44.0f, 64.0f, 5.0f );
                ui_draw_round_rect (
                    &g_app.ren,
                    cx + 14.0f,
                    gy + 4.0f,
                    44.0f,
                    64.0f,
                    5.0f,
                    (D2D1_COLOR_F) { 1.0f, 1.0f, 1.0f, 0.10f },
                    1.0f
                );
                ui_draw_text (
                    &g_app.ren,
                    g_app.ren.tf_body_bold,
                    gdisp,
                    cx + 68.0f,
                    gy + 15.0f,
                    left_w - 80.0f,
                    22.0f,
                    pal->text_primary,
                    DWRITE_TEXT_ALIGNMENT_LEADING,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                );
                char meta[ 64 ], sz[ 32 ];
                sv_format_size ( g->total_size, sz, sizeof ( sz ) );
                snprintf ( meta, sizeof ( meta ), "%zu · %s", g->version_count, sz );
                ui_draw_text (
                    &g_app.ren,
                    g_app.ren.tf_caption,
                    meta,
                    cx + 68.0f,
                    gy + 39.0f,
                    left_w - 80.0f,
                    20.0f,
                    pal->text_secondary,
                    DWRITE_TEXT_ALIGNMENT_LEADING,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                );
            }
            add_hit ( gx, gy, m.cell_w, m.cell_h, ACT_SELECT_RESTORE_GAME, (int) i, g->game_id );
        }
        ui_pop_clip ( &g_app.ren );
        clip_hits_range ( left_hit_start, cx + 2.0f, list_top, left_w - 4.0f, list_h );
    }

    if ( g_app.selected_restore_group >= 0 && g_app.selected_restore_group < (int) g_app.backup_group_count )
    {
        const SvBackupGameGroup* g = &g_app.backups[ g_app.selected_restore_group ];
        // Delete hits carry the version ID. Bind them to the game that painted this frame.
        sv_strlcpy ( g_app.restore_hits_game_id, g->game_id, sizeof ( g_app.restore_hits_game_id ) );
        // Game-level actions ONLY (removed redundant "还原选中版本")
        float w_up  = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_HIST_UPLOAD_CLOUD ), 24.0f, 100.0f );
        float w_exp = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_HIST_EXPORT_ALL ), 24.0f, 96.0f );
        char  gdisp[ SV_MAX_NAME ];
        backup_group_display_name ( g, gdisp, sizeof ( gdisp ) );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_heading,
            gdisp,
            right_x,
            top_y,
            right_w - w_up - w_exp - 20.0f,
            28,
            pal->text_primary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );

        draw_button (
            pal,
            right_x + right_w - w_up - w_exp - 8.0f,
            top_y,
            w_exp,
            28,
            sv_tr ( STR_HIST_EXPORT_ALL ),
            false,
            false,
            ACT_EXPORT_GAME_BACKUPS_ZIP,
            g_app.selected_restore_group,
            g->game_id
        );
        draw_button (
            pal,
            right_x + right_w - w_up,
            top_y,
            w_up,
            28,
            sv_tr ( STR_HIST_UPLOAD_CLOUD ),
            false,
            false,
            ACT_SYNC_ONE_GAME,
            0,
            g->game_id
        );

        int ver_hit_start                   = g_app.hit_count;
        g_app.tab_viewport_h[ TAB_RESTORE ] = body_h - 38.0f;
        ui_push_clip ( &g_app.ren, right_x, top_y + 38, right_w, body_h - 38 );

        float vt = 1.0f;
        if ( g_app.anim.restore_ver_enter_active )
        {
            double elapsed = anim_now_s () - g_app.anim.restore_ver_enter_t0;
            vt = 0.68f + 0.32f * anim_ease_out_cubic ( (float) ( elapsed / 0.14 ) );
        }
        float  actions_w   = fmaxf (
                                 ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_HIST_PIN ), 18, 48 ),
                                 ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_HIST_UNPIN ), 18, 48 )
                             )
                           + ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_HIST_OPEN_DIR ), 18, 56 )
                           + ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_HIST_EXPORT_ZIP ), 18, 48 )
                           + ui_btn_w ( g_app.ren.tf_body_bold, sv_tr ( STR_HIST_RESTORE_BTN ), 22, 58 )
                           + ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_HIST_DELETE ), 18, 46 ) + 4 * 6;
        bool   ver_two_row = right_w < fmaxf ( 500.0f, actions_w + 184.0f );
        float  card_h      = ver_two_row ? 88.0f : 70.0f;
        float  row_stride  = ver_two_row ? 96.0f : 78.0f;
        float  list_y      = top_y + 40.0f - g_app.scroll_y[ TAB_RESTORE ];
        const char* dir_lbl = sv_tr ( STR_HIST_OPEN_DIR );
        const char* zip_lbl = sv_tr ( STR_HIST_EXPORT_ZIP );
        const char* rst_lbl = sv_tr ( STR_HIST_RESTORE_BTN );
        const char* del_lbl = sv_tr ( STR_HIST_DELETE );
        float bpad  = ver_two_row ? 14.0f : 18.0f;
        float bgap  = ver_two_row ? 5.0f : 6.0f;
        float w_del = ui_btn_w ( g_app.ren.tf_body, del_lbl, bpad, 46.0f );
        float w_rst = ui_btn_w ( g_app.ren.tf_body_bold, rst_lbl, bpad + 4.0f, 58.0f );
        float w_zip = ui_btn_w ( g_app.ren.tf_body, zip_lbl, bpad, 48.0f );
        float w_dir = ui_btn_w ( g_app.ren.tf_body, dir_lbl, bpad, 56.0f );
        float w_pin = fmaxf ( ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_HIST_PIN ), bpad, 48.0f ),
                              ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_HIST_UNPIN ), bpad, 48.0f ) );
        float all_bw = w_pin + w_dir + w_zip + w_rst + w_del + bgap * 4.0f;
        float max_bw = fmaxf ( 120.0f, right_w - 32.0f );
        if ( all_bw > max_bw )
        {
            float sc = max_bw / all_bw;
            w_pin    = floorf ( w_pin * sc );
            w_dir    = floorf ( w_dir * sc );
            w_zip    = floorf ( w_zip * sc );
            w_rst    = floorf ( w_rst * sc );
            w_del    = floorf ( w_del * sc );
            all_bw   = w_pin + w_dir + w_zip + w_rst + w_del + bgap * 4.0f;
        }
        size_t first = (size_t) fmaxf ( 0, floorf ( g_app.scroll_y[ TAB_RESTORE ] / row_stride ) );
        for ( size_t j = first; j < g->version_count; ++j )
        {
            float rvy = list_y + (float) j * row_stride;
            if ( rvy > top_y + body_h )
                break;
            const SvBackupVersion* v = &g->versions[ j ];
            bool         vsel = ( (int) j == g_app.selected_restore_version );
            bool         vhov = !g_app.restore_popover_open && is_hovered ( right_x, rvy, right_w - 8, card_h );
            D2D1_COLOR_F vbg  = vsel ? pal->nav_active : ( vhov ? pal->card_hover : pal->card_bg );
            D2D1_COLOR_F vbrd = vsel ? pal->accent : pal->card_border;
            D2D1_COLOR_F vfg1 = pal->text_primary;
            D2D1_COLOR_F vfg2 = pal->text_secondary;
            vbg.a *= vt;
            vbrd.a *= vt;
            vfg1.a *= vt;
            vfg2.a *= vt;
            ui_fill_round_rect ( &g_app.ren, right_x, rvy, right_w - 8, card_h, 7.0f, vbg );
            ui_draw_round_rect (
                &g_app.ren,
                right_x,
                rvy,
                right_w - 8,
                card_h,
                7.0f,
                vbrd,
                vsel ? 1.5f : 1.0f
            );

            const char* pin_lbl = v->is_permanent ? sv_tr ( STR_HIST_UNPIN ) : sv_tr ( STR_HIST_PIN );
            char disp_time[ 32 ], sz[ 96 ];
            sv_format_version_display ( v->version_id, disp_time, sizeof ( disp_time ) );
            sv_format_size ( v->size_bytes, sz, sizeof ( sz ) );
            if ( v->mixed_progress )
            {
                char size[ 32 ];
                sv_format_size ( v->size_bytes, size, sizeof ( size ) );
                snprintf ( sz, sizeof ( sz ), "%s · %s", sv_tr ( STR_MIXED_SAVE ), size );
            }

            if ( ver_two_row )
            {
                add_hit ( right_x, rvy, right_w - 8, 42.0f, ACT_SELECT_RESTORE_VER, (int) j, v->version_id );
                float sz_w =
                    fmaxf ( 68.0f, ui_measure_text_width ( &g_app.ren, g_app.ren.tf_caption, sz ) + 10.0f );
                float time_w = fmaxf ( 80.0f, right_w - 36.0f - sz_w );
                ui_draw_text (
                    &g_app.ren,
                    g_app.ren.tf_body_bold,
                    disp_time,
                    right_x + 12.0f,
                    rvy + 10.0f,
                    time_w,
                    22.0f,
                    vfg1,
                    DWRITE_TEXT_ALIGNMENT_LEADING,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                );
                if ( v->is_permanent )
                {
                    float pw = ui_btn_w ( g_app.ren.tf_caption_bold, sv_tr ( STR_HIST_PIN ), 14.0f, 42.0f );
                    D2D1_COLOR_F pfg = pal->warning;
                    D2D1_COLOR_F pbg = { pal->warning.r, pal->warning.g, pal->warning.b, 0.16f * vt };
                    pfg.a *= vt;
                    draw_badge (
                        pal,
                        right_x + right_w - 20.0f - sz_w - pw - 6.0f,
                        rvy + 11.0f,
                        pw,
                        20.0f,
                        sv_tr ( STR_HIST_PIN ),
                        pfg,
                        pbg
                    );
                }
                ui_draw_text (
                    &g_app.ren,
                    g_app.ren.tf_caption,
                    sz,
                    right_x + right_w - 20.0f - sz_w,
                    rvy + 10.0f,
                    sz_w,
                    22.0f,
                    vfg2,
                    DWRITE_TEXT_ALIGNMENT_TRAILING,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                );
                {
                    float cur_bx = right_x + right_w - 18.0f - all_bw;
                    float by     = rvy + 46.0f;
                    draw_button (
                        pal,
                        cur_bx,
                        by,
                        w_pin,
                        28.0f,
                        pin_lbl,
                        false,
                        false,
                        ACT_PIN_VERSION,
                        (int) j,
                        v->version_id
                    );
                    cur_bx += w_pin + bgap;
                    draw_button (
                        pal,
                        cur_bx,
                        by,
                        w_dir,
                        28.0f,
                        dir_lbl,
                        false,
                        false,
                        ACT_OPEN_BACKUP_DIR,
                        (int) j,
                        v->version_id
                    );
                    cur_bx += w_dir + bgap;
                    draw_button (
                        pal,
                        cur_bx,
                        by,
                        w_zip,
                        28.0f,
                        zip_lbl,
                        false,
                        false,
                        ACT_EXPORT_VERSION_ZIP,
                        (int) j,
                        v->version_id
                    );
                    cur_bx += w_zip + bgap;
                    draw_button (
                        pal,
                        cur_bx,
                        by,
                        w_rst,
                        28.0f,
                        rst_lbl,
                        true,
                        false,
                        ACT_RESTORE_VERSION,
                        (int) j,
                        v->version_id
                    );
                    cur_bx += w_rst + bgap;
                    draw_button (
                        pal,
                        cur_bx,
                        by,
                        w_del,
                        28.0f,
                        del_lbl,
                        false,
                        true,
                        ACT_DEL_VERSION,
                        (int) j,
                        v->version_id
                    );
                }
            }
            else
            {
                float bx = right_x + right_w - 14.0f - all_bw;
                add_hit (
                    right_x,
                    rvy,
                    fmaxf ( 120.0f, bx - right_x - 8.0f ),
                    card_h,
                    ACT_SELECT_RESTORE_VER,
                    (int) j,
                    v->version_id
                );
                ui_draw_text (
                    &g_app.ren,
                    g_app.ren.tf_body_bold,
                    disp_time,
                    right_x + 14,
                    rvy + 10,
                    186,
                    22,
                    vfg1,
                    DWRITE_TEXT_ALIGNMENT_LEADING,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                );
                if ( v->is_permanent )
                {
                    float pw = ui_btn_w ( g_app.ren.tf_caption_bold, sv_tr ( STR_HIST_PIN ), 16.0f, 46.0f );
                    D2D1_COLOR_F pfg = pal->warning;
                    D2D1_COLOR_F pbg = { pal->warning.r, pal->warning.g, pal->warning.b, 0.16f * vt };
                    pfg.a *= vt;
                    float size_w = ui_measure_text_width ( &g_app.ren, g_app.ren.tf_caption, sz );
                    draw_badge (
                        pal,
                        right_x + 22 + size_w,
                        rvy + 36,
                        pw,
                        20,
                        sv_tr ( STR_HIST_PIN ),
                        pfg,
                        pbg
                    );
                }
                ui_draw_text (
                    &g_app.ren,
                    g_app.ren.tf_caption,
                    sz,
                    right_x + 14,
                    rvy + 36,
                    fmaxf ( 120.0f, bx - right_x - 24.0f ),
                    20,
                    vfg2,
                    DWRITE_TEXT_ALIGNMENT_LEADING,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                );
                {
                    float cur_bx = bx;
                    draw_button (
                        pal,
                        cur_bx,
                        rvy + 20,
                        w_pin,
                        30,
                        pin_lbl,
                        false,
                        false,
                        ACT_PIN_VERSION,
                        (int) j,
                        v->version_id
                    );
                    cur_bx += w_pin + bgap;
                    draw_button (
                        pal,
                        cur_bx,
                        rvy + 20,
                        w_dir,
                        30,
                        dir_lbl,
                        false,
                        false,
                        ACT_OPEN_BACKUP_DIR,
                        (int) j,
                        v->version_id
                    );
                    cur_bx += w_dir + bgap;
                    draw_button (
                        pal,
                        cur_bx,
                        rvy + 20,
                        w_zip,
                        30,
                        zip_lbl,
                        false,
                        false,
                        ACT_EXPORT_VERSION_ZIP,
                        (int) j,
                        v->version_id
                    );
                    cur_bx += w_zip + bgap;
                    draw_button (
                        pal,
                        cur_bx,
                        rvy + 20,
                        w_rst,
                        30,
                        rst_lbl,
                        true,
                        false,
                        ACT_RESTORE_VERSION,
                        (int) j,
                        v->version_id
                    );
                    cur_bx += w_rst + bgap;
                    draw_button (
                        pal,
                        cur_bx,
                        rvy + 20,
                        w_del,
                        30,
                        del_lbl,
                        false,
                        true,
                        ACT_DEL_VERSION,
                        (int) j,
                        v->version_id
                    );
                }
            }
        }
        ui_pop_clip ( &g_app.ren );
        clip_hits_range ( ver_hit_start, right_x, top_y + 38, right_w, body_h - 38 );
        g_app.content_h[ TAB_RESTORE ] = g->version_count * row_stride + 20.0f;
    }
    else if ( g_app.history_target[ 0 ] )
    {
        g_app.content_h[ TAB_RESTORE ] = 0;
        int i = find_detected_idx_by_id ( g_app.history_target );
        const char* title = i >= 0 ? sv_game_display_name ( &g_app.detected[ i ].entry ) : g_app.history_target;
        ui_draw_text ( &g_app.ren, g_app.ren.tf_heading, title, right_x, top_y, right_w, 28.0f, pal->text_primary,
                       DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER );
        float mid = top_y + body_h * 0.48f;
        ui_draw_text ( &g_app.ren, g_app.ren.tf_body,
                       g_app.history_loading ? sv_tr ( STR_LIB_SCANNING ) : sv_tr ( STR_HIST_NO_GAME_BACKUP ),
                       right_x, mid - 36.0f, right_w, 36.0f, pal->text_secondary,
                       DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER );
        if ( !g_app.history_loading && i >= 0 )
        {
            const char* label = sv_tr ( STR_LIB_BACKUP_NOW );
            float width = ui_btn_w ( g_app.ren.tf_body_bold, label, 30.0f, 108.0f );
            draw_button ( pal, right_x + ( right_w - width ) * 0.5f, mid + 10.0f, width, 32.0f, label, true, false,
                          ACT_BACKUP_ONE, i, g_app.history_target );
        }
    }
    else
    {
        g_app.content_h[ TAB_RESTORE ] = 0;
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_body,
            sv_tr ( STR_HIST_SELECT_GAME ),
            right_x,
            top_y + 40.0f,
            right_w,
            fmaxf ( 60.0f, body_h - 80.0f ),
            pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_CENTER,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
    }
}

static void draw_tab_custom ( const UiPalette* pal, float cx, float cy, float cw, float ch )
{
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_title,
        sv_tr ( STR_CUST_TITLE ),
        cx,
        cy,
        380,
        32,
        pal->text_primary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );

    float y                            = cy + 44.0f - g_app.scroll_y[ TAB_CUSTOM ];
    float clip_top                     = cy + 38.0f;
    float clip_bot                     = cy + ch;
    g_app.tab_viewport_h[ TAB_CUSTOM ] = ch - 38.0f;
    int custom_hit_start               = g_app.hit_count;
    ui_push_clip ( &g_app.ren, cx, clip_top, cw, ch - 38.0f );

    // Card 1: Export & Import (plaintext credential export removed per security audit)
    g_app.export_include_sec = false;
    ui_fill_round_rect ( &g_app.ren, cx, y, cw - 8, 118, 8.0f, pal->card_bg );
    ui_draw_round_rect ( &g_app.ren, cx, y, cw - 8, 118, 8.0f, pal->card_border, 1.0f );
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_heading,
        sv_tr ( STR_CUST_EXPORT_CARD ),
        cx + 16,
        y + 12,
        480,
        24,
        pal->text_primary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );

    float cfg_lbl_w = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CUST_INC_CONFIG ), 12.0f, 160.0f );
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_body,
        sv_tr ( STR_CUST_INC_CONFIG ),
        cx + 16,
        y + 48,
        cfg_lbl_w,
        22,
        pal->text_secondary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    draw_toggle ( pal, cx + 24.0f + cfg_lbl_w, y + 49, g_app.export_include_cfg, ACT_TOGGLE_EXPORT_CFG, 0, nullptr );

    float w_eall = ui_btn_w ( g_app.ren.tf_body_bold, sv_tr ( STR_CUST_EXPORT_ALL_BTN ), 28.0f, 180.0f );
    float w_imp  = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CUST_IMPORT_BTN ), 28.0f, 170.0f );
    draw_button (
        pal,
        cx + 16,
        y + 78,
        w_eall,
        30,
        sv_tr ( STR_CUST_EXPORT_ALL_BTN ),
        true,
        false,
        ACT_EXPORT_ARCHIVE,
        0,
        nullptr
    );
    draw_button (
        pal,
        cx + 26.0f + w_eall,
        y + 78,
        w_imp,
        30,
        sv_tr ( STR_CUST_IMPORT_BTN ),
        false,
        false,
        ACT_IMPORT_ARCHIVE,
        0,
        nullptr
    );
    y += 134.0f;

    // Precompute wrapped quick-path chips height so card never clips
    static const struct
    {
        const char* label;
        const char* tpl;
        float       w;
    } chips[] = {
        { "+ AppData", "{{p|appdata}}", 92.0f },
        { "+ LocalAppData", "{{p|localappdata}}", 116.0f },
        { "+ Documents", "{{p|userprofile/documents}}", 102.0f },
        { "+ LocalLow", "{{p|userprofile/appdata/locallow}}", 94.0f },
        { "+ Steam", "{{p|steam}}", 84.0f },
        { "+ UID", "{{p|uid}}", 74.0f },
    };
    float chip_max_x = cx + cw - 24.0f;
    float test_cx    = cx + 16.0f;
    int   chip_rows  = 1;
    for ( int i = 0; i < 6; ++i )
    {
        if ( test_cx + chips[ i ].w > chip_max_x && test_cx > cx + 16.0f )
        {
            test_cx = cx + 16.0f;
            ++chip_rows;
        }
        test_cx += chips[ i ].w + 6.0f;
    }
    float extra_chip_h = (float) ( chip_rows - 1 ) * 30.0f;
    float card2_h      = 304.0f + extra_chip_h;

    ui_fill_round_rect ( &g_app.ren, cx, y, cw - 8, card2_h, 8.0f, pal->card_bg );
    ui_draw_round_rect ( &g_app.ren, cx, y, cw - 8, card2_h, 8.0f, pal->card_border, 1.0f );
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_heading,
        sv_tr ( STR_CUST_ADD_CARD ),
        cx + 16,
        y + 12,
        580,
        24,
        pal->text_primary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );

    float half_w = ( cw - 56 ) * 0.5f;
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_caption,
        sv_tr ( STR_CUST_GAME_NAME ),
        cx + 16,
        y + 42,
        half_w,
        18,
        pal->text_secondary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    draw_textbox (
        pal,
        EDIT_CUSTOM_TITLE,
        cx + 16,
        y + 62,
        half_w,
        30,
        "Black Myth: Wukong",
        y + 92 > clip_top && y + 62 < clip_bot
    );

    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_caption,
        sv_tr ( STR_CUST_PROC_NAME ),
        cx + 32 + half_w,
        y + 42,
        half_w,
        18,
        pal->text_secondary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    draw_textbox (
        pal,
        EDIT_CUSTOM_EXE,
        cx + 32 + half_w,
        y + 62,
        half_w,
        30,
        "b1-Win64-Shipping.exe",
        y + 92 > clip_top && y + 62 < clip_bot
    );

    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_caption,
        sv_tr ( STR_CUST_SAVE_PATH ),
        cx + 16,
        y + 100,
        380,
        18,
        pal->text_secondary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    float w_bdir = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CUST_BROWSE_DIR ), 22.0f, 84.0f );
    float w_bfil = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CUST_BROWSE_FILE ), 22.0f, 76.0f );
    draw_textbox (
        pal,
        EDIT_CUSTOM_PATH,
        cx + 16,
        y + 120,
        cw - w_bdir - w_bfil - 58.0f,
        30,
        "%APPDATA%\\MyGame\\Saves",
        y + 150 > clip_top && y + 120 < clip_bot
    );
    draw_button (
        pal,
        cx + cw - w_bdir - w_bfil - 32.0f,
        y + 120,
        w_bdir,
        30,
        sv_tr ( STR_CUST_BROWSE_DIR ),
        false,
        false,
        ACT_BROWSE_CUSTOM_DIR,
        0,
        nullptr
    );
    draw_button (
        pal,
        cx + cw - w_bfil - 24.0f,
        y + 120,
        w_bfil,
        30,
        sv_tr ( STR_CUST_BROWSE_FILE ),
        false,
        false,
        ACT_BROWSE_CUSTOM_FILE,
        0,
        nullptr
    );

    float chip_x = cx + 16.0f;
    float chip_y = y + 158.0f;
    for ( int i = 0; i < 6; ++i )
    {
        if ( chip_x + chips[ i ].w > chip_max_x && chip_x > cx + 16.0f )
        {
            chip_x = cx + 16.0f;
            chip_y += 30.0f;
        }
        draw_button (
            pal,
            chip_x,
            chip_y,
            chips[ i ].w,
            24,
            chips[ i ].label,
            false,
            false,
            ACT_INSERT_PLACEHOLDER,
            i,
            chips[ i ].tpl
        );
        chip_x += chips[ i ].w + 6.0f;
    }

    float y2          = y + 190.0f + extra_chip_h;
    float w_post      = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CUST_BROWSE_POSTER ), 24.0f, 118.0f );
    float w_save      = ui_btn_w ( g_app.ren.tf_body_bold, sv_tr ( STR_CUST_SAVE_BTN ), 24.0f, 118.0f );
    float right_col_w = fmaxf ( w_post, w_save );
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_caption,
        sv_tr ( STR_CUST_POSTER_PATH ),
        cx + 16,
        y2,
        380,
        18,
        pal->text_secondary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    draw_textbox (
        pal,
        EDIT_CUSTOM_POSTER,
        cx + 16,
        y2 + 20,
        cw - right_col_w - 50.0f,
        30,
        "JPG / PNG / WebP",
        y2 + 50 > clip_top && y2 + 20 < clip_bot
    );
    draw_button (
        pal,
        cx + cw - right_col_w - 24.0f,
        y2 + 20,
        right_col_w,
        30,
        sv_tr ( STR_CUST_BROWSE_POSTER ),
        false,
        false,
        ACT_BROWSE_CUSTOM_POSTER,
        0,
        nullptr
    );

    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_caption,
        sv_tr ( STR_CUST_REG_PATH ),
        cx + 16,
        y2 + 56,
        380,
        18,
        pal->text_secondary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    draw_textbox (
        pal,
        EDIT_CUSTOM_REG,
        cx + 16,
        y2 + 74,
        cw - right_col_w - 50.0f,
        30,
        "HKEY_CURRENT_USER\\Software\\...",
        y2 + 104 > clip_top && y2 + 74 < clip_bot
    );
    draw_button (
        pal,
        cx + cw - right_col_w - 24.0f,
        y2 + 74,
        right_col_w,
        30,
        sv_tr ( STR_CUST_SAVE_BTN ),
        true,
        false,
        ACT_ADD_CUSTOM_GAME,
        0,
        nullptr
    );
    y += card2_h + 16.0f;

    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_heading,
        sv_tr ( STR_CUST_LIST_TITLE ),
        cx,
        y,
        280,
        24,
        pal->text_primary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    y += 30.0f;
    if ( g_app.custom_count == 0 )
    {
        ui_fill_round_rect ( &g_app.ren, cx, y, cw - 8, 56, 7.0f, pal->card_bg );
        ui_draw_round_rect ( &g_app.ren, cx, y, cw - 8, 56, 7.0f, pal->card_border, 1.0f );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_caption,
            sv_tr ( STR_CUST_EMPTY_HINT ),
            cx + 16,
            y + 12,
            cw - 40,
            32,
            pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        y += 64.0f;
    }
    for ( size_t i = 0; i < g_app.custom_count; ++i )
    {
        const SvGameEntry* cg = &g_app.custom_games[ i ];
        ui_fill_round_rect ( &g_app.ren, cx, y, cw - 8, 54, 7.0f, pal->card_bg );
        ui_draw_round_rect ( &g_app.ren, cx, y, cw - 8, 54, 7.0f, pal->card_border, 1.0f );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_body_bold,
            cg->title,
            cx + 14,
            y + 6,
            300,
            20,
            pal->text_primary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        const char* p0 = cg->win_templates.count > 0
                           ? cg->win_templates.items[ 0 ]
                           : ( cg->reg_templates.count > 0 ? cg->reg_templates.items[ 0 ] : "" );
        char        disp_p0[ SV_MAX_PATH ];
        if ( sv_strncasecmp ( p0, "{{p|userprofile/documents}}", 27 ) == 0 )
            snprintf ( disp_p0, sizeof ( disp_p0 ), "~\\Documents%s", p0 + 27 );
        else if ( sv_strncasecmp ( p0, "{{p|userprofile/appdata/locallow}}", 34 ) == 0 )
            snprintf ( disp_p0, sizeof ( disp_p0 ), "~\\AppData\\LocalLow%s", p0 + 34 );
        else if ( sv_strncasecmp ( p0, "{{p|userprofile}}", 17 ) == 0 )
            snprintf ( disp_p0, sizeof ( disp_p0 ), "~%s", p0 + 17 );
        else if ( sv_strncasecmp ( p0, "{{p|appdata}}", 13 ) == 0 )
            snprintf ( disp_p0, sizeof ( disp_p0 ), "%%APPDATA%%%s", p0 + 13 );
        else if ( sv_strncasecmp ( p0, "{{p|localappdata}}", 18 ) == 0 )
            snprintf ( disp_p0, sizeof ( disp_p0 ), "%%LOCALAPPDATA%%%s", p0 + 18 );
        else
            sv_strlcpy ( disp_p0, p0, sizeof ( disp_p0 ) );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_caption,
            disp_p0,
            cx + 14,
            y + 28,
            cw - 130,
            18,
            pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        float w_del = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_HIST_DELETE ), 20.0f, 68.0f );
        draw_button (
            pal,
            cx + cw - w_del - 22.0f,
            y + 12,
            w_del,
            28,
            sv_tr ( STR_HIST_DELETE ),
            false,
            true,
            ACT_DEL_CUSTOM_GAME,
            (int) i,
            nullptr
        );
        y += 62.0f;
    }

    ui_pop_clip ( &g_app.ren );
    clip_hits_range ( custom_hit_start, cx, clip_top, cw, ch - 38.0f );
    g_app.content_h[ TAB_CUSTOM ] = ( y + g_app.scroll_y[ TAB_CUSTOM ] ) - ( cy + 44.0f ) + 20.0f;
}

static void draw_progress_bar_line (
    const UiPalette* pal,
    float            x,
    float            y,
    float            w,
    float            h,
    float            ratio,
    D2D1_COLOR_F     fill_col
)
{
    if ( ratio < 0.0f )
        ratio = 0.0f;
    if ( ratio > 1.0f )
        ratio = 1.0f;
    float        rad   = h * 0.5f;
    D2D1_COLOR_F track = fill_col;
    track.a            = pal->is_dark ? 0.16f : 0.13f;
    ui_fill_round_rect ( &g_app.ren, x, y, w, h, rad, track );
    if ( ratio > 0.0f )
    {
        float fw = w * ratio;
        if ( fw < h )
            fw = h;
        ui_fill_round_rect ( &g_app.ren, x, y, fw, h, rad, fill_col );
    }
}

static D2D1_COLOR_F cloud_progress_color ( const UiPalette* pal, SvCloudProvider provider )
{
    // Use a facet of the corresponding icon, with a deeper shade on light cards.
    switch ( provider )
    {
    case SV_CLOUD_GDRIVE:
        return pal->is_dark ? (D2D1_COLOR_F) { 0.000f, 0.675f, 0.278f, 1.0f }
                            : (D2D1_COLOR_F) { 0.000f, 0.514f, 0.176f, 1.0f };
    case SV_CLOUD_ONEDRIVE:
        return pal->is_dark ? (D2D1_COLOR_F) { 0.157f, 0.659f, 0.918f, 1.0f }
                            : (D2D1_COLOR_F) { 0.000f, 0.471f, 0.831f, 1.0f };
    case SV_CLOUD_WEBDAV:
        return pal->is_dark ? (D2D1_COLOR_F) { 0.706f, 0.627f, 1.0f, 1.0f }
                            : (D2D1_COLOR_F) { 0.529f, 0.392f, 0.722f, 1.0f };
    case SV_CLOUD_RCLONE:
        return pal->is_dark ? (D2D1_COLOR_F) { 0.212f, 0.761f, 0.835f, 1.0f }
                            : (D2D1_COLOR_F) { 0.082f, 0.565f, 0.659f, 1.0f };
    default:
        return pal->accent;
    }
}

static void draw_cloud_progress (
    const UiPalette*      pal,
    const SvProgressInfo* p,
    SvCloudProvider       provider,
    float                 x,
    float                 y,
    float                 w
)
{
    if ( p->provider != provider || !p->provider_active || p->provider_total <= 0 )
        return;
    float ratio = (float) p->provider_done / (float) p->provider_total;
    draw_progress_bar_line ( pal, x + 8.0f, y + 1.0f, w - 16.0f, 3.0f, ratio, cloud_progress_color ( pal, provider ) );
}

typedef enum ProviderIconKind
{
    PROV_ICON_GDRIVE   = 0,
    PROV_ICON_ONEDRIVE = 1,
    PROV_ICON_WEBDAV   = 2,
    PROV_ICON_RCLONE   = 3,
} ProviderIconKind;

static void draw_provider_icon_box ( float x, float y, bool enabled, ProviderIconKind kind )
{
    if ( kind == PROV_ICON_GDRIVE || kind == PROV_ICON_ONEDRIVE )
    {
        bool         dark     = ui_app_is_dark ();
        D2D1_COLOR_F tile_bg  = dark ? (D2D1_COLOR_F) { 1.0f, 1.0f, 1.0f, enabled ? 0.085f : 0.045f }
                                     : (D2D1_COLOR_F) { 1.0f, 1.0f, 1.0f, enabled ? 0.96f : 0.72f };
        D2D1_COLOR_F tile_brd = dark ? (D2D1_COLOR_F) { 1.0f, 1.0f, 1.0f, enabled ? 0.14f : 0.07f }
                                     : (D2D1_COLOR_F) { 0.0f, 0.0f, 0.0f, enabled ? 0.09f : 0.05f };
        ui_fill_round_rect ( &g_app.ren, x, y, 40.0f, 40.0f, 9.0f, tile_bg );
        ui_draw_round_rect ( &g_app.ren, x, y, 40.0f, 40.0f, 9.0f, tile_brd, 1.0f );
        float alpha = enabled ? 1.0f : 0.42f;
        if ( kind == PROV_ICON_GDRIVE )
        {
            ui_draw_gdrive_logo ( &g_app.ren, x + 20.0f, y + 20.0f, 24.0f, alpha );
        }
        else
        {
            ui_draw_onedrive_logo ( &g_app.ren, x + 20.0f, y + 20.0f, 26.0f, alpha );
        }
        return;
    }
    if ( kind == PROV_ICON_RCLONE )
    {
        D2D1_COLOR_F g0 =
            enabled ? (D2D1_COLOR_F) { 0.082f, 0.565f, 0.659f, 1.0f } : (D2D1_COLOR_F) { 0.54f, 0.54f, 0.56f, 0.85f };
        D2D1_COLOR_F g1 =
            enabled ? (D2D1_COLOR_F) { 0.212f, 0.761f, 0.835f, 1.0f } : (D2D1_COLOR_F) { 0.39f, 0.39f, 0.41f, 0.85f };
        ui_fill_linear_gradient_round_rect ( &g_app.ren, x, y, 40.0f, 40.0f, 9.0f, x, y, x + 40.0f, y + 40.0f, g0, g1 );
        D2D1_COLOR_F white = { 1.0f, 1.0f, 1.0f, enabled ? 0.98f : 0.78f };
        ui_draw_icon ( &g_app.ren, 0xE895, x, y, 40.0f, 40.0f, white );
        return;
    }
    D2D1_COLOR_F g0 =
        enabled ? (D2D1_COLOR_F) { 0.529f, 0.392f, 0.722f, 1.0f } : (D2D1_COLOR_F) { 0.54f, 0.54f, 0.56f, 0.85f };
    D2D1_COLOR_F g1 =
        enabled ? (D2D1_COLOR_F) { 0.706f, 0.627f, 1.0f, 1.0f } : (D2D1_COLOR_F) { 0.39f, 0.39f, 0.41f, 0.85f };
    ui_fill_linear_gradient_round_rect ( &g_app.ren, x, y, 40.0f, 40.0f, 9.0f, x, y, x + 40.0f, y + 40.0f, g0, g1 );
    D2D1_COLOR_F white = { 1.0f, 1.0f, 1.0f, enabled ? 0.98f : 0.78f };
    ui_draw_server_vector ( &g_app.ren, x + 20.0f, y + 20.0f, white );
}

static void sync_auto_backup_derived_flags ( void )
{
    g_app.cfg.monitor_enabled =
        g_app.cfg.auto_backup_enabled && ( g_app.cfg.auto_backup_mode == SV_AUTO_BACKUP_IMMEDIATE );
    g_app.cfg.scheduled_sync_enabled =
        g_app.cfg.auto_backup_enabled && ( g_app.cfg.auto_backup_mode == SV_AUTO_BACKUP_SCHEDULED );
}

static float draw_cloud_mode_seg ( const UiPalette* pal, float right_edge_x, float y, bool is_local, HitAction act )
{
    const char* lbl_web = sv_tr ( STR_CLOUD_MODE_WEB_OAUTH );
    const char* lbl_dsk = sv_tr ( STR_CLOUD_STATUS_LOCAL_APP );
    float       half    = fmaxf (
        ui_btn_w ( g_app.ren.tf_caption_bold, lbl_web, 18.0f, 64.0f ),
        ui_btn_w ( g_app.ren.tf_caption_bold, lbl_dsk, 18.0f, 72.0f )
    );
    float        seg_w  = half * 2.0f + 4.0f;
    float        seg_h  = 26.0f;
    float        seg_x  = right_edge_x - seg_w;
    D2D1_COLOR_F seg_bg = pal->is_dark ? (D2D1_COLOR_F) { 1, 1, 1, 0.045f } : (D2D1_COLOR_F) { 0, 0, 0, 0.045f };
    ui_fill_round_rect ( &g_app.ren, seg_x, y, seg_w, seg_h, 6.0f, seg_bg );
    ui_draw_round_rect ( &g_app.ren, seg_x, y, seg_w, seg_h, 6.0f, pal->layer_border, 1.0f );

    float        tx       = seg_x + 2.0f + ( is_local ? half : 0.0f );
    D2D1_COLOR_F thumb_bg = pal->is_dark ? (D2D1_COLOR_F) { 1, 1, 1, 0.12f } : (D2D1_COLOR_F) { 1, 1, 1, 0.96f };
    ui_fill_round_rect ( &g_app.ren, tx, y + 2.0f, half, seg_h - 4.0f, 4.0f, thumb_bg );
    if ( !pal->is_dark )
    {
        ui_draw_round_rect ( &g_app.ren, tx, y + 2.0f, half, seg_h - 4.0f, 4.0f, pal->card_border, 0.8f );
    }
    ui_draw_text (
        &g_app.ren,
        !is_local ? g_app.ren.tf_caption_bold : g_app.ren.tf_caption,
        lbl_web,
        seg_x + 2.0f,
        y,
        half,
        seg_h,
        !is_local ? pal->accent : pal->text_secondary,
        DWRITE_TEXT_ALIGNMENT_CENTER,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    ui_draw_text (
        &g_app.ren,
        is_local ? g_app.ren.tf_caption_bold : g_app.ren.tf_caption,
        lbl_dsk,
        seg_x + 2.0f + half,
        y,
        half,
        seg_h,
        is_local ? pal->success : pal->text_secondary,
        DWRITE_TEXT_ALIGNMENT_CENTER,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    add_hit ( seg_x, y, half + 2.0f, seg_h, act, 0, nullptr );
    add_hit ( seg_x + half + 2.0f, y, half + 2.0f, seg_h, act, 1, nullptr );
    return seg_w;
}

static void draw_tab_cloud (
    const UiPalette*      pal,
    float                 cx,
    float                 cy,
    float                 cw,
    float                 ch,
    const SvProgressInfo* progress
)
{
    anim_sync_cloud_targets ();

    // Centered max-width 880px container (Win11 Fluent spacious layout)
    float max_w = 880.0f;
    float bx    = cx;
    float bw    = cw - 8.0f;
    if ( bw > max_w )
    {
        bx = cx + ( bw - max_w ) * 0.5f;
        bw = max_w;
    }

    bool busy           = InterlockedCompareExchange ( &g_app.batch_sync_active, 0, 0 ) > 0;
    int  enabled_clouds = anim_enabled_cloud_count ();
    bool download_only  = ( g_app.cfg.sync_mode == SV_SYNC_DOWNLOAD_ONLY );

    // ------------------------------------------------------------------
    // 1. Page Header: Title + Segmented Mode Control + Single Primary CTA
    // ------------------------------------------------------------------
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_page_title,
        sv_tr ( STR_CLOUD_TITLE ),
        bx,
        cy,
        320.0f,
        38.0f,
        pal->text_primary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );

    const char* top_act_lbl = ( g_app.cfg.sync_mode == SV_SYNC_INCREMENTAL )
                                ? sv_tr ( STR_CLOUD_UPLOAD_ALL )
                                : ( ( g_app.cfg.sync_mode == SV_SYNC_DOWNLOAD_ONLY ) ? sv_tr ( STR_CLOUD_DOWNLOAD_ALL )
                                                                                     : sv_tr ( STR_CLOUD_SYNC_ALL ) );
    wchar_t     top_icon    = busy ? 0xE895
                                   : ( ( g_app.cfg.sync_mode == SV_SYNC_INCREMENTAL )
                                             ? 0xE898
                                             : ( ( g_app.cfg.sync_mode == SV_SYNC_DOWNLOAD_ONLY ) ? 0xE896 : 0xE895 ) );
    float       cta_w       = ui_icon_btn_w ( g_app.ren.tf_body_bold, top_act_lbl, 124.0f );
    float       cta_x       = bx + bw - cta_w;
    draw_button_ex (
        pal,
        cta_x,
        cy + 3.0f,
        cta_w,
        32.0f,
        top_act_lbl,
        top_icon,
        busy ? g_app.anim.sync_spin_deg : 0.0f,
        1.0f,
        false,
        false,
        ACT_SYNC_ALL_NOW,
        0,
        nullptr
    );

    // Animated 3-Way Segmented Control: [ 仅上传 | 仅下载 | 双向同步 ]
    const char* seg0_lbl = sv_tr ( STR_CLOUD_MODE_UPLOAD );
    const char* seg1_lbl = sv_tr ( STR_CLOUD_MODE_DOWNLOAD );
    const char* seg2_lbl = sv_tr ( STR_CLOUD_MODE_BIDIR );
    float       seg_item = fmaxf (
        ui_btn_w ( g_app.ren.tf_body_bold, seg0_lbl, 20.0f, 76.0f ),
        fmaxf (
            ui_btn_w ( g_app.ren.tf_body_bold, seg1_lbl, 20.0f, 76.0f ),
            ui_btn_w ( g_app.ren.tf_body_bold, seg2_lbl, 20.0f, 76.0f )
        )
    );
    float        seg_w = seg_item * 3.0f + 4.0f, seg_h = 32.0f;
    float        seg_x  = cta_x - seg_w - 10.0f;
    float        seg_y  = cy + 3.0f;
    D2D1_COLOR_F seg_bg = pal->is_dark ? (D2D1_COLOR_F) { 1, 1, 1, 0.045f } : (D2D1_COLOR_F) { 0, 0, 0, 0.045f };
    ui_fill_round_rect ( &g_app.ren, seg_x, seg_y, seg_w, seg_h, 6.0f, seg_bg );
    ui_draw_round_rect ( &g_app.ren, seg_x, seg_y, seg_w, seg_h, 6.0f, pal->layer_border, 1.0f );

    float sp = g_app.anim.seg_pos;
    if ( sp < 0.0f )
        sp = 0.0f;
    if ( sp > 2.0f )
        sp = 2.0f;
    float        thumb_x  = seg_x + 2.0f + sp * seg_item;
    D2D1_COLOR_F thumb_bg = pal->is_dark ? (D2D1_COLOR_F) { 1, 1, 1, 0.12f } : (D2D1_COLOR_F) { 1, 1, 1, 0.96f };
    ui_fill_round_rect ( &g_app.ren, thumb_x, seg_y + 2.0f, seg_item, seg_h - 4.0f, 4.0f, thumb_bg );
    if ( !pal->is_dark )
    {
        ui_draw_round_rect ( &g_app.ren, thumb_x, seg_y + 2.0f, seg_item, seg_h - 4.0f, 4.0f, pal->card_border, 0.8f );
    }

    float w0 = fmaxf ( 0.0f, 1.0f - fabsf ( sp - 0.0f ) );
    float w1 = fmaxf ( 0.0f, 1.0f - fabsf ( sp - 1.0f ) );
    float w2 = fmaxf ( 0.0f, 1.0f - fabsf ( sp - 2.0f ) );
    ui_draw_text (
        &g_app.ren,
        w0 > 0.5f ? g_app.ren.tf_body_bold : g_app.ren.tf_body,
        seg0_lbl,
        seg_x + 2.0f,
        seg_y,
        seg_item,
        seg_h,
        ui_lerp_color ( pal->text_secondary, pal->text_primary, w0 ),
        DWRITE_TEXT_ALIGNMENT_CENTER,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    ui_draw_text (
        &g_app.ren,
        w1 > 0.5f ? g_app.ren.tf_body_bold : g_app.ren.tf_body,
        seg1_lbl,
        seg_x + 2.0f + seg_item,
        seg_y,
        seg_item,
        seg_h,
        ui_lerp_color ( pal->text_secondary, pal->text_primary, w1 ),
        DWRITE_TEXT_ALIGNMENT_CENTER,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    ui_draw_text (
        &g_app.ren,
        w2 > 0.5f ? g_app.ren.tf_body_bold : g_app.ren.tf_body,
        seg2_lbl,
        seg_x + 2.0f + seg_item * 2.0f,
        seg_y,
        seg_item,
        seg_h,
        ui_lerp_color ( pal->text_secondary, pal->text_primary, w2 ),
        DWRITE_TEXT_ALIGNMENT_CENTER,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    add_hit ( seg_x, seg_y, seg_item + 2.0f, seg_h, ACT_SET_SYNC_MODE, SV_SYNC_INCREMENTAL, nullptr );
    add_hit ( seg_x + 2.0f + seg_item, seg_y, seg_item, seg_h, ACT_SET_SYNC_MODE, SV_SYNC_DOWNLOAD_ONLY, nullptr );
    add_hit (
        seg_x + 2.0f + seg_item * 2.0f,
        seg_y,
        seg_item + 2.0f,
        seg_h,
        ACT_SET_SYNC_MODE,
        SV_SYNC_BIDIRECTIONAL,
        nullptr
    );

    int   cloud_hit_start             = g_app.hit_count;
    float clip_top                    = cy + 48.0f;
    float clip_h                      = ch - 48.0f;
    g_app.tab_viewport_h[ TAB_CLOUD ] = clip_h;
    ui_push_clip ( &g_app.ren, cx - 4.0f, clip_top, cw + 8.0f, clip_h );

    float y     = clip_top + 4.0f - g_app.scroll_y[ TAB_CLOUD ];
    float col_x = bx + 20.0f + 56.0f;
    float col_w = bw - 20.0f - 56.0f - 20.0f;

    // ------------------------------------------------------------------
    // 2. Hero Overview Card (96px, Dynamic Route Pills — ZERO truncation!)
    // ------------------------------------------------------------------
    float        hero_h   = 96.0f;
    D2D1_COLOR_F hero_c0  = pal->accent;
    D2D1_COLOR_F hero_c1  = pal->accent;
    hero_c0.a             = pal->is_dark ? 0.14f : 0.10f;
    hero_c1.a             = pal->is_dark ? 0.03f : 0.02f;
    D2D1_COLOR_F hero_brd = pal->accent;
    hero_brd.a            = pal->is_dark ? 0.22f : 0.18f;
    ui_fill_linear_gradient_round_rect ( &g_app.ren, bx, y, bw, hero_h, 8.0f, bx, y, bx + bw, y, hero_c0, hero_c1 );
    ui_draw_round_rect ( &g_app.ren, bx, y, bw, hero_h, 8.0f, hero_brd, 1.0f );

    float ring_cx = bx + 20.0f + 28.0f;
    float ring_cy = y + hero_h * 0.5f;
    ui_draw_ring_progress (
        &g_app.ren,
        ring_cx,
        ring_cy,
        24.0f,
        4.5f,
        g_app.anim.hero_ring,
        pal->divider,
        pal->accent
    );
    char ring_txt[ 16 ];
    snprintf ( ring_txt, sizeof ( ring_txt ), "%d/4", enabled_clouds );
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_heading,
        ring_txt,
        ring_cx - 22.0f,
        ring_cy - 12.0f,
        44.0f,
        24.0f,
        pal->text_primary,
        DWRITE_TEXT_ALIGNMENT_CENTER,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );

    char hero_title[ 128 ];
    snprintf (
        hero_title,
        sizeof ( hero_title ),
        "%s · %d/4",
        enabled_clouds > 0 ? sv_tr ( STR_CLOUD_HERO_ALL_OK ) : sv_tr ( STR_CLOUD_HERO_DISABLED ),
        enabled_clouds
    );
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_hero_title,
        hero_title,
        bx + 92.0f,
        y + 14.0f,
        bw - 180.0f,
        24.0f,
        pal->text_primary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );

    const char* hero_sub = download_only                                ? sv_tr ( STR_CLOUD_DOWNLOAD_HINT )
                         : g_app.cfg.sync_mode == SV_SYNC_BIDIRECTIONAL ? sv_tr ( STR_CLOUD_BIDIR_NEWEST_HINT )
                                                                        : sv_tr ( STR_CLOUD_HERO_SUB );
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_caption,
        hero_sub,
        bx + 92.0f,
        y + 39.0f,
        bw - 180.0f,
        18.0f,
        ( g_app.cfg.sync_mode == SV_SYNC_BIDIRECTIONAL || g_app.cfg.sync_mode == SV_SYNC_DOWNLOAD_ONLY )
            ? pal->accent
            : pal->text_secondary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );

    // Dynamic Route Pills (width measured via DirectWrite — never clips!)
    float px          = bx + 92.0f;
    float py          = y + 63.0f;
    bool  gd_oauth_ok = ( g_app.cfg.gdrive.refresh_token[ 0 ] != '\0' || g_app.cfg.gdrive.access_token[ 0 ] != '\0' );
    bool  od_oauth_ok =
        ( g_app.cfg.onedrive.refresh_token[ 0 ] != '\0' || g_app.cfg.onedrive.access_token[ 0 ] != '\0' );
    bool gd_local =
        !g_app.cfg.gdrive.force_api_mode && g_app.cfg.gdrive.use_local_sync && g_app.cfg.gdrive.local_sync_dir[ 0 ];
    bool od_local    = !g_app.cfg.onedrive.force_api_mode && g_app.cfg.onedrive.use_local_sync
                    && g_app.cfg.onedrive.local_sync_dir[ 0 ];
    int  pills_drawn = 0;
    if ( g_app.cfg.gdrive.enabled )
    {
        char t[ 96 ];
        snprintf (
            t,
            sizeof ( t ),
            "Google Drive → %s",
            gd_local ? sv_tr ( STR_CLOUD_STATUS_LOCAL_APP ) : sv_tr ( STR_CLOUD_MODE_WEB_OAUTH )
        );
        float pw = ui_btn_w ( g_app.ren.tf_caption_bold, t, 20.0f, 110.0f );
        draw_badge ( pal, px, py, pw, 20.0f, t, pal->text_secondary, pal->neutral_pill_bg );
        px += pw + 8.0f;
        ++pills_drawn;
    }
    if ( g_app.cfg.onedrive.enabled )
    {
        char t[ 96 ];
        snprintf (
            t,
            sizeof ( t ),
            "OneDrive → %s",
            od_local ? sv_tr ( STR_CLOUD_STATUS_LOCAL_APP ) : sv_tr ( STR_CLOUD_MODE_WEB_OAUTH )
        );
        float pw = ui_btn_w ( g_app.ren.tf_caption_bold, t, 20.0f, 110.0f );
        draw_badge ( pal, px, py, pw, 20.0f, t, pal->text_secondary, pal->neutral_pill_bg );
        px += pw + 8.0f;
        ++pills_drawn;
    }
    if ( g_app.cfg.webdav.enabled )
    {
        const char* t  = "WebDAV";
        float       pw = ui_btn_w ( g_app.ren.tf_caption_bold, t, 20.0f, 68.0f );
        draw_badge ( pal, px, py, pw, 20.0f, t, pal->text_secondary, pal->neutral_pill_bg );
        px += pw + 8.0f;
        ++pills_drawn;
    }
    if ( g_app.cfg.rclone.enabled )
    {
        char t[ 96 ];
        if ( g_app.cfg.rclone.remote[ 0 ] )
            snprintf ( t, sizeof ( t ), "rclone → %.40s", g_app.cfg.rclone.remote );
        else
            sv_strlcpy ( t, "rclone", sizeof ( t ) );
        float pw = ui_btn_w ( g_app.ren.tf_caption_bold, t, 20.0f, 68.0f );
        draw_badge ( pal, px, py, pw, 20.0f, t, pal->text_secondary, pal->neutral_pill_bg );
        px += pw + 8.0f;
        ++pills_drawn;
    }
    if ( pills_drawn == 0 )
    {
        const char* t  = sv_tr ( STR_CLOUD_HERO_DISABLED );
        float       pw = ui_btn_w ( g_app.ren.tf_caption_bold, t, 20.0f, 140.0f );
        draw_badge ( pal, px, py, pw, 20.0f, t, pal->text_tertiary, pal->neutral_pill_bg );
    }

    draw_toggle (
        pal,
        bx + bw - 60.0f,
        y + ( hero_h - 20.0f ) * 0.5f,
        g_app.cfg.redundant_cloud_backup,
        ACT_TOGGLE_REDUNDANT_CLOUD,
        0,
        nullptr
    );
    y += hero_h + 14.0f;

    // ------------------------------------------------------------------
    // 2b. Unified Automatic Backup Policy Card (Immediate vs Scheduled)
    // ------------------------------------------------------------------
    {
        float en_t = g_app.anim.auto_bk_en;
        if ( en_t < 0.0f )
            en_t = 0.0f;
        if ( en_t > 1.0f )
            en_t = 1.0f;
        float sch_t = g_app.anim.sched_en;
        if ( sch_t < 0.0f )
            sch_t = 0.0f;
        if ( sch_t > 1.0f )
            sch_t = 1.0f;
        float base_h      = 68.0f;
        float mode_row_h  = 48.0f;
        float sched_row_h = 50.0f;
        float card_h      = base_h + en_t * ( mode_row_h + sch_t * sched_row_h );

        bool is_sched = ( g_app.cfg.auto_backup_mode == SV_AUTO_BACKUP_SCHEDULED );
        bool abk_on   = g_app.cfg.auto_backup_enabled;

        ui_fill_round_rect ( &g_app.ren, bx, y, bw, card_h, 8.0f, pal->card_bg );
        ui_draw_round_rect ( &g_app.ren, bx, y, bw, card_h, 8.0f, pal->card_border, 1.0f );

        // 40x40 Icon tile (lightning for immediate, clock for scheduled)
        D2D1_COLOR_F tile_bg = abk_on ? pal->badge_bg : pal->neutral_pill_bg;
        D2D1_COLOR_F tile_fg = abk_on ? pal->accent : pal->text_secondary;
        ui_fill_round_rect ( &g_app.ren, bx + 20.0f, y + 14.0f, 40.0f, 40.0f, 9.0f, tile_bg );
        ui_draw_icon ( &g_app.ren, is_sched ? 0xE823 : 0xE945, bx + 20.0f, y + 14.0f, 40.0f, 40.0f, tile_fg );

        const char* stitle   = sv_tr ( STR_AUTO_BK_TITLE );
        float       stitle_w = ui_btn_w ( g_app.ren.tf_heading, stitle, 10.0f, 108.0f );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_heading,
            stitle,
            col_x,
            y + 14.0f,
            stitle_w,
            22.0f,
            abk_on ? pal->text_primary : pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );

        // Live status pill
        char spill[ 128 ] = "";
        if ( !abk_on )
        {
            sv_strlcpy ( spill, sv_tr ( STR_CLOUD_STATUS_DISABLED ), sizeof ( spill ) );
            float pw = ui_btn_w ( g_app.ren.tf_caption_bold, spill, 24.0f, 68.0f );
            draw_status_pill (
                pal,
                col_x + stitle_w + 4.0f,
                y + 15.0f,
                pw,
                20.0f,
                spill,
                pal->text_tertiary,
                pal->text_secondary,
                pal->neutral_pill_bg
            );
        }
        else if ( !is_sched )
        {
            sv_strlcpy (
                spill,
                enabled_clouds > 0 && g_app.cfg.auto_sync_after_backup ? sv_tr ( STR_AUTO_BK_PILL_IMM )
                                                                       : sv_tr ( STR_AUTO_BK_PILL_IMM_LOCAL ),
                sizeof ( spill )
            );
            float pw = ui_btn_w ( g_app.ren.tf_caption_bold, spill, 24.0f, 110.0f );
            draw_status_pill (
                pal,
                col_x + stitle_w + 4.0f,
                y + 15.0f,
                pw,
                20.0f,
                spill,
                pal->success,
                pal->success,
                pal->success_bg
            );
        }
        else
        {
            uint64_t nxt           = sv_schedule_next_run_unix ( &g_app.cfg, sv_now_unix_sec () );
            char     next_hm[ 16 ] = "--:--";
            if ( nxt > 0 )
            {
                time_t    tt = (time_t) nxt;
                struct tm lt = { 0 };
                if ( localtime_s ( &lt, &tt ) == 0 )
                {
                    snprintf ( next_hm, sizeof ( next_hm ), "%02d:%02d", lt.tm_hour, lt.tm_min );
                }
            }
            if ( g_app.cfg.scheduled_type == SV_SCHED_TYPE_DAILY_AT )
            {
                snprintf (
                    spill,
                    sizeof ( spill ),
                    "%s %02d:%02d · %s %s",
                    sv_tr ( STR_SCHED_DAILY_AT ),
                    g_app.cfg.scheduled_hour,
                    g_app.cfg.scheduled_minute,
                    sv_tr ( STR_SCHED_NEXT ),
                    next_hm
                );
            }
            else
            {
                const char* ilbl = nullptr;
                switch ( g_app.cfg.scheduled_interval_min )
                {
                case 15:
                    ilbl = sv_tr ( STR_SCHED_INT_15M );
                    break;
                case 30:
                    ilbl = sv_tr ( STR_SCHED_INT_30M );
                    break;
                case 60:
                    ilbl = sv_tr ( STR_SCHED_INT_1H );
                    break;
                case 120:
                    ilbl = sv_tr ( STR_SCHED_INT_2H );
                    break;
                case 240:
                    ilbl = sv_tr ( STR_SCHED_INT_4H );
                    break;
                case 360:
                    ilbl = sv_tr ( STR_SCHED_INT_6H );
                    break;
                case 720:
                    ilbl = sv_tr ( STR_SCHED_INT_12H );
                    break;
                case 1440:
                    ilbl = sv_tr ( STR_SCHED_INT_24H );
                    break;
                default:
                    break;
                }
                if ( ilbl )
                    snprintf ( spill, sizeof ( spill ), "%s · %s %s", ilbl, sv_tr ( STR_SCHED_NEXT ), next_hm );
                else
                    snprintf (
                        spill,
                        sizeof ( spill ),
                        "%d min · %s %s",
                        g_app.cfg.scheduled_interval_min,
                        sv_tr ( STR_SCHED_NEXT ),
                        next_hm
                    );
            }
            float pw = ui_btn_w ( g_app.ren.tf_caption_bold, spill, 24.0f, 110.0f );
            draw_status_pill (
                pal,
                col_x + stitle_w + 4.0f,
                y + 15.0f,
                pw,
                20.0f,
                spill,
                pal->success,
                pal->success,
                pal->success_bg
            );
        }

        // Subtitle
        char sub_line[ 256 ];
        if ( !is_sched )
        {
            sv_strlcpy ( sub_line, sv_tr ( STR_AUTO_BK_SUB_IMM ), sizeof ( sub_line ) );
        }
        else
        {
            const char* act_desc = ( g_app.cfg.scheduled_action == SV_SCHED_CLOUD_SYNC_BIDIR )
                                     ? sv_tr ( STR_SCHED_ACT_BIDIR )
                                     : ( g_app.cfg.scheduled_action == SV_SCHED_CLOUD_UPLOAD_ONLY
                                               ? sv_tr ( STR_SCHED_ACT_UP_ONLY )
                                               : ( g_app.cfg.scheduled_action == SV_SCHED_CLOUD_DOWNLOAD_ONLY
                                                         ? sv_tr ( STR_SCHED_ACT_CLOUD_DL )
                                                         : sv_tr ( STR_SCHED_ACT_BACKUP_UP ) ) );
            snprintf ( sub_line, sizeof ( sub_line ), "%s · %s", sv_tr ( STR_AUTO_BK_SUB_SCHED ), act_desc );
        }
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_caption,
            sub_line,
            col_x,
            y + 38.0f,
            fmaxf ( 120.0f, col_w - 80.0f ),
            18.0f,
            pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );

        // Master toggle
        draw_toggle ( pal, bx + bw - 60.0f, y + 24.0f, abk_on, ACT_TOGGLE_AUTO_BACKUP, 0, nullptr );

        // Collapsible Row 1 (Mode switch + right action/status) & Row 2 (Schedule controls)
        if ( en_t > 0.02f )
        {
            ui_push_clip ( &g_app.ren, bx, y + base_h - 1.0f, bw, card_h - base_h + 1.0f );
            float r1_y = y + base_h;
            ui_draw_line ( &g_app.ren, bx + 20.0f, r1_y, bx + bw - 20.0f, r1_y, pal->divider, 1.0f );
            float m_ctrl_y = r1_y + 9.0f;

            // Spring-animated 2-way mode switch: [ Immediate | Scheduled ]
            const char* m0_lbl = sv_tr ( STR_AUTO_BK_MODE_IMM );
            const char* m1_lbl = sv_tr ( STR_AUTO_BK_MODE_SCHED );
            float       m_half = fmaxf (
                ui_btn_w ( g_app.ren.tf_body_bold, m0_lbl, 24.0f, 118.0f ),
                ui_btn_w ( g_app.ren.tf_body_bold, m1_lbl, 24.0f, 108.0f )
            );
            float        m_seg_w = m_half * 2.0f + 4.0f;
            float        m_seg_x = col_x;
            D2D1_COLOR_F mseg_bg =
                pal->is_dark ? (D2D1_COLOR_F) { 1, 1, 1, 0.045f } : (D2D1_COLOR_F) { 0, 0, 0, 0.045f };
            ui_fill_round_rect ( &g_app.ren, m_seg_x, m_ctrl_y, m_seg_w, 30.0f, 6.0f, mseg_bg );
            ui_draw_round_rect ( &g_app.ren, m_seg_x, m_ctrl_y, m_seg_w, 30.0f, 6.0f, pal->layer_border, 1.0f );
            float amp = g_app.anim.auto_mode_pos;
            if ( amp < 0.0f )
                amp = 0.0f;
            if ( amp > 1.0f )
                amp = 1.0f;
            float        m_thumb_x = m_seg_x + 2.0f + amp * m_half;
            D2D1_COLOR_F m_thumb_bg =
                pal->is_dark ? (D2D1_COLOR_F) { 1, 1, 1, 0.12f } : (D2D1_COLOR_F) { 1, 1, 1, 0.96f };
            ui_fill_round_rect ( &g_app.ren, m_thumb_x, m_ctrl_y + 2.0f, m_half, 26.0f, 4.0f, m_thumb_bg );
            if ( !pal->is_dark )
            {
                ui_draw_round_rect (
                    &g_app.ren,
                    m_thumb_x,
                    m_ctrl_y + 2.0f,
                    m_half,
                    26.0f,
                    4.0f,
                    pal->card_border,
                    0.8f
                );
            }
            ui_draw_text (
                &g_app.ren,
                amp < 0.5f ? g_app.ren.tf_body_bold : g_app.ren.tf_body,
                m0_lbl,
                m_seg_x + 2.0f,
                m_ctrl_y,
                m_half,
                30.0f,
                ui_lerp_color ( pal->text_primary, pal->text_secondary, amp ),
                DWRITE_TEXT_ALIGNMENT_CENTER,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );
            ui_draw_text (
                &g_app.ren,
                amp >= 0.5f ? g_app.ren.tf_body_bold : g_app.ren.tf_body,
                m1_lbl,
                m_seg_x + 2.0f + m_half,
                m_ctrl_y,
                m_half,
                30.0f,
                ui_lerp_color ( pal->text_secondary, pal->text_primary, amp ),
                DWRITE_TEXT_ALIGNMENT_CENTER,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );
            add_hit (
                m_seg_x,
                m_ctrl_y,
                m_half + 2.0f,
                30.0f,
                ACT_SET_AUTO_BACKUP_MODE,
                SV_AUTO_BACKUP_IMMEDIATE,
                nullptr
            );
            add_hit (
                m_seg_x + m_half + 2.0f,
                m_ctrl_y,
                m_half + 2.0f,
                30.0f,
                ACT_SET_AUTO_BACKUP_MODE,
                SV_AUTO_BACKUP_SCHEDULED,
                nullptr
            );

            // Right control on Row 1
            if ( is_sched )
            {
                const char* run_lbl = sv_tr ( STR_SCHED_RUN_NOW );
                float       w_run   = ui_icon_btn_w ( g_app.ren.tf_body, run_lbl, 102.0f );
                draw_button_ex (
                    pal,
                    bx + bw - 20.0f - w_run,
                    m_ctrl_y,
                    w_run,
                    30.0f,
                    run_lbl,
                    0xE768,
                    0.0f,
                    0.0f,
                    false,
                    false,
                    ACT_RUN_SCHED_NOW,
                    0,
                    nullptr
                );
            }
            else if ( !g_app.agent_status.connected )
            {
                const char* st_lbl = sv_tr ( STR_SET_AGENT_START );
                float       w_st   = ui_btn_w ( g_app.ren.tf_body, st_lbl, 24.0f, 110.0f );
                draw_button (
                    pal,
                    bx + bw - 20.0f - w_st,
                    m_ctrl_y,
                    w_st,
                    30.0f,
                    st_lbl,
                    true,
                    false,
                    ACT_AGENT_START_STOP,
                    0,
                    nullptr
                );
            }
            else if ( g_app.agent_status.paused )
            {
                const char* rs_lbl = sv_tr ( STR_SET_AGENT_RESUME );
                float       w_rs   = ui_btn_w ( g_app.ren.tf_body, rs_lbl, 24.0f, 96.0f );
                draw_button (
                    pal,
                    bx + bw - 20.0f - w_rs,
                    m_ctrl_y,
                    w_rs,
                    30.0f,
                    rs_lbl,
                    false,
                    false,
                    ACT_AGENT_PAUSE_RESUME,
                    0,
                    nullptr
                );
            }
            else
            {
                const char* mon_txt = sv_tr ( STR_AGENT_RUNNING );
                float       pw      = ui_btn_w ( g_app.ren.tf_caption_bold, mon_txt, 26.0f, 96.0f );
                draw_status_pill (
                    pal,
                    bx + bw - 20.0f - pw,
                    m_ctrl_y + 4.0f,
                    pw,
                    22.0f,
                    mon_txt,
                    pal->success,
                    pal->success,
                    pal->success_bg
                );
            }

            // Collapsible Row 2: Schedule configuration (only in SCHEDULED mode)
            if ( sch_t > 0.02f )
            {
                float r2_y = r1_y + mode_row_h;
                ui_push_clip ( &g_app.ren, bx, r2_y - 1.0f, bw, sch_t * sched_row_h + 1.0f );
                ui_draw_line ( &g_app.ren, col_x, r2_y, bx + bw - 20.0f, r2_y, pal->divider, 1.0f );
                float ctrl_y  = r2_y + 10.0f;
                bool  row_vis = ( en_t > 0.65f ) && ( sch_t > 0.65f ) && ( ctrl_y + 30.0f > clip_top )
                             && ( ctrl_y < clip_top + clip_h );

                const char* t0_lbl = sv_tr ( STR_SCHED_BY_INTERVAL );
                const char* t1_lbl = sv_tr ( STR_SCHED_DAILY_AT );
                float       t_half = fmaxf (
                    ui_btn_w ( g_app.ren.tf_body_bold, t0_lbl, 22.0f, 76.0f ),
                    ui_btn_w ( g_app.ren.tf_body_bold, t1_lbl, 22.0f, 76.0f )
                );
                float        t_seg_w = t_half * 2.0f + 4.0f;
                float        t_seg_x = col_x;
                D2D1_COLOR_F tseg_bg =
                    pal->is_dark ? (D2D1_COLOR_F) { 1, 1, 1, 0.045f } : (D2D1_COLOR_F) { 0, 0, 0, 0.045f };
                ui_fill_round_rect ( &g_app.ren, t_seg_x, ctrl_y, t_seg_w, 30.0f, 6.0f, tseg_bg );
                ui_draw_round_rect ( &g_app.ren, t_seg_x, ctrl_y, t_seg_w, 30.0f, 6.0f, pal->layer_border, 1.0f );
                float ssp = g_app.anim.sched_seg_pos;
                if ( ssp < 0.0f )
                    ssp = 0.0f;
                if ( ssp > 1.0f )
                    ssp = 1.0f;
                float        t_thumb_x = t_seg_x + 2.0f + ssp * t_half;
                D2D1_COLOR_F t_thumb_bg =
                    pal->is_dark ? (D2D1_COLOR_F) { 1, 1, 1, 0.12f } : (D2D1_COLOR_F) { 1, 1, 1, 0.96f };
                ui_fill_round_rect ( &g_app.ren, t_thumb_x, ctrl_y + 2.0f, t_half, 26.0f, 4.0f, t_thumb_bg );
                if ( !pal->is_dark )
                {
                    ui_draw_round_rect (
                        &g_app.ren,
                        t_thumb_x,
                        ctrl_y + 2.0f,
                        t_half,
                        26.0f,
                        4.0f,
                        pal->card_border,
                        0.8f
                    );
                }
                ui_draw_text (
                    &g_app.ren,
                    ssp < 0.5f ? g_app.ren.tf_body_bold : g_app.ren.tf_body,
                    t0_lbl,
                    t_seg_x + 2.0f,
                    ctrl_y,
                    t_half,
                    30.0f,
                    ui_lerp_color ( pal->text_primary, pal->text_secondary, ssp ),
                    DWRITE_TEXT_ALIGNMENT_CENTER,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                );
                ui_draw_text (
                    &g_app.ren,
                    ssp >= 0.5f ? g_app.ren.tf_body_bold : g_app.ren.tf_body,
                    t1_lbl,
                    t_seg_x + 2.0f + t_half,
                    ctrl_y,
                    t_half,
                    30.0f,
                    ui_lerp_color ( pal->text_secondary, pal->text_primary, ssp ),
                    DWRITE_TEXT_ALIGNMENT_CENTER,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                );
                add_hit ( t_seg_x, ctrl_y, t_half + 2.0f, 30.0f, ACT_SET_SCHED_TYPE, SV_SCHED_TYPE_INTERVAL, nullptr );
                add_hit (
                    t_seg_x + t_half + 2.0f,
                    ctrl_y,
                    t_half + 2.0f,
                    30.0f,
                    ACT_SET_SCHED_TYPE,
                    SV_SCHED_TYPE_DAILY_AT,
                    nullptr
                );

                float val_x = t_seg_x + t_seg_w + 12.0f;
                if ( g_app.cfg.scheduled_type == SV_SCHED_TYPE_INTERVAL )
                {
                    DropdownItem kIntItems[ 8 ] = {
                        { sv_tr ( STR_SCHED_INT_15M ), 15 },
                        { sv_tr ( STR_SCHED_INT_30M ), 30 },
                        { sv_tr ( STR_SCHED_INT_1H ), 60 },
                        { sv_tr ( STR_SCHED_INT_2H ), 120 },
                        { sv_tr ( STR_SCHED_INT_4H ), 240 },
                        { sv_tr ( STR_SCHED_INT_6H ), 360 },
                        { sv_tr ( STR_SCHED_INT_12H ), 720 },
                        { sv_tr ( STR_SCHED_INT_24H ), 1440 },
                    };
                    char custom_int_lbl[ 32 ] = "";
                    bool in_presets           = false;
                    for ( int k = 0; k < 8; ++k )
                    {
                        if ( kIntItems[ k ].value == g_app.cfg.scheduled_interval_min )
                        {
                            in_presets = true;
                            break;
                        }
                    }
                    if ( !in_presets )
                        snprintf (
                            custom_int_lbl,
                            sizeof ( custom_int_lbl ),
                            "%d min",
                            g_app.cfg.scheduled_interval_min
                        );
                    draw_dropdown (
                        pal,
                        DD_SCHED_PRESET,
                        val_x,
                        ctrl_y,
                        136.0f,
                        30.0f,
                        in_presets ? nullptr : custom_int_lbl,
                        kIntItems,
                        8,
                        g_app.cfg.scheduled_interval_min,
                        row_vis
                    );
                }
                else
                {
                    draw_textbox ( pal, EDIT_SCHED_HOUR, val_x, ctrl_y, 48.0f, 30.0f, "22", row_vis );
                    ui_draw_text (
                        &g_app.ren,
                        g_app.ren.tf_body_bold,
                        ":",
                        val_x + 48.0f,
                        ctrl_y,
                        14.0f,
                        30.0f,
                        pal->text_primary,
                        DWRITE_TEXT_ALIGNMENT_CENTER,
                        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                    );
                    draw_textbox ( pal, EDIT_SCHED_MIN, val_x + 62.0f, ctrl_y, 48.0f, 30.0f, "00", row_vis );
                }

                DropdownItem kActItems[ 4 ] = {
                    { sv_tr ( STR_SCHED_ACT_BACKUP_UP ), SV_SCHED_BACKUP_AND_UPLOAD },
                    { sv_tr ( STR_SCHED_ACT_UP_ONLY ), SV_SCHED_CLOUD_UPLOAD_ONLY },
                    { sv_tr ( STR_SCHED_ACT_CLOUD_DL ), SV_SCHED_CLOUD_DOWNLOAD_ONLY },
                    { sv_tr ( STR_SCHED_ACT_BIDIR ), SV_SCHED_CLOUD_SYNC_BIDIR },
                };
                float act_dd_w = 166.0f;
                draw_dropdown (
                    pal,
                    DD_SCHED_ACTION,
                    bx + bw - 20.0f - act_dd_w,
                    ctrl_y,
                    act_dd_w,
                    30.0f,
                    nullptr,
                    kActItems,
                    4,
                    (int) g_app.cfg.scheduled_action,
                    row_vis
                );
                ui_pop_clip ( &g_app.ren );
            }
            ui_pop_clip ( &g_app.ren );
        }
        y += card_h + 18.0f;
    }

    // Section Label
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_body_bold,
        sv_tr ( STR_CLOUD_PROVIDERS_HEADING ),
        bx + 2.0f,
        y,
        220.0f,
        20.0f,
        pal->text_secondary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    y += 28.0f;

    // ------------------------------------------------------------------
    // 3. Google Drive Card
    // ------------------------------------------------------------------
    {
        float en_t = g_app.anim.card_en[ 0 ];
        if ( en_t < 0.0f )
            en_t = 0.0f;
        if ( en_t > 1.0f )
            en_t = 1.0f;
        float adv_t = g_app.anim.card_adv[ 0 ];
        if ( adv_t < 0.0f )
            adv_t = 0.0f;
        if ( adv_t > 1.0f )
            adv_t = 1.0f;

        float       base_h = 80.0f;
        const char* up_lbl = ( g_app.cfg.sync_mode == SV_SYNC_INCREMENTAL ) ? sv_tr ( STR_CLOUD_UPLOAD_NOW )
                                                                            : sv_tr ( STR_CLOUD_SYNC_NOW );
        float       w_up   = download_only ? 0.0f : ui_icon_btn_w ( g_app.ren.tf_body_bold, up_lbl, 100.0f );
        float       w_tst  = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CLOUD_TEST_CONN ), 20.0f, 76.0f );
        float       w_opn  = ui_icon_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CLOUD_OPEN_FOLDER ), 124.0f );
        float       w_chg  = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CLOUD_CHANGE_DIR ), 22.0f, 80.0f );
        float       w_web  = ui_icon_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CLOUD_GD_WEB_AUTH_BTN ), 116.0f );
        float       w_re   = ui_icon_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CLOUD_WEB_REAUTH_BTN ), 122.0f );
        float       w_bnd  = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CLOUD_BIND_LOCAL ), 22.0f, 102.0f );
        float       w_dl   = ui_icon_btn_w ( g_app.ren.tf_body_bold, sv_tr ( STR_CLOUD_DOWNLOAD_NOW ), 100.0f );
        float       left_w = gd_local ? w_opn + w_chg + w_web + 12.0f : w_re + w_bnd + 8.0f;
        float       wrap   = ( gd_local || gd_oauth_ok ) && left_w + w_tst + w_up + w_dl + 24.0f > col_w ? 40.0f : 0.0f;
        float       body_h = 92.0f + wrap;
        float       adv_body_h = 164.0f; // advanced form drawer
        float       card_h     = base_h + en_t * ( body_h + adv_t * adv_body_h );

        bool hov = is_hovered ( bx, y, bw, card_h );
        if ( ( hov ? 1.0f : 0.0f ) != g_app.anim.card_hov_target[ 0 ] )
        {
            g_app.anim.card_hov_target[ 0 ] = hov ? 1.0f : 0.0f;
            if ( anim_system_enabled () )
                anim_kick ();
            else
                g_app.anim.card_hov[ 0 ] = g_app.anim.card_hov_target[ 0 ];
        }
        float        ht   = g_app.anim.card_hov[ 0 ];
        D2D1_COLOR_F cbg  = ui_lerp_color ( pal->card_bg, pal->card_hover, ht );
        D2D1_COLOR_F cbrd = ui_lerp_color ( pal->card_border, pal->ctrl_border, ht );

        ui_fill_round_rect ( &g_app.ren, bx, y, bw, card_h, 8.0f, cbg );
        ui_draw_round_rect ( &g_app.ren, bx, y, bw, card_h, 8.0f, cbrd, 1.0f );
        draw_cloud_progress ( pal, progress, SV_CLOUD_GDRIVE, bx, y, bw );

        // Official Google Drive multicolor vector brand icon
        draw_provider_icon_box ( bx + 20.0f, y + 20.0f, g_app.cfg.gdrive.enabled, PROV_ICON_GDRIVE );

        // Title + Status Pill
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_heading,
            "Google Drive",
            col_x,
            y + 17.0f,
            118.0f,
            22.0f,
            g_app.cfg.gdrive.enabled ? pal->text_primary : pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );

        if ( !g_app.cfg.gdrive.enabled )
        {
            const char* st = sv_tr ( STR_CLOUD_STATUS_DISABLED );
            draw_status_pill (
                pal,
                col_x + 122.0f,
                y + 18.0f,
                ui_btn_w ( g_app.ren.tf_caption_bold, st, 24.0f, 70.0f ),
                20.0f,
                st,
                pal->text_tertiary,
                pal->text_secondary,
                pal->neutral_pill_bg
            );
        }
        else if ( gd_local )
        {
            const char* st = sv_tr ( STR_CLOUD_STATUS_LOCAL_APP );
            draw_status_pill (
                pal,
                col_x + 122.0f,
                y + 18.0f,
                ui_btn_w ( g_app.ren.tf_caption_bold, st, 24.0f, 88.0f ),
                20.0f,
                st,
                pal->success,
                pal->success,
                pal->success_bg
            );
        }
        else if ( gd_oauth_ok )
        {
            const char* st = sv_tr ( STR_CLOUD_STATUS_OAUTH_OK );
            draw_status_pill (
                pal,
                col_x + 122.0f,
                y + 18.0f,
                ui_btn_w ( g_app.ren.tf_caption_bold, st, 24.0f, 96.0f ),
                20.0f,
                st,
                pal->accent,
                pal->accent,
                pal->badge_bg
            );
        }
        else
        {
            const char* st = sv_tr ( STR_CLOUD_STATUS_NOT_SETUP );
            draw_status_pill (
                pal,
                col_x + 122.0f,
                y + 18.0f,
                ui_btn_w ( g_app.ren.tf_caption_bold, st, 24.0f, 74.0f ),
                20.0f,
                st,
                pal->warning,
                pal->warning,
                pal->warning_bg
            );
        }
        if ( g_app.cfg.gdrive.enabled )
        {
            draw_cloud_mode_seg ( pal, bx + bw - 72.0f, y + 15.0f, gd_local, ACT_SET_GD_MODE );
        }
        draw_toggle ( pal, bx + bw - 60.0f, y + 30.0f, g_app.cfg.gdrive.enabled, ACT_TOGGLE_GD, 0, nullptr );

        // Meta line
        char gd_meta[ SV_MAX_PATH + 128 ];
        if ( gd_local )
        {
            char gd_target[ SV_MAX_PATH ] = "";
            sv_local_cloud_root ( &g_app.cfg.gdrive, gd_target, sizeof ( gd_target ) );
            snprintf ( gd_meta, sizeof ( gd_meta ), "%s · %s", gd_target, sv_tr ( STR_CLOUD_LOCAL_DESC ) );
        }
        else if ( gd_oauth_ok )
        {
            const char* em = g_app.cfg.gdrive.account_email[ 0 ] ? g_app.cfg.gdrive.account_email : "Google Account";
            snprintf (
                gd_meta,
                sizeof ( gd_meta ),
                "%s · %s: /%s",
                em,
                sv_tr ( STR_CLOUD_REMOTE_DIR ),
                g_app.cfg.gdrive.remote_folder[ 0 ] ? g_app.cfg.gdrive.remote_folder : "game_saver"
            );
        }
        else
        {
            sv_strlcpy ( gd_meta, sv_tr ( STR_CLOUD_GD_WEB_UNAUTH_DESC ), sizeof ( gd_meta ) );
        }
        ui_draw_icon (
            &g_app.ren,
            gd_local ? 0xE8B7 : 0xE774,
            col_x - 2.0f,
            y + 46.0f,
            16.0f,
            18.0f,
            pal->text_tertiary
        );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_caption,
            gd_meta,
            col_x + 18.0f,
            y + 46.0f,
            fmaxf ( 120.0f, col_w - 76.0f ),
            18.0f,
            pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );

        // Collapsible enabled body (action row + advanced drawer)
        if ( en_t > 0.02f )
        {
            ui_push_clip ( &g_app.ren, bx, y + base_h - 4.0f, bw, card_h - base_h + 4.0f );
            float act_y      = y + 80.0f;
            float btn_accent = ht;
            if ( gd_local )
            {
                draw_button_ex (
                    pal,
                    col_x,
                    act_y,
                    w_opn,
                    32.0f,
                    sv_tr ( STR_CLOUD_OPEN_FOLDER ),
                    0xE838,
                    0.0f,
                    0.0f,
                    false,
                    false,
                    ACT_OPEN_GD_DIR,
                    0,
                    nullptr
                );
                draw_button_ex (
                    pal,
                    col_x + w_opn + 6.0f,
                    act_y,
                    w_chg,
                    32.0f,
                    sv_tr ( STR_CLOUD_CHANGE_DIR ),
                    0,
                    0.0f,
                    0.0f,
                    false,
                    false,
                    ACT_PICK_GD_DIR,
                    0,
                    nullptr
                );
                draw_button_ex (
                    pal,
                    col_x + w_opn + w_chg + 12.0f,
                    act_y,
                    w_web,
                    32.0f,
                    sv_tr ( STR_CLOUD_GD_WEB_AUTH_BTN ),
                    0xE774,
                    0.0f,
                    0.0f,
                    false,
                    false,
                    ACT_QUICK_GD,
                    0,
                    nullptr
                );
            }
            else if ( gd_oauth_ok )
            {
                draw_button_ex (
                    pal,
                    col_x,
                    act_y,
                    w_re,
                    32.0f,
                    sv_tr ( STR_CLOUD_WEB_REAUTH_BTN ),
                    0xE774,
                    0.0f,
                    0.0f,
                    false,
                    false,
                    ACT_QUICK_GD,
                    0,
                    nullptr
                );
                draw_button_ex (
                    pal,
                    col_x + w_re + 8.0f,
                    act_y,
                    w_bnd,
                    32.0f,
                    sv_tr ( STR_CLOUD_BIND_LOCAL ),
                    0,
                    0.0f,
                    0.0f,
                    false,
                    false,
                    ACT_PICK_GD_DIR,
                    0,
                    nullptr
                );
            }
            else
            {
                float w_bnd = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CLOUD_BIND_LOCAL ), 22.0f, 108.0f );
                float w_con = ui_icon_btn_w ( g_app.ren.tf_body_bold, sv_tr ( STR_CLOUD_GD_WEB_AUTH_BTN ), 132.0f );
                draw_button_ex (
                    pal,
                    col_x,
                    act_y,
                    w_bnd,
                    32.0f,
                    sv_tr ( STR_CLOUD_BIND_LOCAL ),
                    0,
                    0.0f,
                    0.0f,
                    false,
                    false,
                    ACT_PICK_GD_DIR,
                    0,
                    nullptr
                );
                draw_button_ex (
                    pal,
                    bx + bw - w_con - 20.0f,
                    act_y,
                    w_con,
                    32.0f,
                    sv_tr ( STR_CLOUD_GD_WEB_AUTH_BTN ),
                    0xE774,
                    0.0f,
                    btn_accent > 0.85f ? btn_accent : 0.85f,
                    false,
                    false,
                    ACT_QUICK_GD,
                    0,
                    nullptr
                );
            }

            if ( gd_local || gd_oauth_ok )
            {
                float dl_x = bx + bw - w_dl - 20.0f;
                float up_x = download_only ? dl_x : dl_x - 8.0f - w_up;
                draw_button_ex (
                    pal,
                    up_x - w_tst - 8.0f,
                    act_y + wrap,
                    w_tst,
                    32.0f,
                    sv_tr ( STR_CLOUD_TEST_CONN ),
                    0,
                    0.0f,
                    0.0f,
                    false,
                    false,
                    ACT_TEST_GD,
                    0,
                    nullptr
                );
                if ( !download_only )
                    draw_button_ex (
                        pal,
                        up_x,
                        act_y + wrap,
                        w_up,
                        32.0f,
                        up_lbl,
                        g_app.cfg.sync_mode == SV_SYNC_BIDIRECTIONAL ? 0xE895 : 0xE898,
                        0.0f,
                        btn_accent,
                        false,
                        false,
                        ACT_SYNC_GD,
                        0,
                        nullptr
                    );
                draw_button_ex (
                    pal,
                    dl_x,
                    act_y + wrap,
                    w_dl,
                    32.0f,
                    sv_tr ( STR_CLOUD_DOWNLOAD_NOW ),
                    0xE896,
                    0.0f,
                    btn_accent,
                    false,
                    false,
                    ACT_DOWNLOAD_GD,
                    0,
                    nullptr
                );
            }
            float adv_row_y = y + 132.0f + wrap;
            ui_draw_line ( &g_app.ren, bx + 1.0f, adv_row_y, bx + bw - 1.0f, adv_row_y, pal->divider, 1.0f );
            bool adv_hov = is_hovered ( bx, adv_row_y, bw, 40.0f );
            if ( adv_hov )
            {
                ui_fill_round_rect ( &g_app.ren, bx + 1.0f, adv_row_y + 1.0f, bw - 2.0f, 38.0f, 6.0f, pal->nav_hover );
            }
            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_body,
                sv_tr ( STR_CLOUD_ADVANCED ),
                bx + 20.0f,
                adv_row_y,
                180.0f,
                40.0f,
                adv_hov ? pal->text_primary : pal->text_secondary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );
            ui_draw_icon_ex (
                &g_app.ren,
                g_app.ren.tf_icon,
                0xE70D,
                bx + bw - 44.0f,
                adv_row_y,
                24.0f,
                40.0f,
                pal->text_secondary,
                adv_t * 180.0f
            );
            add_hit ( bx, adv_row_y, bw, 40.0f, ACT_TOGGLE_GD_ADV, 0, nullptr );

            // Spring-animated Advanced Drawer Body
            if ( adv_t > 0.02f )
            {
                float ay     = adv_row_y + 40.0f;
                float draw_h = adv_t * adv_body_h;
                ui_push_clip ( &g_app.ren, bx, ay, bw, draw_h );
                ui_draw_line ( &g_app.ren, bx + 20.0f, ay, bx + bw - 20.0f, ay, pal->divider, 1.0f );
                bool  vis_inputs = ( adv_t > 0.65f ) && ( ay + 40.0f > clip_top ) && ( ay < clip_top + clip_h );
                float fw         = ( bw - 40.0f - 12.0f ) * 0.5f;

                ui_draw_text (
                    &g_app.ren,
                    g_app.ren.tf_caption_bold,
                    sv_tr ( STR_CLOUD_GD_CID_LBL ),
                    bx + 20.0f,
                    ay + 12.0f,
                    fw,
                    16.0f,
                    pal->text_secondary,
                    DWRITE_TEXT_ALIGNMENT_LEADING,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                );
                draw_textbox (
                    pal,
                    EDIT_GD_CID,
                    bx + 20.0f,
                    ay + 32.0f,
                    fw,
                    32.0f,
                    sv_tr ( STR_CLOUD_GD_CID_HINT ),
                    vis_inputs
                );

                ui_draw_text (
                    &g_app.ren,
                    g_app.ren.tf_caption_bold,
                    "Client Secret",
                    bx + 20.0f + fw + 12.0f,
                    ay + 12.0f,
                    fw,
                    16.0f,
                    pal->text_secondary,
                    DWRITE_TEXT_ALIGNMENT_LEADING,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                );
                draw_textbox (
                    pal,
                    EDIT_GD_SECRET,
                    bx + 20.0f + fw + 12.0f,
                    ay + 32.0f,
                    fw,
                    32.0f,
                    sv_tr ( STR_CLOUD_GD_SECRET_HINT ),
                    vis_inputs
                );

                ui_draw_text (
                    &g_app.ren,
                    g_app.ren.tf_caption_bold,
                    sv_tr ( STR_CLOUD_REMOTE_DIR ),
                    bx + 20.0f,
                    ay + 74.0f,
                    160.0f,
                    16.0f,
                    pal->text_secondary,
                    DWRITE_TEXT_ALIGNMENT_LEADING,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                );
                draw_textbox ( pal, EDIT_GD_FOLDER, bx + 20.0f, ay + 94.0f, 200.0f, 32.0f, "GameSaver", vis_inputs );

                ui_draw_text (
                    &g_app.ren,
                    g_app.ren.tf_body,
                    sv_tr ( STR_CLOUD_FORCE_OAUTH ),
                    bx + 240.0f,
                    ay + 94.0f,
                    bw - 310.0f,
                    32.0f,
                    pal->text_secondary,
                    DWRITE_TEXT_ALIGNMENT_LEADING,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                );
                draw_toggle (
                    pal,
                    bx + bw - 60.0f,
                    ay + 100.0f,
                    g_app.cfg.gdrive.force_api_mode,
                    ACT_TOGGLE_GD_FORCE_API,
                    0,
                    nullptr
                );

                // Bottom row inside advanced: Import JSON (left) + Disconnect (right, subtle danger)
                float w_imp = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CLOUD_IMPORT_JSON ), 22.0f, 108.0f );
                draw_button_ex (
                    pal,
                    bx + 20.0f,
                    ay + 132.0f,
                    w_imp,
                    28.0f,
                    sv_tr ( STR_CLOUD_IMPORT_JSON ),
                    0,
                    0.0f,
                    0.0f,
                    false,
                    false,
                    ACT_IMPORT_GD_JSON,
                    0,
                    nullptr
                );
                if ( g_app.cfg.gdrive.account_email[ 0 ] || gd_local )
                {
                    float w_dis = ui_icon_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CLOUD_DISCONNECT ), 102.0f );
                    draw_button_ex (
                        pal,
                        bx + bw - w_dis - 20.0f,
                        ay + 132.0f,
                        w_dis,
                        28.0f,
                        sv_tr ( STR_CLOUD_DISCONNECT ),
                        0xE711,
                        0.0f,
                        0.0f,
                        true,
                        true,
                        ACT_DISCONNECT_GD,
                        0,
                        nullptr
                    );
                }
                ui_pop_clip ( &g_app.ren );
            }
            ui_pop_clip ( &g_app.ren );
        }
        y += card_h + 12.0f;
    }

    // ------------------------------------------------------------------
    // 4. OneDrive Card
    // ------------------------------------------------------------------
    {
        float en_t = g_app.anim.card_en[ 1 ];
        if ( en_t < 0.0f )
            en_t = 0.0f;
        if ( en_t > 1.0f )
            en_t = 1.0f;
        float adv_t = g_app.anim.card_adv[ 1 ];
        if ( adv_t < 0.0f )
            adv_t = 0.0f;
        if ( adv_t > 1.0f )
            adv_t = 1.0f;

        float       base_h = 80.0f;
        const char* up_lbl = ( g_app.cfg.sync_mode == SV_SYNC_INCREMENTAL ) ? sv_tr ( STR_CLOUD_UPLOAD_NOW )
                                                                            : sv_tr ( STR_CLOUD_SYNC_NOW );
        float       w_up   = download_only ? 0.0f : ui_icon_btn_w ( g_app.ren.tf_body_bold, up_lbl, 100.0f );
        float       w_tst  = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CLOUD_TEST_CONN ), 20.0f, 76.0f );
        float       w_opn  = ui_icon_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CLOUD_OPEN_FOLDER ), 124.0f );
        float       w_chg  = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CLOUD_CHANGE_DIR ), 22.0f, 80.0f );
        float       w_web  = ui_icon_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CLOUD_MODE_WEB_OAUTH ), 104.0f );
        float       w_re   = ui_icon_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CLOUD_WEB_REAUTH_BTN ), 122.0f );
        float       w_bnd  = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CLOUD_BIND_LOCAL ), 22.0f, 102.0f );
        float       w_dl   = ui_icon_btn_w ( g_app.ren.tf_body_bold, sv_tr ( STR_CLOUD_DOWNLOAD_NOW ), 100.0f );
        float       left_w = od_local ? w_opn + w_chg + w_web + 12.0f : w_re + w_bnd + 8.0f;
        float       wrap   = ( od_local || od_oauth_ok ) && left_w + w_tst + w_up + w_dl + 24.0f > col_w ? 40.0f : 0.0f;
        float       body_h = 92.0f + wrap;
        float       adv_body_h = 152.0f;
        float       card_h     = base_h + en_t * ( body_h + adv_t * adv_body_h );

        bool hov = is_hovered ( bx, y, bw, card_h );
        if ( ( hov ? 1.0f : 0.0f ) != g_app.anim.card_hov_target[ 1 ] )
        {
            g_app.anim.card_hov_target[ 1 ] = hov ? 1.0f : 0.0f;
            if ( anim_system_enabled () )
                anim_kick ();
            else
                g_app.anim.card_hov[ 1 ] = g_app.anim.card_hov_target[ 1 ];
        }
        float        ht   = g_app.anim.card_hov[ 1 ];
        D2D1_COLOR_F cbg  = ui_lerp_color ( pal->card_bg, pal->card_hover, ht );
        D2D1_COLOR_F cbrd = ui_lerp_color ( pal->card_border, pal->ctrl_border, ht );

        ui_fill_round_rect ( &g_app.ren, bx, y, bw, card_h, 8.0f, cbg );
        ui_draw_round_rect ( &g_app.ren, bx, y, bw, card_h, 8.0f, cbrd, 1.0f );
        draw_cloud_progress ( pal, progress, SV_CLOUD_ONEDRIVE, bx, y, bw );

        // Official Microsoft OneDrive layered vector brand icon
        draw_provider_icon_box ( bx + 20.0f, y + 20.0f, g_app.cfg.onedrive.enabled, PROV_ICON_ONEDRIVE );

        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_heading,
            "OneDrive",
            col_x,
            y + 17.0f,
            88.0f,
            22.0f,
            g_app.cfg.onedrive.enabled ? pal->text_primary : pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );

        if ( !g_app.cfg.onedrive.enabled )
        {
            const char* st = sv_tr ( STR_CLOUD_STATUS_DISABLED );
            draw_status_pill (
                pal,
                col_x + 92.0f,
                y + 18.0f,
                ui_btn_w ( g_app.ren.tf_caption_bold, st, 24.0f, 70.0f ),
                20.0f,
                st,
                pal->text_tertiary,
                pal->text_secondary,
                pal->neutral_pill_bg
            );
        }
        else if ( od_local )
        {
            const char* st = sv_tr ( STR_CLOUD_STATUS_LOCAL_APP );
            draw_status_pill (
                pal,
                col_x + 92.0f,
                y + 18.0f,
                ui_btn_w ( g_app.ren.tf_caption_bold, st, 24.0f, 88.0f ),
                20.0f,
                st,
                pal->success,
                pal->success,
                pal->success_bg
            );
        }
        else if ( od_oauth_ok )
        {
            const char* st = sv_tr ( STR_CLOUD_STATUS_OAUTH_OK );
            draw_status_pill (
                pal,
                col_x + 92.0f,
                y + 18.0f,
                ui_btn_w ( g_app.ren.tf_caption_bold, st, 24.0f, 96.0f ),
                20.0f,
                st,
                pal->accent,
                pal->accent,
                pal->badge_bg
            );
        }
        else
        {
            const char* st = sv_tr ( STR_CLOUD_STATUS_NOT_SETUP );
            draw_status_pill (
                pal,
                col_x + 92.0f,
                y + 18.0f,
                ui_btn_w ( g_app.ren.tf_caption_bold, st, 24.0f, 74.0f ),
                20.0f,
                st,
                pal->warning,
                pal->warning,
                pal->warning_bg
            );
        }
        if ( g_app.cfg.onedrive.enabled )
        {
            draw_cloud_mode_seg ( pal, bx + bw - 72.0f, y + 15.0f, od_local, ACT_SET_OD_MODE );
        }
        draw_toggle ( pal, bx + bw - 60.0f, y + 30.0f, g_app.cfg.onedrive.enabled, ACT_TOGGLE_OD, 0, nullptr );

        // Meta line
        char od_meta[ SV_MAX_PATH + 128 ];
        if ( od_local )
        {
            char od_target[ SV_MAX_PATH ] = "";
            sv_local_cloud_root ( &g_app.cfg.onedrive, od_target, sizeof ( od_target ) );
            snprintf ( od_meta, sizeof ( od_meta ), "%s · %s", od_target, sv_tr ( STR_CLOUD_LOCAL_DESC ) );
        }
        else if ( od_oauth_ok )
        {
            const char* em =
                g_app.cfg.onedrive.account_email[ 0 ] ? g_app.cfg.onedrive.account_email : "OneDrive Account";
            snprintf (
                od_meta,
                sizeof ( od_meta ),
                "%s · %s: /%s",
                em,
                sv_tr ( STR_CLOUD_REMOTE_DIR ),
                g_app.cfg.onedrive.remote_folder[ 0 ] ? g_app.cfg.onedrive.remote_folder : "game_saver"
            );
        }
        else
        {
            sv_strlcpy ( od_meta, sv_tr ( STR_CLOUD_STATUS_NOT_SETUP ), sizeof ( od_meta ) );
        }
        ui_draw_icon (
            &g_app.ren,
            od_local ? 0xE8B7 : 0xE774,
            col_x - 2.0f,
            y + 46.0f,
            16.0f,
            18.0f,
            pal->text_tertiary
        );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_caption,
            od_meta,
            col_x + 18.0f,
            y + 46.0f,
            fmaxf ( 120.0f, col_w - 76.0f ),
            18.0f,
            pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );

        if ( en_t > 0.02f )
        {
            ui_push_clip ( &g_app.ren, bx, y + base_h - 4.0f, bw, card_h - base_h + 4.0f );
            float act_y      = y + 80.0f;
            float btn_accent = ht;
            if ( od_local )
            {
                draw_button_ex (
                    pal,
                    col_x,
                    act_y,
                    w_opn,
                    32.0f,
                    sv_tr ( STR_CLOUD_OPEN_FOLDER ),
                    0xE838,
                    0.0f,
                    0.0f,
                    false,
                    false,
                    ACT_OPEN_OD_DIR,
                    0,
                    nullptr
                );
                draw_button_ex (
                    pal,
                    col_x + w_opn + 6.0f,
                    act_y,
                    w_chg,
                    32.0f,
                    sv_tr ( STR_CLOUD_CHANGE_DIR ),
                    0,
                    0.0f,
                    0.0f,
                    false,
                    false,
                    ACT_PICK_OD_DIR,
                    0,
                    nullptr
                );
                draw_button_ex (
                    pal,
                    col_x + w_opn + w_chg + 12.0f,
                    act_y,
                    w_web,
                    32.0f,
                    sv_tr ( STR_CLOUD_MODE_WEB_OAUTH ),
                    0xE774,
                    0.0f,
                    0.0f,
                    false,
                    false,
                    ACT_QUICK_OD,
                    0,
                    nullptr
                );
            }
            else if ( od_oauth_ok )
            {
                draw_button_ex (
                    pal,
                    col_x,
                    act_y,
                    w_re,
                    32.0f,
                    sv_tr ( STR_CLOUD_WEB_REAUTH_BTN ),
                    0xE774,
                    0.0f,
                    0.0f,
                    false,
                    false,
                    ACT_QUICK_OD,
                    0,
                    nullptr
                );
                draw_button_ex (
                    pal,
                    col_x + w_re + 8.0f,
                    act_y,
                    w_bnd,
                    32.0f,
                    sv_tr ( STR_CLOUD_BIND_LOCAL ),
                    0,
                    0.0f,
                    0.0f,
                    false,
                    false,
                    ACT_PICK_OD_DIR,
                    0,
                    nullptr
                );
            }
            else
            {
                float w_bnd = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CLOUD_BIND_LOCAL ), 22.0f, 108.0f );
                float w_con = ui_icon_btn_w ( g_app.ren.tf_body_bold, sv_tr ( STR_CLOUD_CONNECT ), 124.0f );
                draw_button_ex (
                    pal,
                    col_x,
                    act_y,
                    w_bnd,
                    32.0f,
                    sv_tr ( STR_CLOUD_BIND_LOCAL ),
                    0,
                    0.0f,
                    0.0f,
                    false,
                    false,
                    ACT_PICK_OD_DIR,
                    0,
                    nullptr
                );
                draw_button_ex (
                    pal,
                    bx + bw - w_con - 20.0f,
                    act_y,
                    w_con,
                    32.0f,
                    sv_tr ( STR_CLOUD_CONNECT ),
                    0xE774,
                    0.0f,
                    btn_accent > 0.85f ? btn_accent : 0.85f,
                    false,
                    false,
                    ACT_QUICK_OD,
                    0,
                    nullptr
                );
            }

            if ( od_local || od_oauth_ok )
            {
                float dl_x = bx + bw - w_dl - 20.0f;
                float up_x = download_only ? dl_x : dl_x - 8.0f - w_up;
                draw_button_ex (
                    pal,
                    up_x - w_tst - 8.0f,
                    act_y + wrap,
                    w_tst,
                    32.0f,
                    sv_tr ( STR_CLOUD_TEST_CONN ),
                    0,
                    0.0f,
                    0.0f,
                    false,
                    false,
                    ACT_TEST_OD,
                    0,
                    nullptr
                );
                if ( !download_only )
                    draw_button_ex (
                        pal,
                        up_x,
                        act_y + wrap,
                        w_up,
                        32.0f,
                        up_lbl,
                        g_app.cfg.sync_mode == SV_SYNC_BIDIRECTIONAL ? 0xE895 : 0xE898,
                        0.0f,
                        btn_accent,
                        false,
                        false,
                        ACT_SYNC_OD,
                        0,
                        nullptr
                    );
                draw_button_ex (
                    pal,
                    dl_x,
                    act_y + wrap,
                    w_dl,
                    32.0f,
                    sv_tr ( STR_CLOUD_DOWNLOAD_NOW ),
                    0xE896,
                    0.0f,
                    btn_accent,
                    false,
                    false,
                    ACT_DOWNLOAD_OD,
                    0,
                    nullptr
                );
            }
            float adv_row_y = y + 132.0f + wrap;
            ui_draw_line ( &g_app.ren, bx + 1.0f, adv_row_y, bx + bw - 1.0f, adv_row_y, pal->divider, 1.0f );
            bool adv_hov = is_hovered ( bx, adv_row_y, bw, 40.0f );
            if ( adv_hov )
            {
                ui_fill_round_rect ( &g_app.ren, bx + 1.0f, adv_row_y + 1.0f, bw - 2.0f, 38.0f, 6.0f, pal->nav_hover );
            }
            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_body,
                sv_tr ( STR_CLOUD_ADVANCED ),
                bx + 20.0f,
                adv_row_y,
                180.0f,
                40.0f,
                adv_hov ? pal->text_primary : pal->text_secondary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );
            ui_draw_icon_ex (
                &g_app.ren,
                g_app.ren.tf_icon,
                0xE70D,
                bx + bw - 44.0f,
                adv_row_y,
                24.0f,
                40.0f,
                pal->text_secondary,
                adv_t * 180.0f
            );
            add_hit ( bx, adv_row_y, bw, 40.0f, ACT_TOGGLE_OD_ADV, 0, nullptr );

            if ( adv_t > 0.02f )
            {
                float ay     = adv_row_y + 40.0f;
                float draw_h = adv_t * adv_body_h;
                ui_push_clip ( &g_app.ren, bx, ay, bw, draw_h );
                ui_draw_line ( &g_app.ren, bx + 20.0f, ay, bx + bw - 20.0f, ay, pal->divider, 1.0f );
                bool  vis_inputs = ( adv_t > 0.65f ) && ( ay + 40.0f > clip_top ) && ( ay < clip_top + clip_h );
                float cid_w      = bw - 40.0f - 212.0f;

                ui_draw_text (
                    &g_app.ren,
                    g_app.ren.tf_caption_bold,
                    sv_tr ( STR_CLOUD_OD_CID_LBL ),
                    bx + 20.0f,
                    ay + 12.0f,
                    cid_w,
                    16.0f,
                    pal->text_secondary,
                    DWRITE_TEXT_ALIGNMENT_LEADING,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                );
                draw_textbox (
                    pal,
                    EDIT_OD_CID,
                    bx + 20.0f,
                    ay + 32.0f,
                    cid_w,
                    32.0f,
                    sv_tr ( STR_CLOUD_OD_CID_HINT ),
                    vis_inputs
                );

                ui_draw_text (
                    &g_app.ren,
                    g_app.ren.tf_caption_bold,
                    sv_tr ( STR_CLOUD_REMOTE_DIR ),
                    bx + 20.0f + cid_w + 12.0f,
                    ay + 12.0f,
                    200.0f,
                    16.0f,
                    pal->text_secondary,
                    DWRITE_TEXT_ALIGNMENT_LEADING,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                );
                draw_textbox (
                    pal,
                    EDIT_OD_FOLDER,
                    bx + 20.0f + cid_w + 12.0f,
                    ay + 32.0f,
                    200.0f,
                    32.0f,
                    "game_saver",
                    vis_inputs
                );

                ui_draw_text (
                    &g_app.ren,
                    g_app.ren.tf_body,
                    sv_tr ( STR_CLOUD_FORCE_OAUTH ),
                    bx + 20.0f,
                    ay + 78.0f,
                    bw - 90.0f,
                    28.0f,
                    pal->text_secondary,
                    DWRITE_TEXT_ALIGNMENT_LEADING,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                );
                draw_toggle (
                    pal,
                    bx + bw - 60.0f,
                    ay + 82.0f,
                    g_app.cfg.onedrive.force_api_mode,
                    ACT_TOGGLE_OD_FORCE_API,
                    0,
                    nullptr
                );

                if ( g_app.cfg.onedrive.account_email[ 0 ] || od_local )
                {
                    float w_dis = ui_icon_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CLOUD_DISCONNECT ), 102.0f );
                    draw_button_ex (
                        pal,
                        bx + bw - w_dis - 20.0f,
                        ay + 116.0f,
                        w_dis,
                        28.0f,
                        sv_tr ( STR_CLOUD_DISCONNECT ),
                        0xE711,
                        0.0f,
                        0.0f,
                        true,
                        true,
                        ACT_DISCONNECT_OD,
                        0,
                        nullptr
                    );
                }
                ui_pop_clip ( &g_app.ren );
            }
            ui_pop_clip ( &g_app.ren );
        }
        y += card_h + 12.0f;
    }

    // ------------------------------------------------------------------
    // 5. WebDAV Card (Custom Vector Server Icon + Preset Chips + Clean 2-Col Form)
    // ------------------------------------------------------------------
    {
        float en_t = g_app.anim.card_en[ 2 ];
        if ( en_t < 0.0f )
            en_t = 0.0f;
        if ( en_t > 1.0f )
            en_t = 1.0f;

        bool        wd_en      = sv_i18n_get_lang () == SV_LANG_EN;
        bool        wd_open    = g_app.cfg.webdav.enabled || g_app.wd_setup;
        bool        wd_pending = webdav_changed () || g_app.wd_setup;
        bool        nutstore   = sv_webdav_is_jianguoyun ( g_app.wd_draft.url );
        const char* get_server = wd_en ? "Self-host" : "自行部署";
        const char* paste_link = g_app.pairing_webdav ? ( wd_en ? "Pairing…" : "正在配对…" )
                                                      : ( wd_en ? "Paste pairing link" : "粘贴配对链接" );
        float       pair_w     = ui_btn_w ( g_app.ren.tf_body_bold, paste_link, 44.0f, 124.0f );
        float       pkg_w      = ui_btn_w ( g_app.ren.tf_body, get_server, 30.0f, 100.0f );
        bool        pair_wrap  = bw < 396.0f + pair_w + pkg_w;
        float       base_h     = pair_wrap ? 120.0f : 80.0f;
        float       form_h     = 216.0f;
        float       card_h     = base_h + en_t * form_h;

        bool hov = is_hovered ( bx, y, bw, card_h );
        if ( ( hov ? 1.0f : 0.0f ) != g_app.anim.card_hov_target[ 2 ] )
        {
            g_app.anim.card_hov_target[ 2 ] = hov ? 1.0f : 0.0f;
            if ( anim_system_enabled () )
                anim_kick ();
            else
                g_app.anim.card_hov[ 2 ] = g_app.anim.card_hov_target[ 2 ];
        }
        float        ht   = g_app.anim.card_hov[ 2 ];
        D2D1_COLOR_F cbg  = ui_lerp_color ( pal->card_bg, pal->card_hover, ht );
        D2D1_COLOR_F cbrd = ui_lerp_color ( pal->card_border, pal->ctrl_border, ht );

        ui_fill_round_rect ( &g_app.ren, bx, y, bw, card_h, 8.0f, cbg );
        ui_draw_round_rect ( &g_app.ren, bx, y, bw, card_h, 8.0f, cbrd, 1.0f );
        draw_cloud_progress ( pal, progress, SV_CLOUD_WEBDAV, bx, y, bw );

        // WebDAV server-rack vector icon
        draw_provider_icon_box ( bx + 20.0f, y + 20.0f, wd_open, PROV_ICON_WEBDAV );

        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_heading,
            "WebDAV",
            col_x,
            y + 17.0f,
            84.0f,
            22.0f,
            wd_open ? pal->text_primary : pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );

        if ( !wd_open )
        {
            const char* st = sv_tr ( STR_CLOUD_STATUS_DISABLED );
            draw_status_pill (
                pal,
                col_x + 88.0f,
                y + 18.0f,
                ui_btn_w ( g_app.ren.tf_caption_bold, st, 24.0f, 70.0f ),
                20.0f,
                st,
                pal->text_tertiary,
                pal->text_secondary,
                pal->neutral_pill_bg
            );
        }
        else if ( !wd_pending && g_app.cfg.webdav.url[ 0 ] )
        {
            const char* st = sv_tr ( STR_CLOUD_STATUS_CONFIGURED );
            draw_status_pill (
                pal,
                col_x + 88.0f,
                y + 18.0f,
                ui_btn_w ( g_app.ren.tf_caption_bold, st, 24.0f, 76.0f ),
                20.0f,
                st,
                pal->accent,
                pal->accent,
                pal->badge_bg
            );
        }
        else
        {
            const char* st = wd_pending ? ( wd_en ? "Not saved" : "待验证" ) : sv_tr ( STR_CLOUD_STATUS_NOT_SETUP );
            draw_status_pill (
                pal,
                col_x + 88.0f,
                y + 18.0f,
                ui_btn_w ( g_app.ren.tf_caption_bold, st, 24.0f, 74.0f ),
                20.0f,
                st,
                pal->warning,
                pal->warning,
                pal->warning_bg
            );
        }
        draw_toggle ( pal, bx + bw - 60.0f, y + 30.0f, wd_open, ACT_TOGGLE_WD, 0, nullptr );

        float pair_x = bx + bw - ( pair_wrap ? 20.0f : 76.0f ) - pair_w;
        float pair_y = y + ( pair_wrap ? 74.0f : 24.0f );
        float pkg_x  = pair_x - pkg_w - 8.0f;
        draw_button ( pal, pkg_x, pair_y, pkg_w, 32.0f, get_server, false, false, ACT_WD_SERVER_PACKAGE, 0, nullptr );
        draw_button_ex (
            pal,
            pair_x,
            pair_y,
            pair_w,
            32.0f,
            paste_link,
            0xE77F,
            0.0f,
            g_app.cfg.webdav.url[ 0 ] ? 0.0f : 1.0f,
            false,
            false,
            ACT_PAIR_WD,
            0,
            nullptr
        );
        char wd_meta[ SV_MAX_PATH + 64 ];
        if ( wd_pending )
            sv_strlcpy ( wd_meta, wd_en ? "Test to save this connection." : "测试通过后才会保存。", sizeof ( wd_meta ) );
        else if ( g_app.cfg.webdav.url[ 0 ] )
        {
            snprintf ( wd_meta, sizeof ( wd_meta ), "%s", g_app.cfg.webdav.url );
        }
        else
        {
            sv_strlcpy (
                wd_meta,
                wd_en ? "Pair your server or enter a WebDAV address." : "可配对自建服务，也可手动填写 WebDAV 地址。",
                sizeof ( wd_meta )
            );
        }
        ui_draw_icon ( &g_app.ren, 0xE774, col_x - 2.0f, y + 43.0f, 16.0f, 18.0f, pal->text_tertiary );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_caption,
            wd_meta,
            col_x + 18.0f,
            y + 43.0f,
            pair_wrap ? col_w - 86.0f : pkg_x - col_x - 30.0f,
            18.0f,
            pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );

        if ( en_t > 0.02f )
        {
            ui_push_clip ( &g_app.ren, bx, y + base_h - 2.0f, bw, card_h - base_h + 2.0f );
            float fy = y + base_h - 2.0f;
            ui_draw_line ( &g_app.ren, bx + 20.0f, fy, bx + bw - 20.0f, fy, pal->divider, 1.0f );

            // Preset Chips row
            const char* kPresets[ 4 ] =
                { ( sv_i18n_get_lang () == SV_LANG_ZH_CN ) ? "坚果云" : "Nutstore", "Nextcloud", "Alist", "NAS" };
            const char* pr_lbl = sv_tr ( STR_CLOUD_WD_PRESETS );
            float       pr_w   = ui_measure_text_width ( &g_app.ren, g_app.ren.tf_caption, pr_lbl ) + 8.0f;
            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_caption,
                pr_lbl,
                bx + 20.0f,
                fy + 12.0f,
                pr_w,
                22.0f,
                pal->text_tertiary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );
            float chip_x = bx + 24.0f + pr_w;
            for ( int p = 0; p < 4; ++p )
            {
                float cw_p = ui_btn_w ( g_app.ren.tf_caption_bold, kPresets[ p ], 18.0f, 52.0f );
                bool  chov = is_hovered ( chip_x, fy + 11.0f, cw_p, 24.0f );
                ui_fill_round_rect (
                    &g_app.ren,
                    chip_x,
                    fy + 11.0f,
                    cw_p,
                    24.0f,
                    12.0f,
                    chov ? pal->ctrl_hover : pal->neutral_pill_bg
                );
                ui_draw_text (
                    &g_app.ren,
                    g_app.ren.tf_caption_bold,
                    kPresets[ p ],
                    chip_x,
                    fy + 11.0f,
                    cw_p,
                    24.0f,
                    chov ? pal->text_primary : pal->text_secondary,
                    DWRITE_TEXT_ALIGNMENT_CENTER,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                );
                add_hit ( chip_x, fy + 11.0f, cw_p, 24.0f, ACT_WEBDAV_PRESET, p, nullptr );
                chip_x += cw_p + 8.0f;
            }

            if ( webdav_changed () )
                draw_button ( pal, bx + bw - 102.0f, fy + 10.0f, 82.0f, 26.0f, wd_en ? "Undo" : "撤销修改",
                              false, false, ACT_WD_REVERT, 0, nullptr );
            bool  vis_wd  = ( en_t > 0.65f ) && ( fy + 160.0f > clip_top ) && ( fy < clip_top + clip_h );
            float inner_w = bw - 40.0f;
            float col2_w  = ( inner_w - 12.0f ) * 0.5f;

            // URL row
            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_caption_bold,
                sv_tr ( STR_CLOUD_WD_URL_LBL ),
                bx + 20.0f,
                fy + 44.0f,
                260.0f,
                16.0f,
                pal->text_secondary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );
            draw_textbox (
                pal,
                EDIT_WD_URL,
                bx + 20.0f,
                fy + 64.0f,
                inner_w,
                32.0f,
                sv_tr ( STR_CLOUD_WD_URL_HINT ),
                vis_wd
            );

            // 2-col Username & Password
            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_caption_bold,
                sv_tr ( STR_CLOUD_WD_USER_LBL ),
                bx + 20.0f,
                fy + 106.0f,
                col2_w,
                16.0f,
                pal->text_secondary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );
            draw_textbox (
                pal,
                EDIT_WD_USER,
                bx + 20.0f,
                fy + 126.0f,
                col2_w,
                32.0f,
                nutstore ? ( wd_en ? "Nutstore account" : "坚果云注册账号" ) : sv_tr ( STR_CLOUD_WD_USER_HINT ),
                vis_wd
            );

            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_caption_bold,
                sv_tr ( STR_CLOUD_WD_PASS_LBL ),
                bx + 20.0f + col2_w + 12.0f,
                fy + 106.0f,
                col2_w,
                16.0f,
                pal->text_secondary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );
            draw_textbox (
                pal,
                EDIT_WD_PASS,
                bx + 20.0f + col2_w + 12.0f,
                fy + 126.0f,
                col2_w,
                32.0f,
                nutstore ? ( wd_en ? "Nutstore app password" : "坚果云应用密码" ) : sv_tr ( STR_CLOUD_WD_PASS_HINT ),
                vis_wd
            );

            // Bottom row: DPAPI security hint (left) + Test, Upload/Sync & Download (right)
            const char* wd_up  = ( g_app.cfg.sync_mode == SV_SYNC_INCREMENTAL ) ? sv_tr ( STR_CLOUD_UPLOAD_NOW )
                                                                                : sv_tr ( STR_CLOUD_SYNC_NOW );
            wchar_t     wd_ico = ( g_app.cfg.sync_mode == SV_SYNC_INCREMENTAL ) ? 0xE898 : 0xE895;
            float       w_wdl  = ui_icon_btn_w ( g_app.ren.tf_body_bold, sv_tr ( STR_CLOUD_DOWNLOAD_NOW ), 100.0f );
            float       w_wdu  = ui_icon_btn_w ( g_app.ren.tf_body_bold, wd_up, 100.0f );
            const char* test_label = g_app.wd_testing ? ( wd_en ? "Testing…" : "测试中…" )
                                   : wd_pending ? ( wd_en ? "Test & save" : "测试并保存" )
                                                : sv_tr ( STR_CLOUD_TEST_CONN );
            float       w_wdt  = ui_btn_w ( g_app.ren.tf_body, test_label, 20.0f, 80.0f );
            float       wdl_x  = bx + bw - w_wdl - 20.0f;
            float       wdu_x  = download_only ? wdl_x : wdl_x - 8.0f - w_wdu;
            float       wdt_x  = wdu_x - 8.0f - w_wdt;

            ui_draw_icon ( &g_app.ren, 0xE72E, bx + 18.0f, fy + 174.0f, 16.0f, 20.0f, pal->text_tertiary );
            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_caption,
                nutstore ? ( wd_en ? "Use an app password from Security." : "安全选项 → 第三方应用管理 → 生成密码" )
                         : sv_tr ( STR_CLOUD_WD_DPAPI_HINT ),
                bx + 38.0f,
                fy + 174.0f,
                fmaxf ( 120.0f, wdt_x - ( bx + 48.0f ) ),
                20.0f,
                pal->text_tertiary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );

            draw_button_ex (
                pal,
                wdt_x,
                fy + 168.0f,
                w_wdt,
                32.0f,
                test_label,
                0,
                0.0f,
                0.0f,
                false,
                false,
                ACT_TEST_WD,
                0,
                nullptr
            );
            if ( !download_only )
                draw_button_ex (
                    pal,
                    wdu_x,
                    fy + 168.0f,
                    w_wdu,
                    32.0f,
                    wd_up,
                    wd_ico,
                    0.0f,
                    ht,
                    false,
                    false,
                    ACT_SYNC_WD,
                    0,
                    nullptr
                );
            draw_button_ex (
                pal,
                wdl_x,
                fy + 168.0f,
                w_wdl,
                32.0f,
                sv_tr ( STR_CLOUD_DOWNLOAD_NOW ),
                0xE896,
                0.0f,
                ht,
                false,
                false,
                ACT_DOWNLOAD_WD,
                0,
                nullptr
            );
            ui_pop_clip ( &g_app.ren );
        }
        y += card_h + 12.0f;
    }

    // ------------------------------------------------------------------
    // 6. rclone Card (Auto-detected rclone.conf remotes + custom config)
    // ------------------------------------------------------------------
    {
        float en_t = g_app.anim.card_en[ 3 ];
        if ( en_t < 0.0f )
            en_t = 0.0f;
        if ( en_t > 1.0f )
            en_t = 1.0f;

        float base_h = 80.0f;
        float form_h = 216.0f;
        float card_h = base_h + en_t * form_h;

        bool hov = is_hovered ( bx, y, bw, card_h );
        if ( ( hov ? 1.0f : 0.0f ) != g_app.anim.card_hov_target[ 3 ] )
        {
            g_app.anim.card_hov_target[ 3 ] = hov ? 1.0f : 0.0f;
            if ( anim_system_enabled () )
                anim_kick ();
            else
                g_app.anim.card_hov[ 3 ] = g_app.anim.card_hov_target[ 3 ];
        }
        float        ht   = g_app.anim.card_hov[ 3 ];
        D2D1_COLOR_F cbg  = ui_lerp_color ( pal->card_bg, pal->card_hover, ht );
        D2D1_COLOR_F cbrd = ui_lerp_color ( pal->card_border, pal->ctrl_border, ht );

        ui_fill_round_rect ( &g_app.ren, bx, y, bw, card_h, 8.0f, cbg );
        ui_draw_round_rect ( &g_app.ren, bx, y, bw, card_h, 8.0f, cbrd, 1.0f );
        draw_cloud_progress ( pal, progress, SV_CLOUD_RCLONE, bx, y, bw );

        draw_provider_icon_box ( bx + 20.0f, y + 20.0f, g_app.cfg.rclone.enabled, PROV_ICON_RCLONE );

        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_heading,
            "rclone",
            col_x,
            y + 17.0f,
            72.0f,
            22.0f,
            g_app.cfg.rclone.enabled ? pal->text_primary : pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );

        if ( !g_app.cfg.rclone.enabled )
        {
            const char* st = sv_tr ( STR_CLOUD_STATUS_DISABLED );
            draw_status_pill (
                pal,
                col_x + 76.0f,
                y + 18.0f,
                ui_btn_w ( g_app.ren.tf_caption_bold, st, 24.0f, 70.0f ),
                20.0f,
                st,
                pal->text_tertiary,
                pal->text_secondary,
                pal->neutral_pill_bg
            );
        }
        else if ( g_app.cfg.rclone.remote[ 0 ] )
        {
            const char* st = sv_tr ( STR_CLOUD_STATUS_CONFIGURED );
            draw_status_pill (
                pal,
                col_x + 76.0f,
                y + 18.0f,
                ui_btn_w ( g_app.ren.tf_caption_bold, st, 24.0f, 76.0f ),
                20.0f,
                st,
                pal->accent,
                pal->accent,
                pal->badge_bg
            );
        }
        else
        {
            const char* st = sv_tr ( STR_CLOUD_STATUS_NOT_SETUP );
            draw_status_pill (
                pal,
                col_x + 76.0f,
                y + 18.0f,
                ui_btn_w ( g_app.ren.tf_caption_bold, st, 24.0f, 74.0f ),
                20.0f,
                st,
                pal->warning,
                pal->warning,
                pal->warning_bg
            );
        }
        draw_toggle ( pal, bx + bw - 60.0f, y + 30.0f, g_app.cfg.rclone.enabled, ACT_TOGGLE_RC, 0, nullptr );

        char rc_meta[ SV_MAX_PATH + 64 ];
        if ( g_app.cfg.rclone.remote[ 0 ] )
            snprintf ( rc_meta, sizeof ( rc_meta ), "%s", g_app.cfg.rclone.remote );
        else
            sv_strlcpy ( rc_meta, sv_tr ( STR_CLOUD_RCLONE_DESC ), sizeof ( rc_meta ) );
        ui_draw_icon ( &g_app.ren, 0xE774, col_x - 2.0f, y + 43.0f, 16.0f, 18.0f, pal->text_tertiary );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_caption,
            rc_meta,
            col_x + 18.0f,
            y + 43.0f,
            col_w - 86.0f,
            18.0f,
            pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );

        if ( en_t > 0.02f )
        {
            ui_push_clip ( &g_app.ren, bx, y + base_h - 2.0f, bw, card_h - base_h + 2.0f );
            float fy = y + 78.0f;
            ui_draw_line ( &g_app.ren, bx + 20.0f, fy, bx + bw - 20.0f, fy, pal->divider, 1.0f );

            const char* rm_lbl = sv_tr ( STR_CLOUD_RC_REMOTES );
            float       rm_w   = ui_measure_text_width ( &g_app.ren, g_app.ren.tf_caption, rm_lbl ) + 8.0f;
            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_caption,
                rm_lbl,
                bx + 20.0f,
                fy + 12.0f,
                rm_w,
                22.0f,
                pal->text_tertiary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );
            float chip_x   = bx + 24.0f + rm_w;
            float max_chip = bx + bw - 88.0f;
            if ( g_app.rclone_remotes.count == 0 )
            {
                ui_draw_text (
                    &g_app.ren,
                    g_app.ren.tf_caption,
                    sv_tr ( STR_CLOUD_RC_NO_REMOTES ),
                    chip_x,
                    fy + 12.0f,
                    fmaxf ( 120.0f, max_chip - chip_x ),
                    22.0f,
                    pal->text_tertiary,
                    DWRITE_TEXT_ALIGNMENT_LEADING,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                );
            }
            else
            {
                size_t show_n = g_app.rclone_remotes.count < 6 ? g_app.rclone_remotes.count : 6;
                for ( size_t p = 0; p < show_n; ++p )
                {
                    const char* rname = g_app.rclone_remotes.items[ p ];
                    float       cw_p  = ui_btn_w ( g_app.ren.tf_caption_bold, rname, 18.0f, 52.0f );
                    if ( chip_x + cw_p > max_chip )
                        break;
                    bool chov = is_hovered ( chip_x, fy + 11.0f, cw_p, 24.0f );
                    ui_fill_round_rect (
                        &g_app.ren,
                        chip_x,
                        fy + 11.0f,
                        cw_p,
                        24.0f,
                        12.0f,
                        chov ? pal->ctrl_hover : pal->neutral_pill_bg
                    );
                    ui_draw_text (
                        &g_app.ren,
                        g_app.ren.tf_caption_bold,
                        rname,
                        chip_x,
                        fy + 11.0f,
                        cw_p,
                        24.0f,
                        chov ? pal->text_primary : pal->text_secondary,
                        DWRITE_TEXT_ALIGNMENT_CENTER,
                        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                    );
                    add_hit ( chip_x, fy + 11.0f, cw_p, 24.0f, ACT_RCLONE_PRESET, (int) p, rname );
                    chip_x += cw_p + 8.0f;
                }
            }
            const char* ref_lbl = sv_tr ( STR_CLOUD_RC_REFRESH );
            float       ref_w   = ui_btn_w ( g_app.ren.tf_caption_bold, ref_lbl, 18.0f, 52.0f );
            float       ref_x   = bx + bw - 20.0f - ref_w;
            bool        rhov    = is_hovered ( ref_x, fy + 11.0f, ref_w, 24.0f );
            ui_fill_round_rect (
                &g_app.ren,
                ref_x,
                fy + 11.0f,
                ref_w,
                24.0f,
                12.0f,
                rhov ? pal->ctrl_hover : pal->neutral_pill_bg
            );
            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_caption_bold,
                ref_lbl,
                ref_x,
                fy + 11.0f,
                ref_w,
                24.0f,
                rhov ? pal->text_primary : pal->text_secondary,
                DWRITE_TEXT_ALIGNMENT_CENTER,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );
            add_hit ( ref_x, fy + 11.0f, ref_w, 24.0f, ACT_REFRESH_RC_REMOTES, 0, nullptr );

            bool  vis_rc  = ( en_t > 0.65f ) && ( fy + 160.0f > clip_top ) && ( fy < clip_top + clip_h );
            float inner_w = bw - 40.0f;
            float brw_w   = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_SET_BROWSE ), 18.0f, 76.0f );

            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_caption_bold,
                sv_tr ( STR_CLOUD_RC_REMOTE_LBL ),
                bx + 20.0f,
                fy + 44.0f,
                320.0f,
                16.0f,
                pal->text_secondary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );
            draw_textbox (
                pal,
                EDIT_RC_REMOTE,
                bx + 20.0f,
                fy + 64.0f,
                inner_w,
                32.0f,
                sv_tr ( STR_CLOUD_RC_REMOTE_HINT ),
                vis_rc
            );

            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_caption_bold,
                sv_tr ( STR_CLOUD_RC_CFG_LBL ),
                bx + 20.0f,
                fy + 106.0f,
                inner_w,
                16.0f,
                pal->text_secondary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );
            draw_textbox (
                pal,
                EDIT_RC_CONFIG,
                bx + 20.0f,
                fy + 126.0f,
                inner_w - brw_w - 8.0f,
                32.0f,
                sv_tr ( STR_CLOUD_RC_CFG_HINT ),
                vis_rc
            );
            draw_button_ex (
                pal,
                bx + 20.0f + inner_w - brw_w,
                fy + 126.0f,
                brw_w,
                32.0f,
                sv_tr ( STR_SET_BROWSE ),
                0,
                0.0f,
                0.0f,
                false,
                false,
                ACT_PICK_RC_CONFIG,
                0,
                nullptr
            );

            const char* rc_up  = ( g_app.cfg.sync_mode == SV_SYNC_INCREMENTAL ) ? sv_tr ( STR_CLOUD_UPLOAD_NOW )
                                                                                : sv_tr ( STR_CLOUD_SYNC_NOW );
            wchar_t     rc_ico = ( g_app.cfg.sync_mode == SV_SYNC_INCREMENTAL ) ? 0xE898 : 0xE895;
            float       w_rdl  = ui_icon_btn_w ( g_app.ren.tf_body_bold, sv_tr ( STR_CLOUD_DOWNLOAD_NOW ), 100.0f );
            float       w_rdu  = ui_icon_btn_w ( g_app.ren.tf_body_bold, rc_up, 100.0f );
            float       w_rdt  = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_CLOUD_TEST_CONN ), 20.0f, 80.0f );
            float       rdl_x  = bx + bw - w_rdl - 20.0f;
            float       rdu_x  = download_only ? rdl_x : rdl_x - 8.0f - w_rdu;
            float       rdt_x  = rdu_x - 8.0f - w_rdt;

            ui_draw_icon (
                &g_app.ren,
                g_app.rclone_bin_available ? 0xE73E : 0xE7BA,
                bx + 18.0f,
                fy + 174.0f,
                16.0f,
                20.0f,
                g_app.rclone_bin_available ? pal->success : pal->warning
            );
            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_caption,
                g_app.rclone_bin_available ? sv_tr ( STR_CLOUD_RC_BIN_OK ) : sv_tr ( STR_CLOUD_RC_BIN_MISSING ),
                bx + 38.0f,
                fy + 174.0f,
                fmaxf ( 120.0f, rdt_x - ( bx + 48.0f ) ),
                20.0f,
                g_app.rclone_bin_available ? pal->text_tertiary : pal->warning,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );

            draw_button_ex (
                pal,
                rdt_x,
                fy + 168.0f,
                w_rdt,
                32.0f,
                sv_tr ( STR_CLOUD_TEST_CONN ),
                0,
                0.0f,
                0.0f,
                false,
                false,
                ACT_TEST_RC,
                0,
                nullptr
            );
            if ( !download_only )
                draw_button_ex (
                    pal,
                    rdu_x,
                    fy + 168.0f,
                    w_rdu,
                    32.0f,
                    rc_up,
                    rc_ico,
                    0.0f,
                    ht,
                    false,
                    false,
                    ACT_SYNC_RC,
                    0,
                    nullptr
                );
            draw_button_ex (
                pal,
                rdl_x,
                fy + 168.0f,
                w_rdl,
                32.0f,
                sv_tr ( STR_CLOUD_DOWNLOAD_NOW ),
                0xE896,
                0.0f,
                ht,
                false,
                false,
                ACT_DOWNLOAD_RC,
                0,
                nullptr
            );
            ui_pop_clip ( &g_app.ren );
        }
        y += card_h + 16.0f;
    }

    ui_pop_clip ( &g_app.ren );
    clip_hits_range ( cloud_hit_start, cx - 4.0f, clip_top, cw + 8.0f, clip_h );
    g_app.content_h[ TAB_CLOUD ] = ( y + g_app.scroll_y[ TAB_CLOUD ] ) - clip_top + 24.0f;
}

static void draw_tab_logs ( const UiPalette* pal, float cx, float cy, float cw, float ch )
{
    const char* ltitle = sv_tr ( STR_LOG_TITLE );
    float       lt_w   = ui_btn_w ( g_app.ren.tf_title, ltitle, 12.0f, 96.0f );
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_title,
        ltitle,
        cx,
        cy,
        lt_w,
        32,
        pal->text_primary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );

    char log_path[ SV_MAX_PATH ] = "", log_hdr[ SV_MAX_PATH + 64 ];
    sv_log_get_path ( log_path, sizeof ( log_path ) );
    int keep_d = 7, max_mb = 10;
    sv_log_get_retention ( &keep_d, &max_mb );
    snprintf ( log_hdr, sizeof ( log_hdr ), "%s  (%dd / %d MB)", log_path, keep_d, max_mb );
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_caption,
        log_hdr,
        cx + lt_w + 4.0f,
        cy + 3,
        cw - lt_w - 10.0f,
        28,
        pal->text_secondary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );

    float       bar_y  = cy + 40.0f;
    const char* flbl   = sv_tr ( STR_LOG_FILTER_LABEL );
    float       flbl_w = ui_btn_w ( g_app.ren.tf_body, flbl, 8.0f, 48.0f );
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_body,
        flbl,
        cx,
        bar_y,
        flbl_w,
        28,
        pal->text_primary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    DropdownItem kLogFilterItems[ 2 ] = {
        { sv_tr ( STR_LOG_FILTER_ALL ), 0 },
        { sv_tr ( STR_LOG_FILTER_ERR ), 1 },
    };
    draw_dropdown (
        pal,
        DD_LOG_FILTER,
        cx + flbl_w + 4.0f,
        bar_y,
        148,
        28,
        nullptr,
        kLogFilterItems,
        2,
        g_app.log_filter,
        true
    );

    float rx    = cx + cw;
    float w_clr = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_LOG_CLEAR ), 20.0f, 64.0f );
    float w_opn = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_LOG_OPEN_DIR ), 22.0f, 92.0f );
    float w_cpy = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_LOG_COPY_ALL ), 20.0f, 76.0f );
    float w_ref = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_LOG_REFRESH ), 20.0f, 64.0f );
    float x_clr = rx - w_clr;
    float x_opn = x_clr - w_opn - 6.0f;
    float x_cpy = x_opn - w_cpy - 6.0f;
    float x_ref = x_cpy - w_ref - 6.0f;
    draw_button ( pal, x_ref, bar_y, w_ref, 28, sv_tr ( STR_LOG_REFRESH ), false, false, ACT_LOG_REFRESH, 0, nullptr );
    draw_button (
        pal,
        x_cpy,
        bar_y,
        w_cpy,
        28,
        sv_tr ( STR_LOG_COPY_ALL ),
        false,
        false,
        ACT_LOG_COPY_ALL,
        0,
        nullptr
    );
    draw_button (
        pal,
        x_opn,
        bar_y,
        w_opn,
        28,
        sv_tr ( STR_LOG_OPEN_DIR ),
        false,
        false,
        ACT_LOG_OPEN_FILE,
        0,
        nullptr
    );
    draw_button ( pal, x_clr, bar_y, w_clr, 28, sv_tr ( STR_LOG_CLEAR ), false, true, ACT_LOG_CLEAR, 0, nullptr );

    if ( !g_app.log_cache )
        reload_log_cache ();

    float box_y = bar_y + 38.0f;
    float box_h = ch - ( box_y - cy );
    ui_fill_round_rect ( &g_app.ren, cx, box_y, cw - 4, box_h, 8.0f, pal->card_bg );
    ui_draw_round_rect ( &g_app.ren, cx, box_y, cw - 4, box_h, 8.0f, pal->card_border, 1.0f );

    ui_push_clip ( &g_app.ren, cx + 10.0f, box_y + 8.0f, cw - 24.0f, box_h - 16.0f );

    int         shown   = 0;
    float       y       = box_y + 10.0f - g_app.scroll_y[ TAB_LOGS ];
    float       total_h = 0.0f;
    const char* p       = g_app.log_cache ? g_app.log_cache : "";
    while ( *p )
    {
        const char* nl  = strchr ( p, '\n' );
        size_t      len = nl ? (size_t) ( nl - p ) : strlen ( p );
        while ( len > 0 && ( p[ len - 1 ] == '\r' || p[ len - 1 ] == '\n' ) )
            --len;
        if ( len > 0 )
        {
            size_t cpy = len < 1023 ? len : 1023;
            char   line[ 1024 ];
            memcpy ( line, p, cpy );
            line[ cpy ] = '\0';

            bool is_err  = strstr ( line, "[ERROR]" ) != nullptr || strstr ( line, "[ERR]" ) != nullptr;
            bool is_warn = strstr ( line, "[WARN]" ) != nullptr;
            if ( g_app.log_filter == 0 || is_err || is_warn )
            {
                size_t cols = 0;
                for ( size_t k = 0; k < cpy; ++k )
                {
                    unsigned char lc = (unsigned char) line[ k ];
                    if ( lc < 0x80 )
                        ++cols;
                    else if ( ( lc & 0xC0 ) != 0x80 )
                        cols += 2;
                }
                float rh = ( cols > 180 ) ? 38.0f : 22.0f;
                if ( y + rh >= box_y && y <= box_y + box_h )
                {
                    D2D1_COLOR_F fg = is_err ? pal->danger : ( is_warn ? pal->warning : pal->text_primary );
                    ui_draw_text (
                        &g_app.ren,
                        g_app.ren.tf_caption,
                        line,
                        cx + 14.0f,
                        y,
                        cw - 32.0f,
                        rh,
                        fg,
                        DWRITE_TEXT_ALIGNMENT_LEADING,
                        DWRITE_PARAGRAPH_ALIGNMENT_NEAR
                    );
                }
                y += rh;
                total_h += rh;
                ++shown;
            }
        }
        if ( !nl )
            break;
        p = nl + 1;
    }

    if ( shown == 0 )
    {
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_body,
            sv_tr ( STR_LOG_EMPTY ),
            cx + 16.0f,
            box_y + 36.0f,
            cw - 36.0f,
            36.0f,
            pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_CENTER,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
    }

    ui_pop_clip ( &g_app.ren );
    g_app.tab_viewport_h[ TAB_LOGS ] = box_h - 16.0f;
    g_app.content_h[ TAB_LOGS ]      = total_h + 24.0f;
}

static void draw_settings_icon_tile (
    const UiPalette* pal,
    float            x,
    float            y,
    wchar_t          glyph,
    D2D1_COLOR_F     fg,
    D2D1_COLOR_F     bg
)
{
    (void) pal;
    ui_fill_round_rect ( &g_app.ren, x, y, 38.0f, 38.0f, 9.0f, bg );
    ui_draw_icon ( &g_app.ren, glyph, x, y, 38.0f, 38.0f, fg );
}

static void draw_tab_settings ( const UiPalette* pal, float cx, float cy, float cw, float ch )
{
    float sx = cx + fmaxf ( 0.0f, ( cw - 880.0f ) * 0.5f );
    float sw = fminf ( cw - 8.0f, 880.0f );

    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_page_title,
        sv_tr ( STR_SET_TITLE ),
        sx,
        cy,
        340.0f,
        38.0f,
        pal->text_primary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );

    const char* guide_label = guide_text[ sv_i18n_get_lang () ].title;
    float guide_w = ui_icon_btn_w ( g_app.ren.tf_body, guide_label, 108.0f );
    draw_button_ex ( pal, sx + sw - guide_w, cy + 3.0f, guide_w, 32.0f, guide_label, 0xE897,
                     0.0f, 0.0f, false, false, ACT_GUIDE_OPEN, 0, nullptr );
    int   set_hit_start                  = g_app.hit_count;
    float clip_top                       = cy + 44.0f;
    float clip_h                         = ch - 44.0f;
    g_app.tab_viewport_h[ TAB_SETTINGS ] = clip_h;
    ui_push_clip ( &g_app.ren, cx - 4.0f, clip_top, cw + 8.0f, clip_h );

    float y     = clip_top + 4.0f - g_app.scroll_y[ TAB_SETTINGS ];
    float col_x = sx + 20.0f + 50.0f;

    // ------------------------------------------------------------------
    // Card 1: Background Service (后台守护服务 GameSaver / gs)
    // ------------------------------------------------------------------
    {
        float card_h = 120.0f;
        ui_fill_round_rect ( &g_app.ren, sx, y, sw, card_h, 10.0f, pal->card_bg );
        ui_draw_round_rect ( &g_app.ren, sx, y, sw, card_h, 10.0f, pal->card_border, 1.0f );

        bool         conn   = g_app.agent_status.connected;
        bool         paused = conn && g_app.agent_status.paused;
        D2D1_COLOR_F st_col = !conn ? pal->text_tertiary : ( paused ? pal->warning : pal->success );
        D2D1_COLOR_F st_bg  = !conn ? pal->neutral_pill_bg : ( paused ? pal->warning_bg : pal->success_bg );
        draw_settings_icon_tile (
            pal,
            sx + 20.0f,
            y + 16.0f,
            0xE950,
            conn ? st_col : pal->text_secondary,
            conn ? st_bg : pal->neutral_pill_bg
        );

        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_heading,
            sv_tr ( STR_SET_AGENT_CARD ),
            col_x,
            y + 14.0f,
            sw - 220.0f,
            22.0f,
            pal->text_primary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );

        const char* st_label =
            !conn ? sv_tr ( STR_AGENT_STOPPED ) : ( paused ? sv_tr ( STR_AGENT_PAUSED ) : sv_tr ( STR_AGENT_RUNNING ) );
        float st_pw = ui_btn_w ( g_app.ren.tf_caption_bold, st_label, 26.0f, 92.0f );
        draw_status_pill ( pal, sx + sw - 20.0f - st_pw, y + 16.0f, st_pw, 22.0f, st_label, st_col, st_col, st_bg );

        char info[ 512 ];
        if ( conn )
        {
            const char* active_part =
                g_app.agent_status.active_list[ 0 ] && strcmp ( g_app.agent_status.active_list, "-" ) != 0
                    ? g_app.agent_status.active_list
                    : sv_tr ( STR_SET_ACTIVE_NONE );
            snprintf (
                info,
                sizeof ( info ),
                "PID %u  ·  %.2f MB  ·  %d %s  ·  %.160s",
                g_app.agent_status.pid,
                (double) g_app.agent_status.working_set_kb / 1024.0,
                g_app.agent_status.watched_games,
                sv_tr ( STR_UNIT_GAMES ),
                active_part
            );
        }
        else
        {
            sv_strlcpy ( info, sv_tr ( STR_AGENT_STOPPED ), sizeof ( info ) );
        }
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_caption,
            info,
            col_x,
            y + 37.0f,
            sw - 96.0f,
            18.0f,
            pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );

        ui_draw_line ( &g_app.ren, sx + 20.0f, y + 66.0f, sx + sw - 20.0f, y + 66.0f, pal->divider, 1.0f );

        const char* ag_lbl = conn ? sv_tr ( STR_SET_AGENT_STOP ) : sv_tr ( STR_SET_AGENT_START );
        float       w_ag   = ui_icon_btn_w ( g_app.ren.tf_body, ag_lbl, 128.0f );
        draw_button_ex (
            pal,
            sx + 20.0f,
            y + 78.0f,
            w_ag,
            30.0f,
            ag_lbl,
            conn ? 0xE71A : 0xE768,
            0.0f,
            conn ? 0.0f : 1.0f,
            false,
            conn,
            ACT_AGENT_START_STOP,
            0,
            nullptr
        );
        if ( conn )
        {
            const char* p_lbl = paused ? sv_tr ( STR_SET_AGENT_RESUME ) : sv_tr ( STR_SET_AGENT_PAUSE );
            float       w_pa  = ui_icon_btn_w ( g_app.ren.tf_body, p_lbl, 110.0f );
            draw_button_ex (
                pal,
                sx + 28.0f + w_ag,
                y + 78.0f,
                w_pa,
                30.0f,
                p_lbl,
                paused ? 0xE768 : 0xE769,
                0.0f,
                0.0f,
                false,
                false,
                ACT_AGENT_PAUSE_RESUME,
                0,
                nullptr
            );
        }
        const char* ht_lbl = sv_tr ( STR_TRAY_HIDE_WINDOW );
        float       w_ht   = ui_icon_btn_w ( g_app.ren.tf_body, ht_lbl, 116.0f );
        draw_button_ex (
            pal,
            sx + sw - 20.0f - w_ht,
            y + 78.0f,
            w_ht,
            30.0f,
            ht_lbl,
            0xE74B,
            0.0f,
            0.0f,
            false,
            false,
            ACT_HIDE_TO_TRAY,
            0,
            nullptr
        );
        y += card_h + 14.0f;
    }

    // ------------------------------------------------------------------
    // Card 2: General & Backup Strategy (常规与备份策略)
    // ------------------------------------------------------------------
    {
        float card_h = 412.0f;
        ui_fill_round_rect ( &g_app.ren, sx, y, sw, card_h, 10.0f, pal->card_bg );
        ui_draw_round_rect ( &g_app.ren, sx, y, sw, card_h, 10.0f, pal->card_border, 1.0f );

        draw_settings_icon_tile ( pal, sx + 20.0f, y + 16.0f, 0xE713, pal->accent, pal->badge_bg );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_heading,
            sv_tr ( STR_SET_GENERAL_CARD ),
            col_x,
            y + 23.0f,
            sw - 100.0f,
            24.0f,
            pal->text_primary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );

        ui_draw_line ( &g_app.ren, sx + 20.0f, y + 66.0f, sx + sw - 20.0f, y + 66.0f, pal->divider, 1.0f );

        // Row 1: Symmetric 2-column Dropdowns (Language | Appearance Theme)
        float half_col_w = ( sw - 40.0f - 28.0f ) * 0.5f;
        float col1_x     = sx + 20.0f;
        float col2_x     = col1_x + half_col_w + 28.0f;
        float dd_y       = y + 79.0f;
        float dd_w       = 156.0f;
        bool  dd_vis     = ( dd_y + 30.0f > clip_top && dd_y < clip_top + clip_h );

        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_body,
            sv_tr ( STR_SET_LANGUAGE ),
            col1_x,
            dd_y,
            half_col_w - dd_w - 8.0f,
            30.0f,
            pal->text_primary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        static const DropdownItem kLangItems[ SV_LANG_COUNT ] = {
            { "简体中文", SV_LANG_ZH_CN },
            { "English", SV_LANG_EN },
            { "日本語", SV_LANG_JA },
            { "한국어", SV_LANG_KO },
            { "Español", SV_LANG_ES },
            { "Русский", SV_LANG_RU },
        };
        draw_dropdown (
            pal,
            DD_LANGUAGE,
            col1_x + half_col_w - dd_w,
            dd_y,
            dd_w,
            30.0f,
            nullptr,
            kLangItems,
            SV_LANG_COUNT,
            (int) sv_i18n_get_lang (),
            dd_vis
        );

        ui_draw_line (
            &g_app.ren,
            col1_x + half_col_w + 14.0f,
            dd_y + 3.0f,
            col1_x + half_col_w + 14.0f,
            dd_y + 27.0f,
            pal->divider,
            1.0f
        );

        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_body,
            sv_tr ( STR_SET_THEME ),
            col2_x,
            dd_y,
            half_col_w - dd_w - 8.0f,
            30.0f,
            pal->text_primary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        DropdownItem kThemeItems[ 3 ] = {
            { sv_tr ( STR_SET_THEME_SYSTEM ), SV_THEME_SYSTEM },
            { sv_tr ( STR_SET_THEME_DARK ), SV_THEME_DARK },
            { sv_tr ( STR_SET_THEME_LIGHT ), SV_THEME_LIGHT },
        };
        draw_dropdown (
            pal,
            DD_THEME_MODE,
            col2_x + half_col_w - dd_w,
            dd_y,
            dd_w,
            30.0f,
            nullptr,
            kThemeItems,
            3,
            (int) g_app.cfg.theme,
            dd_vis
        );

        ui_draw_line ( &g_app.ren, sx + 20.0f, y + 122.0f, sx + sw - 20.0f, y + 122.0f, pal->divider, 1.0f );

        // Row 2: Local Backup Directory
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_caption_bold,
            sv_tr ( STR_SET_BACKUP_DIR ),
            sx + 20.0f,
            y + 132.0f,
            320.0f,
            18.0f,
            pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        float w_brw   = ui_btn_w ( g_app.ren.tf_body, sv_tr ( STR_SET_BROWSE ), 24.0f, 88.0f );
        bool  dir_vis = ( y + 184.0f > clip_top && y + 154.0f < clip_top + clip_h );
        draw_textbox (
            pal,
            EDIT_BACKUP_DIR,
            sx + 20.0f,
            y + 154.0f,
            sw - 40.0f - w_brw - 10.0f,
            30.0f,
            "E:\\game_saver",
            dir_vis
        );
        draw_button (
            pal,
            sx + sw - 20.0f - w_brw,
            y + 154.0f,
            w_brw,
            30.0f,
            sv_tr ( STR_SET_BROWSE ),
            false,
            false,
            ACT_BROWSE_BACKUP_DIR,
            0,
            nullptr
        );

        ui_draw_line ( &g_app.ren, sx + 20.0f, y + 198.0f, sx + sw - 20.0f, y + 198.0f, pal->divider, 1.0f );

        // Row 3: Crisp 2-Column Toggle Grid (right-aligned toggles in each column)
        const struct
        {
            const char* label;
            bool        on;
            HitAction   act;
        } kToggles[] = {
            { sv_tr ( STR_SET_AUTOSTART ), g_app.cfg.monitor_autostart, ACT_TOGGLE_AUTOSTART },
            { sv_tr ( STR_SET_ALL_ACCOUNTS ), g_app.cfg.backup_all_accounts, ACT_TOGGLE_ALL_ACCOUNTS },
            { sv_tr ( STR_SET_NOTIFY ), g_app.cfg.monitor_notify, ACT_TOGGLE_NOTIFY },
            { sv_tr ( STR_SET_CLOSE_TO_TRAY ), g_app.cfg.close_to_tray, ACT_TOGGLE_CLOSE_TO_TRAY },
            { sv_tr ( STR_SET_HIDE_TRAY ), g_app.cfg.hide_tray_icon, ACT_TOGGLE_HIDE_TRAY },
            { sv_tr ( STR_SET_SYNC_AFTER_BACKUP ), g_app.cfg.auto_sync_after_backup, ACT_TOGGLE_AUTOSYNC },
        };
        for ( size_t ti = 0; ti < sizeof ( kToggles ) / sizeof ( kToggles[ 0 ] ); ++ti )
        {
            int   tc = ti % 2;
            int   tr = ti / 2;
            float tx = ( tc == 0 ) ? col1_x : col2_x;
            float ty = y + 210.0f + (float) tr * 36.0f;
            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_body,
                kToggles[ ti ].label,
                tx,
                ty,
                half_col_w - 52.0f,
                24.0f,
                pal->text_primary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );
            draw_toggle ( pal, tx + half_col_w - 40.0f, ty + 2.0f, kToggles[ ti ].on, kToggles[ ti ].act, 0, nullptr );
        }
        ui_draw_line (
            &g_app.ren,
            col1_x + half_col_w + 14.0f,
            y + 210.0f,
            col1_x + half_col_w + 14.0f,
            y + 306.0f,
            pal->divider,
            1.0f
        );

        ui_draw_line ( &g_app.ren, sx + 20.0f, y + 320.0f, sx + sw - 20.0f, y + 320.0f, pal->divider, 1.0f );

        // Row 4: Max Backups Stepper (right-aligned [- 10 +])
        float max_y   = y + 332.0f;
        bool  max_vis = ( max_y + 30.0f > clip_top && max_y < clip_top + clip_h );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_body,
            sv_tr ( STR_SET_MAX_BACKUPS ),
            sx + 20.0f,
            max_y,
            sw - 176.0f,
            30.0f,
            pal->text_primary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        draw_numeric_stepper ( pal, EDIT_MAX_BACKUPS, sx + sw - 20.0f - 116.0f, max_y, 116.0f, 30.0f, 1, 999, max_vis );

        ui_draw_text ( &g_app.ren, g_app.ren.tf_body, sv_tr ( STR_SET_CONFIRM_DELETE_VERSION ),
                       sx + 20.0f, y + 370.0f, sw - 96.0f, 30.0f, pal->text_primary,
                       DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER );
        draw_toggle ( pal, sx + sw - 60.0f, y + 375.0f, g_app.cfg.confirm_delete_version,
                      ACT_TOGGLE_CONFIRM_DELETE_VERSION, 0, nullptr );
        y += card_h + 14.0f;
    }

    // ------------------------------------------------------------------
    // Card 3: Log Storage & Auto-Cleanup (日志存储与自动清理)
    // ------------------------------------------------------------------
    {
        float card_h = 122.0f;
        ui_fill_round_rect ( &g_app.ren, sx, y, sw, card_h, 10.0f, pal->card_bg );
        ui_draw_round_rect ( &g_app.ren, sx, y, sw, card_h, 10.0f, pal->card_border, 1.0f );

        draw_settings_icon_tile ( pal, sx + 20.0f, y + 16.0f, 0xE9F9, pal->accent, pal->badge_bg );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_heading,
            sv_tr ( STR_SET_LOG_CARD ),
            col_x,
            y + 23.0f,
            sw - 100.0f,
            24.0f,
            pal->text_primary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );

        ui_draw_line ( &g_app.ren, sx + 20.0f, y + 66.0f, sx + sw - 20.0f, y + 66.0f, pal->divider, 1.0f );

        float half_col_w = ( sw - 40.0f - 28.0f ) * 0.5f;
        float col1_x     = sx + 20.0f;
        float col2_x     = col1_x + half_col_w + 28.0f;
        float row_y      = y + 78.0f;
        bool  log_vis    = ( row_y + 30.0f > clip_top && row_y < clip_top + clip_h );

        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_body,
            sv_tr ( STR_SET_LOG_DAYS ),
            col1_x,
            row_y,
            half_col_w - 126.0f,
            30.0f,
            pal->text_primary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        draw_numeric_stepper ( pal, EDIT_LOG_DAYS, col1_x + half_col_w - 116.0f, row_y, 116.0f, 30.0f, 1, 90, log_vis );

        ui_draw_line (
            &g_app.ren,
            col1_x + half_col_w + 14.0f,
            row_y + 2.0f,
            col1_x + half_col_w + 14.0f,
            row_y + 28.0f,
            pal->divider,
            1.0f
        );

        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_body,
            sv_tr ( STR_SET_LOG_MB ),
            col2_x,
            row_y,
            half_col_w - 126.0f,
            30.0f,
            pal->text_primary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        draw_numeric_stepper ( pal, EDIT_LOG_MB, col2_x + half_col_w - 116.0f, row_y, 116.0f, 30.0f, 1, 100, log_vis );

        y += card_h + 14.0f;
    }

    // ------------------------------------------------------------------
    // Card 4: Parallel Acceleration Settings (并行加速设置)
    // ------------------------------------------------------------------
    {
        bool  stacked = sw < 744.0f;
        float card_h  = stacked ? 154.0f : 124.0f;
        ui_fill_round_rect ( &g_app.ren, sx, y, sw, card_h, 10.0f, pal->card_bg );
        ui_draw_round_rect ( &g_app.ren, sx, y, sw, card_h, 10.0f, pal->card_border, 1.0f );

        draw_settings_icon_tile ( pal, sx + 20.0f, y + 12.0f, 0xE945, pal->accent, pal->badge_bg );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_heading,
            sv_tr ( STR_SET_PERF_CARD ),
            col_x,
            y + 19.0f,
            sw - 100.0f,
            24.0f,
            pal->text_primary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );

        ui_draw_line ( &g_app.ren, sx + 20.0f, y + 58.0f, sx + sw - 20.0f, y + 58.0f, pal->divider, 1.0f );

        float sub_gap  = 12.0f;
        float sub_w    = ( sw - 40.0f - sub_gap * 2.0f ) / 3.0f;
        float sub_y    = y + 68.0f;
        float sub_h    = stacked ? 74.0f : 44.0f;
        bool  conc_vis = ( sub_y + sub_h > clip_top && sub_y < clip_top + clip_h );
        const struct
        {
            const char* title;
            EditId      edit_id;
        } kConc[ 3 ] = {
            { sv_tr ( STR_SET_LOCAL_CONC ), EDIT_LOCAL_CONC },
            { sv_tr ( STR_SET_UP_CONC ), EDIT_UPLOAD_CONC },
            { sv_tr ( STR_SET_DOWN_CONC ), EDIT_DOWNLOAD_CONC },
        };
        for ( int ci = 0; ci < 3; ++ci )
        {
            float bx_c = sx + 20.0f + (float) ci * ( sub_w + sub_gap );
            ui_fill_round_rect ( &g_app.ren, bx_c, sub_y, sub_w, sub_h, 8.0f, pal->neutral_pill_bg );
            ui_draw_round_rect ( &g_app.ren, bx_c, sub_y, sub_w, sub_h, 8.0f, pal->layer_border, 1.0f );

            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_body_bold,
                kConc[ ci ].title,
                bx_c + 14.0f,
                sub_y + ( stacked ? 6.0f : 11.0f ),
                stacked ? sub_w - 28.0f : sub_w - 140.0f,
                22.0f,
                pal->text_primary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );
            draw_numeric_stepper (
                pal,
                kConc[ ci ].edit_id,
                stacked ? bx_c + 14.0f : bx_c + sub_w - 116.0f - 12.0f,
                sub_y + ( stacked ? 34.0f : 7.0f ),
                116.0f,
                30.0f,
                1,
                32,
                conc_vis
            );
        }
        y += card_h + 14.0f;
    }

    // ------------------------------------------------------------------
    // Card 5: About (关于)
    // ------------------------------------------------------------------
    {
        float card_h = 82.0f;
        ui_fill_round_rect ( &g_app.ren, sx, y, sw, card_h, 10.0f, pal->card_bg );
        ui_draw_round_rect ( &g_app.ren, sx, y, sw, card_h, 10.0f, pal->card_border, 1.0f );

        if ( g_app.has_app_icon && g_app.app_icon_bmp.bmp )
        {
            ui_fill_round_rect ( &g_app.ren, sx + 20.0f, y + 22.0f, 38.0f, 38.0f, 9.0f, pal->neutral_pill_bg );
            ui_draw_bitmap_hq ( &g_app.ren, &g_app.app_icon_bmp, sx + 25.0f, y + 27.0f, 28.0f, 28.0f );
        }
        else
        {
            draw_settings_icon_tile ( pal, sx + 20.0f, y + 22.0f, 0xE946, pal->accent, pal->badge_bg );
        }

        const char* app_nm = "Game Saver";
        float       nm_w   = ui_measure_text_width ( &g_app.ren, g_app.ren.tf_heading, app_nm ) + 8.0f;
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_heading,
            app_nm,
            col_x,
            y + 18.0f,
            nm_w,
            22.0f,
            pal->text_primary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        float ver_w = ui_btn_w ( g_app.ren.tf_caption_bold, SV_APP_VERSION_TAG, 16.0f, 52.0f );
        draw_badge (
            pal,
            col_x + nm_w + 4.0f,
            y + 20.0f,
            ver_w,
            18.0f,
            SV_APP_VERSION_TAG,
            pal->accent,
            pal->badge_bg
        );

        const char* cfg_btn = sv_tr ( STR_SET_OPEN_CONFIG_DIR );
        float       w_cfg   = ui_icon_btn_w ( g_app.ren.tf_body, cfg_btn, 128.0f );
        char        about[ 256 ];
        snprintf ( about, sizeof ( about ), sv_tr ( STR_SET_ABOUT_DESC ), g_app.db.count );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_caption,
            about,
            col_x,
            y + 43.0f,
            sw - 96.0f - w_cfg,
            20.0f,
            pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );

        draw_button_ex (
            pal,
            sx + sw - 20.0f - w_cfg,
            y + ( card_h - 30.0f ) * 0.5f,
            w_cfg,
            30.0f,
            cfg_btn,
            0xE8B7,
            0.0f,
            0.0f,
            false,
            false,
            ACT_OPEN_CONFIG_DIR,
            0,
            nullptr
        );
        y += card_h;
    }

    ui_pop_clip ( &g_app.ren );
    clip_hits_range ( set_hit_start, cx - 4.0f, clip_top, cw + 8.0f, clip_h );
    g_app.content_h[ TAB_SETTINGS ] = ( y + g_app.scroll_y[ TAB_SETTINGS ] ) - ( clip_top + 4.0f ) + 28.0f;
}

static void draw_progress_banner ( const UiPalette* pal, float x, float y, float w, const SvProgressInfo* progress )
{
    const SvProgressInfo p             = *progress;
    D2D1_COLOR_F         accent        = cloud_progress_color ( pal, p.provider );
    D2D1_COLOR_F         overall_color = p.provider != SV_CLOUD_NONE ? accent : pal->success;
    D2D1_COLOR_F caption = p.provider != SV_CLOUD_NONE ? ui_lerp_color ( accent, pal->text_primary, 0.23f ) : accent;
    ui_fill_round_rect ( &g_app.ren, x, y, w - 8.0f, 92.0f, 8.0f, pal->card_bg );
    ui_draw_round_rect ( &g_app.ren, x, y, w - 8.0f, 92.0f, 8.0f, accent, 1.2f );

    bool        en      = sv_i18n_get_lang () == SV_LANG_EN;
    bool        scan    = p.phase == SV_PROG_CLOUD_SCAN;
    bool        checked = p.up_to_date;
    bool        prune   = p.phase == SV_PROG_CLOUD_PRUNE;
    bool        local   = p.phase == SV_PROG_LOCAL_BACKUP;
    char        top_left[ 384 ], top_right[ 96 ];
    float       inner_w = w - 36.0f;
    const char* title   = p.cur_game_title[ 0 ] ? p.cur_game_title : ( en ? "Preparing" : "准备中" );
    const char* label   = local ? ( en ? "Save paths" : "当前游戏存档路径" )
                        : scan  ? ( p.remote_scan ? ( en ? "Checking folders" : "核对云端目录" )
                                                  : ( en ? "Checking backups" : "核对备份" ) )
                        : p.phase == SV_PROG_CLOUD_DOWNLOAD ? ( en ? "Downloading" : "下载备份" )
                                                            : ( en ? "Uploading" : "上传备份" );
    if ( checked || prune )
        snprintf (
            top_left,
            sizeof ( top_left ),
            "%s  ·  %s",
            prune ? ( en ? "Removing old backups" : "清理旧备份" ) : ( en ? "Check complete" : "核对完成" ),
            p.cur_provider
        );
    else
        snprintf (
            top_left,
            sizeof ( top_left ),
            "%s  ·  %s%s%s%s",
            label,
            title,
            p.cur_provider[ 0 ] ? "  (" : "",
            p.cur_provider,
            p.cur_provider[ 0 ] ? ")" : ""
        );
    int   done      = local ? p.cur_done : p.provider_done;
    int   total     = local ? p.cur_total : p.provider_total;
    float top_ratio = checked ? 1.0f : total > 0 ? (float) done / (float) total : 0.0f;
    if ( checked )
        sv_strlcpy ( top_right, en ? "Up to date" : "已是最新", sizeof ( top_right ) );
    else if ( scan && !total )
        sv_strlcpy ( top_right, en ? "Checking..." : "正在核对…", sizeof ( top_right ) );
    else
    {
        const char* unit = local ? ( en ? ( total == 1 ? "path" : "paths" ) : "处" )
                         : scan  ? ( p.remote_scan ? ( en ? ( total == 1 ? "folder" : "folders" ) : "个目录" )
                                                   : ( en ? ( total == 1 ? "game" : "games" ) : "款游戏" ) )
                                 : ( en ? ( total == 1 ? "version" : "versions" ) : "份" );
        snprintf (
            top_right,
            sizeof ( top_right ),
            "%d / %d %s (%d%%)",
            done,
            total,
            unit,
            total ? (int) ( (int64_t) done * 100 / total ) : 0
        );
    }

    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_body_bold,
        top_left,
        x + 14.0f,
        y + 7.0f,
        inner_w - 150.0f,
        20.0f,
        pal->text_primary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_caption,
        top_right,
        x + 14.0f + inner_w - 146.0f,
        y + 7.0f,
        146.0f,
        20.0f,
        caption,
        DWRITE_TEXT_ALIGNMENT_TRAILING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    draw_progress_bar_line ( pal, x + 14.0f, y + 31.0f, inner_w, 7.0f, top_ratio, accent );

    char bot_left[ 192 ], bot_right[ 128 ];
    snprintf (
        bot_left,
        sizeof ( bot_left ),
        "%s  ·  %s",
        scan    ? ( en ? "Clouds checked" : "云盘核对进度" )
        : prune ? ( en ? "Overall cleanup" : "清理总进度" )
                : ( en ? "Games completed" : "游戏完成进度" ),
        p.mode_label[ 0 ] ? p.mode_label : ( en ? "Running" : "执行中" )
    );
    int ov_den = scan || prune ? p.overall_items_total : p.overall_games_total;
    int ov_num = scan || prune ? p.overall_items_done : p.overall_games_done;
    if ( checked )
        sv_strlcpy ( bot_right, en ? "No changes needed" : "无需传输", sizeof ( bot_right ) );
    else if ( prune )
        snprintf ( bot_right, sizeof ( bot_right ), en ? "%d / %d removed" : "已清理 %d / %d 份", ov_num, ov_den );
    else if ( scan && ov_den > 0 )
        snprintf ( bot_right, sizeof ( bot_right ), en ? "%d / %d checked" : "已核对 %d / %d 个云盘", ov_num, ov_den );
    else if ( scan )
        sv_strlcpy ( bot_right, en ? "Preparing..." : "正在准备…", sizeof ( bot_right ) );
    else
        snprintf (
            bot_right,
            sizeof ( bot_right ),
            en ? ( ov_den == 1 ? "%d / %d game (%d%%)" : "%d / %d games (%d%%)" ) : "%d / %d 款游戏 (%d%%)",
            ov_num,
            ov_den,
            ov_den ? ( ov_num * 100 ) / ov_den : 0
        );

    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_body_bold,
        bot_left,
        x + 14.0f,
        y + 48.0f,
        inner_w - 250.0f,
        20.0f,
        pal->text_primary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_caption,
        bot_right,
        x + 14.0f + inner_w - 246.0f,
        y + 48.0f,
        246.0f,
        20.0f,
        p.provider != SV_CLOUD_NONE ? caption : overall_color,
        DWRITE_TEXT_ALIGNMENT_TRAILING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    draw_progress_bar_line (
        pal,
        x + 14.0f,
        y + 72.0f,
        inner_w,
        7.0f,
        ov_den > 0 ? (float) ov_num / (float) ov_den : 0.0f,
        overall_color
    );
}

static void draw_restore_popover_overlay ( const UiPalette* pal )
{
    if ( !g_app.restore_popover_open || g_app.tab != TAB_RESTORE )
        return;

    float pop_w = 208.0f;
    float pop_h = 8.0f + 20.0f + 4.0f * 34.0f + 6.0f;
    float pop_x = g_app.restore_pop_anchor_r - pop_w;
    if ( pop_x < 12.0f )
        pop_x = 12.0f;
    if ( pop_x + pop_w > g_app.win_w - 12.0f )
        pop_x = g_app.win_w - 12.0f - pop_w;
    float pop_y = g_app.restore_pop_anchor_y;
    if ( pop_y + pop_h > g_app.win_h - 12.0f )
        pop_y = g_app.win_h - 12.0f - pop_h;

    add_hit ( 0.0f, 0.0f, g_app.win_w, g_app.win_h, ACT_CLOSE_RESTORE_POPOVER, 0, nullptr );
    // Keep the inline view controls above the dismiss layer, below the menu.
    for ( int i = 0, count = g_app.hit_count; i < count; ++i )
    {
        const HitBox* hit = &g_app.hits[ i ];
        if ( hit->act == ACT_SET_RESTORE_VIEW )
            add_hit ( hit->x, hit->y, hit->w, hit->h, hit->act, hit->idx, nullptr );
    }

    D2D1_COLOR_F sh_col = { 0.0f, 0.0f, 0.0f, pal->is_dark ? 0.45f : 0.18f };
    ui_fill_round_rect ( &g_app.ren, pop_x + 2.0f, pop_y + 4.0f, pop_w, pop_h, 8.0f, sh_col );

    D2D1_COLOR_F pop_bg =
        pal->is_dark ? (D2D1_COLOR_F) { 0.145f, 0.155f, 0.185f, 1.0f } : (D2D1_COLOR_F) { 0.99f, 0.99f, 1.00f, 1.0f };
    ui_fill_round_rect ( &g_app.ren, pop_x, pop_y, pop_w, pop_h, 8.0f, pop_bg );
    ui_draw_round_rect ( &g_app.ren, pop_x, pop_y, pop_w, pop_h, 8.0f, pal->ctrl_border, 1.0f );
    add_hit ( pop_x, pop_y, pop_w, pop_h, ACT_RESTORE_POPOVER_NOOP, 0, nullptr );

    float ry = pop_y + 8.0f;
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_caption_bold,
        sv_tr ( STR_HIST_SORT_BY ),
        pop_x + 14.0f,
        ry,
        pop_w - 28.0f,
        18.0f,
        pal->text_tertiary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    ry += 20.0f;

    int  cur_cat = restore_sort_category ( g_app.cfg.restore_sort_mode );
    bool is_up   = restore_sort_is_asc_arrow ( g_app.cfg.restore_sort_mode );
    for ( int cat = 0; cat < 4; ++cat )
    {
        bool active = ( cat == cur_cat );
        bool hov    = is_hovered ( pop_x + 6.0f, ry, pop_w - 12.0f, 32.0f );
        if ( hov || active )
        {
            ui_fill_round_rect (
                &g_app.ren,
                pop_x + 6.0f,
                ry,
                pop_w - 12.0f,
                32.0f,
                5.0f,
                hov ? pal->ctrl_hover : pal->nav_active
            );
        }
        D2D1_COLOR_F fg = active ? pal->accent : ( hov ? pal->text_primary : pal->text_secondary );
        ui_draw_text (
            &g_app.ren,
            active ? g_app.ren.tf_body_bold : g_app.ren.tf_body,
            restore_sort_cat_label ( cat ),
            pop_x + 14.0f,
            ry,
            pop_w - 46.0f,
            32.0f,
            fg,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        if ( active )
        {
            draw_restore_sort_arrow ( pop_x + pop_w - 20.0f, ry + 16.0f, is_up, pal->accent );
        }
        add_hit ( pop_x + 6.0f, ry, pop_w - 12.0f, 32.0f, ACT_SET_RESTORE_SORT_CAT, cat, nullptr );
        ry += 34.0f;
    }
}

// Reuse the game library only while a guide page is sliding. The bitmap stays
// on the render device. A failed copy simply falls back to drawing the library.
static void capture_guide_backdrop ( ID2D1RenderTarget* rt )
{
    UiRenderer* r = &g_app.ren;
    D2D1_BITMAP_PROPERTIES props = {
        .pixelFormat = { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED },
        .dpiX = 96.0f * r->dpi_scale,
        .dpiY = 96.0f * r->dpi_scale,
    };
    D2D1_SIZE_U size = { r->px_w, r->px_h };
    UiBitmap* cache = &g_app.guide_backdrop;
    if ( SUCCEEDED ( ID2D1RenderTarget_CreateBitmap ( rt, size, nullptr, 0, &props, &cache->bmp ) )
         && FAILED ( ID2D1Bitmap_CopyFromRenderTarget ( cache->bmp, nullptr, rt, nullptr ) ) )
        ui_bitmap_free ( cache );
}

void ui_app_on_paint ( void )
{
    if ( !ui_renderer_begin ( &g_app.ren ) )
        return;

    g_app.hit_count = 0;
    memset ( g_app.edit_vis, 0, sizeof ( g_app.edit_vis ) );
    g_app.open_dd_seen  = false;
    UiPalette pal_light = ui_get_palette ( false );
    UiPalette pal_dark  = ui_get_palette ( true );
    UiPalette pal       = ui_lerp_palette ( &pal_light, &pal_dark, g_app.anim.theme_dark_t );
    float     w = g_app.win_w, h = g_app.win_h;

    bool sliding = g_app.modal.kind == MODAL_GETTING_STARTED && g_app.modal.guide_t < 1.0f
                && g_app.anim.modal_target > 0.5f && !g_app.toast_visible;
    ID2D1RenderTarget* rt = (ID2D1RenderTarget*) g_app.ren.d2d_ctx;
    if ( sliding && g_app.guide_backdrop.bmp )
    {
        ID2D1RenderTarget_DrawBitmap ( rt, g_app.guide_backdrop.bmp, nullptr, 1.0f,
                                      D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, nullptr );
        draw_modal_overlay ( &pal );
        ui_renderer_end ( &g_app.ren );
        return;
    }
    if ( !sliding && g_app.guide_backdrop.bmp )
        ui_bitmap_free ( &g_app.guide_backdrop );

    // 1. Custom WinUI 3 TitleBar over Mica (40px height, focus-aware)
    float        ft     = g_app.anim.win_focus_t;
    D2D1_COLOR_F tb_fg  = ui_lerp_color ( pal.text_tertiary, pal.text_primary, ft );
    D2D1_COLOR_F tb_sub = ui_lerp_color ( pal.text_tertiary, pal.text_secondary, ft );
    if ( g_app.has_app_icon && g_app.app_icon_bmp.bmp )
    {
        ui_draw_bitmap_hq ( &g_app.ren, &g_app.app_icon_bmp, 16, 11, 18, 18 );
    }
    else
    {
        ui_draw_icon ( &g_app.ren, 0xE74E, 16, 10, 20, 20, pal.accent );
    }
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_body_bold,
        "Game Saver",
        44,
        0,
        86,
        40,
        tb_fg,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    draw_badge ( &pal, 134, 11, 52, 18, SV_APP_VERSION_TAG, pal.accent, pal.badge_bg );
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_caption,
        sv_tr ( STR_APP_SUBTITLE ),
        196,
        0,
        240,
        40,
        tb_sub,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );

    float cap_w = 46.0f;
    // Quick 6-language selector pill right next to caption buttons
    static const DropdownItem kTbLangItems[ SV_LANG_COUNT ] = {
        { "简体中文", SV_LANG_ZH_CN },
        { "English", SV_LANG_EN },
        { "日本語", SV_LANG_JA },
        { "한국어", SV_LANG_KO },
        { "Español", SV_LANG_ES },
        { "Русский", SV_LANG_RU },
    };
    float lang_dd_w = 104.0f;
    float lang_dd_x = w - cap_w * 3.0f - lang_dd_w - 10.0f;
    draw_dropdown (
        &pal,
        DD_TITLEBAR_LANG,
        lang_dd_x,
        7.0f,
        lang_dd_w,
        26.0f,
        nullptr,
        kTbLangItems,
        SV_LANG_COUNT,
        (int) sv_i18n_get_lang (),
        true
    );

    LONG active_cnt = InterlockedCompareExchange ( &g_app.active_workers, 0, 0 );
    if ( active_cnt > 0 )
    {
        char busy_lbl[ 64 ];
        snprintf ( busy_lbl, sizeof ( busy_lbl ), "%ld %s", active_cnt, sv_tr ( STR_BADGE_ACTIVE ) );
        float bw_b = ui_btn_w ( g_app.ren.tf_caption_bold, busy_lbl, 16.0f, 76.0f );
        draw_badge ( &pal, lang_dd_x - bw_b - 10.0f, 10, bw_b, 20, busy_lbl, pal.accent, pal.badge_bg );
    }

    bool min_hov = ( g_app.nc_hover_ht == HTMINBUTTON ) || is_hovered ( w - cap_w * 3, 0, cap_w, 40 );
    if ( min_hov )
        ui_fill_round_rect ( &g_app.ren, w - cap_w * 3, 0, cap_w, 40, 0, pal.nav_hover );
    ui_draw_icon ( &g_app.ren, 0xE921, w - cap_w * 3, 0, cap_w, 40, tb_fg );
    add_hit ( w - cap_w * 3, 0, cap_w, 40, ACT_CAPTION_MIN, 0, nullptr );

    bool max_hov = ( g_app.nc_hover_ht == HTMAXBUTTON ) || is_hovered ( w - cap_w * 2, 0, cap_w, 40 );
    if ( max_hov )
        ui_fill_round_rect ( &g_app.ren, w - cap_w * 2, 0, cap_w, 40, 0, pal.nav_hover );
    ui_draw_icon ( &g_app.ren, IsZoomed ( g_app.hwnd ) ? 0xE923 : 0xE922, w - cap_w * 2, 0, cap_w, 40, tb_fg );
    add_hit ( w - cap_w * 2, 0, cap_w, 40, ACT_CAPTION_MAX, 0, nullptr );

    bool cls_hov = ( g_app.nc_hover_ht == HTCLOSE ) || is_hovered ( w - cap_w, 0, cap_w, 40 );
    if ( cls_hov )
    {
        D2D1_COLOR_F close_red = { 0.77f, 0.17f, 0.15f, 0.92f };
        ui_fill_round_rect ( &g_app.ren, w - cap_w, 0, cap_w, 40, 0, close_red );
    }
    ui_draw_icon ( &g_app.ren, 0xE8BB, w - cap_w, 0, cap_w, 40, cls_hov ? (D2D1_COLOR_F) { 1, 1, 1, 1 } : tb_fg );
    add_hit ( w - cap_w, 0, cap_w, 40, ACT_CAPTION_CLOSE, 0, nullptr );

    // 2. NavigationView Left Pane (slim dynamic width, transparent over Mica)
    const char* ag_title = g_app.agent_status.connected
                             ? ( g_app.agent_status.paused ? sv_tr ( STR_AGENT_PAUSED ) : sv_tr ( STR_AGENT_RUNNING ) )
                             : sv_tr ( STR_AGENT_STOPPED );
    char        sub_ag[ 64 ];
    if ( g_app.agent_status.connected )
        snprintf ( sub_ag, sizeof ( sub_ag ), "%d %s", g_app.agent_status.watched_games, sv_tr ( STR_UNIT_GAMES ) );
    else
        sv_strlcpy ( sub_ag, sv_tr ( STR_AGENT_CLICK_SETUP ), sizeof ( sub_ag ) );

    float max_nav_tw = 0.0f;
    for ( int s = 0; s < 6; ++s )
    {
        float nw = ui_measure_text_width ( &g_app.ren, g_app.ren.tf_body_bold, sv_tr ( k_nav_order[ s ].str_id ) );
        if ( nw > max_nav_tw )
            max_nav_tw = nw;
    }
    float ag_tw1   = ui_measure_text_width ( &g_app.ren, g_app.ren.tf_body_bold, ag_title );
    float ag_tw2   = ui_measure_text_width ( &g_app.ren, g_app.ren.tf_caption, sub_ag );
    float need_nav = 44.0f + ceilf ( max_nav_tw ) + 18.0f;
    float need_ag  = 32.0f + ceilf ( fmaxf ( ag_tw1, ag_tw2 ) ) + 18.0f;
    float nav_w    = fminf ( 204.0f, fmaxf ( 152.0f, fmaxf ( need_nav, need_ag ) ) );

    D2D1_COLOR_F nav_accent = ui_lerp_color ( pal.text_tertiary, pal.accent, ft );
    for ( int s = 0; s < 6; ++s )
    {
        float ny     = 52.0f + (float) s * 40.0f;
        bool  active = ( g_app.tab == k_nav_order[ s ].tab );
        bool  hov    = is_hovered ( 8, ny, nav_w - 16, 36 );
        if ( active || hov )
        {
            ui_fill_round_rect ( &g_app.ren, 8, ny, nav_w - 16, 36, 4.0f, active ? pal.nav_active : pal.nav_hover );
        }
        ui_draw_icon ( &g_app.ren, k_nav_order[ s ].icon, 16, ny, 22, 36, active ? nav_accent : pal.text_secondary );
        ui_draw_text (
            &g_app.ren,
            active ? g_app.ren.tf_body_bold : g_app.ren.tf_body,
            sv_tr ( k_nav_order[ s ].str_id ),
            44,
            ny,
            nav_w - 56,
            36,
            active ? pal.text_primary : pal.text_secondary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        add_hit ( 8, ny, nav_w - 16, 36, ACT_NAV_TAB, (int) k_nav_order[ s ].tab, nullptr );
    }
    // Animated Stretch-Slide Active Indicator Pill (3px wide, focus-aware Accent)
    float ind_h = g_app.anim.nav_bot - g_app.anim.nav_top;
    if ( ind_h < 16.0f )
        ind_h = 16.0f;
    ui_fill_round_rect ( &g_app.ren, 8.0f, g_app.anim.nav_top, 3.0f, ind_h, 1.5f, nav_accent );

    // Sidebar Footer: Agent Status Card + Tray/Theme Icons
    float footer_row_y = h - 38.0f;
    float pill_y       = footer_row_y - 60.0f;
    ui_fill_round_rect ( &g_app.ren, 10, pill_y, nav_w - 20, 52, 8.0f, pal.card_bg );
    ui_draw_round_rect ( &g_app.ren, 10, pill_y, nav_w - 20, 52, 8.0f, pal.card_border, 1.0f );
    D2D1_COLOR_F dot_col =
        !g_app.agent_status.connected ? pal.text_tertiary : ( g_app.agent_status.paused ? pal.warning : pal.success );
    ui_fill_circle ( &g_app.ren, 22, pill_y + 19, 4.0f, dot_col );
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_body_bold,
        ag_title,
        32,
        pill_y + 8,
        nav_w - 46,
        20,
        pal.text_primary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    ui_draw_text (
        &g_app.ren,
        g_app.ren.tf_caption,
        sub_ag,
        32,
        pill_y + 27,
        nav_w - 46,
        18,
        pal.text_tertiary,
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER
    );
    add_hit ( 10, pill_y, nav_w - 20, 52, ACT_NAV_TAB, TAB_SETTINGS, nullptr );

    // Subtle Hide-to-Tray & Sun/Moon Theme Toggle in sidebar footer
    float th_x   = nav_w - 38.0f;
    float tr_x   = th_x - 30.0f;
    bool  tr_hov = is_hovered ( tr_x, footer_row_y, 28.0f, 28.0f );
    if ( tr_hov )
        ui_fill_round_rect ( &g_app.ren, tr_x, footer_row_y, 28.0f, 28.0f, 4.0f, pal.nav_hover );
    ui_draw_icon (
        &g_app.ren,
        0xE74B,
        tr_x,
        footer_row_y,
        28.0f,
        28.0f,
        tr_hov ? pal.text_primary : pal.text_secondary
    );
    add_hit ( tr_x, footer_row_y, 28.0f, 28.0f, ACT_HIDE_TO_TRAY, 0, nullptr );

    bool th_hov = is_hovered ( th_x, footer_row_y, 28.0f, 28.0f );
    if ( th_hov )
        ui_fill_round_rect ( &g_app.ren, th_x, footer_row_y, 28.0f, 28.0f, 4.0f, pal.nav_hover );
    ui_draw_icon (
        &g_app.ren,
        ui_app_is_dark () ? 0xE706 : 0xE708,
        th_x,
        footer_row_y,
        28.0f,
        28.0f,
        th_hov ? pal.text_primary : pal.text_secondary
    );
    add_hit ( th_x, footer_row_y, 28.0f, 28.0f, ACT_THEME_TOGGLE, 0, nullptr );

    // 3. Elevated Content Layer Surface (Win11 NavigationView style)
    float lx = nav_w, ly = 40.0f, lw = w - nav_w, lh = h - 40.0f;
    ui_fill_round_rect ( &g_app.ren, lx, ly, lw + 8.0f, lh + 8.0f, 8.0f, pal.layer_bg );
    ui_draw_round_rect ( &g_app.ren, lx, ly, lw + 8.0f, lh + 8.0f, 8.0f, pal.layer_border, 1.0f );

    float enter_dy = ( 1.0f - g_app.anim.tab_enter_t ) * 12.0f + ( 1.0f - g_app.anim.open_enter_t ) * 8.0f;
    float cx = lx + 24.0f, cy = ly + 22.0f + enter_dy, cw = lw - 44.0f, ch = lh - 34.0f;
    ui_push_clip ( &g_app.ren, lx + 1.0f, ly + 1.0f, lw - 2.0f, lh - 2.0f );
    // Take one snapshot per frame so the banner and the highlighted card always agree.
    SvProgressInfo progress = { 0 };
    AcquireSRWLockShared ( &g_app.prog_lock );
    bool show_progress = g_app.prog_visible;
    if ( show_progress )
        progress = g_app.prog_live;
    ReleaseSRWLockShared ( &g_app.prog_lock );
    if ( show_progress )
    {
        draw_progress_banner ( &pal, cx, cy, cw, &progress );
        cy += 102.0f;
        ch -= 102.0f;
    }
    switch ( g_app.tab )
    {
    case TAB_BACKUP:
        draw_tab_backup ( &pal, cx, cy, cw, ch );
        break;
    case TAB_RESTORE:
        draw_tab_restore ( &pal, cx, cy, cw, ch );
        break;
    case TAB_CUSTOM:
        draw_tab_custom ( &pal, cx, cy, cw, ch );
        break;
    case TAB_CLOUD:
        draw_tab_cloud ( &pal, cx, cy, cw, ch, &progress );
        break;
    case TAB_LOGS:
        draw_tab_logs ( &pal, cx, cy, cw, ch );
        break;
    case TAB_SETTINGS:
        draw_tab_settings ( &pal, cx, cy, cw, ch );
        break;
    }
    ui_pop_clip ( &g_app.ren );

    if ( g_app.open_dd != DD_NONE )
    {
        if ( !g_app.open_dd_seen )
            g_app.open_dd = DD_NONE;
        else
            draw_dropdown_overlay ( &pal );
    }
    if ( g_app.restore_popover_open )
    {
        if ( g_app.tab != TAB_RESTORE )
            g_app.restore_popover_open = false;
        else
            draw_restore_popover_overlay ( &pal );
    }

    if ( sliding )
        capture_guide_backdrop ( rt );

    // 3b. Unified In-App Direct2D Fluent Modal Dialog Layer
    if ( g_app.modal.kind != MODAL_NONE )
    {
        draw_modal_overlay ( &pal );
    }

    // 4. InfoBar Toast Notification (Smooth slide-in / fade-out)
    if ( g_app.toast_visible && g_app.toast_msg[ 0 ] && g_app.anim.toast_t > 0.01f )
    {
        float        tt = anim_ease_out_cubic ( g_app.anim.toast_t );
        float        tw = 460.0f, th = 42.0f;
        float        tx  = w - tw - 24.0f;
        float        ty  = ( h - th - 22.0f ) + ( 1.0f - tt ) * 18.0f;
        D2D1_COLOR_F tbg = pal.is_dark ? (D2D1_COLOR_F) { 0.18f, 0.19f, 0.21f, 0.96f * tt }
                                       : (D2D1_COLOR_F) { 0.98f, 0.98f, 0.99f, 0.96f * tt };
        D2D1_COLOR_F accent =
            g_app.toast_level == 1 ? pal.success : ( g_app.toast_level == 2 ? pal.danger : pal.accent );
        accent.a *= tt;
        D2D1_COLOR_F ttxt = pal.text_primary;
        ttxt.a *= tt;
        ui_fill_round_rect ( &g_app.ren, tx, ty, tw, th, 8.0f, tbg );
        ui_draw_round_rect ( &g_app.ren, tx, ty, tw, th, 8.0f, accent, 1.1f );
        ui_fill_circle ( &g_app.ren, tx + 20, ty + th * 0.5f, 4.5f, accent );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_body,
            g_app.toast_msg,
            tx + 34,
            ty,
            tw - 48,
            th,
            ttxt,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
    }

    ui_renderer_end ( &g_app.ren );
}

static int find_detected_idx_by_id ( const char* game_id )
{
    if ( !game_id || !game_id[ 0 ] )
        return -1;
    char target_norm[ SV_MAX_ID ];
    normalize_poster_id ( game_id, target_norm, sizeof ( target_norm ) );
    for ( size_t i = 0; i < g_app.detected_count; ++i )
    {
        if ( sv_strcasecmp ( g_app.detected[ i ].entry.id, game_id ) == 0 )
            return (int) i;
        char norm[ SV_MAX_ID ];
        normalize_poster_id ( g_app.detected[ i ].entry.id, norm, sizeof ( norm ) );
        if ( sv_strcasecmp ( norm, target_norm ) == 0 )
            return (int) i;
    }
    return -1;
}

static bool has_install_override_for_game ( const char* game_id )
{
    if ( !game_id || !game_id[ 0 ] )
        return false;
    for ( size_t i = 0; i < g_app.cfg.install_override_ids.count && i < g_app.cfg.install_override_paths.count; ++i )
    {
        if ( sv_strcasecmp ( g_app.cfg.install_override_ids.items[ i ], game_id ) == 0 )
            return true;
    }
    return false;
}

static void strlist_remove_ci ( SvStrList* list, const char* s )
{
    if ( !list || !s || !s[ 0 ] )
        return;
    for ( size_t i = 0; i < list->count; )
    {
        if ( sv_strcasecmp ( list->items[ i ], s ) == 0 )
        {
            free ( list->items[ i ] );
            for ( size_t j = i + 1; j < list->count; ++j )
                list->items[ j - 1 ] = list->items[ j ];
            list->count--;
        }
        else
        {
            ++i;
        }
    }
}

// The action promises the Recycle Bin. Never fall back to permanent removal.
static bool recycle_backup_version ( const char* path )
{
    wchar_t* wide = sv_utf8_to_wide ( path );
    if ( !wide )
        return false;
    IShellItem* item = nullptr;
    HRESULT hr = SHCreateItemFromParsingName ( wide, nullptr, &IID_IShellItem, (void**) &item );
    free ( wide );
    if ( FAILED ( hr ) || !item )
        return false;

    IFileOperation* op = nullptr;
    hr = CoCreateInstance ( &CLSID_FileOperation, nullptr, CLSCTX_INPROC_SERVER, &IID_IFileOperation, (void**) &op );
    BOOL aborted = TRUE;
    if ( SUCCEEDED ( hr ) && op )
    {
        hr = op->lpVtbl->SetOperationFlags ( op, FOFX_RECYCLEONDELETE | FOFX_EARLYFAILURE | FOF_NO_UI );
        if ( SUCCEEDED ( hr ) )
            hr = op->lpVtbl->DeleteItem ( op, item, nullptr );
        if ( SUCCEEDED ( hr ) )
            hr = op->lpVtbl->PerformOperations ( op );
        if ( SUCCEEDED ( hr ) )
            hr = op->lpVtbl->GetAnyOperationsAborted ( op, &aborted );
        op->lpVtbl->Release ( op );
    }
    item->lpVtbl->Release ( item );
    return SUCCEEDED ( hr ) && !aborted && !sv_path_exists ( path );
}

static bool set_delete_confirmation ( bool enabled )
{
    bool previous = g_app.cfg.confirm_delete_version;
    g_app.cfg.confirm_delete_version = enabled;
    if ( sv_config_save ( &g_app.cfg, nullptr ) )
        return true;
    g_app.cfg.confirm_delete_version = previous;
    show_toast ( 2, sv_tr ( STR_DELETE_PREF_FAILED ) );
    return false;
}

static void delete_backup_version ( const char* game_id, const char* version_id, bool skip_prompt )
{
    if ( g_app.deleting_version )
        return;
    // The selection can change during a refresh. Only queue the exact version confirmed.
    int gi = history_group_for_id ( game_id );
    int vi = gi >= 0 ? find_version_idx_by_id ( &g_app.backups[ gi ], version_id, -1 ) : -1;
    if ( vi < 0 )
    {
        show_toast ( 0, sv_tr ( STR_HIST_VER_CHANGED ) );
        reload_backups_and_sync_state ();
        return;
    }
    WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
    if ( job )
    {
        job->task      = WTASK_RECYCLE_VERSION;
        job->bool_arg1 = skip_prompt;
        sv_strlcpy ( job->str_arg, g_app.backups[ gi ].versions[ vi ].full_path, sizeof ( job->str_arg ) );
        g_app.deleting_version = spawn_worker_job ( job, nullptr );
    }
    if ( !g_app.deleting_version )
        show_toast ( 2, sv_tr ( STR_DELETE_VERSION_FAILED ) );
}

static void open_modal_dialog ( ModalKind kind )
{
    g_app.open_dd                = DD_NONE;
    g_app.restore_popover_open   = false;
    g_app.anim.hov_card_idx      = -1;
    g_app.anim.hov_card_t        = 0.0f;
    g_app.anim.hov_card_target   = 0.0f;
    g_app.anim.toggle_init[ 16 ] = false;
    if ( g_app.focused_edit >= 0 )
        set_focused_edit ( -1 );
    if ( kind == MODAL_GETTING_STARTED )
    {
        g_app.modal.guide_page = g_app.modal.guide_previous = 0;
        g_app.modal.guide_from = 0.0f;
        g_app.modal.guide_t    = 1.0f;
    }
    g_app.modal.kind        = kind;
    g_app.anim.modal_target = 1.0f;
    if ( !anim_system_enabled () )
    {
        g_app.anim.modal_t = 1.0f;
    }
    else
    {
        if ( g_app.anim.modal_t < 0.01f )
            g_app.anim.modal_t = 0.01f;
        anim_kick ();
    }
}

// The Linux package is optional. Locate it only when the user opens the guide.
// Never execute it, download it in the background, or require it for pairing.
static bool server_package_at ( wchar_t out[ SV_MAX_PATH ], const wchar_t* dir, const wchar_t* subdir )
{
    int n = swprintf ( out, SV_MAX_PATH, L"%ls\\%lsGameSaver-Server.run", dir, subdir );
    if ( n <= 0 || n >= SV_MAX_PATH )
        return false;
    DWORD attr = GetFileAttributesW ( out );
    return attr != INVALID_FILE_ATTRIBUTES && !( attr & FILE_ATTRIBUTE_DIRECTORY );
}

static void find_server_package ( wchar_t out[ SV_MAX_PATH ] )
{
    wchar_t dir[ SV_MAX_PATH ];
    DWORD   n = GetModuleFileNameW ( nullptr, dir, SV_MAX_PATH );
    if ( n && n < SV_MAX_PATH )
    {
        wchar_t* slash = wcsrchr ( dir, L'\\' );
        if ( slash )
        {
            *slash = L'\0';
            if ( server_package_at ( out, dir, L"" ) || server_package_at ( out, dir, L"server\\" ) )
                return;
        }
    }

    // Installed copies can also find a separate .run beside the original setup.
    const wchar_t* key = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{1A20E39B-B73C-45C1-800C-58B1D9B49151}_is1";
    DWORD bytes = sizeof ( dir );
    if ( RegGetValueW ( HKEY_CURRENT_USER, key, L"Inno Setup CodeFile: ServerSource", RRF_RT_REG_SZ, nullptr, dir, &bytes )
             == ERROR_SUCCESS
         && wcslen ( dir ) >= 3 && dir[ 1 ] == L':' && dir[ 2 ] == L'\\' )
    {
        const wchar_t drive[] = { dir[ 0 ], L':', L'\\', L'\0' };
        if ( GetDriveTypeW ( drive ) == DRIVE_FIXED && server_package_at ( out, dir, L"" ) )
            return;
    }
    out[ 0 ] = L'\0';
}

static bool copy_server_command ( void )
{
    static const wchar_t command[] = L"" SERVER_SETUP_CMD;
    HGLOBAL text = GlobalAlloc ( GMEM_MOVEABLE, sizeof ( command ) );
    if ( !text )
        return false;
    void* dst = GlobalLock ( text );
    if ( dst )
    {
        memcpy ( dst, command, sizeof ( command ) );
        GlobalUnlock ( text );
        if ( OpenClipboard ( g_app.hwnd ) )
        {
            bool ok = EmptyClipboard () && SetClipboardData ( CF_UNICODETEXT, text );
            CloseClipboard ();
            if ( ok )
                return true;
        }
    }
    GlobalFree ( text );
    return false;
}

static bool show_server_package ( const wchar_t* file )
{
    if ( !file[ 0 ] )
        return (INT_PTR) ShellExecuteW (
                   g_app.hwnd, L"open", L"https://github.com/zybin7890/GameSaver/releases", nullptr, nullptr, SW_SHOWNORMAL
               ) > 32;
    return GetFileAttributesW ( file ) != INVALID_FILE_ATTRIBUTES && ui_reveal_file ( file );
}

static void offer_webdav_pair ( const char* text )
{
    bool en = sv_i18n_get_lang () == SV_LANG_EN;
    if ( g_app.pairing_webdav || g_app.wd_testing || g_app.prog_task_active > 0 )
    {
        show_toast ( 0, en ? "Wait for the current task to finish." : "请等当前任务完成后再配对。" );
        return;
    }
    if ( !text )
        text = "";
    text += strspn ( text, " \n\r\t" );
    size_t n = strlen ( text );
    while ( n && strchr ( " \n\r\t", text[ n - 1 ] ) )
        --n;
    SecureZeroMemory ( g_app.modal.pair_link, sizeof ( g_app.modal.pair_link ) );
    if ( n < sizeof ( g_app.modal.pair_link ) )
        memcpy ( g_app.modal.pair_link, text, n );
    if ( !sv_webdav_pair_base ( g_app.modal.pair_link, g_app.modal.pair_address, sizeof ( g_app.modal.pair_address ) ) )
    {
        SecureZeroMemory ( g_app.modal.pair_link, sizeof ( g_app.modal.pair_link ) );
        show_toast (
            2,
            en ? "Copy the complete link from gamesaver-server pair."
               : "请先复制服务端生成的完整配对链接，有效期 10 分钟。"
        );
        return;
    }
    open_modal_dialog ( MODAL_CONFIRM_WD_PAIR );
}

static void paste_webdav_pair ( void )
{
    char link[ 640 ] = "";
    if ( OpenClipboard ( g_app.hwnd ) )
    {
        HANDLE data = GetClipboardData ( CF_UNICODETEXT );
        if ( data )
        {
            const wchar_t* text = (const wchar_t*) GlobalLock ( data );
            if ( text )
            {
                size_t max = GlobalSize ( data ) / sizeof ( wchar_t );
                size_t n   = 0;
                while ( n < max && n < sizeof ( link ) && text[ n ] )
                    ++n;
                if ( n < max && n < sizeof ( link ) )
                    sv_wide_to_utf8_buf ( text, link, sizeof ( link ) );
                GlobalUnlock ( data );
            }
        }
        CloseClipboard ();
    }
    offer_webdav_pair ( link );
    SecureZeroMemory ( link, sizeof ( link ) );
}
static void close_modal_dialog ( void )
{
    if ( g_app.modal.kind == MODAL_NONE )
        return;
    if ( g_app.modal.kind == MODAL_CONFIRM_WD_PAIR )
        SecureZeroMemory ( g_app.modal.pair_link, sizeof ( g_app.modal.pair_link ) );
    if ( g_app.modal.kind == MODAL_GETTING_STARTED && !g_app.cfg.guide_seen )
    {
        g_app.cfg.guide_seen = true;
        if ( !sv_config_save ( &g_app.cfg, nullptr ) )
        {
            g_app.cfg.guide_seen = false;
            show_toast ( 2, sv_i18n_get_lang () == SV_LANG_ZH_CN ? "无法记住引导状态。" : "Could not save the guide status." );
        }
    }
    g_app.anim.modal_target = 0.0f;
    if ( !anim_system_enabled () )
    {
        g_app.anim.modal_t = 0.0f;
        if ( g_app.modal.has_restore_ver )
        {
            free ( g_app.modal.restore_ver.paths );
            g_app.modal.restore_ver.paths = nullptr;
            g_app.modal.has_restore_ver   = false;
        }
        g_app.modal.kind = MODAL_NONE;
    }
    else
    {
        anim_kick ();
    }
}

static float guide_position ( void )
{
    const ModalState* m = &g_app.modal;
    return m->guide_from + ( (float) m->guide_page - m->guide_from ) * anim_ease_out_cubic ( m->guide_t );
}

static void select_guide_page ( int page )
{
    ModalState* m = &g_app.modal;
    if ( m->kind != MODAL_GETTING_STARTED || g_app.anim.modal_target < 0.5f || page < 0 || page == m->guide_page )
        return;
    if ( page >= GUIDE_PAGES )
        close_modal_dialog ();
    else
    {
        // Retarget from the interpolated position, including rapid clicks.
        m->guide_from     = guide_position ();
        m->guide_previous = m->guide_page;
        m->guide_page     = page;
        m->guide_t        = anim_system_enabled () ? 0.0f : 1.0f;
        m->guide_started  = anim_now_s ();
        if ( m->guide_t < 1.0f )
            anim_kick ();
    }
    InvalidateRect ( g_app.hwnd, nullptr, FALSE );
}

static void guide_label (
    IDWriteTextFormat* font, const char* text, float x, float y, float width, float height, D2D1_COLOR_F color
)
{
    ui_draw_text ( &g_app.ren, font, text, x, y, width, height, color, DWRITE_TEXT_ALIGNMENT_LEADING,
                   DWRITE_PARAGRAPH_ALIGNMENT_NEAR );
}

static void draw_guide_content (
    const UiPalette* pal, const GuidePage* page, float x, float y, float width, float height, float opacity
)
{
    if ( opacity <= 0.001f )
        return;
    UiRenderer* r = &g_app.ren;
    D2D1_COLOR_F title = pal->text_primary, body = pal->text_secondary, number = pal->accent, circle = pal->badge_bg;
    title.a  *= opacity;
    body.a   *= opacity;
    number.a *= opacity;
    circle.a *= opacity;
    guide_label ( r->tf_title, page->title, x, y + 27.0f, width, 38.0f, title );
    float row = ( height - 78.0f ) / 3.0f;
    for ( int i = 0; i < 3; ++i )
    {
        float top = y + 77.0f + i * row;
        const char step[] = { (char) ( '1' + i ), 0 };
        ui_fill_circle ( r, x + 12.0f, top + 11.0f, 12.0f, circle );
        ui_draw_text ( r, r->tf_caption_bold, step, x, top - 1.0f, 24.0f, 24.0f, number,
                       DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER );
        guide_label ( r->tf_heading, page->rows[ i ].action, x + 37.0f, top, width - 37.0f, 24.0f, title );
        guide_label ( r->tf_body, page->rows[ i ].detail, x + 37.0f, top + 27.0f, width - 37.0f, row - 30.0f, body );
    }
}

static void draw_getting_started (
    const UiPalette* pal, float x, float y, float w, float h, float opacity, bool interactive
)
{
    static const wchar_t icons[ GUIDE_PAGES ] = { 0xE7FC, 0xE74E, 0xE895, 0xE81C, 0xE753, 0xE774 };
    const GuideText* text = &guide_text[ sv_i18n_get_lang () ];
    const ModalState* m = &g_app.modal;
    UiRenderer* r = &g_app.ren;
    float side = 194.0f, content_h = h - 62.0f;
    float step = ( content_h - 120.0f ) / GUIDE_PAGES;
    float pos = guide_position ();
    float top = y + 63.0f;
    D2D1_COLOR_F panel = pal->badge_bg;
    panel.a *= 0.34f * opacity;
    ui_push_clip ( r, x, y, side, content_h );
    ui_fill_round_rect ( r, x, y, w, h, 12.0f, panel );
    ui_pop_clip ( r );
    ui_draw_line ( r, x + side, y + 1.0f, x + side, y + content_h, pal->divider, 1.0f );
    guide_label ( r->tf_heading, text->title, x + 22.0f, y + 24.0f, side - 28.0f, 26.0f, pal->text_primary );
    float selected_y = top + pos * step;
    ui_fill_round_rect ( r, x + 11.0f, selected_y, side - 22.0f, 36.0f, 6.0f, pal->badge_bg );
    ui_fill_round_rect ( r, x + 11.0f, selected_y + 9.0f, 3.0f, 18.0f, 1.5f, pal->accent );
    for ( int i = 0; i < GUIDE_PAGES; ++i )
    {
        float row_y = top + i * step;
        if ( i != m->guide_page && interactive && is_hovered_raw ( x + 11.0f, row_y, side - 22.0f, 36.0f ) )
            ui_fill_round_rect ( r, x + 11.0f, row_y, side - 22.0f, 36.0f, 6.0f, pal->nav_hover );
        D2D1_COLOR_F color = ui_lerp_color ( pal->text_secondary, pal->accent, 1.0f - fabsf ( pos - (float) i ) );
        ui_draw_icon ( r, icons[ i ], x + 21.0f, row_y, 24.0f, 36.0f, color );
        ui_draw_text ( r, r->tf_body_bold, text->pages[ i ].section, x + 54.0f, row_y, side - 68.0f, 36.0f,
                       color, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER );
        if ( interactive )
            add_hit ( x + 11.0f, row_y, side - 22.0f, 36.0f, ACT_GUIDE_PAGE, i, nullptr );
    }
    char count[ 24 ];
    snprintf ( count, sizeof ( count ), "%d / %d", m->guide_page + 1, GUIDE_PAGES );
    float line_y = y + content_h - 30.0f;
    ui_draw_text ( r, r->tf_caption_bold, count, x + 22.0f, line_y - 10.0f, 44.0f, 20.0f, pal->text_secondary,
                   DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER );
    ui_fill_round_rect ( r, x + 68.0f, line_y - 2.0f, side - 90.0f, 4.0f, 2.0f, pal->ctrl_border );
    ui_fill_round_rect ( r, x + 68.0f, line_y - 2.0f, ( side - 90.0f ) * ( pos + 1.0f ) / GUIDE_PAGES,
                         4.0f, 2.0f, pal->accent );

    float dir = m->guide_page < m->guide_previous ? -1.0f : 1.0f;
    float leave = fminf ( 1.0f, m->guide_t / 0.38f );
    float enter = anim_ease_out_cubic ( ( m->guide_t - 0.20f ) / 0.80f );
    float left = x + side + 30.0f, width = w - side - 64.0f;
    ui_push_clip ( r, x + side + 3.0f, y + 10.0f, w - side - 14.0f, content_h - 12.0f );
    if ( leave < 1.0f )
        draw_guide_content ( pal, &text->pages[ m->guide_previous ], left - dir * 10.0f * leave,
                             y, width, content_h, ( 1.0f - leave ) * opacity );
    draw_guide_content ( pal, &text->pages[ m->guide_page ], left + dir * 16.0f * ( 1.0f - enter ),
                         y, width, content_h, enter * opacity );
    ui_pop_clip ( r );

    float by = y + h - 47.0f, right = x + w - 20.0f;
    bool last = m->guide_page == GUIDE_PAGES - 1;
    if ( !g_app.cfg.guide_seen && !last )
    {
        float skip_w = ui_btn_w ( r->tf_body, text->skip, 22.0f, 84.0f );
        bool hover = interactive && is_hovered_raw ( x + 12.0f, by, skip_w, 32.0f );
        if ( hover )
            ui_fill_round_rect ( r, x + 12.0f, by, skip_w, 32.0f, 5.0f, pal->nav_hover );
        ui_draw_text ( r, r->tf_body, text->skip, x + 12.0f, by, skip_w, 32.0f,
                       hover ? pal->text_primary : pal->text_secondary, DWRITE_TEXT_ALIGNMENT_CENTER,
                       DWRITE_PARAGRAPH_ALIGNMENT_CENTER );
        if ( interactive )
            add_hit ( x + 12.0f, by, skip_w, 32.0f, ACT_MODAL_CLOSE, 0, nullptr );
    }
    if ( m->guide_page > 0 )
        draw_button ( pal, right - 220.0f, by, 100.0f, 32.0f, text->previous, false, false,
                      ACT_GUIDE_PAGE, m->guide_page - 1, nullptr );
    draw_button ( pal, right - 110.0f, by, 110.0f, 32.0f, last ? text->finish : text->next,
                  true, false, ACT_GUIDE_PAGE, m->guide_page + 1, nullptr );
}

static void draw_modal_overlay ( const UiPalette* pal )
{
    if ( g_app.modal.kind == MODAL_NONE || g_app.anim.modal_t <= 0.005f )
        return;

    // Clear all background hits so modal strictly traps mouse interaction
    g_app.hit_count = 0;

    float t           = anim_ease_out_cubic ( g_app.anim.modal_t );
    float scale       = 0.96f + 0.04f * t;
    float w           = g_app.win_w;
    float h           = g_app.win_h;
    bool  interactive = ( g_app.anim.modal_target > 0.5f );

    g_rendering_modal_layer = true;

    // 1. Dimmed backdrop scrim: rgba(0, 0, 0, 0.52)
    D2D1_COLOR_F scrim = { 0.0f, 0.0f, 0.0f, 0.52f * t };
    ui_fill_round_rect ( &g_app.ren, 0.0f, 0.0f, w, h, 0.0f, scrim );
    if ( interactive )
        add_hit ( 0.0f, 0.0f, w, h, ACT_MODAL_BACKDROP_CLOSE, 0, nullptr );

    float mw = 464.0f;
    float mh = 236.0f;
    if ( g_app.modal.kind == MODAL_GETTING_STARTED )
    {
        mw = fminf ( 756.0f, w - 40.0f );
        mh = fminf ( 454.0f, h - 36.0f );
    }
    else if ( g_app.modal.kind == MODAL_GAME_DETAILS )
    {
        mw = fminf ( 560.0f, w - 40.0f );
        mh = 414.0f;
    }
    else if ( g_app.modal.kind == MODAL_WD_SERVER_GUIDE )
    {
        mw = fminf ( 550.0f, w - 40.0f );
        mh = 286.0f;
    }
    else if ( g_app.modal.kind == MODAL_CONFIRM_WD_PAIR )
    {
        mw = fminf ( 516.0f, w - 40.0f );
        mh = 254.0f;
    }
    else if ( g_app.modal.kind == MODAL_CONFIRM_RESTORE )
    {
        mw = fminf ( 492.0f, w - 40.0f );
        mh = g_app.modal.local_is_newer ? 304.0f : 244.0f;
    }
    else
    {
        mw = fminf ( 448.0f, w - 40.0f );
        mh = g_app.modal.kind == MODAL_CONFIRM_DELETE_VER ? 232.0f : 204.0f;
    }

    float mx = floorf ( ( w - mw ) * 0.5f );
    float my = floorf ( ( h - mh ) * 0.5f );

    // Subtle 0.96f -> 1.0f scale transform around modal center
    ID2D1RenderTarget* rt      = (ID2D1RenderTarget*) g_app.ren.d2d_ctx;
    D2D1_MATRIX_3X2_F  prev_xf = { ._11 = 1.0f, ._22 = 1.0f };
    ID2D1RenderTarget_GetTransform ( rt, &prev_xf );
    float             cx_m  = mx + mw * 0.5f;
    float             cy_m  = my + mh * 0.5f;
    D2D1_MATRIX_3X2_F sc_xf = {
        ._11 = scale,
        ._12 = 0.0f,
        ._21 = 0.0f,
        ._22 = scale,
        ._31 = cx_m - cx_m * scale,
        ._32 = cy_m - cy_m * scale,
    };
    ID2D1RenderTarget_SetTransform ( rt, &sc_xf );

    // Multi-layer drop shadow
    for ( int s = 4; s >= 1; --s )
    {
        float        sp_pad = (float) s * 4.5f;
        float        sy_off = (float) s * 2.5f;
        float        sa     = ( pal->is_dark ? 0.14f : 0.065f ) * t * ( 5.0f - (float) s ) * 0.28f;
        D2D1_COLOR_F sh     = { 0.0f, 0.0f, 0.0f, sa };
        ui_fill_round_rect (
            &g_app.ren,
            mx - sp_pad * 0.5f,
            my - sp_pad * 0.35f + sy_off,
            mw + sp_pad,
            mh + sp_pad,
            12.0f + sp_pad * 0.4f,
            sh
        );
    }

    // Elevated opaque modal card (#25272C dark / #FFFFFF light, 12px radius, 1px subtle border)
    D2D1_COLOR_F card_bg = pal->is_dark ? (D2D1_COLOR_F) { 0.145f, 0.153f, 0.173f, 1.0f * t }
                                        : (D2D1_COLOR_F) { 1.0f, 1.0f, 1.0f, 1.0f * t };
    D2D1_COLOR_F card_brd =
        pal->is_dark ? (D2D1_COLOR_F) { 1.0f, 1.0f, 1.0f, 0.11f * t } : (D2D1_COLOR_F) { 0.0f, 0.0f, 0.0f, 0.10f * t };
    D2D1_COLOR_F foot_bg = pal->is_dark ? (D2D1_COLOR_F) { 0.118f, 0.125f, 0.142f, 1.0f * t }
                                        : (D2D1_COLOR_F) { 0.965f, 0.969f, 0.978f, 1.0f * t };

    ui_fill_round_rect ( &g_app.ren, mx, my, mw, mh, 12.0f, card_bg );
    // Bottom action bar subtle surface
    ui_push_clip ( &g_app.ren, mx, my + mh - 62.0f, mw, 62.0f );
    ui_fill_round_rect ( &g_app.ren, mx, my + mh - 74.0f, mw, 74.0f, 12.0f, foot_bg );
    ui_pop_clip ( &g_app.ren );
    ui_draw_line ( &g_app.ren, mx + 1.0f, my + mh - 62.0f, mx + mw - 1.0f, my + mh - 62.0f, pal->divider, 1.0f );
    ui_draw_round_rect ( &g_app.ren, mx, my, mw, mh, 12.0f, card_brd, 1.0f );

    if ( interactive )
        add_hit ( mx, my, mw, mh, ACT_MODAL_NOOP, 0, nullptr );

    // Top-right close × button
    float xbtn_x = mx + mw - 44.0f;
    float xbtn_y = my + 14.0f;
    bool  xhov   = interactive && is_hovered_raw ( xbtn_x, xbtn_y, 30.0f, 30.0f );
    if ( xhov )
        ui_fill_round_rect ( &g_app.ren, xbtn_x, xbtn_y, 30.0f, 30.0f, 6.0f, pal->ctrl_hover );
    ui_draw_icon ( &g_app.ren, 0xE711, xbtn_x, xbtn_y, 30.0f, 30.0f, xhov ? pal->text_primary : pal->text_secondary );
    if ( interactive )
        add_hit ( xbtn_x, xbtn_y, 30.0f, 30.0f, ACT_MODAL_CLOSE, 0, nullptr );

    if ( g_app.modal.kind == MODAL_GETTING_STARTED )
    {
        draw_getting_started ( pal, mx, my, mw, mh, t, interactive );
        if ( !interactive )
            g_app.hit_count = 0;
    }
    else if ( g_app.modal.kind == MODAL_GAME_DETAILS )
    {
        int                   det_idx = find_detected_idx_by_id ( g_app.modal.game_id );
        const SvDetectedGame* dg      = ( det_idx >= 0 ) ? &g_app.detected[ det_idx ] : nullptr;
        const char*           gtitle  = dg ? sv_game_display_name ( &dg->entry ) : g_app.modal.game_title;
        const char*           plat    = ( dg && dg->entry.platform[ 0 ] ) ? dg->entry.platform : "PC";
        bool                  is_inst = dg ? dg->entry.is_installed : false;

        // Header: 48x68 rounded poster + title + platform badge + installed badge
        const PosterSlot* ps = visible_poster ( g_app.modal.game_id );
        draw_poster_artwork ( ps, gtitle, mx + 22.0f, my + 18.0f, 48.0f, 68.0f, 6.0f );
        ui_draw_round_rect (
            &g_app.ren,
            mx + 22.0f,
            my + 18.0f,
            48.0f,
            68.0f,
            6.0f,
            (D2D1_COLOR_F) { 1.0f, 1.0f, 1.0f, 0.12f },
            1.0f
        );

        float hx = mx + 84.0f;
        float hw = mw - 84.0f - 54.0f;
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_caption_bold,
            sv_tr ( STR_MODAL_GAME_DETAILS_TITLE ),
            hx,
            my + 16.0f,
            hw,
            16.0f,
            pal->accent,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_hero_title,
            gtitle,
            hx,
            my + 34.0f,
            hw,
            24.0f,
            pal->text_primary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );

        float p_bw = fmaxf ( 56.0f, ui_btn_w ( g_app.ren.tf_caption_bold, plat, 16.0f, 56.0f ) );
        draw_platform_badge ( pal, hx, my + 64.0f, p_bw, 20.0f, plat, false );

        const char*  inst_lbl = is_inst ? sv_tr ( STR_MODAL_BADGE_INSTALLED ) : sv_tr ( STR_MODAL_BADGE_NOT_INSTALLED );
        float        i_bw     = ui_btn_w ( g_app.ren.tf_caption_bold, inst_lbl, 22.0f, 64.0f );
        D2D1_COLOR_F inst_col = is_inst ? pal->success : pal->text_tertiary;
        D2D1_COLOR_F inst_bg  = is_inst ? pal->success_bg : pal->neutral_pill_bg;
        draw_status_pill ( pal, hx + p_bw + 8.0f, my + 64.0f, i_bw, 20.0f, inst_lbl, inst_col, inst_col, inst_bg );

        float ry = my + 100.0f;
        ui_draw_line ( &g_app.ren, mx + 22.0f, ry, mx + mw - 22.0f, ry, pal->divider, 1.0f );

        // Row 1: Save Path + [打开目录] [导出 .zip]
        {
            const char* b_open = sv_tr ( STR_HIST_OPEN_DIR );
            const char* b_zip  = sv_tr ( STR_MODAL_EXPORT_ZIP );
            float       w_zip  = ui_btn_w ( g_app.ren.tf_body, b_zip, 20.0f, 78.0f );
            float       w_open = ui_btn_w ( g_app.ren.tf_body, b_open, 20.0f, 76.0f );
            float       r_edge = mx + mw - 22.0f;
            float       x_zip  = r_edge - w_zip;
            float       x_open = x_zip - 8.0f - w_open;

            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_body_bold,
                sv_tr ( STR_MODAL_SAVE_PATH ),
                mx + 22.0f,
                ry + 10.0f,
                220.0f,
                20.0f,
                pal->text_primary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );

            const char* save_p = ( dg && dg->path_count > 0 ) ? dg->paths[ 0 ].resolved : sv_tr ( STR_LIB_NONE );
            char        save_line[ SV_MAX_PATH + 32 ];
            if ( dg && dg->path_count > 1 )
                snprintf ( save_line, sizeof ( save_line ), "%s (+%zu)", save_p, dg->path_count - 1 );
            else
                sv_strlcpy ( save_line, save_p, sizeof ( save_line ) );

            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_caption,
                save_line,
                mx + 22.0f,
                ry + 32.0f,
                fmaxf ( 140.0f, x_open - ( mx + 34.0f ) ),
                18.0f,
                pal->text_secondary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );

            if ( dg && dg->path_count > 0 )
            {
                draw_button (
                    pal,
                    x_open,
                    ry + 15.0f,
                    w_open,
                    28.0f,
                    b_open,
                    false,
                    false,
                    ACT_OPEN_SAVE_DIR,
                    det_idx,
                    dg->entry.id
                );
                draw_button (
                    pal,
                    x_zip,
                    ry + 15.0f,
                    w_zip,
                    28.0f,
                    b_zip,
                    false,
                    false,
                    ACT_EXPORT_LIVE_GAME_ZIP,
                    det_idx,
                    nullptr
                );
            }
        }
        ry += 60.0f;
        ui_draw_line ( &g_app.ren, mx + 22.0f, ry, mx + mw - 22.0f, ry, pal->divider, 1.0f );

        // Row 2: Install Directory + [重置默认] (if override) + [更改目录]
        {
            bool        has_ovr = has_install_override_for_game ( g_app.modal.game_id );
            const char* b_chg   = sv_tr ( STR_MODAL_CHANGE_DIR );
            const char* b_rst   = sv_tr ( STR_MODAL_RESET_DIR );
            float       w_chg   = ui_btn_w ( g_app.ren.tf_body, b_chg, 20.0f, 80.0f );
            float       w_rst   = has_ovr ? ui_btn_w ( g_app.ren.tf_body, b_rst, 18.0f, 72.0f ) : 0.0f;
            float       r_edge  = mx + mw - 22.0f;
            float       x_chg   = r_edge - w_chg;
            float       x_rst   = has_ovr ? ( x_chg - 8.0f - w_rst ) : x_chg;

            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_body_bold,
                sv_tr ( STR_MODAL_INSTALL_PATH ),
                mx + 22.0f,
                ry + 10.0f,
                220.0f,
                20.0f,
                pal->text_primary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );

            const char* inst_p =
                ( dg && dg->entry.install_path[ 0 ] ) ? dg->entry.install_path : sv_tr ( STR_MODAL_INSTALL_NOT_FOUND );
            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_caption,
                inst_p,
                mx + 22.0f,
                ry + 32.0f,
                fmaxf ( 140.0f, x_rst - ( mx + 34.0f ) ),
                18.0f,
                ( dg && dg->entry.install_path[ 0 ] ) ? pal->text_secondary : pal->text_tertiary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );

            if ( has_ovr )
            {
                draw_button (
                    pal,
                    x_rst,
                    ry + 15.0f,
                    w_rst,
                    28.0f,
                    b_rst,
                    false,
                    false,
                    ACT_MODAL_RESET_INSTALL_DIR,
                    det_idx,
                    g_app.modal.game_id
                );
            }
            draw_button (
                pal,
                x_chg,
                ry + 15.0f,
                w_chg,
                28.0f,
                b_chg,
                false,
                false,
                ACT_MODAL_CHANGE_INSTALL_DIR,
                det_idx,
                g_app.modal.game_id
            );
        }
        ry += 60.0f;
        ui_draw_line ( &g_app.ren, mx + 22.0f, ry, mx + mw - 22.0f, ry, pal->divider, 1.0f );

        // Row 3: Background Auto-Backup Toggle (monitor_prefs.json)
        {
            bool auto_mon = dg ? dg->entry.auto_monitor : true;
            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_body_bold,
                sv_tr ( STR_MODAL_AUTO_BACKUP_GAME ),
                mx + 22.0f,
                ry + 10.0f,
                mw - 104.0f,
                20.0f,
                pal->text_primary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );
            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_caption,
                sv_tr ( sv_game_has_mixed_progress ( dg ) ? STR_MIXED_BACKUP : STR_MODAL_AUTO_BACKUP_DESC ),
                mx + 22.0f,
                ry + 32.0f,
                mw - 104.0f,
                18.0f,
                pal->text_secondary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );
            draw_toggle (
                pal,
                mx + mw - 22.0f - 40.0f,
                ry + 20.0f,
                auto_mon,
                ACT_MODAL_TOGGLE_GAME_AUTO_BACKUP,
                det_idx,
                g_app.modal.game_id
            );
        }
        ry += 60.0f;
        ui_draw_line ( &g_app.ren, mx + 22.0f, ry, mx + mw - 22.0f, ry, pal->divider, 1.0f );

        // Row 4: Backup Summary (latest backup time + version count + save size)
        {
            size_t ver_cnt      = count_game_backups_in_state ( g_app.modal.game_id );
            char   sz_str[ 32 ] = "0 B", bak_disp[ 32 ] = "";
            if ( dg )
            {
                sv_format_size ( dg->save_size, sz_str, sizeof ( sz_str ) );
                sv_format_version_display ( dg->latest_backup_str, bak_disp, sizeof ( bak_disp ) );
            }
            char summary[ 256 ];
            snprintf (
                summary,
                sizeof ( summary ),
                "%s: %s   ·   %s: %zu   ·   %s: %s",
                sv_tr ( STR_LIB_LATEST_BACKUP_LBL ),
                bak_disp[ 0 ] ? bak_disp : sv_tr ( STR_LIB_NONE ),
                sv_tr ( STR_HIST_SORT_COUNT ),
                ver_cnt,
                sv_tr ( STR_LIB_SAVE_LBL ),
                sz_str
            );
            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_body_bold,
                sv_tr ( STR_MODAL_BACKUP_OVERVIEW ),
                mx + 22.0f,
                ry + 8.0f,
                220.0f,
                20.0f,
                pal->text_primary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );
            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_caption,
                summary,
                mx + 22.0f,
                ry + 30.0f,
                mw - 44.0f,
                18.0f,
                pal->text_secondary,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );
        }

        // Bottom Bar: left [云同步此游戏] (if any cloud enabled), right [关闭], [立即备份], [版本与还原 (N)]
        float  by      = my + mh - 46.0f;
        bool   any_cld = anim_enabled_cloud_count () > 0;
        size_t ver_cnt = count_game_backups_in_state ( g_app.modal.game_id );
        if ( any_cld )
        {
            const char* c_lbl = sv_tr ( STR_MODAL_SYNC_THIS_GAME );
            float       w_cld = ui_icon_btn_w ( g_app.ren.tf_body, c_lbl, 120.0f );
            draw_button_ex (
                pal,
                mx + 22.0f,
                by,
                w_cld,
                30.0f,
                c_lbl,
                0xE753,
                0.0f,
                0.0f,
                false,
                false,
                ACT_SYNC_ONE_GAME,
                0,
                g_app.modal.game_id
            );
        }

        float rx_b = mx + mw - 22.0f;
        if ( ver_cnt > 0 )
        {
            char h_lbl[ 96 ];
            snprintf ( h_lbl, sizeof ( h_lbl ), "%s (%zu)", sv_tr ( STR_MODAL_VIEW_HISTORY ), ver_cnt );
            float w_hist = ui_btn_w ( g_app.ren.tf_body, h_lbl, 20.0f, 104.0f );
            rx_b -= w_hist;
            draw_button (
                pal,
                rx_b,
                by,
                w_hist,
                30.0f,
                h_lbl,
                false,
                false,
                ACT_JUMP_RESTORE_GAME,
                det_idx,
                g_app.modal.game_id
            );
            rx_b -= 8.0f;
        }
        if ( dg )
        {
            const char* b_bak = sv_tr ( STR_LIB_BACKUP_NOW );
            float       w_bak = ui_btn_w ( g_app.ren.tf_body_bold, b_bak, 22.0f, 88.0f );
            rx_b -= w_bak;
            draw_button ( pal, rx_b, by, w_bak, 30.0f, b_bak, true, false, ACT_BACKUP_ONE, det_idx, dg->entry.id );
            rx_b -= 8.0f;
        }
        const char* b_cls = sv_tr ( STR_MODAL_CLOSE );
        float       w_cls = ui_btn_w ( g_app.ren.tf_body, b_cls, 22.0f, 72.0f );
        rx_b -= w_cls;
        draw_button ( pal, rx_b, by, w_cls, 30.0f, b_cls, false, false, ACT_MODAL_CLOSE, 0, nullptr );
    }
    else if ( g_app.modal.kind == MODAL_CONFIRM_RESTORE )
    {
        bool         conflict = g_app.modal.local_is_newer;
        D2D1_COLOR_F ico_col  = conflict ? pal->warning : pal->accent;
        D2D1_COLOR_F ico_bg   = conflict ? pal->warning_bg : pal->badge_bg;
        ui_fill_round_rect ( &g_app.ren, mx + 22.0f, my + 18.0f, 36.0f, 36.0f, 8.0f, ico_bg );
        ui_draw_icon ( &g_app.ren, conflict ? 0xE7BA : 0xE81C, mx + 22.0f, my + 18.0f, 36.0f, 36.0f, ico_col );

        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_hero_title,
            conflict ? sv_tr ( STR_MODAL_RESTORE_CONFLICT_TITLE ) : sv_tr ( STR_MODAL_RESTORE_TITLE ),
            mx + 70.0f,
            my + 22.0f,
            mw - 124.0f,
            26.0f,
            pal->text_primary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );

        float cy_m_row = my + 66.0f;
        ui_fill_round_rect ( &g_app.ren, mx + 22.0f, cy_m_row, mw - 44.0f, 54.0f, 8.0f, pal->neutral_pill_bg );
        char meta1[ 320 ], meta2[ 160 ];
        snprintf ( meta1, sizeof ( meta1 ), "%s:  %s", sv_tr ( STR_MODAL_RESTORE_GAME_LBL ), g_app.modal.game_title );
        snprintf (
            meta2,
            sizeof ( meta2 ),
            "%s:  %s  (%s)",
            sv_tr ( STR_MODAL_RESTORE_VER_LBL ),
            g_app.modal.version_disp[ 0 ] ? g_app.modal.version_disp : g_app.modal.version_id,
            g_app.modal.size_str
        );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_body_bold,
            meta1,
            mx + 34.0f,
            cy_m_row + 6.0f,
            mw - 68.0f,
            20.0f,
            pal->text_primary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_caption,
            meta2,
            mx + 34.0f,
            cy_m_row + 28.0f,
            mw - 68.0f,
            18.0f,
            pal->accent,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        cy_m_row += 64.0f;

        if ( conflict )
        {
            ui_fill_round_rect ( &g_app.ren, mx + 22.0f, cy_m_row, mw - 44.0f, 48.0f, 8.0f, pal->warning_bg );
            D2D1_COLOR_F wbrd = pal->warning;
            wbrd.a *= 0.35f;
            ui_draw_round_rect ( &g_app.ren, mx + 22.0f, cy_m_row, mw - 44.0f, 48.0f, 8.0f, wbrd, 1.0f );
            ui_draw_icon ( &g_app.ren, 0xE7BA, mx + 32.0f, cy_m_row + 14.0f, 20.0f, 20.0f, pal->warning );
            ui_draw_text (
                &g_app.ren,
                g_app.ren.tf_caption_bold,
                sv_tr ( STR_MODAL_RESTORE_NEWER_WARN ),
                mx + 58.0f,
                cy_m_row + 6.0f,
                mw - 92.0f,
                36.0f,
                pal->warning,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER
            );
            cy_m_row += 58.0f;
        }

        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_caption,
            sv_tr ( g_app.modal.restore_ver.mixed_progress ? STR_MIXED_RESTORE : STR_MODAL_RESTORE_BODY ),
            mx + 24.0f,
            cy_m_row,
            mw - 48.0f,
            40.0f,
            pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );

        float       by    = my + mh - 46.0f;
        const char* b_ok  = sv_tr ( STR_MODAL_CONFIRM_RESTORE_BTN );
        const char* b_can = sv_tr ( STR_MODAL_CANCEL );
        float       w_ok  = ui_btn_w ( g_app.ren.tf_body_bold, b_ok, 28.0f, 98.0f );
        float       w_can = ui_btn_w ( g_app.ren.tf_body, b_can, 26.0f, 82.0f );
        draw_button (
            pal,
            mx + mw - 22.0f - w_ok - 10.0f - w_can,
            by,
            w_can,
            30.0f,
            b_can,
            false,
            false,
            ACT_MODAL_CLOSE,
            0,
            nullptr
        );
        draw_button ( pal, mx + mw - 22.0f - w_ok, by, w_ok, 30.0f, b_ok, true, false, ACT_MODAL_CONFIRM, 0, nullptr );
    }
    else if ( g_app.modal.kind == MODAL_WD_SERVER_GUIDE )
    {
        bool        en    = sv_i18n_get_lang () == SV_LANG_EN;
        bool        local = g_app.modal.server_package[ 0 ] != 0;
        const char* get   = local ? ( en ? "Show in folder" : "定位安装包" ) : ( en ? "View releases" : "查看发布页" );
        const char* copy  = g_app.modal.copied_command ? ( en ? "Copied" : "已复制" ) : ( en ? "Copy command" : "复制命令" );
        draw_provider_icon_box ( mx + 22.0f, my + 18.0f, true, PROV_ICON_WEBDAV );
        ui_draw_text (
            &g_app.ren, g_app.ren.tf_hero_title, en ? "Self-host WebDAV" : "自行部署 WebDAV",
            mx + 74.0f, my + 21.0f, mw - 120.0f, 31.0f, pal->text_primary,
            DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        ui_draw_text (
            &g_app.ren, g_app.ren.tf_body,
            en ? "Upload GameSaver-Server.run to your Linux server." : "把 GameSaver-Server.run 上传到 Linux 服务器。",
            mx + 24.0f, my + 68.0f, mw - 48.0f, 25.0f, pal->text_primary,
            DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        ui_draw_text (
            &g_app.ren, g_app.ren.tf_body,
            en ? "Run this in the same folder and follow the prompts."
               : "在安装包目录运行命令，按提示填写域名。",
            mx + 24.0f, my + 93.0f, mw - 48.0f, 25.0f, pal->text_primary,
            DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        ui_fill_round_rect ( &g_app.ren, mx + 22.0f, my + 127.0f, mw - 44.0f, 38.0f, 6.0f, pal->badge_bg );
        ui_draw_text (
            &g_app.ren, g_app.ren.tf_body_bold, SERVER_SETUP_CMD,
            mx + 34.0f, my + 127.0f, mw - 68.0f, 38.0f, pal->accent,
            DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        ui_draw_text (
            &g_app.ren, g_app.ren.tf_body,
            en ? "Copy the link from the terminal, then choose Paste pairing link."
               : "复制终端里的链接，回到 WebDAV 点「粘贴配对链接」。",
            mx + 24.0f, my + 176.0f, mw - 48.0f, 27.0f, pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        draw_button (
            pal, mx + mw - 312.0f, my + mh - 47.0f, 140.0f, 32.0f, copy,
            false, false, ACT_COPY_SERVER_COMMAND, 0, nullptr
        );
        draw_button ( pal, mx + mw - 162.0f, my + mh - 47.0f, 140.0f, 32.0f, get, true, false, ACT_MODAL_CONFIRM, 0, nullptr );
    }
    else if ( g_app.modal.kind == MODAL_CONFIRM_WD_PAIR )
    {
        bool en         = sv_i18n_get_lang () == SV_LANG_EN;
        bool replace_wd = g_app.cfg.webdav.url[ 0 ] || g_app.cfg.webdav.username[ 0 ] || g_app.cfg.webdav.password[ 0 ];
        const char* title  = replace_wd ? ( en ? "Replace WebDAV connection?" : "替换现有 WebDAV 连接？" )
                                        : ( en ? "Pair Game Saver Server" : "配对 Game Saver 服务端" );
        const char* policy = g_app.cfg.redundant_cloud_backup && g_app.cfg.active_cloud != SV_CLOUD_NONE
                                  && g_app.cfg.active_cloud != SV_CLOUD_WEBDAV
                               ? ( en ? "WebDAV will join multi-cloud backup. Your primary stays the same."
                                      : "WebDAV 将加入多云备份，当前主云盘保持不变。" )
                               : ( en ? "WebDAV will be your primary cloud." : "配对后将使用 WebDAV 作为主云盘。" );
        draw_provider_icon_box ( mx + 22.0f, my + 18.0f, true, PROV_ICON_WEBDAV );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_hero_title,
            title,
            mx + 74.0f,
            my + 21.0f,
            mw - 100.0f,
            31.0f,
            pal->text_primary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        ui_fill_round_rect ( &g_app.ren, mx + 22.0f, my + 70.0f, mw - 44.0f, 38.0f, 6.0f, pal->badge_bg );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_body_bold,
            g_app.modal.pair_address,
            mx + 34.0f,
            my + 70.0f,
            mw - 68.0f,
            38.0f,
            pal->accent,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_body,
            policy,
            mx + 24.0f,
            my + 118.0f,
            mw - 48.0f,
            26.0f,
            pal->text_primary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        const char* note = g_app.cfg.auto_sync_after_backup
                             ? ( en ? "Auto-sync is on. Pair only with a server you trust."
                                    : "已开启备份后自动同步，请确认这是你信任的服务器。" )
                             : ( en ? "Check the server address. Pairing will not start a transfer."
                                    : "请确认服务器地址，配对时不会立即传输存档。" );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_caption,
            note,
            mx + 24.0f,
            my + 144.0f,
            mw - 48.0f,
            25.0f,
            pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        draw_button (
            pal,
            mx + mw - 246.0f,
            my + mh - 47.0f,
            86.0f,
            32.0f,
            sv_tr ( STR_MODAL_CANCEL ),
            false,
            false,
            ACT_MODAL_CLOSE,
            0,
            nullptr
        );
        draw_button (
            pal,
            mx + mw - 150.0f,
            my + mh - 47.0f,
            128.0f,
            32.0f,
            en ? "Pair device" : "确认配对",
            true,
            false,
            ACT_MODAL_CONFIRM,
            0,
            nullptr
        );
    }
    else
    {
        // Danger confirmation modals: Delete Backup Version, Disconnect Cloud, Clear Logs
        const char* title_txt       = "";
        char        body_txt[ 384 ] = "";
        const char* confirm_lbl     = "";
        wchar_t     glyph           = 0xE74D;

        if ( g_app.modal.kind == MODAL_CONFIRM_DELETE_VER )
        {
            title_txt   = sv_tr ( STR_MODAL_DELETE_TITLE );
            confirm_lbl = sv_tr ( STR_MODAL_DELETE_BTN );
            glyph       = 0xE74D;
            snprintf (
                body_txt,
                sizeof ( body_txt ),
                sv_tr ( STR_MODAL_DELETE_BODY ),
                g_app.modal.version_disp[ 0 ] ? g_app.modal.version_disp : g_app.modal.version_id
            );
        }
        else if ( g_app.modal.kind == MODAL_CONFIRM_DISCONNECT )
        {
            title_txt   = sv_tr ( STR_MODAL_DISCONNECT_TITLE );
            confirm_lbl = sv_tr ( STR_CLOUD_DISCONNECT );
            glyph       = 0xE711;
            snprintf ( body_txt, sizeof ( body_txt ), sv_tr ( STR_MODAL_DISCONNECT_BODY ), g_app.modal.provider_name );
        }
        else if ( g_app.modal.kind == MODAL_CONFIRM_CLEAR_LOGS )
        {
            title_txt   = sv_tr ( STR_MODAL_CLEAR_LOGS_TITLE );
            confirm_lbl = sv_tr ( STR_LOG_CLEAR );
            glyph       = 0xE74D;
            sv_strlcpy ( body_txt, sv_tr ( STR_MODAL_CLEAR_LOGS_BODY ), sizeof ( body_txt ) );
        }

        ui_fill_round_rect ( &g_app.ren, mx + 22.0f, my + 20.0f, 36.0f, 36.0f, 8.0f, pal->danger_bg );
        ui_draw_icon ( &g_app.ren, glyph, mx + 22.0f, my + 20.0f, 36.0f, 36.0f, pal->danger );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_hero_title,
            title_txt,
            mx + 70.0f,
            my + 24.0f,
            mw - 124.0f,
            26.0f,
            pal->text_primary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_body,
            body_txt,
            mx + 24.0f,
            my + 72.0f,
            mw - 48.0f,
            54.0f,
            pal->text_secondary,
            DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );

        if ( g_app.modal.kind == MODAL_CONFIRM_DELETE_VER )
        {
            const char* label = sv_tr ( STR_MODAL_DELETE_SKIP );
            float x = mx + 24.0f, y = my + 126.0f;
            float width = fminf ( mw - 48.0f, ui_btn_w ( g_app.ren.tf_body, label, 32.0f, 84.0f ) );
            bool hovered = interactive && is_hovered_raw ( x, y, width, 28.0f );
            bool checked = g_app.modal.skip_delete_prompt;
            D2D1_COLOR_F box = hovered ? pal->accent_hover : pal->accent;
            ui_fill_round_rect ( &g_app.ren, x, y + 5.0f, 18.0f, 18.0f, 4.0f,
                                 checked ? box : ( hovered ? pal->ctrl_hover : pal->ctrl_bg ) );
            if ( checked )
                ui_draw_icon ( &g_app.ren, 0xE73E, x, y + 5.0f, 18.0f, 18.0f, pal->accent_text );
            else
                ui_draw_round_rect ( &g_app.ren, x, y + 5.0f, 18.0f, 18.0f, 4.0f, pal->text_secondary, 1.0f );
            ui_draw_text ( &g_app.ren, g_app.ren.tf_body, label, x + 26.0f, y, width - 26.0f, 28.0f,
                           pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER );
            if ( interactive )
                add_hit ( x, y, width, 28.0f, ACT_MODAL_TOGGLE_DELETE_SKIP, 0, nullptr );
        }

        float       by    = my + mh - 46.0f;
        const char* b_can = sv_tr ( STR_MODAL_CANCEL );
        float       w_ok  = ui_btn_w ( g_app.ren.tf_body_bold, confirm_lbl, 28.0f, 96.0f );
        float       w_can = ui_btn_w ( g_app.ren.tf_body, b_can, 26.0f, 82.0f );
        draw_button (
            pal,
            mx + mw - 22.0f - w_ok - 10.0f - w_can,
            by,
            w_can,
            30.0f,
            b_can,
            false,
            false,
            ACT_MODAL_CLOSE,
            0,
            nullptr
        );

        // Danger button with subtle danger fill + border
        float        dbx  = mx + mw - 22.0f - w_ok;
        bool         dhov = interactive && is_hovered_raw ( dbx, by, w_ok, 30.0f );
        bool         dprs = dhov && g_app.mouse_down;
        D2D1_COLOR_F dbg  = pal->danger_bg;
        if ( dhov )
            dbg.a = fminf ( 0.34f, dbg.a * 1.65f );
        if ( dprs )
            dbg.a *= 0.8f;
        ui_fill_round_rect ( &g_app.ren, dbx, by, w_ok, 30.0f, 4.0f, dbg );
        D2D1_COLOR_F dbrd = pal->danger;
        dbrd.a *= 0.45f;
        ui_draw_round_rect ( &g_app.ren, dbx, by, w_ok, 30.0f, 4.0f, dbrd, 1.0f );
        ui_draw_text (
            &g_app.ren,
            g_app.ren.tf_body_bold,
            confirm_lbl,
            dbx + 8.0f,
            by,
            w_ok - 16.0f,
            30.0f,
            pal->danger,
            DWRITE_TEXT_ALIGNMENT_CENTER,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER
        );
        if ( interactive )
            add_hit ( dbx, by, w_ok, 30.0f, ACT_MODAL_CONFIRM, 0, nullptr );
    }

    ID2D1RenderTarget_SetTransform ( rt, &prev_xf );
    g_rendering_modal_layer = false;
}
static void sync_edits_from_state ( void )
{
    set_edit_text_utf8 ( EDIT_SEARCH, g_app.search_query );
    set_edit_text_utf8 ( EDIT_RESTORE_SEARCH, g_app.restore_search_query );
    set_edit_text_utf8 ( EDIT_CUSTOM_TITLE, g_app.custom_title );
    set_edit_text_utf8 ( EDIT_CUSTOM_EXE, g_app.custom_exe );
    set_edit_text_utf8 ( EDIT_CUSTOM_PATH, g_app.custom_path );
    set_edit_text_utf8 ( EDIT_CUSTOM_REG, g_app.custom_reg );
    set_edit_text_utf8 ( EDIT_CUSTOM_POSTER, g_app.custom_poster );
    // WebDAV has a separate, uncommitted editor.
    set_edit_text_utf8 ( EDIT_RC_REMOTE, g_app.cfg.rclone.remote );
    set_edit_text_utf8 ( EDIT_RC_CONFIG, g_app.cfg.rclone.config_path );
    set_edit_text_utf8 ( EDIT_OD_CID, g_app.cfg.onedrive.client_id );
    set_edit_text_utf8 ( EDIT_OD_FOLDER, g_app.cfg.onedrive.remote_folder );
    set_edit_text_utf8 ( EDIT_GD_CID, g_app.cfg.gdrive.client_id );
    set_edit_text_utf8 ( EDIT_GD_SECRET, g_app.cfg.gdrive.client_secret );
    set_edit_text_utf8 ( EDIT_GD_FOLDER, g_app.cfg.gdrive.remote_folder );
    if ( g_app.focused_edit != ( EDIT_BACKUP_DIR - EDIT_SEARCH ) )
        set_edit_text_utf8 ( EDIT_BACKUP_DIR, g_app.cfg.backup_dir );
    static const EditId kNumEdits[] = {
        EDIT_MAX_BACKUPS,
        EDIT_SCHED_INTERVAL,
        EDIT_SCHED_HOUR,
        EDIT_SCHED_MIN,
        EDIT_LOCAL_CONC,
        EDIT_UPLOAD_CONC,
        EDIT_DOWNLOAD_CONC,
        EDIT_LOG_DAYS,
        EDIT_LOG_MB
    };
    for ( size_t i = 0; i < sizeof ( kNumEdits ) / sizeof ( kNumEdits[ 0 ] ); ++i )
    {
        if ( g_app.focused_edit != (int) ( kNumEdits[ i ] - EDIT_SEARCH ) )
        {
            format_numeric_edit_from_cfg ( kNumEdits[ i ] );
        }
    }
}

static void commit_edit_focus_loss ( int prev_idx )
{
    if ( prev_idx < 0 || prev_idx >= EDIT_NUM )
        return;
    EditId id = (EditId) ( EDIT_SEARCH + prev_idx );
    if ( is_numeric_edit ( id ) )
    {
        format_numeric_edit_from_cfg ( id );
        if ( id == EDIT_MAX_BACKUPS )
        {
            sv_prune_all_backups ( &g_app.cfg );
            reload_backups_and_sync_state ();
        }
    }
    else if ( id == EDIT_BACKUP_DIR )
    {
        char path[ SV_MAX_PATH ] = "";
        get_edit_text_utf8 ( EDIT_BACKUP_DIR, path, sizeof ( path ) );
        commit_backup_directory ( path );
    }
    else if ( id > EDIT_WD_PASS && id <= EDIT_GD_FOLDER )
    {
        sv_config_save ( &g_app.cfg, nullptr );
        if ( id == EDIT_RC_CONFIG )
            refresh_local_cloud_detection ();
        notify_agent_reload_async ();
    }
}

static void set_focused_edit ( int next_idx )
{
    if ( next_idx >= 0 )
    {
        g_app.open_dd              = DD_NONE;
        g_app.restore_popover_open = false;
    }
    if ( g_app.focused_edit == next_idx )
    {
        if ( next_idx >= 0 )
        {
            g_app.caret_visible = true;
            SetTimer ( g_app.hwnd, TIMER_CARET_BLINK, 530, nullptr );
        }
        return;
    }
    int prev           = g_app.focused_edit;
    g_app.focused_edit = next_idx;
    if ( prev >= 0 )
        commit_edit_focus_loss ( prev );
    if ( next_idx >= 0 )
    {
        g_app.caret_visible = true;
        if ( anim_system_enabled () )
        {
            g_app.anim.focus_line_t = 0.0f;
            g_app.anim.focus_t0     = anim_now_s ();
            g_app.anim.focus_active = true;
            anim_kick ();
        }
        else
        {
            g_app.anim.focus_line_t = 1.0f;
            g_app.anim.focus_active = false;
        }
        SetTimer ( g_app.hwnd, TIMER_CARET_BLINK, 530, nullptr );
    }
    else
    {
        g_app.caret_visible     = false;
        g_app.anim.focus_active = false;
        KillTimer ( g_app.hwnd, TIMER_CARET_BLINK );
    }
}

static void apply_dropdown_selection ( DropdownId dd, int val )
{
    switch ( dd )
    {
    case DD_VIEW_MODE:
        g_app.cfg.view_mode          = (SvViewMode) val;
        g_app.scroll_y[ TAB_BACKUP ] = 0;
        sv_config_save ( &g_app.cfg, nullptr );
        break;
    case DD_SORT_MODE:
        g_app.cfg.sort_mode          = (SvSortMode) val;
        g_app.scroll_y[ TAB_BACKUP ] = 0;
        rebuild_display_order ();
        sv_config_save ( &g_app.cfg, nullptr );
        break;
    case DD_PLATFORM_FILTER:
        g_app.platform_filter        = val;
        g_app.scroll_y[ TAB_BACKUP ] = 0;
        break;
    case DD_SYNC_MODE:
        g_app.cfg.sync_mode = (SvSyncMode) val;
        sv_config_save ( &g_app.cfg, nullptr );
        notify_agent_reload_async ();
        break;
    case DD_SCHED_ACTION:
        g_app.cfg.scheduled_action = (SvScheduleAction) val;
        sv_config_save ( &g_app.cfg, nullptr );
        notify_agent_reload_async ();
        break;
    case DD_SCHED_TYPE:
        g_app.cfg.scheduled_type = ( val == SV_SCHED_TYPE_DAILY_AT ) ? SV_SCHED_TYPE_DAILY_AT : SV_SCHED_TYPE_INTERVAL;
        g_app.cfg.scheduled_anchor_unix = sv_now_unix_sec ();
        format_numeric_edit_from_cfg ( EDIT_SCHED_INTERVAL );
        format_numeric_edit_from_cfg ( EDIT_SCHED_HOUR );
        format_numeric_edit_from_cfg ( EDIT_SCHED_MIN );
        sv_config_save ( &g_app.cfg, nullptr );
        notify_agent_reload_async ();
        break;
    case DD_SCHED_PRESET:
    {
        int next                         = ( val < 1 ) ? 1 : ( val > 1440 ? 1440 : val );
        g_app.cfg.scheduled_interval_min = next;
        g_app.cfg.scheduled_anchor_unix  = sv_now_unix_sec ();
        format_numeric_edit_from_cfg ( EDIT_SCHED_INTERVAL );
        sv_config_save ( &g_app.cfg, nullptr );
        notify_agent_reload_async ();
        break;
    }
    case DD_SCHED_TIME_PRESET:
    {
        int hr = val / 60;
        int mn = val % 60;
        if ( hr < 0 )
            hr = 0;
        if ( hr > 23 )
            hr = 23;
        if ( mn < 0 )
            mn = 0;
        if ( mn > 59 )
            mn = 59;
        g_app.cfg.scheduled_hour        = hr;
        g_app.cfg.scheduled_minute      = mn;
        g_app.cfg.scheduled_anchor_unix = sv_now_unix_sec ();
        format_numeric_edit_from_cfg ( EDIT_SCHED_HOUR );
        format_numeric_edit_from_cfg ( EDIT_SCHED_MIN );
        sv_config_save ( &g_app.cfg, nullptr );
        notify_agent_reload_async ();
        break;
    }
    case DD_LOG_FILTER:
        g_app.log_filter           = val;
        g_app.scroll_y[ TAB_LOGS ] = 0;
        break;
    case DD_THEME_MODE:
        g_app.cfg.theme = (SvThemeMode) val;
        ui_renderer_apply_mica ( g_app.hwnd, ui_app_is_dark () );
        g_app.anim.theme_dark_target = ui_app_is_dark () ? 1.0f : 0.0f;
        if ( !anim_system_enabled () )
            g_app.anim.theme_dark_t = g_app.anim.theme_dark_target;
        else
            anim_kick ();
        sv_config_save ( &g_app.cfg, nullptr );
        break;
    case DD_LANGUAGE:
    case DD_TITLEBAR_LANG:
        apply_language_live ( (SvLang) val, true );
        break;
    default:
        break;
    }
}

static void launch_restore_for_version ( const SvBackupVersion* ver )
{
    if ( !ver )
        return;

    bool local_is_newer = sv_restore_check_conflict ( &g_app.cfg, &g_app.launcher, ver );

    char gdisp[ SV_MAX_NAME ] = "";
    for ( size_t gi = 0; gi < g_app.backup_group_count; ++gi )
    {
        if ( sv_strcasecmp ( g_app.backups[ gi ].game_id, ver->game_id ) == 0 )
        {
            backup_group_display_name ( &g_app.backups[ gi ], gdisp, sizeof ( gdisp ) );
            break;
        }
    }
    if ( !gdisp[ 0 ] )
    {
        sv_strlcpy ( gdisp, ver->game_title[ 0 ] ? ver->game_title : ver->game_id, sizeof ( gdisp ) );
    }

    if ( g_app.modal.has_restore_ver )
    {
        free ( g_app.modal.restore_ver.paths );
        g_app.modal.restore_ver.paths = nullptr;
        g_app.modal.has_restore_ver   = false;
    }

    sv_strlcpy ( g_app.modal.game_id, ver->game_id, sizeof ( g_app.modal.game_id ) );
    sv_strlcpy ( g_app.modal.game_title, gdisp, sizeof ( g_app.modal.game_title ) );
    sv_strlcpy ( g_app.modal.version_id, ver->version_id, sizeof ( g_app.modal.version_id ) );
    sv_format_version_display ( ver->version_id, g_app.modal.version_disp, sizeof ( g_app.modal.version_disp ) );
    sv_format_size ( ver->size_bytes, g_app.modal.size_str, sizeof ( g_app.modal.size_str ) );
    g_app.modal.local_is_newer  = local_is_newer;
    g_app.modal.restore_ver     = clone_backup_version ( ver );
    g_app.modal.has_restore_ver = true;
    open_modal_dialog ( MODAL_CONFIRM_RESTORE );
}

static void execute_modal_confirm ( void )
{
    ModalKind kind = g_app.modal.kind;
    if ( kind == MODAL_CONFIRM_RESTORE )
    {
        if ( g_app.modal.has_restore_ver )
        {
            bool       en  = ( sv_i18n_get_lang () == SV_LANG_EN );
            WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
            if ( job )
            {
                job->task            = WTASK_RESTORE_ONE;
                job->cfg             = g_app.cfg;
                job->bool_arg1       = true;
                job->restore_ver     = clone_backup_version ( &g_app.modal.restore_ver );
                job->has_restore_ver = true;
                clone_launcher_info ( &g_app.launcher, &job->launcher_copy );
                job->has_launcher_copy = true;
                spawn_worker_job ( job, en ? "Restoring save backup in background..." : "正在后台还原存档..." );
            }
        }
        close_modal_dialog ();
    }
    else if ( kind == MODAL_CONFIRM_DELETE_VER )
    {
        if ( g_app.anim.modal_target < 0.5f )
            return;
        close_modal_dialog ();
        delete_backup_version ( g_app.modal.game_id, g_app.modal.version_id, g_app.modal.skip_delete_prompt );
    }
    else if ( kind == MODAL_CONFIRM_DISCONNECT )
    {
        if ( g_app.modal.provider == SV_CLOUD_GDRIVE )
        {
            memset ( &g_app.cfg.gdrive, 0, sizeof ( g_app.cfg.gdrive ) );
            sv_strlcpy ( g_app.cfg.gdrive.remote_folder, "game_saver", sizeof ( g_app.cfg.gdrive.remote_folder ) );
            sync_active_cloud_fallback ( &g_app.cfg );
            sv_config_save ( &g_app.cfg, nullptr );
            notify_agent_reload_async ();
            sync_edits_from_state ();
            refresh_local_cloud_detection ();
            show_toast ( 0, "已解绑 Google Drive" );
        }
        else if ( g_app.modal.provider == SV_CLOUD_ONEDRIVE )
        {
            memset ( &g_app.cfg.onedrive, 0, sizeof ( g_app.cfg.onedrive ) );
            sv_strlcpy ( g_app.cfg.onedrive.remote_folder, "game_saver", sizeof ( g_app.cfg.onedrive.remote_folder ) );
            sync_active_cloud_fallback ( &g_app.cfg );
            sv_config_save ( &g_app.cfg, nullptr );
            notify_agent_reload_async ();
            sync_edits_from_state ();
            refresh_local_cloud_detection ();
            show_toast ( 0, "已解绑 OneDrive" );
        }
        close_modal_dialog ();
    }
    else if ( kind == MODAL_WD_SERVER_GUIDE )
    {
        if ( show_server_package ( g_app.modal.server_package ) )
            close_modal_dialog ();
        else
        {
            bool local = g_app.modal.server_package[ 0 ] != 0;
            bool en = sv_i18n_get_lang () == SV_LANG_EN;
            show_toast ( 2, local ? ( en ? "Cannot locate the package. See releases." : "找不到安装包，请查看发布页。" )
                                  : ( en ? "Could not open the releases page." : "无法打开发布页。" ) );
            g_app.modal.server_package[ 0 ] = L'\0';
        }
    }
    else if ( kind == MODAL_CONFIRM_WD_PAIR && g_app.modal.pair_link[ 0 ] && !g_app.pairing_webdav )
    {
        WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( *job ) );
        if ( !job )
            return;
        job->wd_revision = g_app.wd_revision;
        job->task = WTASK_PAIR_WD;
        job->cfg  = g_app.cfg;
        sv_strlcpy ( job->str_arg, g_app.modal.pair_link, sizeof ( job->str_arg ) );
        close_modal_dialog ();
        g_app.pairing_webdav =
            spawn_worker_job ( job, sv_i18n_get_lang () == SV_LANG_EN ? "Verifying WebDAV…" : "正在验证 WebDAV 连接…" );
    }
    else if ( kind == MODAL_CONFIRM_CLEAR_LOGS )
    {
        sv_log_clear ();
        reload_log_cache ();
        g_app.scroll_y[ TAB_LOGS ] = 0;
        show_toast ( 0, "已清空运行日志" );
        close_modal_dialog ();
    }
}

static void open_game_details_for_id ( const char* game_id )
{
    int det_idx = find_detected_idx_by_id ( game_id );
    if ( det_idx >= 0 )
    {
        sv_strlcpy ( g_app.modal.game_id, g_app.detected[ det_idx ].entry.id, sizeof ( g_app.modal.game_id ) );
        sv_strlcpy (
            g_app.modal.game_title,
            sv_game_display_name ( &g_app.detected[ det_idx ].entry ),
            sizeof ( g_app.modal.game_title )
        );
    }
    else
    {
        sv_strlcpy ( g_app.modal.game_id, game_id ? game_id : "", sizeof ( g_app.modal.game_id ) );
        sv_strlcpy ( g_app.modal.game_title, game_id ? game_id : "", sizeof ( g_app.modal.game_title ) );
    }
    open_modal_dialog ( MODAL_GAME_DETAILS );
    reload_backups_and_sync_state ();
}

static void execute_hit ( const HitBox* hb )
{
    if ( ( hb->act == ACT_DOWNLOAD_WD || hb->act == ACT_SYNC_WD || hb->act == ACT_SYNC_ALL_NOW
           || hb->act == ACT_RUN_SCHED_NOW ) && ( webdav_changed () || g_app.wd_setup || g_app.wd_testing || g_app.pairing_webdav ) )
    {
        show_toast ( 0, sv_i18n_get_lang () == SV_LANG_EN ? "Verify or undo the WebDAV changes first."
                                                         : "请先验证 WebDAV，或撤销修改。" );
        return;
    }
    switch ( hb->act )
    {
    case ACT_NAV_TAB:
        g_app.open_dd              = DD_NONE;
        g_app.restore_popover_open = false;
        if ( (int) g_app.tab != hb->idx )
        {
            g_app.anim.hov_card_idx    = -1;
            g_app.anim.hov_card_t      = 0.0f;
            g_app.anim.hov_card_target = 0.0f;
            g_app.tab                  = (UiTab) hb->idx;
            g_app.hit_count            = 0;
            anim_start_nav_transition ( hb->idx );
        }
        if ( g_app.tab == TAB_RESTORE )
            reload_backups_and_sync_state ();
        if ( g_app.tab == TAB_CLOUD )
            refresh_local_cloud_detection ();
        if ( g_app.tab == TAB_LOGS )
            reload_log_cache ();
        if ( g_app.tab == TAB_SETTINGS )
            poll_agent_status_async ();
        break;
    case ACT_TOGGLE_DROPDOWN:
    {
        DropdownId clicked         = (DropdownId) hb->idx;
        g_app.restore_popover_open = false;
        g_app.open_dd              = ( g_app.open_dd == clicked ) ? DD_NONE : clicked;
        break;
    }
    case ACT_SELECT_DROPDOWN:
        apply_dropdown_selection ( g_app.open_dd, hb->idx );
        g_app.open_dd = DD_NONE;
        break;
    case ACT_CLOSE_DROPDOWN:
        g_app.open_dd = DD_NONE;
        break;
    case ACT_TOGGLE_RESTORE_POPOVER:
        g_app.open_dd              = DD_NONE;
        g_app.restore_popover_open = !g_app.restore_popover_open;
        break;
    case ACT_CLOSE_RESTORE_POPOVER:
        g_app.restore_popover_open = false;
        break;
    case ACT_RESTORE_POPOVER_NOOP:
        break;
    case ACT_SET_RESTORE_SORT_CAT:
    {
        int               cat  = hb->idx;
        SvRestoreSortMode cur  = g_app.cfg.restore_sort_mode;
        SvRestoreSortMode next = cur;
        switch ( cat )
        {
        case 0:
            next = ( cur == SV_RSORT_BACKUP_NEW ) ? SV_RSORT_BACKUP_OLD : SV_RSORT_BACKUP_NEW;
            break;
        case 1:
            next = ( cur == SV_RSORT_NAME_ASC ) ? SV_RSORT_NAME_DESC : SV_RSORT_NAME_ASC;
            break;
        case 2:
            next = ( cur == SV_RSORT_SIZE_DESC ) ? SV_RSORT_SIZE_ASC : SV_RSORT_SIZE_DESC;
            break;
        case 3:
            next = ( cur == SV_RSORT_COUNT_DESC ) ? SV_RSORT_COUNT_ASC : SV_RSORT_COUNT_DESC;
            break;
        default:
            break;
        }
        g_app.cfg.restore_sort_mode = next;
        rebuild_restore_order ();
        if ( g_app.selected_restore_group >= 0 )
            scroll_restore_group_into_view ( g_app.selected_restore_group );
        else
            g_app.scroll_restore_left = 0.0f;
        sv_config_save ( &g_app.cfg, nullptr );
        break;
    }
    case ACT_SET_RESTORE_VIEW:
    {
        int mode = hb->idx;
        if ( mode >= SV_RVIEW_COMPACT_LIST && mode <= SV_RVIEW_LARGE_GRID )
        {
            g_app.restore_popover_open  = false;
            g_app.cfg.restore_view_mode = (SvRestoreViewMode) mode;
            g_app.anim.restore_sel_snap = true;
            if ( g_app.selected_restore_group >= 0 )
                scroll_restore_group_into_view ( g_app.selected_restore_group );
            else
                g_app.scroll_restore_left = 0.0f;
            sv_config_save ( &g_app.cfg, nullptr );
        }
        break;
    }
    case ACT_CLEAR_SEARCH:
    {
        EditId eid = (EditId) hb->idx;
        if ( eid == EDIT_SEARCH || eid == EDIT_RESTORE_SEARCH )
        {
            HIMC himc = ImmGetContext ( g_app.hwnd );
            if ( himc )
            {
                ImmNotifyIME ( himc, NI_COMPOSITIONSTR, CPS_CANCEL, 0 );
                ImmReleaseContext ( g_app.hwnd, himc );
            }
            set_edit_text_utf8 ( eid, "" );
            apply_edit_change ( eid );
        }
        break;
    }
    case ACT_HIDE_TO_TRAY:
        PostMessageW ( g_app.hwnd, WM_APP_HIDE_TO_TRAY, 0, 0 );
        break;
    case ACT_TOGGLE_CLOSE_TO_TRAY:
        g_app.cfg.close_to_tray = !g_app.cfg.close_to_tray;
        sv_config_save ( &g_app.cfg, nullptr );
        PostMessageW ( g_app.hwnd, WM_APP_SYNC_TRAY, 0, 0 );
        break;
    case ACT_TOGGLE_CONFIRM_DELETE_VERSION:
        set_delete_confirmation ( !g_app.cfg.confirm_delete_version );
        break;
    case ACT_MODAL_TOGGLE_DELETE_SKIP:
        if ( g_app.modal.kind == MODAL_CONFIRM_DELETE_VER && g_app.anim.modal_target > 0.5f )
            g_app.modal.skip_delete_prompt = !g_app.modal.skip_delete_prompt;
        break;
    case ACT_TOGGLE_HIDE_TRAY:
        g_app.cfg.hide_tray_icon = !g_app.cfg.hide_tray_icon;
        sv_config_save ( &g_app.cfg, nullptr );
        notify_agent_reload_async ();
        PostMessageW ( g_app.hwnd, WM_APP_SYNC_TRAY, 0, 0 );
        break;
    case ACT_CAPTION_MIN:
        PostMessageW ( g_app.hwnd, WM_SYSCOMMAND, SC_MINIMIZE, 0 );
        break;
    case ACT_CAPTION_MAX:
        PostMessageW ( g_app.hwnd, WM_SYSCOMMAND, IsZoomed ( g_app.hwnd ) ? SC_RESTORE : SC_MAXIMIZE, 0 );
        break;
    case ACT_CAPTION_CLOSE:
        PostMessageW ( g_app.hwnd, WM_SYSCOMMAND, SC_CLOSE, 0 );
        break;
    case ACT_THEME_TOGGLE:
        g_app.cfg.theme = ui_app_is_dark () ? SV_THEME_LIGHT : SV_THEME_DARK;
        ui_renderer_apply_mica ( g_app.hwnd, ui_app_is_dark () );
        g_app.anim.theme_dark_target = ui_app_is_dark () ? 1.0f : 0.0f;
        if ( !anim_system_enabled () )
            g_app.anim.theme_dark_t = g_app.anim.theme_dark_target;
        else
            anim_kick ();
        sv_config_save ( &g_app.cfg, nullptr );
        break;
    case ACT_FOCUS_EDIT:
        set_focused_edit ( hb->idx - EDIT_SEARCH );
        break;
    case ACT_SCAN_FAST:
    case ACT_SCAN_DEEP:
        start_async_scan ( true, false, "正在扫描本机全部游戏存档..." );
        break;
    case ACT_UPDATE_DB:
        start_simple_task ( WTASK_UPDATE_DB, "正在更新多来源游戏库并合并重复条目…" );
        break;
    case ACT_BACKUP_ALL:
    {
        if ( g_app.detected_count == 0 )
        {
            show_toast ( 0, "暂无可备份的游戏" );
            break;
        }
        size_t take = 0;
        for ( size_t i = 0; i < g_app.detected_count; ++i )
        {
            if ( g_app.cfg.installed_only && !g_app.detected[ i ].entry.is_installed )
                continue;
            ++take;
        }
        if ( take == 0 )
        {
            show_toast ( 0, "当前筛选条件下暂无可备份的游戏" );
            break;
        }
        WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
        if ( !job )
            break;
        job->task        = WTASK_BACKUP_ALL;
        job->cfg         = g_app.cfg;
        job->batch_games = (SvDetectedGame*) calloc ( take, sizeof ( SvDetectedGame ) );
        if ( !job->batch_games )
        {
            free ( job );
            break;
        }
        size_t wi = 0;
        for ( size_t i = 0; i < g_app.detected_count; ++i )
        {
            if ( g_app.cfg.installed_only && !g_app.detected[ i ].entry.is_installed )
                continue;
            job->batch_games[ wi++ ] = clone_detected_game ( &g_app.detected[ i ] );
        }
        job->batch_count = wi;
        spawn_worker_job ( job, "正在并行批量备份所有检测到存档的游戏..." );
        break;
    }
    case ACT_BACKUP_ONE:
    {
        int index = find_detected_idx_by_id ( hb->str_arg );
        if ( index >= 0 && index < (int) g_app.detected_count )
        {
            WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
            if ( !job )
                break;
            job->task            = WTASK_BACKUP_ONE;
            job->cfg             = g_app.cfg;
            job->single_game     = clone_detected_game ( &g_app.detected[ index ] );
            job->has_single_game = true;
            const char* nm       = sv_game_display_name ( &g_app.detected[ index ].entry );
            char        msg[ 160 ];
            snprintf ( msg, sizeof ( msg ), "正在后台备份《%.80s》...", nm );
            spawn_worker_job ( job, msg );
        }
        break;
    }
    case ACT_OPEN_SAVE_DIR:
    {
        int index = find_detected_idx_by_id ( hb->str_arg );
        if ( index >= 0 && g_app.detected[ index ].path_count > 0 )
        {
            const char* p = g_app.detected[ index ].paths[ 0 ].resolved;
            char        dir[ SV_MAX_PATH ];
            if ( g_app.detected[ index ].paths[ 0 ].type == SV_PATH_FILE )
                sv_path_dirname ( dir, sizeof ( dir ), p );
            else
                sv_strlcpy ( dir, p, sizeof ( dir ) );
            wchar_t* wd = sv_utf8_to_wide ( dir );
            if ( wd )
            {
                ShellExecuteW ( nullptr, L"open", wd, nullptr, nullptr, SW_SHOWNORMAL );
                free ( wd );
            }
        }
        break;
    }
    case ACT_OPEN_GAME_DETAILS:
        open_game_details_for_id ( hb->str_arg );
        break;
    case ACT_GUIDE_OPEN:
        open_modal_dialog ( MODAL_GETTING_STARTED );
        break;
    case ACT_GUIDE_PAGE:
        select_guide_page ( hb->idx );
        break;
    case ACT_MODAL_BACKDROP_CLOSE:
    case ACT_MODAL_CLOSE:
        close_modal_dialog ();
        break;
    case ACT_MODAL_NOOP:
        break;
    case ACT_MODAL_CONFIRM:
        execute_modal_confirm ();
        break;
    case ACT_MODAL_CHANGE_INSTALL_DIR:
    {
        const char* gid = hb->str_arg[ 0 ] ? hb->str_arg : g_app.modal.game_id;
        if ( gid[ 0 ] )
        {
            char dir[ SV_MAX_PATH ] = "";
            if ( pick_folder_dialog ( g_app.hwnd, L"选择游戏安装目录", dir, sizeof ( dir ) ) && dir[ 0 ] )
            {
                sv_config_set_install_override ( &g_app.cfg, gid, dir );
                sv_config_save ( &g_app.cfg, nullptr );
                int di = find_detected_idx_by_id ( gid );
                if ( di >= 0 )
                {
                    sv_strlcpy (
                        g_app.detected[ di ].entry.install_path,
                        dir,
                        sizeof ( g_app.detected[ di ].entry.install_path )
                    );
                    g_app.detected[ di ].entry.is_installed = sv_dir_exists ( dir );
                }
                notify_agent_reload_async ();
                start_async_scan ( false, true, nullptr );
            }
        }
        break;
    }
    case ACT_MODAL_RESET_INSTALL_DIR:
    {
        const char* gid = hb->str_arg[ 0 ] ? hb->str_arg : g_app.modal.game_id;
        if ( gid[ 0 ] && sv_config_clear_install_override ( &g_app.cfg, gid ) )
        {
            sv_config_save ( &g_app.cfg, nullptr );
            notify_agent_reload_async ();
            start_async_scan ( false, true, nullptr );
        }
        break;
    }
    case ACT_MODAL_TOGGLE_GAME_AUTO_BACKUP:
    {
        const char* gid = hb->str_arg[ 0 ] ? hb->str_arg : g_app.modal.game_id;
        int         di  = find_detected_idx_by_id ( gid );
        if ( di >= 0 )
        {
            bool next_mon                           = !g_app.detected[ di ].entry.auto_monitor;
            g_app.detected[ di ].entry.auto_monitor = next_mon;

            SvStrList mon_en, mon_dis;
            sv_monitor_prefs_load ( nullptr, &mon_en, &mon_dis );
            strlist_remove_ci ( &mon_en, g_app.detected[ di ].entry.id );
            strlist_remove_ci ( &mon_dis, g_app.detected[ di ].entry.id );
            if ( next_mon )
                sv_strlist_push_unique_ci ( &mon_en, g_app.detected[ di ].entry.id );
            else
                sv_strlist_push_unique_ci ( &mon_dis, g_app.detected[ di ].entry.id );
            sv_monitor_prefs_save ( nullptr, &mon_en, &mon_dis );
            sv_strlist_free ( &mon_en );
            sv_strlist_free ( &mon_dis );

            if ( g_app.detected[ di ].entry.is_custom )
            {
                for ( size_t ci = 0; ci < g_app.custom_count; ++ci )
                {
                    if ( sv_strcasecmp ( g_app.custom_games[ ci ].id, g_app.detected[ di ].entry.id ) == 0 )
                    {
                        g_app.custom_games[ ci ].auto_monitor = next_mon;
                        sv_custom_games_save ( nullptr, g_app.custom_games, g_app.custom_count );
                        break;
                    }
                }
            }
            notify_agent_reload_async ();
        }
        break;
    }
    case ACT_JUMP_RESTORE_GAME:
    {
        // The agent may have written the first backup since the library was opened.
        // Show the chosen game immediately, then reconcile the on-disk versions.
        char id[ SV_MAX_ID ];
        normalize_poster_id ( hb->str_arg, id, sizeof ( id ) );
        if ( g_app.modal.kind == MODAL_GAME_DETAILS )
            close_modal_dialog ();
        g_app.open_dd = DD_NONE;
        g_app.restore_popover_open = false;
        g_app.anim.hov_card_idx    = -1;
        g_app.anim.hov_card_t      = 0.0f;
        g_app.anim.hov_card_target = 0.0f;
        if ( g_app.tab != TAB_RESTORE )
        {
            g_app.tab = TAB_RESTORE;
            anim_start_nav_transition ( TAB_RESTORE );
        }
        int gi = history_group_for_id ( id );
        if ( g_app.restore_search_query[ 0 ] )
        {
            char name[ SV_MAX_NAME ];
            if ( gi < 0 || !restore_group_matches_search (
                    &g_app.backups[ gi ], backup_group_display_name ( &g_app.backups[ gi ], name, sizeof ( name ) ) ) )
            {
                g_app.restore_search_query[ 0 ] = '\0';
                set_edit_text_utf8 ( EDIT_RESTORE_SEARCH, "" );
            }
        }
        sv_strlcpy ( g_app.history_target, id, sizeof ( g_app.history_target ) );
        select_history_group ( gi, nullptr );
        g_app.scroll_y[ TAB_RESTORE ] = 0.0f;
        g_app.anim.restore_sel_snap = true;
        scroll_restore_group_into_view ( gi );
        if ( gi >= 0 )
            anim_start_restore_ver_entrance ();
        reload_backups_and_sync_state ();
        break;
    }
    case ACT_SELECT_RESTORE_GAME:
    {
        int gi = history_group_for_id ( hb->str_arg );
        if ( gi >= 0 && gi != g_app.selected_restore_group )
        {
            g_app.anim.restore_sel_snap = false;
            select_history_group ( gi, nullptr );
            g_app.scroll_y[ TAB_RESTORE ] = 0.0f;
            anim_start_restore_ver_entrance ();
        }
        break;
    }
    case ACT_SELECT_RESTORE_VER:
        if ( g_app.selected_restore_group >= 0 && g_app.selected_restore_group < (int) g_app.backup_group_count )
        {
            const SvBackupGameGroup* g  = &g_app.backups[ g_app.selected_restore_group ];
            int                      vi = find_version_idx_by_id ( g, hb->str_arg, hb->idx );
            if ( vi < 0 )
            {
                show_toast ( 0, sv_tr ( STR_HIST_VER_CHANGED ) );
                reload_backups_and_sync_state ();
                break;
            }
            g_app.selected_restore_version = vi;
            sv_strlcpy (
                g_app.selected_restore_ver_id,
                g->versions[ vi ].version_id,
                sizeof ( g_app.selected_restore_ver_id )
            );
        }
        break;
    case ACT_PIN_VERSION:
        if ( g_app.selected_restore_group >= 0 && g_app.selected_restore_group < (int) g_app.backup_group_count )
        {
            SvBackupGameGroup* g  = &g_app.backups[ g_app.selected_restore_group ];
            int                vi = find_version_idx_by_id ( g, hb->str_arg, hb->idx );
            if ( vi < 0 )
            {
                show_toast ( 0, sv_tr ( STR_HIST_VER_CHANGED ) );
                reload_backups_and_sync_state ();
                break;
            }
            if ( sv_set_backup_pin ( &g->versions[ vi ], !g->versions[ vi ].is_permanent ) && g_app.history_loading )
                ++g_app.history_serial;
        }
        break;
    case ACT_OPEN_BACKUP_DIR:
        if ( g_app.selected_restore_group >= 0 && g_app.selected_restore_group < (int) g_app.backup_group_count )
        {
            const SvBackupGameGroup* g  = &g_app.backups[ g_app.selected_restore_group ];
            int                      vi = find_version_idx_by_id ( g, hb->str_arg, hb->idx );
            if ( vi < 0 )
            {
                show_toast ( 0, sv_tr ( STR_HIST_VER_CHANGED ) );
                reload_backups_and_sync_state ();
                break;
            }
            wchar_t* wd = sv_utf8_to_wide ( g->versions[ vi ].full_path );
            if ( wd )
            {
                ShellExecuteW ( nullptr, L"open", wd, nullptr, nullptr, SW_SHOWNORMAL );
                free ( wd );
            }
        }
        break;
    case ACT_RESTORE_VERSION:
        if ( g_app.selected_restore_group >= 0 && g_app.selected_restore_group < (int) g_app.backup_group_count )
        {
            const SvBackupGameGroup* g  = &g_app.backups[ g_app.selected_restore_group ];
            int                      vi = find_version_idx_by_id ( g, hb->str_arg, hb->idx );
            if ( vi < 0 )
            {
                show_toast ( 0, sv_tr ( STR_HIST_VER_CHANGED ) );
                reload_backups_and_sync_state ();
                break;
            }
            g_app.selected_restore_version = vi;
            sv_strlcpy (
                g_app.selected_restore_ver_id,
                g->versions[ vi ].version_id,
                sizeof ( g_app.selected_restore_ver_id )
            );
            launch_restore_for_version ( &g->versions[ vi ] );
        }
        break;
    case ACT_RESTORE_SELECTED:
        if ( g_app.selected_restore_group >= 0 && g_app.selected_restore_group < (int) g_app.backup_group_count )
        {
            const SvBackupGameGroup* g = &g_app.backups[ g_app.selected_restore_group ];
            if ( !g_app.selected_restore_ver_id[ 0 ] && g_app.selected_restore_version < 0 )
            {
                show_toast ( 0, "请先选择一个备份版本" );
                break;
            }
            int vi = find_version_idx_by_id ( g, g_app.selected_restore_ver_id, g_app.selected_restore_version );
            if ( vi < 0 )
            {
                show_toast ( 0, sv_tr ( STR_HIST_VER_CHANGED ) );
                reload_backups_and_sync_state ();
                break;
            }
            g_app.selected_restore_version = vi;
            sv_strlcpy (
                g_app.selected_restore_ver_id,
                g->versions[ vi ].version_id,
                sizeof ( g_app.selected_restore_ver_id )
            );
            launch_restore_for_version ( &g->versions[ vi ] );
        }
        break;
    case ACT_DEL_VERSION:
    {
        if ( g_app.deleting_version || g_app.modal.kind != MODAL_NONE )
            break;
        int gi = g_app.selected_restore_group;
        if ( gi < 0 || gi >= (int) g_app.backup_group_count
             || strcmp ( g_app.backups[ gi ].game_id, g_app.restore_hits_game_id )
             || find_version_idx_by_id ( &g_app.backups[ gi ], hb->str_arg, -1 ) < 0 )
        {
            show_toast ( 0, sv_tr ( STR_HIST_VER_CHANGED ) );
            reload_backups_and_sync_state ();
            break;
        }
        if ( !g_app.cfg.confirm_delete_version )
        {
            delete_backup_version ( g_app.restore_hits_game_id, hb->str_arg, false );
            break;
        }
        g_app.modal.skip_delete_prompt = false;
        sv_strlcpy ( g_app.modal.game_id, g_app.restore_hits_game_id, sizeof ( g_app.modal.game_id ) );
        sv_strlcpy ( g_app.modal.version_id, hb->str_arg, sizeof ( g_app.modal.version_id ) );
        sv_format_version_display ( hb->str_arg, g_app.modal.version_disp, sizeof ( g_app.modal.version_disp ) );
        open_modal_dialog ( MODAL_CONFIRM_DELETE_VER );
        break;
    }
    case ACT_SYNC_ONE_GAME:
    {
        WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
        if ( !job )
            break;
        job->task      = WTASK_SYNC_ONE;
        job->cfg       = g_app.cfg;
        job->sync_mode = g_app.cfg.sync_mode;
        sv_strlcpy ( job->str_arg, hb->str_arg, sizeof ( job->str_arg ) );
        spawn_worker_job ( job, "正在同步此游戏到云端..." );
        break;
    }
    case ACT_BROWSE_CUSTOM_DIR:
        if ( pick_folder_dialog ( g_app.hwnd, L"选择游戏存档目录", g_app.custom_path, sizeof ( g_app.custom_path ) ) )
        {
            set_edit_text_utf8 ( EDIT_CUSTOM_PATH, g_app.custom_path );
        }
        break;
    case ACT_BROWSE_CUSTOM_FILE:
        if ( pick_file_dialog (
                 g_app.hwnd,
                 false,
                 L"所有文件\0*.*\0",
                 nullptr,
                 "",
                 g_app.custom_path,
                 sizeof ( g_app.custom_path )
             ) )
        {
            set_edit_text_utf8 ( EDIT_CUSTOM_PATH, g_app.custom_path );
        }
        break;
    case ACT_BROWSE_CUSTOM_POSTER:
        if ( pick_file_dialog (
                 g_app.hwnd,
                 false,
                 L"图片文件 (*.jpg;*.png;*.webp;*.bmp)\0*.jpg;*.jpeg;*.png;*.webp;*.bmp\0",
                 nullptr,
                 "",
                 g_app.custom_poster,
                 sizeof ( g_app.custom_poster )
             ) )
        {
            set_edit_text_utf8 ( EDIT_CUSTOM_POSTER, g_app.custom_poster );
        }
        break;
    case ACT_INSERT_PLACEHOLDER:
    {
        char cur[ SV_MAX_PATH ];
        sv_strlcpy ( cur, g_app.custom_path, sizeof ( cur ) );
        size_t cl = strlen ( cur );
        if ( cl > 0 && cur[ cl - 1 ] != '\\' && cur[ cl - 1 ] != '/' )
        {
            snprintf ( g_app.custom_path, sizeof ( g_app.custom_path ), "%.900s\\%.63s\\", cur, hb->str_arg );
        }
        else
        {
            snprintf ( g_app.custom_path, sizeof ( g_app.custom_path ), "%.900s%.63s\\", cur, hb->str_arg );
        }
        set_edit_text_utf8 ( EDIT_CUSTOM_PATH, g_app.custom_path );
        break;
    }
    case ACT_ADD_CUSTOM_GAME:
    {
        if ( !g_app.custom_title[ 0 ] || ( !g_app.custom_path[ 0 ] && !g_app.custom_reg[ 0 ] ) )
        {
            show_toast ( 2, "请填写游戏名称和至少一个存档/注册表路径" );
            break;
        }
        SvGameEntry* next =
            (SvGameEntry*) realloc ( g_app.custom_games, ( g_app.custom_count + 1 ) * sizeof ( SvGameEntry ) );
        if ( next )
        {
            g_app.custom_games = next;
            SvGameEntry* cg    = &g_app.custom_games[ g_app.custom_count ];
            memset ( cg, 0, sizeof ( *cg ) );
            sv_strlist_init ( &cg->win_templates );
            sv_strlist_init ( &cg->reg_templates );
            sv_strlist_init ( &cg->exe_names );
            snprintf ( cg->id, sizeof ( cg->id ), "custom_%llu", (unsigned long long) sv_now_unix_ms () );
            sv_strlcpy ( cg->title, g_app.custom_title, sizeof ( cg->title ) );
            sv_strlcpy ( cg->platform, "Custom", sizeof ( cg->platform ) );
            sv_strlcpy ( cg->poster_path, g_app.custom_poster, sizeof ( cg->poster_path ) );
            cg->is_custom    = true;
            cg->auto_monitor = true;
            if ( g_app.custom_path[ 0 ] )
                sv_strlist_push ( &cg->win_templates, g_app.custom_path );
            if ( g_app.custom_reg[ 0 ] )
                sv_strlist_push ( &cg->reg_templates, g_app.custom_reg );
            if ( g_app.custom_exe[ 0 ] )
                sv_strlist_push ( &cg->exe_names, g_app.custom_exe );
            ++g_app.custom_count;
            sv_custom_games_save ( nullptr, g_app.custom_games, g_app.custom_count );
            g_app.custom_title[ 0 ] = g_app.custom_exe[ 0 ] = g_app.custom_path[ 0 ] = g_app.custom_reg[ 0 ] =
                g_app.custom_poster[ 0 ]                                             = '\0';
            sync_edits_from_state ();
            notify_agent_reload_async ();
            start_async_scan ( false, false, "已保存自定义游戏，正在刷新检测..." );
        }
        break;
    }
    case ACT_DEL_CUSTOM_GAME:
        if ( hb->idx >= 0 && hb->idx < (int) g_app.custom_count )
        {
            sv_game_entry_free ( &g_app.custom_games[ hb->idx ] );
            for ( size_t k = (size_t) hb->idx; k + 1 < g_app.custom_count; ++k )
            {
                g_app.custom_games[ k ] = g_app.custom_games[ k + 1 ];
            }
            --g_app.custom_count;
            sv_custom_games_save ( nullptr, g_app.custom_games, g_app.custom_count );
            notify_agent_reload_async ();
            start_async_scan ( false, true, nullptr );
            show_toast ( 0, "已删除自定义游戏" );
        }
        break;
    case ACT_TOGGLE_EXPORT_CFG:
        g_app.export_include_cfg = !g_app.export_include_cfg;
        break;
    case ACT_TOGGLE_EXPORT_SEC:
        g_app.export_include_sec = !g_app.export_include_sec;
        break;
    case ACT_EXPORT_LIVE_GAME_ZIP:
        if ( hb->idx >= 0 && hb->idx < (int) g_app.detected_count )
        {
            const SvDetectedGame* dg = &g_app.detected[ hb->idx ];
            const char*           nm = sv_game_display_name ( &dg->entry );
            char                  clean_nm[ 128 ], ver[ 32 ], init_nm[ 192 ], out_zip[ SV_MAX_PATH ];
            sv_strlcpy ( clean_nm, nm, sizeof ( clean_nm ) );
            for ( char* p = clean_nm; *p; ++p )
            {
                if ( *p == ':' || *p == '/' || *p == '\\' || *p == '*' || *p == '?' || *p == '"' || *p == '<'
                     || *p == '>' || *p == '|' )
                    *p = '_';
            }
            sv_format_version_now ( ver, sizeof ( ver ) );
            snprintf ( init_nm, sizeof ( init_nm ), "%s-%s.zip", clean_nm, ver );
            if ( pick_file_dialog (
                     g_app.hwnd,
                     true,
                     L"ZIP 压缩包 (*.zip)\0*.zip\0",
                     L"zip",
                     init_nm,
                     out_zip,
                     sizeof ( out_zip )
                 ) )
            {
                WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
                if ( !job )
                    break;
                job->task            = WTASK_EXPORT_LIVE_ZIP;
                job->cfg             = g_app.cfg;
                job->single_game     = clone_detected_game ( dg );
                job->has_single_game = true;
                sv_strlcpy ( job->str_arg, out_zip, sizeof ( job->str_arg ) );
                char msg[ 192 ];
                snprintf ( msg, sizeof ( msg ), "正在导出《%.80s》存档压缩包...", nm );
                spawn_worker_job ( job, msg );
            }
        }
        break;
    case ACT_EXPORT_GAME_BACKUPS_ZIP:
        if ( g_app.selected_restore_group >= 0 && g_app.selected_restore_group < (int) g_app.backup_group_count )
        {
            const SvBackupGameGroup* g = &g_app.backups[ g_app.selected_restore_group ];
            char                     clean_nm[ 128 ], ver[ 32 ], init_nm[ 192 ], out_zip[ SV_MAX_PATH ];
            char                     gid[ SV_MAX_ID ];
            sv_strlcpy ( gid, g->game_id, sizeof ( gid ) );
            backup_group_display_name ( g, clean_nm, sizeof ( clean_nm ) );
            for ( char* p = clean_nm; *p; ++p )
            {
                if ( *p == ':' || *p == '/' || *p == '\\' || *p == '*' || *p == '?' || *p == '"' || *p == '<'
                     || *p == '>' || *p == '|' )
                    *p = '_';
            }
            sv_format_version_now ( ver, sizeof ( ver ) );
            snprintf ( init_nm, sizeof ( init_nm ), "%s-全部历史备份-%s.zip", clean_nm, ver );
            if ( pick_file_dialog (
                     g_app.hwnd,
                     true,
                     L"ZIP 压缩包 (*.zip)\0*.zip\0",
                     L"zip",
                     init_nm,
                     out_zip,
                     sizeof ( out_zip )
                 ) )
            {
                WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
                if ( !job )
                    break;
                job->task = WTASK_EXPORT_GAME_ZIP;
                job->cfg  = g_app.cfg;
                sv_strlcpy ( job->game_id_arg, gid, sizeof ( job->game_id_arg ) );
                sv_strlcpy ( job->str_arg, out_zip, sizeof ( job->str_arg ) );
                spawn_worker_job ( job, "正在打包导出该游戏全部历史版本..." );
            }
        }
        break;
    case ACT_EXPORT_VERSION_ZIP:
        if ( g_app.selected_restore_group >= 0 && g_app.selected_restore_group < (int) g_app.backup_group_count )
        {
            const SvBackupGameGroup* g  = &g_app.backups[ g_app.selected_restore_group ];
            int                      vi = find_version_idx_by_id ( g, hb->str_arg, hb->idx );
            if ( vi < 0 )
            {
                show_toast ( 0, sv_tr ( STR_HIST_VER_CHANGED ) );
                reload_backups_and_sync_state ();
                break;
            }
            {
                const SvBackupVersion* v = &g->versions[ vi ];
                char                   clean_nm[ 128 ], init_nm[ 192 ], out_zip[ SV_MAX_PATH ];
                char                   gid[ SV_MAX_ID ], vid[ sizeof ( v->version_id ) ];
                sv_strlcpy ( gid, g->game_id, sizeof ( gid ) );
                sv_strlcpy ( vid, v->version_id, sizeof ( vid ) );
                backup_group_display_name ( g, clean_nm, sizeof ( clean_nm ) );
                for ( char* p = clean_nm; *p; ++p )
                {
                    if ( *p == ':' || *p == '/' || *p == '\\' || *p == '*' || *p == '?' || *p == '"' || *p == '<'
                         || *p == '>' || *p == '|' )
                        *p = '_';
                }
                snprintf ( init_nm, sizeof ( init_nm ), "%s-%s.zip", clean_nm, v->version_id );
                if ( pick_file_dialog (
                         g_app.hwnd,
                         true,
                         L"ZIP 压缩包 (*.zip)\0*.zip\0",
                         L"zip",
                         init_nm,
                         out_zip,
                         sizeof ( out_zip )
                     ) )
                {
                    // A native dialog pumps messages and can replace the history array.
                    int gi = history_group_for_id ( gid );
                    vi = gi >= 0 ? find_version_idx_by_id ( &g_app.backups[ gi ], vid, -1 ) : -1;
                    if ( vi < 0 )
                    {
                        show_toast ( 0, sv_tr ( STR_HIST_VER_CHANGED ) );
                        break;
                    }
                    v = &g_app.backups[ gi ].versions[ vi ];
                    WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
                    if ( !job )
                        break;
                    job->task            = WTASK_EXPORT_VERSION_ZIP;
                    job->cfg             = g_app.cfg;
                    job->restore_ver     = clone_backup_version ( v );
                    job->has_restore_ver = true;
                    sv_strlcpy ( job->str_arg, out_zip, sizeof ( job->str_arg ) );
                    spawn_worker_job ( job, "正在导出所选历史版本 ZIP..." );
                }
            }
        }
        break;
    case ACT_EXPORT_ARCHIVE:
    {
        char out_zip[ SV_MAX_PATH ], init_nm[ 64 ], ver[ 32 ];
        sv_format_version_now ( ver, sizeof ( ver ) );
        snprintf ( init_nm, sizeof ( init_nm ), "GameSaver-Export-%s.zip", ver );
        if ( pick_file_dialog (
                 g_app.hwnd,
                 true,
                 L"ZIP 压缩包 (*.zip)\0*.zip\0Game Saver 归档 (*.svb)\0*.svb\0",
                 L"zip",
                 init_nm,
                 out_zip,
                 sizeof ( out_zip )
             ) )
        {
            WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
            if ( !job )
                break;
            job->task      = WTASK_EXPORT_ARCHIVE;
            job->cfg       = g_app.cfg;
            job->bool_arg1 = g_app.export_include_cfg;
            job->bool_arg2 = g_app.export_include_sec;
            sv_strlcpy ( job->str_arg, out_zip, sizeof ( job->str_arg ) );
            spawn_worker_job ( job, "正在打包导出存档压缩包..." );
        }
        break;
    }
    case ACT_IMPORT_ARCHIVE:
    {
        char in_zip[ SV_MAX_PATH ];
        if ( pick_file_dialog (
                 g_app.hwnd,
                 false,
                 L"ZIP / Game Saver 归档 (*.zip;*.svb)\0*.zip;*.svb\0",
                 L"zip",
                 "",
                 in_zip,
                 sizeof ( in_zip )
             ) )
        {
            WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
            if ( !job )
                break;
            job->task = WTASK_IMPORT_ARCHIVE;
            job->cfg  = g_app.cfg;
            sv_strlcpy ( job->str_arg, in_zip, sizeof ( job->str_arg ) );
            spawn_worker_job ( job, "正在从压缩包导入存档..." );
        }
        break;
    }
    case ACT_TOGGLE_REDUNDANT_CLOUD:
        g_app.cfg.redundant_cloud_backup = !g_app.cfg.redundant_cloud_backup;
        if ( !g_app.cfg.redundant_cloud_backup )
        {
            sync_active_cloud_fallback ( &g_app.cfg );
            if ( g_app.cfg.active_cloud != SV_CLOUD_NONE )
            {
                set_cloud_provider_enabled ( g_app.cfg.active_cloud, true );
            }
        }
        sv_config_save ( &g_app.cfg, nullptr );
        notify_agent_reload_async ();
        anim_sync_cloud_targets ();
        show_toast (
            0,
            g_app.cfg.redundant_cloud_backup ? "已开启多重备份：存档将备份到多个已启用网盘"
                                             : "已关闭多重备份：恢复单网盘模式"
        );
        break;
    case ACT_SET_SYNC_MODE:
        g_app.cfg.sync_mode = (SvSyncMode) hb->idx;
        sv_config_save ( &g_app.cfg, nullptr );
        notify_agent_reload_async ();
        anim_sync_cloud_targets ();
        break;
    case ACT_WEBDAV_PRESET:
    {
        static const char* kUrls[ 4 ] = {
            "https://dav.jianguoyun.com/dav/game_saver",
            "https://your-nextcloud.example.com/remote.php/dav/files/USER/game_saver",
            "http://127.0.0.1:5244/dav/game_saver",
            "http://192.168.1.100:5005/game_saver",
        };
        int p = hb->idx;
        if ( p >= 0 && p < 4 )
        {
            if ( g_app.pairing_webdav )
                break;
            set_edit_text_utf8 ( EDIT_WD_URL, kUrls[ p ] );
            apply_edit_change ( EDIT_WD_URL );
            set_focused_edit ( ( p == 0 ? EDIT_WD_USER : EDIT_WD_URL ) - EDIT_SEARCH );
        }
        break;
    }
    case ACT_WD_REVERT:
        reset_webdav_edits ();
        break;
    case ACT_TOGGLE_WD_PASS_VIS:
        g_app.wd_pass_revealed = !g_app.wd_pass_revealed;
        break;
    case ACT_TOGGLE_INSTALLED_ONLY:
        g_app.cfg.installed_only     = !g_app.cfg.installed_only;
        g_app.scroll_y[ TAB_BACKUP ] = 0;
        sv_config_save ( &g_app.cfg, nullptr );
        break;
    case ACT_TOGGLE_AUTO_BACKUP:
        g_app.cfg.auto_backup_enabled = !g_app.cfg.auto_backup_enabled;
        sync_auto_backup_derived_flags ();
        if ( g_app.cfg.scheduled_sync_enabled )
        {
            g_app.cfg.scheduled_anchor_unix = sv_now_unix_sec ();
        }
        sv_config_save ( &g_app.cfg, nullptr );
        if ( g_app.cfg.auto_backup_enabled )
            sv_agent_launch_if_needed ();
        notify_agent_reload_async ();
        anim_sync_cloud_targets ();
        show_toast (
            0,
            g_app.cfg.auto_backup_enabled
                ? ( g_app.cfg.auto_backup_mode == SV_AUTO_BACKUP_SCHEDULED ? "已开启自动备份（按时备份）"
                                                                           : "已开启自动备份（游戏结束立即备份）" )
                : "已关闭自动备份"
        );
        break;
    case ACT_SET_AUTO_BACKUP_MODE:
        g_app.cfg.auto_backup_mode =
            ( hb->idx == SV_AUTO_BACKUP_SCHEDULED ) ? SV_AUTO_BACKUP_SCHEDULED : SV_AUTO_BACKUP_IMMEDIATE;
        g_app.cfg.auto_backup_enabled = true;
        sync_auto_backup_derived_flags ();
        if ( g_app.cfg.scheduled_sync_enabled )
        {
            g_app.cfg.scheduled_anchor_unix = sv_now_unix_sec ();
        }
        sv_config_save ( &g_app.cfg, nullptr );
        sv_agent_launch_if_needed ();
        notify_agent_reload_async ();
        anim_sync_cloud_targets ();
        break;
    case ACT_SET_GD_MODE:
    {
        bool gd_oauth_ok =
            ( g_app.cfg.gdrive.refresh_token[ 0 ] != '\0' || g_app.cfg.gdrive.access_token[ 0 ] != '\0' );
        if ( hb->idx == 0 )
        {
            g_app.cfg.gdrive.force_api_mode = true;
            g_app.cfg.gdrive.use_local_sync = false;
            set_cloud_provider_enabled ( SV_CLOUD_GDRIVE, true );
            sv_config_save ( &g_app.cfg, nullptr );
            notify_agent_reload_async ();
            sync_edits_from_state ();
            if ( !gd_oauth_ok )
            {
                start_simple_task (
                    WTASK_QUICK_GD,
                    "正在打开浏览器，请在谷歌网页授权 Game Saver 访问 Google 云端硬盘..."
                );
            }
            else
            {
                show_toast ( 1, "已切换为 Google 网页授权直连模式" );
            }
        }
        else
        {
            if ( !g_app.cfg.gdrive.local_sync_dir[ 0 ] )
            {
                bool inst                   = false;
                char det_dir[ SV_MAX_PATH ] = "";
                if ( sv_detect_local_gdrive ( det_dir, sizeof ( det_dir ), &inst ) && det_dir[ 0 ] )
                {
                    sv_strlcpy ( g_app.cfg.gdrive.local_sync_dir, det_dir, sizeof ( g_app.cfg.gdrive.local_sync_dir ) );
                }
            }
            if ( g_app.cfg.gdrive.local_sync_dir[ 0 ] && sv_dir_exists ( g_app.cfg.gdrive.local_sync_dir )
                 && !sync_dir_conflicts_with_backup_dir (
                     &g_app.cfg.gdrive,
                     g_app.cfg.gdrive.local_sync_dir,
                     g_app.cfg.backup_dir
                 ) )
            {
                g_app.cfg.gdrive.force_api_mode = false;
                g_app.cfg.gdrive.use_local_sync = true;
                set_cloud_provider_enabled ( SV_CLOUD_GDRIVE, true );
                sv_config_save ( &g_app.cfg, nullptr );
                notify_agent_reload_async ();
                sync_edits_from_state ();
                show_toast ( 0, "已切换为 Google Drive 桌面同步文件夹模式" );
            }
            else
            {
                char dir[ SV_MAX_PATH ] = "";
                if ( pick_folder_dialog ( g_app.hwnd, L"选择本机 Google Drive 同步目录", dir, sizeof ( dir ) ) )
                {
                    if ( sync_dir_conflicts_with_backup_dir ( &g_app.cfg.gdrive, dir, g_app.cfg.backup_dir ) )
                    {
                        show_toast (
                            2,
                            sv_i18n_get_lang () == SV_LANG_EN
                                ? "The sync folder is your backup library. Use web authorization or a separate sync "
                                  "folder."
                                : "同步目录与本地备份库相同，请使用网页授权或选择独立的同步目录。"
                        );
                        break;
                    }
                    char     msg[ 256 ] = "";
                    SvStatus st         = sv_gdrive_bind_local_dir ( &g_app.cfg.gdrive, dir, msg, sizeof ( msg ) );
                    if ( st == SV_OK )
                    {
                        g_app.cfg.gdrive.force_api_mode = false;
                        set_cloud_provider_enabled ( SV_CLOUD_GDRIVE, true );
                    }
                    sv_config_save ( &g_app.cfg, nullptr );
                    notify_agent_reload_async ();
                    sync_edits_from_state ();
                    show_toast ( st == SV_OK ? 1 : 2, msg );
                }
            }
        }
        break;
    }
    case ACT_SET_OD_MODE:
    {
        bool od_oauth_ok =
            ( g_app.cfg.onedrive.refresh_token[ 0 ] != '\0' || g_app.cfg.onedrive.access_token[ 0 ] != '\0' );
        if ( hb->idx == 0 )
        {
            g_app.cfg.onedrive.force_api_mode = true;
            g_app.cfg.onedrive.use_local_sync = false;
            set_cloud_provider_enabled ( SV_CLOUD_ONEDRIVE, true );
            sv_config_save ( &g_app.cfg, nullptr );
            notify_agent_reload_async ();
            sync_edits_from_state ();
            if ( !od_oauth_ok )
            {
                start_simple_task ( WTASK_QUICK_OD, "正在打开浏览器，请登录微软账号授权 OneDrive..." );
            }
            else
            {
                show_toast ( 1, "已切换为 OneDrive 网页授权直连模式" );
            }
        }
        else
        {
            if ( !g_app.cfg.onedrive.local_sync_dir[ 0 ] )
            {
                bool inst                   = false;
                char det_dir[ SV_MAX_PATH ] = "", email[ 128 ] = "";
                if ( sv_detect_local_onedrive ( det_dir, sizeof ( det_dir ), email, sizeof ( email ), &inst )
                     && det_dir[ 0 ] )
                {
                    sv_strlcpy (
                        g_app.cfg.onedrive.local_sync_dir,
                        det_dir,
                        sizeof ( g_app.cfg.onedrive.local_sync_dir )
                    );
                }
            }
            if ( g_app.cfg.onedrive.local_sync_dir[ 0 ] && sv_dir_exists ( g_app.cfg.onedrive.local_sync_dir )
                 && !sync_dir_conflicts_with_backup_dir (
                     &g_app.cfg.onedrive,
                     g_app.cfg.onedrive.local_sync_dir,
                     g_app.cfg.backup_dir
                 ) )
            {
                g_app.cfg.onedrive.force_api_mode = false;
                g_app.cfg.onedrive.use_local_sync = true;
                set_cloud_provider_enabled ( SV_CLOUD_ONEDRIVE, true );
                sv_config_save ( &g_app.cfg, nullptr );
                notify_agent_reload_async ();
                sync_edits_from_state ();
                show_toast ( 0, "已切换为 OneDrive 桌面同步文件夹模式" );
            }
            else
            {
                char dir[ SV_MAX_PATH ] = "";
                if ( pick_folder_dialog ( g_app.hwnd, L"选择本机 OneDrive 同步目录", dir, sizeof ( dir ) ) )
                {
                    if ( sync_dir_conflicts_with_backup_dir ( &g_app.cfg.onedrive, dir, g_app.cfg.backup_dir ) )
                    {
                        show_toast (
                            2,
                            sv_i18n_get_lang () == SV_LANG_EN
                                ? "The sync folder is your backup library. Use web authorization or a separate sync "
                                  "folder."
                                : "同步目录与本地备份库相同，请使用网页授权或选择独立的同步目录。"
                        );
                        break;
                    }
                    char     msg[ 256 ] = "";
                    SvStatus st         = sv_onedrive_bind_local_dir ( &g_app.cfg.onedrive, dir, msg, sizeof ( msg ) );
                    if ( st == SV_OK )
                    {
                        g_app.cfg.onedrive.force_api_mode = false;
                        set_cloud_provider_enabled ( SV_CLOUD_ONEDRIVE, true );
                    }
                    sv_config_save ( &g_app.cfg, nullptr );
                    notify_agent_reload_async ();
                    sync_edits_from_state ();
                    show_toast ( st == SV_OK ? 1 : 2, msg );
                }
            }
        }
        break;
    }
    case ACT_TOGGLE_SCHED_ENABLED:
        g_app.cfg.auto_backup_enabled = !g_app.cfg.scheduled_sync_enabled;
        if ( g_app.cfg.auto_backup_enabled )
        {
            g_app.cfg.auto_backup_mode      = SV_AUTO_BACKUP_SCHEDULED;
            g_app.cfg.scheduled_anchor_unix = sv_now_unix_sec ();
        }
        sync_auto_backup_derived_flags ();
        sv_config_save ( &g_app.cfg, nullptr );
        notify_agent_reload_async ();
        anim_sync_cloud_targets ();
        show_toast ( 0, g_app.cfg.scheduled_sync_enabled ? "已开启定时 / 定点备份" : "已关闭定时 / 定点备份" );
        break;
    case ACT_SET_SCHED_TYPE:
        g_app.cfg.scheduled_type =
            ( hb->idx == SV_SCHED_TYPE_DAILY_AT ) ? SV_SCHED_TYPE_DAILY_AT : SV_SCHED_TYPE_INTERVAL;
        g_app.cfg.scheduled_anchor_unix = sv_now_unix_sec ();
        format_numeric_edit_from_cfg ( EDIT_SCHED_HOUR );
        format_numeric_edit_from_cfg ( EDIT_SCHED_MIN );
        sv_config_save ( &g_app.cfg, nullptr );
        notify_agent_reload_async ();
        anim_sync_cloud_targets ();
        break;
    case ACT_RUN_SCHED_NOW:
    {
        if ( g_app.agent_status.connected && g_app.agent_status.sched_running )
        {
            show_toast ( 0, "后台定时任务正在执行中..." );
            break;
        }
        if ( InterlockedCompareExchange ( &g_app.sched_worker_busy, 1, 0 ) != 0 )
        {
            show_toast ( 0, "定时任务正在执行中..." );
            break;
        }
        sv_config_save ( &g_app.cfg, nullptr );
        WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
        if ( !job )
        {
            InterlockedExchange ( &g_app.sched_worker_busy, 0 );
            break;
        }
        job->task      = WTASK_SCHEDULED_RUN;
        job->cfg       = g_app.cfg;
        job->sync_mode = ( g_app.cfg.scheduled_action == SV_SCHED_CLOUD_SYNC_BIDIR )
                           ? SV_SYNC_BIDIRECTIONAL
                           : ( ( g_app.cfg.scheduled_action == SV_SCHED_CLOUD_DOWNLOAD_ONLY ) ? SV_SYNC_DOWNLOAD_ONLY
                                                                                              : SV_SYNC_INCREMENTAL );
        clone_launcher_info ( &g_app.launcher, &job->launcher_copy );
        job->has_launcher_copy = true;
        job->custom_copy       = clone_game_entries ( g_app.custom_games, g_app.custom_count );
        job->custom_copy_cnt   = g_app.custom_count;
        spawn_worker_job ( job, "正在执行定时同步 / 上传备份..." );
        break;
    }
    case ACT_SYNC_ALL_NOW:
    {
        sv_config_save ( &g_app.cfg, nullptr );
        WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
        if ( !job )
            break;
        job->task          = WTASK_SYNC_ALL;
        job->cfg           = g_app.cfg;
        job->sync_mode     = g_app.cfg.sync_mode;
        job->sync_provider = SV_CLOUD_NONE;
        const char* busy   = "";
        if ( g_app.cfg.sync_mode == SV_SYNC_DOWNLOAD_ONLY )
        {
            busy = sv_i18n_get_lang () == SV_LANG_EN ? "Downloading newer/missing cloud saves..."
                                                     : "正在从云端下载缺失或更新的备份...";
        }
        else if ( g_app.cfg.redundant_cloud_backup )
        {
            busy = ( g_app.cfg.sync_mode == SV_SYNC_INCREMENTAL )
                     ? "正在向多个已启用网盘执行多重备份（按保留上限清理旧版）..."
                     : "正在执行多网盘双向同步（自动对比时间戳，以最新存档为准）...";
        }
        else
        {
            busy = ( g_app.cfg.sync_mode == SV_SYNC_INCREMENTAL )
                     ? "正在向当前主网盘执行备份（按保留上限清理旧版）..."
                     : "正在向当前主网盘执行双向同步（自动对比时间戳，以最新存档为准）...";
        }
        spawn_worker_job ( job, busy );
        break;
    }
    case ACT_PAIR_WD:
        paste_webdav_pair ();
        break;
    case ACT_WD_SERVER_PACKAGE:
        g_app.modal.copied_command = false;
        find_server_package ( g_app.modal.server_package );
        open_modal_dialog ( MODAL_WD_SERVER_GUIDE );
        break;
    case ACT_COPY_SERVER_COMMAND:
        if ( g_app.modal.kind == MODAL_WD_SERVER_GUIDE )
        {
            g_app.modal.copied_command = copy_server_command ();
            if ( !g_app.modal.copied_command )
                show_toast ( 2, sv_i18n_get_lang () == SV_LANG_EN ? "Clipboard unavailable." : "无法复制命令。" );
        }
        break;
    case ACT_TOGGLE_WD:
        if ( g_app.pairing_webdav || g_app.wd_testing )
            break;
        reset_webdav_edits ();
        if ( g_app.wd_setup || ( !g_app.cfg.webdav.enabled && !g_app.cfg.webdav.url[ 0 ] ) )
            g_app.wd_setup = !g_app.wd_setup;
        else
        {
            SvCloudProvider primary = g_app.cfg.active_cloud;
            set_cloud_provider_enabled ( SV_CLOUD_WEBDAV, !g_app.cfg.webdav.enabled );
            if ( g_app.cfg.redundant_cloud_backup && g_app.cfg.webdav.enabled && primary != SV_CLOUD_NONE )
                g_app.cfg.active_cloud = primary;
            sv_config_save ( &g_app.cfg, nullptr );
            notify_agent_reload_async ();
        }
        anim_sync_cloud_targets ();
        break;
    case ACT_TEST_WD:
    {
        if ( g_app.wd_testing || g_app.pairing_webdav || GetTickCount64 () < g_app.wd_retry_after )
            break;
        WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
        if ( !job )
            break;
        job->task        = WTASK_TEST_WD;
        job->cfg         = g_app.cfg;
        job->cfg.webdav  = g_app.wd_draft;
        job->wd_revision = g_app.wd_revision;
        g_app.wd_retry_after = GetTickCount64 () + 1000;
        g_app.wd_testing = spawn_worker_job ( job, nullptr );
        break;
    }
    case ACT_SYNC_WD:
    {
        WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
        if ( !job )
            break;
        job->task          = WTASK_SYNC_ALL;
        job->cfg           = g_app.cfg;
        job->sync_mode     = g_app.cfg.sync_mode;
        job->sync_provider = SV_CLOUD_WEBDAV;
        spawn_worker_job ( job, "正在同步到 WebDAV..." );
        break;
    }
    case ACT_TOGGLE_RC:
        set_cloud_provider_enabled ( SV_CLOUD_RCLONE, !g_app.cfg.rclone.enabled );
        sv_config_save ( &g_app.cfg, nullptr );
        notify_agent_reload_async ();
        anim_sync_cloud_targets ();
        if ( g_app.cfg.rclone.enabled )
            refresh_local_cloud_detection ();
        break;
    case ACT_RCLONE_PRESET:
        if ( hb->str_arg[ 0 ] )
        {
            snprintf ( g_app.cfg.rclone.remote, sizeof ( g_app.cfg.rclone.remote ), "%s:GameSaver", hb->str_arg );
            sv_config_save ( &g_app.cfg, nullptr );
            sync_edits_from_state ();
            set_focused_edit ( EDIT_RC_REMOTE - EDIT_SEARCH );
            show_toast ( 0, "已填入 rclone 远端模板，点击「测试连接」验证" );
        }
        break;
    case ACT_REFRESH_RC_REMOTES:
        refresh_local_cloud_detection ();
        show_toast ( 0, g_app.rclone_remotes.count > 0 ? "已刷新 rclone.conf 远端列表" : "未检测到 rclone.conf 远端" );
        break;
    case ACT_PICK_RC_CONFIG:
    {
        char file[ SV_MAX_PATH ] = "";
        if ( pick_file_dialog (
                 g_app.hwnd,
                 false,
                 L"rclone 配置 (*.conf)\0*.conf\0所有文件 (*.*)\0*.*\0",
                 L"conf",
                 "rclone.conf",
                 file,
                 sizeof ( file )
             ) )
        {
            sv_strlcpy ( g_app.cfg.rclone.config_path, file, sizeof ( g_app.cfg.rclone.config_path ) );
            sv_config_save ( &g_app.cfg, nullptr );
            sync_edits_from_state ();
            refresh_local_cloud_detection ();
            notify_agent_reload_async ();
        }
        break;
    }
    case ACT_TEST_RC:
        sv_config_save ( &g_app.cfg, nullptr );
        start_simple_task ( WTASK_TEST_RC, "正在测试 rclone 连接..." );
        break;
    case ACT_SYNC_RC:
    {
        set_cloud_provider_enabled ( SV_CLOUD_RCLONE, true );
        sv_config_save ( &g_app.cfg, nullptr );
        WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
        if ( !job )
            break;
        job->task          = WTASK_SYNC_ALL;
        job->cfg           = g_app.cfg;
        job->sync_mode     = g_app.cfg.sync_mode;
        job->sync_provider = SV_CLOUD_RCLONE;
        spawn_worker_job ( job, "正在通过 rclone 同步..." );
        break;
    }
    case ACT_TOGGLE_OD:
        set_cloud_provider_enabled ( SV_CLOUD_ONEDRIVE, !g_app.cfg.onedrive.enabled );
        sv_config_save ( &g_app.cfg, nullptr );
        notify_agent_reload_async ();
        anim_sync_cloud_targets ();
        break;
    case ACT_QUICK_OD:
        g_app.cfg.onedrive.force_api_mode = true;
        g_app.cfg.onedrive.use_local_sync = false;
        sv_config_save ( &g_app.cfg, nullptr );
        start_simple_task ( WTASK_QUICK_OD, "正在打开浏览器，请登录微软账号授权 OneDrive..." );
        break;
    case ACT_PICK_OD_DIR:
    {
        char dir[ SV_MAX_PATH ] = "";
        if ( pick_folder_dialog ( g_app.hwnd, L"选择本机 OneDrive 同步目录", dir, sizeof ( dir ) ) )
        {
            if ( sync_dir_conflicts_with_backup_dir ( &g_app.cfg.onedrive, dir, g_app.cfg.backup_dir ) )
            {
                show_toast (
                    2,
                    sv_i18n_get_lang () == SV_LANG_EN
                        ? "The sync folder is your backup library. Use web authorization or a separate sync folder."
                        : "同步目录与本地备份库相同，请使用网页授权或选择独立的同步目录。"
                );
                break;
            }
            char     msg[ 256 ] = "";
            SvStatus st         = sv_onedrive_bind_local_dir ( &g_app.cfg.onedrive, dir, msg, sizeof ( msg ) );
            if ( st == SV_OK )
            {
                g_app.cfg.onedrive.force_api_mode = false;
                set_cloud_provider_enabled ( SV_CLOUD_ONEDRIVE, true );
            }
            sv_config_save ( &g_app.cfg, nullptr );
            notify_agent_reload_async ();
            sync_edits_from_state ();
            show_toast ( st == SV_OK ? 1 : 2, msg );
        }
        break;
    }
    case ACT_OPEN_OD_DIR:
    {
        char target[ SV_MAX_PATH ] = "";
        sv_local_cloud_root ( &g_app.cfg.onedrive, target, sizeof ( target ) );
        sv_ensure_dir ( target );
        wchar_t* wp = sv_utf8_to_wide ( target );
        if ( !wp || (INT_PTR) ShellExecuteW ( g_app.hwnd, L"open", wp, nullptr, nullptr, SW_SHOWNORMAL ) <= 32 )
            show_toast ( 2, "无法打开 OneDrive 同步文件夹" );
        free ( wp );
        break;
    }
    case ACT_TOGGLE_OD_FORCE_API:
        g_app.cfg.onedrive.force_api_mode = !g_app.cfg.onedrive.force_api_mode;
        if ( g_app.cfg.onedrive.force_api_mode )
            g_app.cfg.onedrive.use_local_sync = false;
        sv_cloud_auto_resolve_modes ( &g_app.cfg );
        sv_config_save ( &g_app.cfg, nullptr );
        notify_agent_reload_async ();
        sync_edits_from_state ();
        show_toast (
            0,
            g_app.cfg.onedrive.use_local_sync ? "OneDrive 已切换为客户端同步文件夹托管"
                                              : "OneDrive 已切换为内置 OAuth API 模式"
        );
        break;
    case ACT_DISCONNECT_OD:
        g_app.modal.provider = SV_CLOUD_ONEDRIVE;
        sv_strlcpy ( g_app.modal.provider_name, "OneDrive", sizeof ( g_app.modal.provider_name ) );
        open_modal_dialog ( MODAL_CONFIRM_DISCONNECT );
        break;
    case ACT_AUTH_OD:
        sv_config_save ( &g_app.cfg, nullptr );
        start_simple_task ( WTASK_AUTH_OD, "已打开浏览器，请完成 OneDrive 登录授权..." );
        break;
    case ACT_TEST_OD:
        start_simple_task ( WTASK_TEST_OD, "正在验证 OneDrive 连接..." );
        break;
    case ACT_DOWNLOAD_GD:
    case ACT_DOWNLOAD_OD:
    case ACT_DOWNLOAD_WD:
    case ACT_DOWNLOAD_RC:
    {
        WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
        if ( !job )
            break;
        job->task          = WTASK_SYNC_ALL;
        job->cfg           = g_app.cfg;
        job->sync_mode     = SV_SYNC_DOWNLOAD_ONLY;
        job->sync_provider = ( hb->act == ACT_DOWNLOAD_GD )
                               ? SV_CLOUD_GDRIVE
                               : ( ( hb->act == ACT_DOWNLOAD_OD )
                                         ? SV_CLOUD_ONEDRIVE
                                         : ( ( hb->act == ACT_DOWNLOAD_RC ) ? SV_CLOUD_RCLONE : SV_CLOUD_WEBDAV ) );
        spawn_worker_job (
            job,
            sv_i18n_get_lang () == SV_LANG_EN ? "Downloading missing backups..." : "正在下载缺失的备份..."
        );
        break;
    }
    case ACT_SYNC_OD:
    {
        set_cloud_provider_enabled ( SV_CLOUD_ONEDRIVE, true );
        sv_config_save ( &g_app.cfg, nullptr );
        WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
        if ( !job )
            break;
        job->task          = WTASK_SYNC_ALL;
        job->cfg           = g_app.cfg;
        job->sync_mode     = g_app.cfg.sync_mode;
        job->sync_provider = SV_CLOUD_ONEDRIVE;
        spawn_worker_job ( job, "正在同步到 OneDrive..." );
        break;
    }
    case ACT_TOGGLE_OD_ADV:
        g_app.od_show_advanced = !g_app.od_show_advanced;
        anim_sync_cloud_targets ();
        break;
    case ACT_TOGGLE_GD:
        set_cloud_provider_enabled ( SV_CLOUD_GDRIVE, !g_app.cfg.gdrive.enabled );
        sv_config_save ( &g_app.cfg, nullptr );
        notify_agent_reload_async ();
        anim_sync_cloud_targets ();
        break;
    case ACT_QUICK_GD:
        g_app.cfg.gdrive.force_api_mode = true;
        g_app.cfg.gdrive.use_local_sync = false;
        sv_config_save ( &g_app.cfg, nullptr );
        start_simple_task ( WTASK_QUICK_GD, "正在打开浏览器，请登入 Google 账号授权云端同步..." );
        break;
    case ACT_PICK_GD_DIR:
    {
        char dir[ SV_MAX_PATH ] = "";
        if ( pick_folder_dialog ( g_app.hwnd, L"选择本机 Google Drive 同步目录", dir, sizeof ( dir ) ) )
        {
            if ( sync_dir_conflicts_with_backup_dir ( &g_app.cfg.gdrive, dir, g_app.cfg.backup_dir ) )
            {
                show_toast (
                    2,
                    sv_i18n_get_lang () == SV_LANG_EN
                        ? "The sync folder is your backup library. Use web authorization or a separate sync folder."
                        : "同步目录与本地备份库相同，请使用网页授权或选择独立的同步目录。"
                );
                break;
            }
            char     msg[ 256 ] = "";
            SvStatus st         = sv_gdrive_bind_local_dir ( &g_app.cfg.gdrive, dir, msg, sizeof ( msg ) );
            if ( st == SV_OK )
            {
                g_app.cfg.gdrive.force_api_mode = false;
                set_cloud_provider_enabled ( SV_CLOUD_GDRIVE, true );
            }
            sv_config_save ( &g_app.cfg, nullptr );
            notify_agent_reload_async ();
            sync_edits_from_state ();
            show_toast ( st == SV_OK ? 1 : 2, msg );
        }
        break;
    }
    case ACT_OPEN_GD_DIR:
    {
        char target[ SV_MAX_PATH ] = "";
        sv_local_cloud_root ( &g_app.cfg.gdrive, target, sizeof ( target ) );
        sv_ensure_dir ( target );
        wchar_t* wp = sv_utf8_to_wide ( target );
        if ( !wp || (INT_PTR) ShellExecuteW ( g_app.hwnd, L"open", wp, nullptr, nullptr, SW_SHOWNORMAL ) <= 32 )
            show_toast ( 2, "无法打开 Google Drive 同步文件夹" );
        free ( wp );
        break;
    }
    case ACT_TOGGLE_GD_FORCE_API:
        g_app.cfg.gdrive.force_api_mode = !g_app.cfg.gdrive.force_api_mode;
        if ( g_app.cfg.gdrive.force_api_mode )
            g_app.cfg.gdrive.use_local_sync = false;
        sv_cloud_auto_resolve_modes ( &g_app.cfg );
        sv_config_save ( &g_app.cfg, nullptr );
        notify_agent_reload_async ();
        sync_edits_from_state ();
        show_toast (
            0,
            g_app.cfg.gdrive.use_local_sync ? "Google Drive 已切换为客户端同步文件夹托管"
                                            : "Google Drive 已切换为内置 OAuth API 模式"
        );
        break;
    case ACT_DISCONNECT_GD:
        g_app.modal.provider = SV_CLOUD_GDRIVE;
        sv_strlcpy ( g_app.modal.provider_name, "Google Drive", sizeof ( g_app.modal.provider_name ) );
        open_modal_dialog ( MODAL_CONFIRM_DISCONNECT );
        break;
    case ACT_IMPORT_GD_JSON:
    {
        char jpath[ SV_MAX_PATH ];
        if ( pick_file_dialog (
                 g_app.hwnd,
                 false,
                 L"Google OAuth JSON (*.json)\0*.json\0",
                 L"json",
                 "",
                 jpath,
                 sizeof ( jpath )
             ) )
        {
            WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
            if ( !job )
                break;
            job->task = WTASK_AUTH_GD;
            job->cfg  = g_app.cfg;
            sv_strlcpy ( job->str_arg, jpath, sizeof ( job->str_arg ) );
            spawn_worker_job ( job, "正在验证桌面应用凭证，请在浏览器中完成 Google Drive 登录..." );
        }
        break;
    }
    case ACT_AUTH_GD:
        sv_config_save ( &g_app.cfg, nullptr );
        start_simple_task ( WTASK_AUTH_GD, "已打开浏览器，请完成 Google Drive 登录授权..." );
        break;
    case ACT_TEST_GD:
        start_simple_task ( WTASK_TEST_GD, "正在验证 Google Drive 连接..." );
        break;
    case ACT_SYNC_GD:
    {
        set_cloud_provider_enabled ( SV_CLOUD_GDRIVE, true );
        sv_config_save ( &g_app.cfg, nullptr );
        WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
        if ( !job )
            break;
        job->task          = WTASK_SYNC_ALL;
        job->cfg           = g_app.cfg;
        job->sync_mode     = g_app.cfg.sync_mode;
        job->sync_provider = SV_CLOUD_GDRIVE;
        spawn_worker_job ( job, "正在同步到 Google Drive..." );
        break;
    }
    case ACT_TOGGLE_GD_ADV:
        g_app.gd_show_advanced = !g_app.gd_show_advanced;
        anim_sync_cloud_targets ();
        break;
    case ACT_AGENT_START_STOP:
        if ( g_app.agent_status.connected )
        {
            start_simple_task ( WTASK_AGENT_STOP, "正在停止后台自动运行..." );
        }
        else
        {
            start_simple_task ( WTASK_AGENT_START, "正在启动后台自动运行..." );
        }
        break;
    case ACT_AGENT_PAUSE_RESUME:
    {
        WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
        if ( job )
        {
            job->task      = WTASK_AGENT_PAUSE_RESUME;
            job->bool_arg1 = g_app.agent_status.paused;
            spawn_worker_job ( job, nullptr );
        }
        break;
    }
    case ACT_OPEN_GLOBAL_BACKUP_DIR:
    {
        wchar_t* path = sv_utf8_to_wide ( g_app.cfg.backup_dir );
        if ( !path || !sv_dir_exists ( g_app.cfg.backup_dir )
             || (INT_PTR) ShellExecuteW ( g_app.hwnd, L"open", path, nullptr, nullptr, SW_SHOWNORMAL ) <= 32 )
            show_toast ( 2, "无法打开本机备份文件夹" );
        free ( path );
        break;
    }
    case ACT_BROWSE_BACKUP_DIR:
    {
        char path[ SV_MAX_PATH ] = "";
        if ( pick_folder_dialog ( g_app.hwnd, L"选择备份存储目录", path, sizeof ( path ) ) )
            commit_backup_directory ( path );
        break;
    }
    case ACT_TOGGLE_AUTOSTART:
    {
        g_app.cfg.monitor_autostart = !g_app.cfg.monitor_autostart;
        char exe_dir[ SV_MAX_PATH ], ag_exe[ SV_MAX_PATH ];
        sv_get_exe_dir ( exe_dir, sizeof ( exe_dir ) );
        sv_path_join ( ag_exe, sizeof ( ag_exe ), exe_dir, "gs.exe" );
        sv_set_agent_autostart ( g_app.cfg.monitor_autostart, ag_exe );
        sv_config_save ( &g_app.cfg, nullptr );
        break;
    }
    case ACT_STEP_NUM_EDIT:
    {
        EditId eid   = (EditId) hb->idx;
        int    dir   = 1;
        int    min_v = 1;
        int    max_v = 999;
        if ( sscanf ( hb->str_arg, "%d,%d,%d", &dir, &min_v, &max_v ) == 3 )
        {
            int  step          = ( GetKeyState ( VK_SHIFT ) < 0 ) ? 5 : 1;
            char cur_buf[ 32 ] = "";
            get_edit_text_utf8 ( eid, cur_buf, sizeof ( cur_buf ) );
            int cur_v  = atoi ( cur_buf );
            int next_v = cur_v + dir * step;
            if ( next_v < min_v )
                next_v = min_v;
            if ( next_v > max_v )
                next_v = max_v;
            char next_buf[ 32 ];
            snprintf ( next_buf, sizeof ( next_buf ), "%d", next_v );
            set_edit_text_utf8 ( eid, next_buf );
            apply_edit_change ( eid );
            format_numeric_edit_from_cfg ( eid );
            if ( eid == EDIT_MAX_BACKUPS )
            {
                sv_prune_all_backups ( &g_app.cfg );
                reload_backups_and_sync_state ();
            }
        }
        break;
    }
    case ACT_OPEN_CONFIG_DIR:
    {
        char appdata[ SV_MAX_PATH ] = "";
        sv_get_appdata_dir ( appdata, sizeof ( appdata ) );
        sv_ensure_dir ( appdata );
        wchar_t* wp = sv_utf8_to_wide ( appdata );
        if ( wp )
        {
            ShellExecuteW ( g_app.hwnd, L"open", wp, nullptr, nullptr, SW_SHOWNORMAL );
            free ( wp );
        }
        break;
    }
    case ACT_TOGGLE_AUTOSYNC:
        g_app.cfg.auto_sync_after_backup = !g_app.cfg.auto_sync_after_backup;
        sv_config_save ( &g_app.cfg, nullptr );
        notify_agent_reload_async ();
        break;
    case ACT_TOGGLE_NOTIFY:
        g_app.cfg.monitor_notify = !g_app.cfg.monitor_notify;
        sv_config_save ( &g_app.cfg, nullptr );
        notify_agent_reload_async ();
        break;
    case ACT_TOGGLE_ALL_ACCOUNTS:
        g_app.cfg.backup_all_accounts = !g_app.cfg.backup_all_accounts;
        sv_config_save ( &g_app.cfg, nullptr );
        notify_agent_reload_async ();
        start_async_scan ( false, true, nullptr );
        break;
    case ACT_LOG_REFRESH:
        reload_log_cache ();
        show_toast ( 0, "已刷新运行日志" );
        break;
    case ACT_LOG_COPY_ALL:
        if ( !g_app.log_cache )
            reload_log_cache ();
        if ( g_app.log_cache && g_app.log_cache[ 0 ] )
        {
            wchar_t* ws = sv_utf8_to_wide ( g_app.log_cache );
            if ( ws )
            {
                size_t  bytes = ( wcslen ( ws ) + 1 ) * sizeof ( wchar_t );
                HGLOBAL hg    = GlobalAlloc ( GMEM_MOVEABLE, bytes );
                if ( hg )
                {
                    void* dst = GlobalLock ( hg );
                    if ( dst )
                    {
                        memcpy ( dst, ws, bytes );
                        GlobalUnlock ( hg );
                    }
                    if ( OpenClipboard ( g_app.hwnd ) )
                    {
                        EmptyClipboard ();
                        SetClipboardData ( CF_UNICODETEXT, hg );
                        CloseClipboard ();
                        show_toast ( 1, "已复制全部日志到剪贴板" );
                    }
                    else
                    {
                        GlobalFree ( hg );
                    }
                }
                free ( ws );
            }
        }
        else
        {
            show_toast ( 0, "当前暂无日志可复制" );
        }
        break;
    case ACT_LOG_OPEN_FILE:
    {
        char lp[ SV_MAX_PATH ] = "";
        sv_log_get_path ( lp, sizeof ( lp ) );
        if ( !sv_file_exists ( lp ) )
            SV_LOG_INFO ( "系统", "日志文件初始化" );
        wchar_t* wlp = sv_utf8_to_wide ( lp );
        if ( wlp )
        {
            ShellExecuteW ( nullptr, L"open", wlp, nullptr, nullptr, SW_SHOWNORMAL );
            free ( wlp );
        }
        break;
    }
    case ACT_LOG_CLEAR:
        open_modal_dialog ( MODAL_CONFIRM_CLEAR_LOGS );
        break;
    default:
        break;
    }
    InvalidateRect ( g_app.hwnd, nullptr, FALSE );
}

bool ui_app_create ( HWND hwnd )
{
    memset ( &g_app, 0, sizeof ( g_app ) );
    InitializeSRWLock ( &g_app.db_lock );
    InitializeSRWLock ( &g_app.prog_lock );
    g_app.hwnd                         = hwnd;
    g_app.focused_edit                 = -1;
    g_app.export_include_cfg           = false;
    g_app.selected_restore_group       = -1;
    g_app.selected_restore_version     = -1;
    g_app.selected_restore_ver_id[ 0 ] = '\0';

    bool show_guide = sv_config_load ( &g_app.cfg, nullptr ) && !g_app.cfg.guide_seen;
    sv_launcher_init ( &g_app.launcher );
    sv_gamedb_init ( &g_app.db );
    sv_gamedb_load ( &g_app.db, g_app.cfg.db_path );
    index_library_ids ();
    sv_custom_games_load ( nullptr, &g_app.custom_games, &g_app.custom_count );
    refresh_local_cloud_detection ();

    UINT  dpi   = GetDpiForWindow ( hwnd );
    float scale = (float) dpi / 96.0f;
    RECT  rc;
    GetClientRect ( hwnd, &rc );
    g_app.win_w = (float) ( rc.right - rc.left ) / scale;
    g_app.win_h = (float) ( rc.bottom - rc.top ) / scale;

    ui_renderer_apply_mica ( hwnd, ui_app_is_dark () );
    if ( !ui_renderer_init ( &g_app.ren, hwnd, scale ) )
        return false;
    apply_language_live ( sv_i18n_from_code ( g_app.cfg.language ), false );
    g_app.has_app_icon = ui_load_app_icon_bitmap ( &g_app.ren, &g_app.app_icon_bmp );

    reset_webdav_edits ();
    sync_edits_from_state ();
    anim_init_from_state ();
    g_app.win_active            = true;
    g_app.anim.win_focus_t      = 1.0f;
    g_app.anim.win_focus_target = 1.0f;
    if ( anim_system_enabled () )
    {
        g_app.anim.open_enter_t      = 0.0f;
        g_app.anim.open_enter_t0     = anim_now_s ();
        g_app.anim.open_enter_active = true;
        anim_kick ();
    }
    else
    {
        g_app.anim.open_enter_t      = 1.0f;
        g_app.anim.open_enter_active = false;
    }

    if ( show_guide )
        open_modal_dialog ( MODAL_GETTING_STARTED );

    // Non-blocking startup: load existing backups right away & scan games asynchronously!
    reload_backups_and_sync_state ();
    start_async_scan ( false, true, nullptr );
    if ( g_app.cfg.auto_backup_enabled || g_app.cfg.monitor_enabled || g_app.cfg.scheduled_sync_enabled )
    {
        sv_agent_launch_if_needed ();
    }
    poll_agent_status_async ();
    SetTimer ( hwnd, TIMER_AGENT_POLL, 450, nullptr );
    SetTimer ( hwnd, TIMER_SCHED_POLL, 5000, nullptr );
    return true;
}

void ui_app_destroy ( void )
{
    sv_cloud_cancel_oauth ();
    HWND hwnd  = g_app.hwnd;
    g_app.hwnd = nullptr;
    KillTimer ( hwnd, TIMER_AGENT_POLL );
    KillTimer ( hwnd, TIMER_TOAST_HIDE );
    KillTimer ( hwnd, TIMER_CARET_BLINK );
    KillTimer ( hwnd, TIMER_PROG_HIDE );
    KillTimer ( hwnd, TIMER_SCHED_POLL );
    KillTimer ( hwnd, TIMER_ANIM );
    g_app.anim.timer_running = false;
    if ( g_app.modal.has_restore_ver )
    {
        free ( g_app.modal.restore_ver.paths );
        g_app.modal.restore_ver.paths = nullptr;
        g_app.modal.has_restore_ver   = false;
    }
    free_poster_cache ();
    ui_bitmap_free ( &g_app.app_icon_bmp );
    ui_bitmap_free ( &g_app.guide_backdrop );
    free ( g_app.log_cache );
    g_app.log_cache = nullptr;
    free ( g_app.display_order );
    g_app.display_order = nullptr;
    free ( g_app.restore_order );
    free ( g_app.library_ids );
    g_app.restore_order       = nullptr;
    g_app.restore_order_count = 0;
    sv_backup_groups_free ( g_app.backups, g_app.backup_group_count );
    sv_detected_games_free ( g_app.detected, g_app.detected_count );
    sv_game_entries_free ( g_app.custom_games, g_app.custom_count );
    sv_strlist_free ( &g_app.rclone_remotes );
    sv_gamedb_free ( &g_app.db );
    sv_launcher_free ( &g_app.launcher );
    ui_renderer_free ( &g_app.ren );
}

void ui_app_on_resize ( UINT px_w, UINT px_h, float dpi_scale )
{
    ui_bitmap_free ( &g_app.guide_backdrop );
    g_app.win_w = (float) px_w / dpi_scale;
    g_app.win_h = (float) px_h / dpi_scale;
    ui_renderer_resize ( &g_app.ren, px_w, px_h, dpi_scale );
    InvalidateRect ( g_app.hwnd, nullptr, FALSE );
}

void ui_app_on_mouse_move ( float x, float y )
{
    g_app.mouse_x = x;
    g_app.mouse_y = y;
    InvalidateRect ( g_app.hwnd, nullptr, FALSE );
}

void ui_app_on_lbutton_down ( float x, float y, bool double_click )
{
    g_app.mouse_x    = x;
    g_app.mouse_y    = y;
    g_app.mouse_down = true;
    SetFocus ( g_app.hwnd );
    HitAction previous = g_app.last_press;
    g_app.last_press = ACT_NONE;
    for ( int i = g_app.hit_count - 1; i >= 0; --i )
    {
        const HitBox* hb = &g_app.hits[ i ];
        if ( x >= hb->x && x <= hb->x + hb->w && y >= hb->y && y <= hb->y + hb->h )
        {
            // The first click may have navigated or moved another version under the pointer.
            if ( double_click && ( previous != hb->act || hb->act == ACT_DEL_VERSION || hb->act == ACT_JUMP_RESTORE_GAME ) )
                return;
            g_app.last_press = hb->act;
            HitBox hit = *hb;
            if ( hit.act != ACT_FOCUS_EDIT && g_app.focused_edit >= 0 )
                set_focused_edit ( -1 );
            execute_hit ( &hit );
            return;
        }
    }
    if ( g_app.focused_edit >= 0 )
    {
        set_focused_edit ( -1 );
        InvalidateRect ( g_app.hwnd, nullptr, FALSE );
    }
}

void ui_app_on_lbutton_up ( float x, float y )
{
    (void) x;
    (void) y;
    if ( g_app.mouse_down )
    {
        g_app.mouse_down = false;
        InvalidateRect ( g_app.hwnd, nullptr, FALSE );
    }
}

static void append_utf8_to_focused ( const char* utf8 )
{
    int idx = g_app.focused_edit;
    if ( idx < 0 || idx >= EDIT_NUM || !utf8 || !utf8[ 0 ] )
        return;
    EditId id    = (EditId) ( EDIT_SEARCH + idx );
    char*  dst   = g_app.edit_bufs[ idx ];
    size_t max_b = edit_field_max_bytes ( id );
    if ( max_b >= sizeof ( g_app.edit_bufs[ idx ] ) )
        max_b = sizeof ( g_app.edit_bufs[ idx ] ) - 1;
    size_t cur = strlen ( dst );

    if ( is_numeric_edit ( id ) )
    {
        for ( const char* p = utf8; *p && cur < max_b; ++p )
        {
            if ( *p >= '0' && *p <= '9' )
                dst[ cur++ ] = *p;
        }
        dst[ cur ] = '\0';
    }
    else
    {
        const char* p = utf8;
        while ( *p )
        {
            unsigned char c    = (unsigned char) *p;
            size_t        clen = 1;
            if ( ( c & 0xE0 ) == 0xC0 )
                clen = 2;
            else if ( ( c & 0xF0 ) == 0xE0 )
                clen = 3;
            else if ( ( c & 0xF8 ) == 0xF0 )
                clen = 4;
            if ( c < 0x20 || c == 0x7F )
            {
                p += 1;
                continue;
            }
            for ( size_t k = 1; k < clen; ++k )
            {
                if ( !p[ k ] )
                {
                    clen = k;
                    break;
                }
            }
            if ( cur + clen > max_b )
                break;
            memcpy ( dst + cur, p, clen );
            cur += clen;
            p += clen;
        }
        dst[ cur ] = '\0';
    }
    apply_edit_change ( id );
}

void ui_app_on_key_down ( WPARAM vk )
{
    if ( g_app.modal.kind != MODAL_NONE )
    {
        if ( g_app.modal.kind == MODAL_CONFIRM_DELETE_VER && vk == VK_SPACE && g_app.anim.modal_target > 0.5f )
        {
            g_app.modal.skip_delete_prompt = !g_app.modal.skip_delete_prompt;
            InvalidateRect ( g_app.hwnd, nullptr, FALSE );
            return;
        }
        if ( g_app.modal.kind == MODAL_GETTING_STARTED && vk != VK_ESCAPE )
        {
            int page = g_app.modal.guide_page;
            if ( vk == VK_LEFT || vk == VK_UP || vk == VK_PRIOR )
                select_guide_page ( page - 1 );
            else if ( vk == VK_RETURN || vk == VK_SPACE )
                select_guide_page ( page + 1 );
            else if ( ( vk == VK_RIGHT || vk == VK_DOWN || vk == VK_NEXT ) && page + 1 < GUIDE_PAGES )
                select_guide_page ( page + 1 );
            else if ( vk == VK_HOME || vk == VK_END )
                select_guide_page ( vk == VK_HOME ? 0 : GUIDE_PAGES - 1 );
            return;
        }
        if ( vk == VK_ESCAPE )
        {
            close_modal_dialog ();
            InvalidateRect ( g_app.hwnd, nullptr, FALSE );
        }
        else if (
            vk == VK_RETURN
            && ( g_app.modal.kind == MODAL_CONFIRM_RESTORE || g_app.modal.kind == MODAL_CONFIRM_DELETE_VER
                 || g_app.modal.kind == MODAL_CONFIRM_WD_PAIR || g_app.modal.kind == MODAL_CONFIRM_DISCONNECT
                 || g_app.modal.kind == MODAL_WD_SERVER_GUIDE || g_app.modal.kind == MODAL_CONFIRM_CLEAR_LOGS )
        )
        {
            execute_modal_confirm ();
            InvalidateRect ( g_app.hwnd, nullptr, FALSE );
        }
        return;
    }
    if ( vk == VK_ESCAPE && ( g_app.open_dd != DD_NONE || g_app.restore_popover_open ) )
    {
        g_app.open_dd              = DD_NONE;
        g_app.restore_popover_open = false;
        InvalidateRect ( g_app.hwnd, nullptr, FALSE );
        return;
    }
    if ( vk == VK_TAB )
    {
        int dir   = GetKeyState ( VK_SHIFT ) < 0 ? -1 : 1;
        int start = g_app.focused_edit;
        int cur   = ( start < 0 ) ? ( dir > 0 ? -1 : 0 ) : start;
        for ( int n = 0; n < EDIT_NUM; ++n )
        {
            cur = ( cur + dir + EDIT_NUM ) % EDIT_NUM;
            if ( g_app.edit_vis[ cur ] )
            {
                set_focused_edit ( cur );
                InvalidateRect ( g_app.hwnd, nullptr, FALSE );
                return;
            }
        }
        return;
    }

    int idx = g_app.focused_edit;
    if ( idx < 0 || idx >= EDIT_NUM )
        return;
    EditId id   = (EditId) ( EDIT_SEARCH + idx );
    bool   ctrl = GetKeyState ( VK_CONTROL ) < 0;

    if ( vk == VK_RETURN )
    {
        set_focused_edit ( -1 );
        InvalidateRect ( g_app.hwnd, nullptr, FALSE );
        return;
    }
    if ( vk == VK_ESCAPE )
    {
        if ( id == EDIT_BACKUP_DIR )
            set_edit_text_utf8 ( EDIT_BACKUP_DIR, g_app.cfg.backup_dir );
        else if ( is_numeric_edit ( id ) )
            format_numeric_edit_from_cfg ( id );
        g_app.focused_edit  = -1;
        g_app.caret_visible = false;
        KillTimer ( g_app.hwnd, TIMER_CARET_BLINK );
        InvalidateRect ( g_app.hwnd, nullptr, FALSE );
        return;
    }
    if ( vk == VK_DELETE || ( ctrl && ( vk == VK_BACK || vk == 'U' ) ) )
    {
        g_app.edit_bufs[ idx ][ 0 ] = '\0';
        g_app.caret_visible         = true;
        apply_edit_change ( id );
        InvalidateRect ( g_app.hwnd, nullptr, FALSE );
        return;
    }
    if ( vk == VK_BACK )
    {
        char*  buf = g_app.edit_bufs[ idx ];
        size_t len = strlen ( buf );
        if ( len > 0 )
        {
            while ( len > 0 && ( (unsigned char) buf[ len - 1 ] & 0xC0 ) == 0x80 )
                --len;
            if ( len > 0 )
                --len;
            buf[ len ] = '\0';
            apply_edit_change ( id );
        }
        g_app.caret_visible = true;
        InvalidateRect ( g_app.hwnd, nullptr, FALSE );
        return;
    }
    if ( ctrl && vk == 'V' )
    {
        if ( OpenClipboard ( g_app.hwnd ) )
        {
            HANDLE h = GetClipboardData ( CF_UNICODETEXT );
            if ( h )
            {
                const wchar_t* ws = (const wchar_t*) GlobalLock ( h );
                if ( ws )
                {
                    char* u8 = sv_wide_to_utf8 ( ws );
                    GlobalUnlock ( h );
                    if ( u8 )
                    {
                        if ( id >= EDIT_WD_URL && id <= EDIT_WD_PASS && strstr ( u8, "#gamesaver-pair" ) )
                        {
                            offer_webdav_pair ( u8 );
                            SecureZeroMemory ( u8, strlen ( u8 ) );
                        }
                        else
                            append_utf8_to_focused ( u8 );
                        free ( u8 );
                    }
                }
            }
            CloseClipboard ();
        }
        g_app.caret_visible = true;
        InvalidateRect ( g_app.hwnd, nullptr, FALSE );
        return;
    }
    if ( ctrl && vk == 'C' )
    {
        if ( id == EDIT_WD_PASS || id == EDIT_GD_SECRET )
            return;
        wchar_t* ws = sv_utf8_to_wide ( g_app.edit_bufs[ idx ] );
        if ( ws )
        {
            size_t  bytes = ( wcslen ( ws ) + 1 ) * sizeof ( wchar_t );
            HGLOBAL hg    = GlobalAlloc ( GMEM_MOVEABLE, bytes );
            if ( hg )
            {
                void* dst = GlobalLock ( hg );
                if ( dst )
                {
                    memcpy ( dst, ws, bytes );
                    GlobalUnlock ( hg );
                }
                if ( OpenClipboard ( g_app.hwnd ) )
                {
                    EmptyClipboard ();
                    SetClipboardData ( CF_UNICODETEXT, hg );
                    CloseClipboard ();
                }
                else
                {
                    GlobalFree ( hg );
                }
            }
            free ( ws );
        }
        return;
    }
}

void ui_app_on_char ( wchar_t ch )
{
    static wchar_t high_surrogate = 0;
    if ( g_app.focused_edit < 0 || g_app.focused_edit >= EDIT_NUM )
    {
        high_surrogate = 0;
        return;
    }
    if ( GetKeyState ( VK_CONTROL ) < 0 || ch < 0x20 || ch == 0x7F )
        return;

    wchar_t wseq[ 3 ] = { 0 };
    if ( ch >= 0xD800 && ch <= 0xDBFF )
    {
        high_surrogate = ch;
        return;
    }
    else if ( ch >= 0xDC00 && ch <= 0xDFFF && high_surrogate != 0 )
    {
        wseq[ 0 ]      = high_surrogate;
        wseq[ 1 ]      = ch;
        high_surrogate = 0;
    }
    else
    {
        high_surrogate = 0;
        wseq[ 0 ]      = ch;
    }

    char u8[ 16 ] = "";
    WideCharToMultiByte ( CP_UTF8, 0, wseq, -1, u8, sizeof ( u8 ), nullptr, nullptr );
    append_utf8_to_focused ( u8 );
    g_app.caret_visible = true;
    InvalidateRect ( g_app.hwnd, nullptr, FALSE );
}

void ui_app_on_ime_start ( HWND hwnd )
{
    int idx = g_app.focused_edit;
    if ( idx < 0 || idx >= EDIT_NUM || !g_app.edit_vis[ idx ] )
        return;
    HIMC himc = ImmGetContext ( hwnd );
    if ( !himc )
        return;
    float           s  = g_app.ren.dpi_scale;
    D2D1_RECT_F     r  = g_app.edit_d2d_rect[ idx ];
    COMPOSITIONFORM cf = {
        .dwStyle      = CFS_POINT,
        .ptCurrentPos = { (LONG) ( ( r.left + 8.0f ) * s ), (LONG) ( ( r.bottom + 2.0f ) * s ) },
    };
    ImmSetCompositionWindow ( himc, &cf );
    ImmReleaseContext ( hwnd, himc );
}

void ui_app_on_wheel ( float delta )
{
    if ( g_app.modal.kind != MODAL_NONE )
        return;
    if ( g_app.open_dd != DD_NONE )
        g_app.open_dd = DD_NONE;
    if ( g_app.restore_popover_open )
        g_app.restore_popover_open = false;
    if ( g_app.tab == TAB_RESTORE && g_app.mouse_x >= g_app.restore_left_x
         && g_app.mouse_x <= g_app.restore_left_x + g_app.restore_left_w )
    {
        g_app.scroll_restore_left -= delta * 0.45f;
        float max_l = g_app.restore_left_content_h - g_app.restore_left_list_h;
        if ( max_l < 0.0f )
            max_l = 0.0f;
        if ( g_app.scroll_restore_left < 0.0f )
            g_app.scroll_restore_left = 0.0f;
        if ( g_app.scroll_restore_left > max_l )
            g_app.scroll_restore_left = max_l;
        if ( g_app.anim.restore_sel_init )
        {
            g_app.anim.restore_sel_y   = g_app.anim.restore_sel_target;
            g_app.anim.restore_sel_vel = 0.0f;
        }
        InvalidateRect ( g_app.hwnd, nullptr, FALSE );
        return;
    }
    float* sy = &g_app.scroll_y[ g_app.tab ];
    *sy -= delta * 0.45f;
    float viewport   = g_app.tab_viewport_h[ g_app.tab ] > 0.0f
                         ? g_app.tab_viewport_h[ g_app.tab ]
                         : ( g_app.win_h - 140.0f - ( g_app.prog_visible ? 102.0f : 0.0f ) );
    float max_scroll = g_app.content_h[ g_app.tab ] - viewport;
    if ( max_scroll < 0.0f )
        max_scroll = 0.0f;
    if ( *sy < 0.0f )
        *sy = 0.0f;
    if ( *sy > max_scroll )
        *sy = max_scroll;
    InvalidateRect ( g_app.hwnd, nullptr, FALSE );
}

void ui_app_on_timer ( UINT_PTR id )
{
    if ( id == TIMER_ANIM )
    {
        anim_tick ();
    }
    else if ( id == TIMER_POSTERS )
    {
        load_pending_posters ();
    }
    else if ( id == TIMER_AGENT_POLL )
    {
        poll_agent_status_async ();
    }
    else if ( id == TIMER_TOAST_HIDE )
    {
        KillTimer ( g_app.hwnd, TIMER_TOAST_HIDE );
        g_app.anim.toast_target = 0.0f;
        if ( !anim_system_enabled () )
        {
            g_app.toast_visible = false;
            g_app.anim.toast_t  = 0.0f;
        }
        else
        {
            anim_kick ();
        }
        InvalidateRect ( g_app.hwnd, nullptr, FALSE );
    }
    else if ( id == TIMER_PROG_HIDE )
    {
        KillTimer ( g_app.hwnd, TIMER_PROG_HIDE );
        if ( InterlockedCompareExchange ( &g_app.prog_task_active, 0, 0 ) == 0 )
        {
            g_app.prog_visible = false;
            InvalidateRect ( g_app.hwnd, nullptr, FALSE );
        }
    }
    else if ( id == TIMER_SCHED_POLL )
    {
        if ( g_app.cfg.auto_backup_enabled && g_app.cfg.auto_backup_mode == SV_AUTO_BACKUP_SCHEDULED
             && g_app.cfg.scheduled_sync_enabled && !g_app.agent_status.connected
             && sv_schedule_is_due ( &g_app.cfg, sv_now_unix_sec () )
             && InterlockedCompareExchange ( &g_app.sched_worker_busy, 1, 0 ) == 0 )
        {
            WorkerJob* job = (WorkerJob*) calloc ( 1, sizeof ( WorkerJob ) );
            if ( job )
            {
                job->task = WTASK_SCHEDULED_RUN;
                job->cfg  = g_app.cfg;
                job->sync_mode =
                    ( g_app.cfg.scheduled_action == SV_SCHED_CLOUD_SYNC_BIDIR )
                        ? SV_SYNC_BIDIRECTIONAL
                        : ( ( g_app.cfg.scheduled_action == SV_SCHED_CLOUD_DOWNLOAD_ONLY ) ? SV_SYNC_DOWNLOAD_ONLY
                                                                                           : SV_SYNC_INCREMENTAL );
                clone_launcher_info ( &g_app.launcher, &job->launcher_copy );
                job->has_launcher_copy = true;
                job->custom_copy       = clone_game_entries ( g_app.custom_games, g_app.custom_count );
                job->custom_copy_cnt   = g_app.custom_count;
                spawn_worker_job ( job, "正在执行定时同步 / 上传备份..." );
            }
            else
            {
                InterlockedExchange ( &g_app.sched_worker_busy, 0 );
            }
        }
    }
    else if ( id == TIMER_CARET_BLINK )
    {
        if ( g_app.focused_edit >= 0 )
        {
            g_app.caret_visible = !g_app.caret_visible;
            InvalidateRect ( g_app.hwnd, nullptr, FALSE );
        }
        else
        {
            KillTimer ( g_app.hwnd, TIMER_CARET_BLINK );
        }
    }
}

void ui_app_on_activate ( bool active )
{
    if ( active && !g_app.win_active && g_app.hwnd && !g_app.history_loading && g_app.modal.kind == MODAL_NONE
         && ( g_app.tab == TAB_BACKUP || g_app.tab == TAB_RESTORE ) && IsWindowVisible ( g_app.hwnd ) )
        reload_backups_and_sync_state ();
    g_app.win_active = active;
    float target     = active ? 1.0f : 0.0f;
    if ( fabsf ( target - g_app.anim.win_focus_target ) > 0.001f )
    {
        g_app.anim.win_focus_target = target;
        if ( !anim_system_enabled () )
        {
            g_app.anim.win_focus_t = target;
            if ( g_app.hwnd )
                InvalidateRect ( g_app.hwnd, nullptr, FALSE );
        }
        else
        {
            anim_kick ();
        }
    }
}

void ui_app_on_minimized ( void )
{
    ui_bitmap_free ( &g_app.guide_backdrop );
    if ( g_app.modal.kind == MODAL_GETTING_STARTED )
    {
        g_app.modal.guide_t = 1.0f;
        g_app.anim.modal_t = g_app.anim.modal_target;
        if ( g_app.anim.modal_target < 0.5f )
            g_app.modal.kind = MODAL_NONE;
    }
    if ( g_app.anim.timer_running && g_app.hwnd )
    {
        KillTimer ( g_app.hwnd, TIMER_ANIM );
        g_app.anim.timer_running = false;
    }
}

void ui_app_on_nc_hover ( int ht )
{
    if ( g_app.nc_hover_ht != ht )
    {
        g_app.nc_hover_ht = ht;
        if ( g_app.hwnd )
            InvalidateRect ( g_app.hwnd, nullptr, FALSE );
    }
}

LRESULT ui_app_nchittest ( HWND hwnd, LPARAM lParam )
{
    POINT pt = { (short) LOWORD ( lParam ), (short) HIWORD ( lParam ) };
    ScreenToClient ( hwnd, &pt );
    float dx = (float) pt.x / g_app.ren.dpi_scale;
    float dy = (float) pt.y / g_app.ren.dpi_scale;
    if ( !IsZoomed ( hwnd ) && dy < 5.0f )
        return HTCLIENT; // let main.c / DefWindowProc handle top border resize
    if ( dy >= 0.0f && dy < 40.0f )
    {
        float cap_w = 46.0f;
        if ( dx >= g_app.win_w - cap_w )
            return HTCLOSE;
        if ( dx >= g_app.win_w - cap_w * 2.0f )
            return HTMAXBUTTON;
        if ( dx >= g_app.win_w - cap_w * 3.0f )
            return HTMINBUTTON;
        // Leave room for quick language selector pill right next to caption buttons
        if ( dx >= g_app.win_w - cap_w * 3.0f - 122.0f )
            return HTCLIENT;
        return HTCAPTION;
    }
    return HTCLIENT;
}
