#include "cJSON.h"
#include "sv_agent_ipc.h"
#include "sv_backup.h"
#include "sv_cloud.h"
#include "sv_config.h"
#include "sv_gamedb.h"
#include "sv_launcher.h"
#include "sv_log.h"
#include "sv_types.h"

// clang-format off
#include <tlhelp32.h>
#include <psapi.h>
#include <sddl.h>
#include <shellapi.h>
// clang-format on

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WM_SV_TRAY        ( WM_APP + 1 )
#define WM_SV_SYNC_TRAY   ( WM_APP + 2 )
#define ID_TRAY_OPEN      1001
#define ID_TRAY_PAUSE     1002
#define ID_TRAY_RELOAD    1003
#define ID_TRAY_EXIT      1004
#define ID_TRAY_HIDE_UI   1005
#define ID_TRAY_HIDE_ICON 1006

typedef struct ActiveSession
{
    DWORD     pid;
    char      exe_name[ SV_MAX_NAME ];
    char      game_id[ SV_MAX_ID ];
    char      game_title[ SV_MAX_NAME ];
    HANDLE    h_proc; // May be NULL if anti-cheat blocks OpenProcess; snapshot fallback handles exit
    bool      active;
    ULONGLONG started_tick;
    ULONGLONG backup_due;
    DWORD     exit_code;
    bool      has_exit_code;
} ActiveSession;

typedef struct AgentState
{
    CRITICAL_SECTION lock;
    HANDLE           wake_event;
    volatile LONG    ready_flag;
    volatile LONG    stop_flag;
    volatile LONG    paused;
    volatile LONG    reload_flag;
    volatile LONG    sched_busy;
    volatile LONG    backups_running;
    volatile LONG    sched_force_flag;
    HWND             hwnd;
    NOTIFYICONDATAW  nid;
    bool             tray_added;

    SvConfig        cfg;
    SvLauncherInfo  launcher;
    SvGameDb        db;
    SvGameEntry*    custom_games;
    size_t          custom_count;
    SvDetectedGame* watched;
    size_t          watched_count;
    bool            has_loaded_once;
    char            last_db_path[ SV_MAX_PATH ];
    uint64_t        last_custom_mtime;
    uint64_t        last_mon_prefs_mtime;

    ActiveSession sessions[ 32 ];
    char          log_ring[ 4096 ];
} AgentState;

static AgentState g_agent;
static UINT       g_msg_activate        = 0;
static UINT       g_msg_hide_main       = 0;
static UINT       g_msg_quit_main       = 0;
static UINT       g_msg_reload_cfg      = 0;
static UINT       g_msg_taskbar_created = 0;

static void sync_agent_tray_icon ( void )
{
    if ( !g_agent.hwnd )
        return;
    EnterCriticalSection ( &g_agent.lock );
    bool hide = g_agent.cfg.hide_tray_icon;
    LeaveCriticalSection ( &g_agent.lock );
    if ( hide && g_agent.tray_added )
    {
        Shell_NotifyIconW ( NIM_DELETE, &g_agent.nid );
        g_agent.tray_added = false;
    }
    else if ( !hide && !g_agent.tray_added )
    {
        if ( Shell_NotifyIconW ( NIM_ADD, &g_agent.nid ) )
        {
            g_agent.tray_added = true;
        }
    }
}

static void agent_log ( const char* fmt, ... )
{
    char    msg[ 512 ];
    va_list ap;
    va_start ( ap, fmt );
    vsnprintf ( msg, sizeof ( msg ), fmt, ap );
    va_end ( ap );

    SYSTEMTIME st;
    GetLocalTime ( &st );
    char line[ 600 ];
    snprintf ( line, sizeof ( line ), "[%02d:%02d:%02d] %s\n", st.wHour, st.wMinute, st.wSecond, msg );

    EnterCriticalSection ( &g_agent.lock );
    size_t cur_len = strlen ( g_agent.log_ring );
    size_t add_len = strlen ( line );
    if ( cur_len + add_len >= sizeof ( g_agent.log_ring ) )
    {
        // Trim oldest half
        const char* nl = strchr ( g_agent.log_ring + sizeof ( g_agent.log_ring ) / 2, '\n' );
        if ( nl && nl[ 1 ] )
        {
            size_t rem = strlen ( nl + 1 );
            memmove ( g_agent.log_ring, nl + 1, rem + 1 );
        }
        else
        {
            g_agent.log_ring[ 0 ] = '\0';
        }
    }
    strncat ( g_agent.log_ring, line, sizeof ( g_agent.log_ring ) - strlen ( g_agent.log_ring ) - 1 );
    LeaveCriticalSection ( &g_agent.lock );

    char appdata[ SV_MAX_PATH ], log_path[ SV_MAX_PATH ];
    sv_get_appdata_dir ( appdata, sizeof ( appdata ) );
    sv_path_join ( log_path, sizeof ( log_path ), appdata, "agent.log" );
    FILE* fp = fopen ( log_path, "ab" );
    if ( fp )
    {
        fwrite ( line, 1, strlen ( line ), fp );
        fclose ( fp );
    }

    SvLogLevel lvl = ( strstr ( msg, "失败" ) || strstr ( msg, "异常" ) ) ? SV_LOG_LVL_ERR : SV_LOG_LVL_INFO;
    sv_log_write ( lvl, "后台守护", "%s", msg );
}

static void show_tray_balloon ( const char* title, const char* body )
{
    EnterCriticalSection ( &g_agent.lock );
    bool skip = !g_agent.cfg.monitor_notify || g_agent.cfg.hide_tray_icon;
    LeaveCriticalSection ( &g_agent.lock );
    if ( skip || !g_agent.tray_added || !g_agent.hwnd )
        return;
    NOTIFYICONDATAW nid = g_agent.nid;
    nid.uFlags          = NIF_INFO;
    nid.dwInfoFlags     = NIIF_INFO;
    sv_utf8_to_wide_buf ( title, nid.szInfoTitle, 64 );
    sv_utf8_to_wide_buf ( body, nid.szInfo, 256 );
    Shell_NotifyIconW ( NIM_MODIFY, &nid );
}

static void reload_watch_list ( bool force_rescan )
{
    SvConfig new_cfg;
    sv_config_load ( &new_cfg, nullptr );

    char appdata[ SV_MAX_PATH ], cust_p[ SV_MAX_PATH ], mon_p[ SV_MAX_PATH ];
    sv_get_appdata_dir ( appdata, sizeof ( appdata ) );
    sv_path_join ( cust_p, sizeof ( cust_p ), appdata, "custom_games.json" );
    sv_path_join ( mon_p, sizeof ( mon_p ), appdata, "monitor_prefs.json" );
    uint64_t cust_mt = 0, mon_mt = 0;
    if ( sv_file_exists ( cust_p ) )
        sv_walk_stats ( cust_p, false, nullptr, &cust_mt, nullptr );
    if ( sv_file_exists ( mon_p ) )
        sv_walk_stats ( mon_p, false, nullptr, &mon_mt, nullptr );

    bool need_scan = force_rescan || !g_agent.has_loaded_once
                  || sv_strcasecmp ( new_cfg.db_path, g_agent.last_db_path ) != 0
                  || cust_mt != g_agent.last_custom_mtime || mon_mt != g_agent.last_mon_prefs_mtime;

    if ( !need_scan )
    {
        EnterCriticalSection ( &g_agent.lock );
        g_agent.cfg = new_cfg;
        LeaveCriticalSection ( &g_agent.lock );
        if ( g_agent.hwnd )
            PostMessageW ( g_agent.hwnd, WM_SV_SYNC_TRAY, 0, 0 );
        return;
    }

    SvLauncherInfo  new_launcher;
    SvGameDb        new_db;
    SvGameEntry*    new_custom      = nullptr;
    size_t          new_custom_cnt  = 0;
    SvDetectedGame* new_watched     = nullptr;
    size_t          new_watched_cnt = 0;

    sv_launcher_init ( &new_launcher );
    sv_launcher_detect ( &new_launcher );
    sv_gamedb_init ( &new_db );
    sv_gamedb_load ( &new_db, new_cfg.db_path );
    sv_custom_games_load ( nullptr, &new_custom, &new_custom_cnt );
    sv_scan_games (
        &new_db,
        &new_launcher,
        &new_cfg,
        new_custom,
        new_custom_cnt,
        false,
        &new_watched,
        &new_watched_cnt
    );
    sv_game_entries_free ( new_custom, new_custom_cnt );
    sv_gamedb_free ( &new_db );

    EnterCriticalSection ( &g_agent.lock );
    bool            first_load      = !g_agent.has_loaded_once;
    SvDetectedGame* old_watched     = g_agent.watched;
    size_t          old_watched_cnt = g_agent.watched_count;
    SvLauncherInfo  old_launcher    = g_agent.launcher;

    g_agent.cfg             = new_cfg;
    g_agent.launcher        = new_launcher;
    g_agent.watched         = new_watched;
    g_agent.watched_count   = new_watched_cnt;
    g_agent.has_loaded_once = true;
    sv_strlcpy ( g_agent.last_db_path, new_cfg.db_path, sizeof ( g_agent.last_db_path ) );
    g_agent.last_custom_mtime    = cust_mt;
    g_agent.last_mon_prefs_mtime = mon_mt;
    LeaveCriticalSection ( &g_agent.lock );

    sv_launcher_free ( &old_launcher );

    if ( g_agent.hwnd )
        PostMessageW ( g_agent.hwnd, WM_SV_SYNC_TRAY, 0, 0 );
    sv_detected_games_free ( old_watched, old_watched_cnt );
    HeapCompact ( GetProcessHeap (), 0 );
    SetProcessWorkingSetSize ( GetCurrentProcess (), (SIZE_T) -1, (SIZE_T) -1 );
    if ( first_load || force_rescan || new_watched_cnt != old_watched_cnt )
    {
        agent_log ( "后台自动运行列表已刷新: 共 %zu 款存档游戏", new_watched_cnt );
    }
}

static void perform_post_exit_backup_and_sync (
    const char* game_id,
    const char* game_title,
    ULONGLONG   duration_ms,
    bool        has_exit_code,
    DWORD       exit_code
)
{
    // Guard against instant crashes / launcher-stub flash exits (< 10s with non-zero exit code)
    if ( duration_ms < 10000ULL && has_exit_code && exit_code != 0 )
    {
        agent_log (
            "检测到短时异常退出/闪退 [%s] (运行 %.1fs, 退出码 0x%08lX)，跳过备份",
            game_title,
            (double) duration_ms / 1000.0,
            (unsigned long) exit_code
        );
        return;
    }

    // Re-load fresh config + custom games + scan outside lock so STATUS pipe never blocks
    SvConfig cfg_copy;
    sv_config_load ( &cfg_copy, nullptr );
    SvLauncherInfo l_copy;
    sv_launcher_init ( &l_copy );
    sv_launcher_detect ( &l_copy );
    SvGameDb db_copy;
    sv_gamedb_init ( &db_copy );
    SvGameEntry* cust_copy = nullptr;
    size_t       cust_cnt  = 0;
    sv_custom_games_load ( nullptr, &cust_copy, &cust_cnt );

    // Re-resolve just the game that exited. A full library scan here delays both
    // the local backup and upload, especially with large multi-source databases.
    const SvGameEntry* custom_target = nullptr;
    for ( size_t i = 0; i < cust_cnt; ++i )
    {
        if ( sv_strcasecmp ( cust_copy[ i ].id, game_id ) == 0 )
        {
            custom_target = &cust_copy[ i ];
            break;
        }
    }
    SvGameDb target_db = { 0 };
    if ( !custom_target && sv_gamedb_load ( &db_copy, cfg_copy.db_path ) )
    {
        for ( size_t i = 0; i < db_copy.count; ++i )
        {
            if ( sv_strcasecmp ( db_copy.entries[ i ].id, game_id ) == 0 )
            {
                target_db.entries = &db_copy.entries[ i ];
                target_db.count   = 1;
                break;
            }
        }
    }
    SvDetectedGame* fresh     = nullptr;
    size_t          fresh_cnt = 0;
    sv_scan_games ( &target_db, &l_copy, &cfg_copy, custom_target, custom_target ? 1 : 0, false, &fresh, &fresh_cnt );

    const SvDetectedGame* target = nullptr;
    for ( size_t i = 0; i < fresh_cnt; ++i )
    {
        if ( strcmp ( fresh[ i ].entry.id, game_id ) == 0 )
        {
            target = &fresh[ i ];
            break;
        }
    }

    if ( !target )
    {
        agent_log ( "退出备份跳过: 未找到 %s 的当前存档路径", game_title );
        sv_detected_games_free ( fresh, fresh_cnt );
        goto cleanup;
    }

    // Wait up to 10s for save files to finish flushing (FILE_SHARE_READ stability probe)
    for ( int w = 0; w < 20; ++w )
    {
        bool all_stable = true;
        for ( size_t pi = 0; pi < target->path_count; ++pi )
        {
            if ( target->paths[ pi ].type == SV_PATH_REG )
                continue;
            if ( !sv_dir_write_stable ( target->paths[ pi ].resolved ) )
            {
                all_stable = false;
                break;
            }
        }
        if ( all_stable )
            break;
        Sleep ( 500 );
    }

    char     ver_id[ 32 ] = "", err[ 256 ] = "";
    bool     created = false;
    SvStatus st      = sv_backup_game_ex2 (
        &cfg_copy,
        target,
        ver_id,
        sizeof ( ver_id ),
        nullptr,
        nullptr,
        0,
        1,
        &created,
        true,
        err,
        sizeof ( err )
    );
    sv_detected_games_free ( fresh, fresh_cnt );

    if ( st != SV_OK )
    {
        agent_log ( "自动备份失败 [%s]: %s", game_title, err );
        show_tray_balloon ( "Game Saver 自动备份失败", game_title );
        goto cleanup;
    }

    if ( !created )
    {
        agent_log ( "游戏已退出 [%s]，存档无变化，跳过备份与云同步", game_title );
        goto cleanup;
    }

    agent_log ( "已自动备份 [%s] -> 版本 %s", game_title, ver_id );

    int  up = 0, down = 0;
    bool any_cloud =
        cfg_copy.webdav.enabled || cfg_copy.onedrive.enabled || cfg_copy.gdrive.enabled || cfg_copy.rclone.enabled;
    if ( cfg_copy.auto_sync_after_backup && any_cloud )
    {
        SvConfig sync_cfg = cfg_copy;
        SvStatus cst      = sv_cloud_sync_game_with_db (
            &sync_cfg,
            &target_db,
            &l_copy,
            custom_target,
            custom_target ? 1 : 0,
            SV_CLOUD_NONE,
            sync_cfg.sync_mode,
            game_id,
            nullptr,
            nullptr,
            &up,
            &down,
            err,
            sizeof ( err )
        );
        if ( cst == SV_OK )
        {
            agent_log ( "云同步完成 [%s]: 上传 %d, 下载 %d", game_title, up, down );
            char note[ 200 ];
            snprintf ( note, sizeof ( note ), "《%s》已备份，上传 %d 个，下载 %d 个", game_title, up, down );
            show_tray_balloon ( "Game Saver 备份与同步完成", note );
        }
        else
        {
            agent_log ( "云同步失败 [%s]: %s", game_title, err );
            char note[ 384 ];
            snprintf ( note, sizeof ( note ), "《%s》本地已备份 (%s)，云同步失败: %.120s", game_title, ver_id, err );
            show_tray_balloon ( "Game Saver 云同步异常", note );
        }
    }
    else
    {
        char note[ 200 ];
        snprintf ( note, sizeof ( note ), "《%s》退出后已自动备份 (%s)", game_title, ver_id );
        show_tray_balloon ( "Game Saver 自动备份完成", note );
    }
cleanup:
    sv_game_entries_free ( cust_copy, cust_cnt );
    sv_gamedb_free ( &db_copy );
    sv_launcher_free ( &l_copy );
}

typedef struct ExitBackup
{
    char      game_id[ SV_MAX_ID ];
    char      title[ SV_MAX_NAME ];
    ULONGLONG duration_ms;
    DWORD     exit_code;
    bool      has_exit_code;
} ExitBackup;

static DWORD WINAPI exit_backup_thread ( LPVOID param )
{
    ExitBackup* job = param;
    perform_post_exit_backup_and_sync (
        job->game_id,
        job->title,
        job->duration_ms,
        job->has_exit_code,
        job->exit_code
    );
    free ( job );
    InterlockedDecrement ( &g_agent.backups_running );
    return 0;
}

static bool is_agent_skipped_container ( const char* name )
{
    static const char* const containers[] = {
        "SteamLibrary",
        "EpicLibrary",
        "EaLibrary",
        "UplayLibrary",
        "RstarLibrary",
        "XboxLibrary",
        "GamesLibrary",
        "Games",
        "PC Games",
        "common",
        "steamapps",
        "saved",
    };
    for ( size_t i = 0; i < sizeof ( containers ) / sizeof ( containers[ 0 ] ); ++i )
    {
        if ( sv_strcasecmp ( name, containers[ i ] ) == 0 )
            return true;
    }
    return false;
}

static void upsert_cfg_install_override ( SvConfig* cfg, const char* game_id, const char* install_dir )
{
    if ( !cfg || !game_id || !game_id[ 0 ] || !install_dir || !install_dir[ 0 ] )
        return;
    for ( size_t i = 0; i < cfg->install_override_ids.count && i < cfg->install_override_paths.count; ++i )
    {
        if ( sv_strcasecmp ( cfg->install_override_ids.items[ i ], game_id ) == 0 )
        {
            char* copy = _strdup ( install_dir );
            if ( copy )
            {
                free ( cfg->install_override_paths.items[ i ] );
                cfg->install_override_paths.items[ i ] = copy;
            }
            return;
        }
    }
    sv_strlist_push ( &cfg->install_override_ids, game_id );
    sv_strlist_push ( &cfg->install_override_paths, install_dir );
}

static void learn_install_dir_from_running_proc ( HANDLE h_proc, const SvGameEntry* game, const char* game_title )
{
    if ( !h_proc || !game || !game->id[ 0 ] )
        return;
    wchar_t wimg[ SV_MAX_PATH ] = { 0 };
    DWORD   wlen                = SV_MAX_PATH;
    if ( !QueryFullProcessImageNameW ( h_proc, 0, wimg, &wlen ) || wlen == 0 )
        return;

    char exe_full[ SV_MAX_PATH ] = "";
    sv_wide_to_utf8_buf ( wimg, exe_full, sizeof ( exe_full ) );
    sv_path_normalize_win ( exe_full );
    if ( !exe_full[ 0 ] )
        return;

    bool has_game_tpl = false;
    for ( size_t t = 0; t < game->win_templates.count; ++t )
    {
        if ( sv_strcasestr ( game->win_templates.items[ t ], "{{p|game}}" ) != nullptr
             || sv_strcasestr ( game->win_templates.items[ t ], "<base>" ) != nullptr
             || sv_strcasestr ( game->win_templates.items[ t ], "<game>" ) != nullptr )
        {
            has_game_tpl = true;
            break;
        }
    }

    char anc[ 4 ][ SV_MAX_PATH ];
    int  anc_cnt = 0;
    char cur[ SV_MAX_PATH ];
    sv_path_dirname ( cur, sizeof ( cur ), exe_full );
    for ( int step = 0; step < 4 && cur[ 0 ] && strlen ( cur ) > 3; ++step )
    {
        sv_strlcpy ( anc[ anc_cnt++ ], cur, SV_MAX_PATH );
        char parent[ SV_MAX_PATH ];
        sv_path_dirname ( parent, sizeof ( parent ), cur );
        if ( !parent[ 0 ] || strcmp ( parent, cur ) == 0 )
            break;
        sv_strlcpy ( cur, parent, sizeof ( cur ) );
    }

    char learned[ SV_MAX_PATH ] = "";
    // 1. Prefer an ancestor matching an install_roots child (and satisfying {{p|game}} subpath if present)
    for ( int a = anc_cnt - 1; a >= 0 && !learned[ 0 ]; --a )
    {
        const char* bn = sv_path_basename ( anc[ a ] );
        if ( is_agent_skipped_container ( bn ) )
            continue;
        char parent[ SV_MAX_PATH ];
        sv_path_dirname ( parent, sizeof ( parent ), anc[ a ] );
        if ( parent[ 0 ] && sv_strlist_contains_ci ( &g_agent.launcher.install_roots, parent ) )
        {
            if ( !has_game_tpl || sv_validate_game_install_dir ( anc[ a ], &game->win_templates, &game->exe_names ) )
            {
                sv_strlcpy ( learned, anc[ a ], sizeof ( learned ) );
            }
        }
    }
    // 2. Otherwise match any ancestor satisfying a {{p|game}} template subpath
    if ( !learned[ 0 ] && has_game_tpl )
    {
        for ( int a = 0; a < anc_cnt; ++a )
        {
            const char* bn = sv_path_basename ( anc[ a ] );
            if ( is_agent_skipped_container ( bn ) )
                continue;
            if ( sv_validate_game_install_dir ( anc[ a ], &game->win_templates, nullptr ) )
            {
                sv_strlcpy ( learned, anc[ a ], sizeof ( learned ) );
                break;
            }
        }
    }
    if ( !learned[ 0 ] )
        return;

    const char* cur_ovr = nullptr;
    for (
        size_t i = 0; i < g_agent.cfg.install_override_ids.count && i < g_agent.cfg.install_override_paths.count; ++i
    )
    {
        if ( sv_strcasecmp ( g_agent.cfg.install_override_ids.items[ i ], game->id ) == 0 )
        {
            cur_ovr = g_agent.cfg.install_override_paths.items[ i ];
            break;
        }
    }
    if ( cur_ovr && sv_strcasecmp ( cur_ovr, learned ) == 0 )
        return;

    upsert_cfg_install_override ( &g_agent.cfg, game->id, learned );
    SvConfig disk_cfg;
    if ( sv_config_load ( &disk_cfg, nullptr ) )
    {
        upsert_cfg_install_override ( &disk_cfg, game->id, learned );
        sv_config_save ( &disk_cfg, nullptr );
        sv_strlist_free ( &disk_cfg.install_override_ids );
        sv_strlist_free ( &disk_cfg.install_override_paths );
    }
    agent_log ( "已自动学习游戏安装目录: %s -> %s", game_title, learned );
}

// Only the monitor thread changes process handles. STATUS reads session fields under lock.
static void observe_process ( DWORD pid, const char* exe, bool seen[ 32 ] )
{
    if ( !exe || !exe[ 0 ] || sv_is_ignored_helper_exe ( exe ) )
        return;
    int free_slot = -1;
    for ( int i = 0; i < 32; ++i )
    {
        ActiveSession* s = &g_agent.sessions[ i ];
        if ( s->active && s->pid == pid && sv_strcasecmp ( s->exe_name, exe ) == 0 )
        {
            seen[ i ] = true;
            return;
        }
        if ( !s->active && !s->backup_due && free_slot < 0 )
            free_slot = i;
    }
    for ( size_t i = 0; i < g_agent.watched_count; ++i )
    {
        const SvGameEntry* game = &g_agent.watched[ i ].entry;
        if ( !game->auto_monitor || !sv_strlist_contains_ci ( &game->exe_names, exe ) )
            continue;
        bool running = false;
        for ( int j = 0; j < 32; ++j )
        {
            ActiveSession* s = &g_agent.sessions[ j ];
            if ( strcmp ( s->game_id, game->id ) != 0 )
                continue;
            if ( s->active )
                running = true;
            if ( s->backup_due )
            {
                s->backup_due = 0;
                free_slot     = j;
            }
        }
        if ( free_slot < 0 )
            return;
        ActiveSession* s = &g_agent.sessions[ free_slot ];
        ULONGLONG      preserved_start =
            ( s->started_tick && strcmp ( s->game_id, game->id ) == 0 ) ? s->started_tick : GetTickCount64 ();
        s->pid    = pid;
        s->h_proc = OpenProcess ( SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid );
        if ( !s->h_proc )
            s->h_proc = OpenProcess ( SYNCHRONIZE, FALSE, pid );
        sv_strlcpy ( s->exe_name, exe, sizeof ( s->exe_name ) );
        sv_strlcpy ( s->game_id, game->id, sizeof ( s->game_id ) );
        sv_strlcpy ( s->game_title, game->zh_cn[ 0 ] ? game->zh_cn : game->title, sizeof ( s->game_title ) );
        s->active         = true;
        s->started_tick   = preserved_start;
        s->exit_code      = 0;
        s->has_exit_code  = false;
        seen[ free_slot ] = true;
        if ( s->h_proc )
        {
            learn_install_dir_from_running_proc ( s->h_proc, game, s->game_title );
        }
        if ( !running )
            agent_log ( "检测到游戏启动: %s (%s, PID %lu)", s->game_title, exe, (unsigned long) pid );
        return;
    }
}

static void scan_running_processes ( void )
{
    HANDLE snap = CreateToolhelp32Snapshot ( TH32CS_SNAPPROCESS, 0 );
    if ( snap == INVALID_HANDLE_VALUE )
        return;
    PROCESSENTRY32W pe         = { .dwSize = sizeof ( pe ) };
    bool            seen[ 32 ] = { 0 };
    EnterCriticalSection ( &g_agent.lock );
    BOOL more = Process32FirstW ( snap, &pe );
    while ( more )
    {
        char exe[ SV_MAX_NAME ];
        sv_wide_to_utf8_buf ( pe.szExeFile, exe, sizeof ( exe ) );
        observe_process ( pe.th32ProcessID, exe, seen );
        more = Process32NextW ( snap, &pe );
    }
    bool complete = GetLastError () == ERROR_NO_MORE_FILES;
    CloseHandle ( snap );
    ULONGLONG now = GetTickCount64 ();
    for ( int i = 0; complete && i < 32; ++i )
    {
        ActiveSession* s = &g_agent.sessions[ i ];
        if ( s->active && !seen[ i ] )
        {
            s->active      = false;
            DWORD ecode    = 0;
            bool  got_code = false;
            if ( s->h_proc )
            {
                if ( GetExitCodeProcess ( s->h_proc, &ecode ) && ecode != STILL_ACTIVE )
                    got_code = true;
                CloseHandle ( s->h_proc );
            }
            s->h_proc        = nullptr;
            s->exit_code     = ecode;
            s->has_exit_code = got_code;
            bool another     = false;
            for ( int j = 0; j < 32; ++j )
            {
                ActiveSession* other = &g_agent.sessions[ j ];
                if ( other->active && strcmp ( other->game_id, s->game_id ) == 0 )
                    another = true;
            }
            if ( !another )
            {
                DWORD settle  = g_agent.cfg.monitor_settle_ms > 0 ? (DWORD) g_agent.cfg.monitor_settle_ms : 3500;
                s->backup_due = now + settle;
                agent_log ( "检测到游戏退出: %s (PID %lu)", s->game_title, (unsigned long) s->pid );
            }
        }
        else if ( s->backup_due && now >= s->backup_due )
        {
            ExitBackup* job    = malloc ( sizeof ( *job ) );
            HANDLE      thread = nullptr;
            if ( job )
            {
                sv_strlcpy ( job->game_id, s->game_id, sizeof ( job->game_id ) );
                sv_strlcpy ( job->title, s->game_title, sizeof ( job->title ) );
                job->duration_ms   = ( s->started_tick && now >= s->started_tick ) ? ( now - s->started_tick ) : 0;
                job->exit_code     = s->exit_code;
                job->has_exit_code = s->has_exit_code;
                InterlockedIncrement ( &g_agent.backups_running );
                thread = CreateThread ( nullptr, 0, exit_backup_thread, job, 0, nullptr );
                if ( !thread )
                {
                    InterlockedDecrement ( &g_agent.backups_running );
                    free ( job );
                }
            }
            if ( thread )
            {
                CloseHandle ( thread );
                s->backup_due   = 0;
                s->started_tick = 0;
            }
            else
                s->backup_due = now + 1000;
        }
    }
    LeaveCriticalSection ( &g_agent.lock );
}

static DWORD WINAPI scheduled_task_thread ( LPVOID param )
{
    bool     forced = ( param != nullptr );
    SvConfig cfg_copy;
    sv_config_load ( &cfg_copy, nullptr );

    if ( forced || sv_schedule_is_due ( &cfg_copy, sv_now_unix_sec () ) )
    {
        SvLauncherInfo l_copy;
        sv_launcher_init ( &l_copy );
        sv_launcher_detect ( &l_copy );
        SvGameDb db_copy;
        sv_gamedb_init ( &db_copy );
        sv_gamedb_load ( &db_copy, cfg_copy.db_path );
        SvGameEntry* cust_copy = nullptr;
        size_t       cust_cnt  = 0;
        sv_custom_games_load ( nullptr, &cust_copy, &cust_cnt );

        SvScheduleResult sres       = { 0 };
        char             err[ 256 ] = "";
        agent_log (
            "开始执行定时%s任务...",
            cfg_copy.scheduled_action == SV_SCHED_CLOUD_SYNC_BIDIR
                ? "双向同步"
                : ( cfg_copy.scheduled_action == SV_SCHED_CLOUD_DOWNLOAD_ONLY
                          ? "仅下载云端存档"
                          : ( cfg_copy.scheduled_action == SV_SCHED_CLOUD_UPLOAD_ONLY ? "仅上传备份" : "备份与上传" ) )
        );
        SvStatus st = sv_run_scheduled_task (
            &cfg_copy,
            &db_copy,
            &l_copy,
            cust_copy,
            cust_cnt,
            nullptr,
            nullptr,
            &sres,
            err,
            sizeof ( err )
        );

        sv_game_entries_free ( cust_copy, cust_cnt );
        sv_gamedb_free ( &db_copy );
        sv_launcher_free ( &l_copy );

        if ( st != SV_ERR_CONFLICT )
        {
            SvConfig latest_cfg;
            sv_config_load ( &latest_cfg, nullptr );
            latest_cfg.last_scheduled_run_unix = cfg_copy.last_scheduled_run_unix;
            if ( !latest_cfg.onedrive.use_local_sync
                 && cfg_copy.onedrive.expires_at_unix > latest_cfg.onedrive.expires_at_unix
                 && sv_strcasecmp ( cfg_copy.onedrive.account_email, latest_cfg.onedrive.account_email ) == 0 )
            {
                sv_strlcpy (
                    latest_cfg.onedrive.access_token,
                    cfg_copy.onedrive.access_token,
                    sizeof ( latest_cfg.onedrive.access_token )
                );
                sv_strlcpy (
                    latest_cfg.onedrive.refresh_token,
                    cfg_copy.onedrive.refresh_token,
                    sizeof ( latest_cfg.onedrive.refresh_token )
                );
                latest_cfg.onedrive.expires_at_unix = cfg_copy.onedrive.expires_at_unix;
            }
            if ( !latest_cfg.gdrive.use_local_sync
                 && strcmp ( cfg_copy.gdrive.client_id, latest_cfg.gdrive.client_id ) == 0
                 && cfg_copy.gdrive.expires_at_unix > latest_cfg.gdrive.expires_at_unix
                 && sv_strcasecmp ( cfg_copy.gdrive.account_email, latest_cfg.gdrive.account_email ) == 0 )
            {
                sv_strlcpy (
                    latest_cfg.gdrive.access_token,
                    cfg_copy.gdrive.access_token,
                    sizeof ( latest_cfg.gdrive.access_token )
                );
                sv_strlcpy (
                    latest_cfg.gdrive.refresh_token,
                    cfg_copy.gdrive.refresh_token,
                    sizeof ( latest_cfg.gdrive.refresh_token )
                );
                latest_cfg.gdrive.expires_at_unix = cfg_copy.gdrive.expires_at_unix;
            }
            sv_config_save ( &latest_cfg, nullptr );

            EnterCriticalSection ( &g_agent.lock );
            g_agent.cfg.last_scheduled_run_unix = cfg_copy.last_scheduled_run_unix;
            LeaveCriticalSection ( &g_agent.lock );

            if ( st == SV_OK )
            {
                if ( forced || sres.games_created > 0 || sres.uploaded > 0 || sres.downloaded > 0 )
                {
                    char msg[ 240 ];
                    snprintf (
                        msg,
                        sizeof ( msg ),
                        "定时任务完成: 新备份 %d 款, 上传 %d 个, 下载 %d 个",
                        sres.games_created,
                        sres.uploaded,
                        sres.downloaded
                    );
                    agent_log ( "%s", msg );
                    show_tray_balloon ( "Game Saver 定时任务完成", msg );
                }
            }
            else
            {
                agent_log ( "定时任务失败: %s", err[ 0 ] ? err : "网络或配置异常" );
                show_tray_balloon ( "Game Saver 定时任务异常", err[ 0 ] ? err : "请检查云端设置" );
            }
        }
    }
    else
    {
        EnterCriticalSection ( &g_agent.lock );
        g_agent.cfg.auto_backup_enabled     = cfg_copy.auto_backup_enabled;
        g_agent.cfg.auto_backup_mode        = cfg_copy.auto_backup_mode;
        g_agent.cfg.monitor_enabled         = cfg_copy.monitor_enabled;
        g_agent.cfg.scheduled_sync_enabled  = cfg_copy.scheduled_sync_enabled;
        g_agent.cfg.scheduled_interval_min  = cfg_copy.scheduled_interval_min;
        g_agent.cfg.scheduled_action        = cfg_copy.scheduled_action;
        g_agent.cfg.scheduled_type          = cfg_copy.scheduled_type;
        g_agent.cfg.scheduled_hour          = cfg_copy.scheduled_hour;
        g_agent.cfg.scheduled_minute        = cfg_copy.scheduled_minute;
        g_agent.cfg.scheduled_anchor_unix   = cfg_copy.scheduled_anchor_unix;
        g_agent.cfg.last_scheduled_run_unix = cfg_copy.last_scheduled_run_unix;
        LeaveCriticalSection ( &g_agent.lock );
    }
    InterlockedExchange ( &g_agent.sched_busy, 0 );
    return 0;
}

static DWORD WINAPI monitor_thread ( LPVOID param )
{
    (void) param;
    reload_watch_list ( true );
    InterlockedExchange ( &g_agent.ready_flag, 1 );

    while ( !InterlockedCompareExchange ( &g_agent.stop_flag, 0, 0 ) )
    {
        LONG rf = InterlockedExchange ( &g_agent.reload_flag, 0 );
        if ( rf != 0 )
        {
            reload_watch_list ( rf == 2 );
        }

        bool monitoring = !InterlockedCompareExchange ( &g_agent.paused, 0, 0 ) && g_agent.cfg.auto_backup_enabled
                       && ( g_agent.cfg.auto_backup_mode == SV_AUTO_BACKUP_IMMEDIATE ) && g_agent.cfg.monitor_enabled;
        if ( monitoring )
        {
            scan_running_processes ();
        }
        else
        {
            EnterCriticalSection ( &g_agent.lock );
            for ( int i = 0; i < 32; ++i )
            {
                ActiveSession* s = &g_agent.sessions[ i ];
                if ( s->h_proc )
                    CloseHandle ( s->h_proc );
                s->h_proc     = nullptr;
                s->active     = false;
                s->backup_due = 0;
            }
            LeaveCriticalSection ( &g_agent.lock );
        }

        bool force_sched = ( InterlockedExchange ( &g_agent.sched_force_flag, 0 ) != 0 );
        bool due_sched   = !InterlockedCompareExchange ( &g_agent.paused, 0, 0 ) && g_agent.cfg.auto_backup_enabled
                        && ( g_agent.cfg.auto_backup_mode == SV_AUTO_BACKUP_SCHEDULED )
                        && g_agent.cfg.scheduled_sync_enabled && sv_schedule_is_due ( &g_agent.cfg, sv_now_unix_sec () );
        if ( ( force_sched || due_sched ) && InterlockedCompareExchange ( &g_agent.sched_busy, 1, 0 ) == 0 )
        {
            HANDLE h_sched =
                CreateThread ( nullptr, 0, scheduled_task_thread, force_sched ? (LPVOID) 1 : nullptr, 0, nullptr );
            if ( h_sched )
            {
                CloseHandle ( h_sched );
            }
            else
            {
                InterlockedExchange ( &g_agent.sched_busy, 0 );
            }
        }

        DWORD  poll = g_agent.cfg.monitor_poll_ms >= 500 ? (DWORD) g_agent.cfg.monitor_poll_ms : 2000;
        HANDLE waits[ 33 ];
        DWORD  count = 0;
        if ( g_agent.wake_event )
            waits[ count++ ] = g_agent.wake_event;
        ULONGLONG now = GetTickCount64 ();
        for ( int i = 0; i < 32; ++i )
        {
            ActiveSession* s = &g_agent.sessions[ i ];
            if ( s->h_proc )
                waits[ count++ ] = s->h_proc;
            if ( s->backup_due )
            {
                ULONGLONG remaining = s->backup_due > now ? s->backup_due - now : 1;
                if ( remaining < poll )
                    poll = (DWORD) remaining;
            }
        }
        if ( count )
            WaitForMultipleObjects ( count, waits, FALSE, poll );
        else
            Sleep ( poll );
    }
    return 0;
}

static DWORD WINAPI pipe_server_thread ( LPVOID param )
{
    (void) param;
    char pipe_name[ 128 ];
    sv_agent_scoped_name ( SV_AGENT_PIPE_NAME, pipe_name, sizeof ( pipe_name ) );

    // Build owner-only + Medium-IL Mandatory Label SDDL to reject Low-Integrity clients
    PSECURITY_DESCRIPTOR sd  = nullptr;
    SECURITY_ATTRIBUTES  sa  = { .nLength = sizeof ( sa ), .lpSecurityDescriptor = nullptr, .bInheritHandle = FALSE };
    HANDLE               tok = nullptr;
    if ( OpenProcessToken ( GetCurrentProcess (), TOKEN_QUERY, &tok ) )
    {
        DWORD sz = 0;
        GetTokenInformation ( tok, TokenUser, nullptr, 0, &sz );
        if ( sz > 0 )
        {
            BYTE* buf = malloc ( sz );
            if ( buf && GetTokenInformation ( tok, TokenUser, buf, sz, &sz ) )
            {
                LPSTR sid_str = nullptr;
                if ( ConvertSidToStringSidA ( ( (TOKEN_USER*) buf )->User.Sid, &sid_str ) && sid_str )
                {
                    char sddl[ 256 ];
                    snprintf ( sddl, sizeof ( sddl ), "O:%sD:P(A;;GRGW;;;%s)S:(ML;;NW;;;ME)", sid_str, sid_str );
                    if ( ConvertStringSecurityDescriptorToSecurityDescriptorA ( sddl, SDDL_REVISION_1, &sd, nullptr ) )
                    {
                        sa.lpSecurityDescriptor = sd;
                    }
                    LocalFree ( sid_str );
                }
            }
            free ( buf );
        }
        CloseHandle ( tok );
    }

    bool first_inst = true;
    while ( !InterlockedCompareExchange ( &g_agent.stop_flag, 0, 0 ) )
    {
        DWORD  open_mode = PIPE_ACCESS_DUPLEX | ( first_inst ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0 );
        HANDLE pipe      = CreateNamedPipeA (
            pipe_name,
            open_mode,
            PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
            4,
            8192,
            1024,
            0,
            sd ? &sa : nullptr
        );
        if ( pipe == INVALID_HANDLE_VALUE )
        {
            first_inst = false;
            Sleep ( 500 );
            continue;
        }
        first_inst = false;
        BOOL conn  = ConnectNamedPipe ( pipe, nullptr ) ? TRUE : ( GetLastError () == ERROR_PIPE_CONNECTED );
        if ( conn )
        {
            char  req[ 512 ] = { 0 };
            DWORD rd         = 0;
            if ( ReadFile ( pipe, req, sizeof ( req ) - 1, &rd, nullptr ) && rd > 0 )
            {
                req[ rd ]          = '\0';
                char reply[ 8192 ] = "OK";
                if ( strncmp ( req, "STATUS", 6 ) == 0 )
                {
                    PROCESS_MEMORY_COUNTERS pmc = { .cb = sizeof ( pmc ) };
                    GetProcessMemoryInfo ( GetCurrentProcess (), &pmc, sizeof ( pmc ) );
                    cJSON* j = cJSON_CreateObject ();
                    EnterCriticalSection ( &g_agent.lock );
                    cJSON_AddBoolToObject ( j, "ready", InterlockedCompareExchange ( &g_agent.ready_flag, 0, 0 ) != 0 );
                    cJSON_AddBoolToObject ( j, "paused", InterlockedCompareExchange ( &g_agent.paused, 0, 0 ) != 0 );
                    cJSON_AddBoolToObject (
                        j,
                        "sched_running",
                        InterlockedCompareExchange ( &g_agent.sched_busy, 0, 0 ) != 0
                    );
                    cJSON_AddNumberToObject ( j, "pid", (double) GetCurrentProcessId () );
                    cJSON_AddNumberToObject ( j, "mem_kb", (double) ( pmc.WorkingSetSize / 1024 ) );
                    cJSON_AddNumberToObject (
                        j,
                        "last_scheduled_run_unix",
                        (double) g_agent.cfg.last_scheduled_run_unix
                    );
                    cJSON_AddNumberToObject ( j, "watched_games", (double) g_agent.watched_count );

                    cJSON_AddNumberToObject (
                        j,
                        "backups_running",
                        InterlockedCompareExchange ( &g_agent.backups_running, 0, 0 )
                    );
                    int  active_cnt     = 0;
                    char act_buf[ 512 ] = "";
                    for ( int s = 0; s < 32; ++s )
                    {
                        if ( g_agent.sessions[ s ].active )
                        {
                            bool listed = false;
                            for ( int j = 0; j < s; ++j )
                            {
                                if ( g_agent.sessions[ j ].active
                                     && strcmp ( g_agent.sessions[ j ].game_id, g_agent.sessions[ s ].game_id ) == 0 )
                                    listed = true;
                            }
                            if ( listed )
                                continue;
                            ++active_cnt;
                            if ( act_buf[ 0 ] )
                                strncat ( act_buf, ", ", sizeof ( act_buf ) - strlen ( act_buf ) - 1 );
                            strncat (
                                act_buf,
                                g_agent.sessions[ s ].game_title,
                                sizeof ( act_buf ) - strlen ( act_buf ) - 1
                            );
                        }
                    }
                    cJSON_AddNumberToObject ( j, "active_games", active_cnt );
                    cJSON_AddStringToObject ( j, "active_list", act_buf );
                    cJSON_AddStringToObject ( j, "recent_logs", g_agent.log_ring );
                    LeaveCriticalSection ( &g_agent.lock );
                    char* ps = cJSON_PrintUnformatted ( j );
                    cJSON_Delete ( j );
                    if ( ps )
                    {
                        sv_strlcpy ( reply, ps, sizeof ( reply ) );
                        free ( ps );
                    }
                }
                else if ( strncmp ( req, "RELOAD", 6 ) == 0 )
                {
                    InterlockedExchange ( &g_agent.reload_flag, 1 );
                    if ( g_agent.wake_event )
                        SetEvent ( g_agent.wake_event );
                }
                else if ( strncmp ( req, "RUN_SCHED", 9 ) == 0 )
                {
                    InterlockedExchange ( &g_agent.sched_force_flag, 1 );
                    if ( g_agent.wake_event )
                        SetEvent ( g_agent.wake_event );
                }
                else if ( strncmp ( req, "PAUSE", 5 ) == 0 )
                {
                    InterlockedExchange ( &g_agent.paused, 1 );
                    if ( g_agent.wake_event )
                        SetEvent ( g_agent.wake_event );
                    agent_log ( "后台自动运行已暂停" );
                }
                else if ( strncmp ( req, "RESUME", 6 ) == 0 )
                {
                    InterlockedExchange ( &g_agent.paused, 0 );
                    if ( g_agent.wake_event )
                        SetEvent ( g_agent.wake_event );
                    agent_log ( "后台自动运行已恢复" );
                }
                else if ( strncmp ( req, "QUIT", 4 ) == 0 )
                {
                    InterlockedExchange ( &g_agent.stop_flag, 1 );
                    if ( g_agent.wake_event )
                        SetEvent ( g_agent.wake_event );
                    if ( g_agent.hwnd )
                        PostMessageW ( g_agent.hwnd, WM_CLOSE, 0, 0 );
                }
                DWORD wr = 0;
                WriteFile ( pipe, reply, (DWORD) strlen ( reply ), &wr, nullptr );
            }
        }
        // This instance is never reused. Disconnect would discard unread replies.
        CloseHandle ( pipe );
    }
    return 0;
}

static void launch_main_ui ( void )
{
    char exe_dir[ SV_MAX_PATH ], ui_exe[ SV_MAX_PATH ];
    sv_get_exe_dir ( exe_dir, sizeof ( exe_dir ) );
    sv_path_join ( ui_exe, sizeof ( ui_exe ), exe_dir, "GameSaver.exe" );
    wchar_t* wu = sv_utf8_to_wide ( ui_exe );
    if ( wu )
    {
        ShellExecuteW ( nullptr, L"open", wu, nullptr, nullptr, SW_SHOWNORMAL );
        free ( wu );
    }
}

static void activate_or_launch_main_ui ( void )
{
    HWND main_hwnd = FindWindowW ( L"GameSaverMainWindowClass", nullptr );
    if ( main_hwnd )
    {
        DWORD prev_pid = 0;
        GetWindowThreadProcessId ( main_hwnd, &prev_pid );
        AllowSetForegroundWindow ( prev_pid ? prev_pid : ASFW_ANY );
        if ( g_msg_activate != 0 )
        {
            PostMessageW ( main_hwnd, g_msg_activate, 0, 0 );
        }
        else
        {
            ShowWindow ( main_hwnd, IsIconic ( main_hwnd ) ? SW_RESTORE : SW_SHOW );
            SetForegroundWindow ( main_hwnd );
        }
    }
    else
    {
        launch_main_ui ();
    }
}

static LRESULT CALLBACK agent_wnd_proc ( HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam )
{
    if ( msg == WM_SV_SYNC_TRAY )
    {
        sync_agent_tray_icon ();
        return 0;
    }
    else if ( g_msg_taskbar_created != 0 && msg == g_msg_taskbar_created )
    {
        g_agent.tray_added = false;
        sync_agent_tray_icon ();
        return 0;
    }
    else if ( msg == WM_SV_TRAY )
    {
        UINT ev = LOWORD ( lParam );
        if ( ev == WM_LBUTTONDBLCLK )
        {
            activate_or_launch_main_ui ();
        }
        else if ( ev == WM_LBUTTONUP )
        {
            HWND main_hwnd = FindWindowW ( L"GameSaverMainWindowClass", nullptr );
            if ( main_hwnd && ( !IsWindowVisible ( main_hwnd ) || IsIconic ( main_hwnd ) ) )
            {
                activate_or_launch_main_ui ();
            }
        }
        else if ( ev == WM_RBUTTONUP )
        {
            POINT pt;
            GetCursorPos ( &pt );
            HWND  main_hwnd  = FindWindowW ( L"GameSaverMainWindowClass", nullptr );
            bool  main_shown = main_hwnd && IsWindowVisible ( main_hwnd ) && !IsIconic ( main_hwnd );
            HMENU menu       = CreatePopupMenu ();
            if ( main_shown )
            {
                AppendMenuW ( menu, MF_STRING, ID_TRAY_HIDE_UI, L"隐藏主界面到托盘" );
            }
            AppendMenuW ( menu, MF_STRING, ID_TRAY_OPEN, L"打开 Game Saver 主界面" );
            bool is_paused = InterlockedCompareExchange ( &g_agent.paused, 0, 0 ) != 0;
            AppendMenuW ( menu, MF_STRING, ID_TRAY_PAUSE, is_paused ? L"恢复后台自动运行" : L"暂停后台自动运行" );
            AppendMenuW ( menu, MF_STRING, ID_TRAY_RELOAD, L"刷新游戏列表" );
            AppendMenuW ( menu, MF_STRING, ID_TRAY_HIDE_ICON, L"隐藏托盘图标" );
            AppendMenuW ( menu, MF_SEPARATOR, 0, nullptr );
            AppendMenuW ( menu, MF_STRING, ID_TRAY_EXIT, L"退出 Game Saver" );
            SetForegroundWindow ( hwnd );
            int cmd = TrackPopupMenu ( menu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr );
            PostMessageW ( hwnd, WM_NULL, 0, 0 );
            DestroyMenu ( menu );
            if ( cmd == ID_TRAY_HIDE_UI )
            {
                if ( main_hwnd && g_msg_hide_main != 0 )
                    PostMessageW ( main_hwnd, g_msg_hide_main, 0, 0 );
            }
            else if ( cmd == ID_TRAY_OPEN )
            {
                activate_or_launch_main_ui ();
            }
            else if ( cmd == ID_TRAY_PAUSE )
            {
                InterlockedExchange ( &g_agent.paused, is_paused ? 0 : 1 );
            }
            else if ( cmd == ID_TRAY_RELOAD )
            {
                InterlockedExchange ( &g_agent.reload_flag, 2 );
                if ( g_agent.wake_event )
                    SetEvent ( g_agent.wake_event );
            }
            else if ( cmd == ID_TRAY_HIDE_ICON )
            {
                SvConfig cfg;
                sv_config_load ( &cfg, nullptr );
                cfg.hide_tray_icon = true;
                sv_config_save ( &cfg, nullptr );
                sv_strlist_free ( &cfg.install_override_ids );
                sv_strlist_free ( &cfg.install_override_paths );
                EnterCriticalSection ( &g_agent.lock );
                g_agent.cfg.hide_tray_icon = true;
                LeaveCriticalSection ( &g_agent.lock );
                sync_agent_tray_icon ();
                if ( main_hwnd && g_msg_reload_cfg != 0 )
                    PostMessageW ( main_hwnd, g_msg_reload_cfg, 0, 0 );
            }
            else if ( cmd == ID_TRAY_EXIT )
            {
                if ( main_hwnd && !IsWindowVisible ( main_hwnd ) && g_msg_quit_main != 0 )
                {
                    PostMessageW ( main_hwnd, g_msg_quit_main, 0, 0 );
                }
                InterlockedExchange ( &g_agent.stop_flag, 1 );
                if ( g_agent.wake_event )
                    SetEvent ( g_agent.wake_event );
                DestroyWindow ( hwnd );
            }
        }
        return 0;
    }
    else if ( msg == WM_DESTROY )
    {
        if ( g_agent.tray_added )
        {
            Shell_NotifyIconW ( NIM_DELETE, &g_agent.nid );
            g_agent.tray_added = false;
        }
        PostQuitMessage ( 0 );
        return 0;
    }
    return DefWindowProcW ( hwnd, msg, wParam, lParam );
}

int WINAPI wWinMain ( HINSTANCE hInst, HINSTANCE hPrev, LPWSTR lpCmd, int nShow )
{
    (void) hPrev;
    (void) nShow;
    if ( lpCmd && wcsstr ( lpCmd, L"--prune-now" ) )
    {
        SvConfig cfg;
        if ( !sv_config_load_strict ( &cfg, nullptr ) )
            return 1;
        sv_prune_all_backups ( &cfg );
        if ( cfg.webdav.enabled || cfg.onedrive.enabled || cfg.gdrive.enabled || cfg.rclone.enabled )
        {
            int  up = 0, down = 0;
            char err[ 256 ] = "";
            if ( sv_cloud_sync_all ( &cfg, SV_CLOUD_NONE, cfg.sync_mode, &up, &down, err, sizeof ( err ) ) != SV_OK )
            {
                return 1;
            }
        }
        return 0;
    }
    char mutex_name[ 128 ];
    sv_agent_scoped_name ( SV_AGENT_MUTEX_NAME, mutex_name, sizeof ( mutex_name ) );
    HANDLE hMutex = CreateMutexA ( nullptr, TRUE, mutex_name );
    DWORD  merr   = GetLastError ();
    if ( merr == ERROR_ALREADY_EXISTS || ( !hMutex && merr == ERROR_ACCESS_DENIED ) )
    {
        if ( hMutex )
            CloseHandle ( hMutex );
        return 0;
    }

    memset ( &g_agent, 0, sizeof ( g_agent ) );
    InitializeCriticalSection ( &g_agent.lock );
    sv_config_load ( &g_agent.cfg, nullptr );
    g_agent.wake_event = CreateEventW ( nullptr, FALSE, FALSE, nullptr );
    sv_launcher_init ( &g_agent.launcher );
    sv_gamedb_init ( &g_agent.db );

    g_msg_activate        = RegisterWindowMessageW ( L"GameSaver.ActivateMainWindow" );
    g_msg_hide_main       = RegisterWindowMessageW ( L"GameSaver.HideMainWindow" );
    g_msg_quit_main       = RegisterWindowMessageW ( L"GameSaver.QuitMainWindow" );
    g_msg_reload_cfg      = RegisterWindowMessageW ( L"GameSaver.ReloadUiConfig" );
    g_msg_taskbar_created = RegisterWindowMessageW ( L"TaskbarCreated" );

    WNDCLASSEXW wc = {
        .cbSize        = sizeof ( wc ),
        .lpfnWndProc   = agent_wnd_proc,
        .hInstance     = hInst,
        .lpszClassName = L"GameSaverAgentTrayClass"
    };
    RegisterClassExW ( &wc );
    g_agent.hwnd = CreateWindowExW (
        WS_EX_TOOLWINDOW,
        wc.lpszClassName,
        L"Game Saver Agent",
        WS_OVERLAPPED,
        0,
        0,
        0,
        0,
        nullptr,
        nullptr,
        hInst,
        nullptr
    );

    g_agent.nid.cbSize           = sizeof ( g_agent.nid );
    g_agent.nid.hWnd             = g_agent.hwnd;
    g_agent.nid.uID              = 1;
    g_agent.nid.uFlags           = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_agent.nid.uCallbackMessage = WM_SV_TRAY;
    g_agent.nid.hIcon            = LoadIconW ( hInst, MAKEINTRESOURCEW ( 101 ) );
    if ( !g_agent.nid.hIcon )
        g_agent.nid.hIcon = LoadIconW ( nullptr, IDI_SHIELD );
    wcscpy ( g_agent.nid.szTip, L"Game Saver 后台自动运行" );
    sync_agent_tray_icon ();

    HANDLE hm = CreateThread ( nullptr, 0, monitor_thread, nullptr, 0, nullptr );
    HANDLE hp = CreateThread ( nullptr, 0, pipe_server_thread, nullptr, 0, nullptr );

    MSG msg;
    while ( GetMessageW ( &msg, nullptr, 0, 0 ) > 0 )
    {
        TranslateMessage ( &msg );
        DispatchMessageW ( &msg );
    }

    InterlockedExchange ( &g_agent.stop_flag, 1 );
    if ( g_agent.wake_event )
        SetEvent ( g_agent.wake_event );
    if ( hm )
    {
        WaitForSingleObject ( hm, 3000 );
        CloseHandle ( hm );
    }
    if ( hp )
    {
        CloseHandle ( hp );
    }
    if ( g_agent.wake_event )
    {
        CloseHandle ( g_agent.wake_event );
        g_agent.wake_event = nullptr;
    }

    sv_detected_games_free ( g_agent.watched, g_agent.watched_count );
    sv_game_entries_free ( g_agent.custom_games, g_agent.custom_count );
    sv_gamedb_free ( &g_agent.db );
    sv_launcher_free ( &g_agent.launcher );
    DeleteCriticalSection ( &g_agent.lock );
    if ( hMutex )
        CloseHandle ( hMutex );
    return 0;
}
