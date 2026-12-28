#include "cJSON.h"
#include "sv_agent_ipc.h"
#include "sv_backup.h"
#include "sv_cloud.h"
#include "sv_config.h"
#include "sv_gamedb.h"
#include "sv_launcher.h"
#include "sv_log.h"
#include "sv_types.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

typedef struct ActiveSession
{
    pid_t    pid;
    char     exe_name[ SV_MAX_NAME ];
    char     game_id[ SV_MAX_ID ];
    char     game_title[ SV_MAX_NAME ];
    bool     active;
    uint64_t started_ms;
} ActiveSession;

typedef struct AgentState
{
    pthread_mutex_t lock;
    atomic_bool     ready;
    atomic_bool     stop;
    atomic_bool     paused;
    atomic_bool     reload_req;
    atomic_bool     sched_busy;
    atomic_bool     sched_force;

    SvConfig        cfg;
    SvDetectedGame* watched;
    size_t          watched_count;
    bool            has_loaded_once;
    char            last_db_path[ SV_MAX_PATH ];
    uint64_t        last_custom_mtime;
    uint64_t        last_mon_prefs_mtime;

    ActiveSession sessions[ 64 ];
    char          log_ring[ 4096 ];
} AgentState;

static AgentState g_agent = { .lock = PTHREAD_MUTEX_INITIALIZER };

static void on_signal ( int sig )
{
    (void) sig;
    atomic_store ( &g_agent.stop, true );
}

static void agent_log ( const char* fmt, ... )
{
    char    msg[ 512 ];
    va_list ap;
    va_start ( ap, fmt );
    vsnprintf ( msg, sizeof ( msg ), fmt, ap );
    va_end ( ap );

    time_t    now = time ( nullptr );
    struct tm lt;
    localtime_r ( &now, &lt );
    char line[ 600 ];
    snprintf ( line, sizeof ( line ), "[%02d:%02d:%02d] %s\n", lt.tm_hour, lt.tm_min, lt.tm_sec, msg );

    pthread_mutex_lock ( &g_agent.lock );
    size_t cur_len = strlen ( g_agent.log_ring );
    size_t add_len = strlen ( line );
    if ( cur_len + add_len >= sizeof ( g_agent.log_ring ) )
    {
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
    pthread_mutex_unlock ( &g_agent.lock );

    SvLogLevel lvl = ( strstr ( msg, "failed" ) || strstr ( msg, "error" ) || strstr ( msg, "失败" ) )
                       ? SV_LOG_LVL_ERR
                       : SV_LOG_LVL_INFO;
    sv_log_write ( lvl, "agent", "%s", msg );
}

static const char* get_proc_root ( void )
{
    const char* env = getenv ( "GAMESAVER_PROC_ROOT" );
    return ( env && env[ 0 ] ) ? env : "/proc";
}

static uint64_t read_self_rss_kb ( void )
{
    FILE* fp = fopen ( "/proc/self/statm", "r" );
    if ( !fp )
        return 0;
    unsigned long size_pages = 0, res_pages = 0;
    if ( fscanf ( fp, "%lu %lu", &size_pages, &res_pages ) != 2 )
        res_pages = 0;
    fclose ( fp );
    long ps = sysconf ( _SC_PAGESIZE );
    if ( ps <= 0 )
        ps = 4096;
    return ( (uint64_t) res_pages * (uint64_t) ps ) / 1024ULL;
}

static void reload_watch_list ( bool force_rescan )
{
    SvConfig new_cfg;
    sv_config_load ( &new_cfg, nullptr );

    char cfgdir[ SV_MAX_PATH ], cust_p[ SV_MAX_PATH ], mon_p[ SV_MAX_PATH ];
    sv_get_config_dir ( cfgdir, sizeof ( cfgdir ) );
    sv_path_join ( cust_p, sizeof ( cust_p ), cfgdir, "custom_games.json" );
    sv_path_join ( mon_p, sizeof ( mon_p ), cfgdir, "monitor_prefs.json" );
    uint64_t cust_mt = sv_file_mtime_ms ( cust_p );
    uint64_t mon_mt  = sv_file_mtime_ms ( mon_p );

    bool need_scan = force_rescan || !g_agent.has_loaded_once || strcmp ( new_cfg.db_path, g_agent.last_db_path ) != 0
                  || cust_mt != g_agent.last_custom_mtime || mon_mt != g_agent.last_mon_prefs_mtime;

    if ( !need_scan )
    {
        pthread_mutex_lock ( &g_agent.lock );
        sv_strlist_free ( &g_agent.cfg.install_override_ids );
        sv_strlist_free ( &g_agent.cfg.install_override_paths );
        g_agent.cfg = new_cfg;
        pthread_mutex_unlock ( &g_agent.lock );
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
    sv_launcher_free ( &new_launcher );

    pthread_mutex_lock ( &g_agent.lock );
    bool            first_load      = !g_agent.has_loaded_once;
    SvDetectedGame* old_watched     = g_agent.watched;
    size_t          old_watched_cnt = g_agent.watched_count;
    sv_strlist_free ( &g_agent.cfg.install_override_ids );
    sv_strlist_free ( &g_agent.cfg.install_override_paths );
    g_agent.cfg             = new_cfg;
    g_agent.watched         = new_watched;
    g_agent.watched_count   = new_watched_cnt;
    g_agent.has_loaded_once = true;
    sv_strlcpy ( g_agent.last_db_path, new_cfg.db_path, sizeof ( g_agent.last_db_path ) );
    g_agent.last_custom_mtime    = cust_mt;
    g_agent.last_mon_prefs_mtime = mon_mt;
    pthread_mutex_unlock ( &g_agent.lock );

    sv_detected_games_free ( old_watched, old_watched_cnt );
    if ( first_load || force_rescan || new_watched_cnt != old_watched_cnt )
    {
        agent_log ( "Watch list refreshed: %zu games", new_watched_cnt );
    }
}

typedef struct ProcInfo
{
    pid_t pid;
    char  comm[ 256 ];
    char  exe_base[ 256 ];
    char  cmd_base[ 256 ];
} ProcInfo;

static bool read_proc_info ( const char* proc_root, pid_t pid, ProcInfo* out )
{
    memset ( out, 0, sizeof ( *out ) );
    out->pid = pid;

    char path[ SV_MAX_PATH ];
    snprintf ( path, sizeof ( path ), "%s/%d/comm", proc_root, (int) pid );
    FILE* fp = fopen ( path, "r" );
    if ( fp )
    {
        if ( fgets ( out->comm, sizeof ( out->comm ), fp ) )
        {
            size_t l = strlen ( out->comm );
            while ( l > 0 && ( out->comm[ l - 1 ] == '\n' || out->comm[ l - 1 ] == '\r' ) )
                out->comm[ --l ] = '\0';
        }
        fclose ( fp );
    }

    snprintf ( path, sizeof ( path ), "%s/%d/exe", proc_root, (int) pid );
    char    exe_target[ SV_MAX_PATH ] = "";
    ssize_t rn                        = readlink ( path, exe_target, sizeof ( exe_target ) - 1 );
    if ( rn > 0 )
    {
        exe_target[ rn ] = '\0';
        sv_strlcpy ( out->exe_base, sv_path_basename ( exe_target ), sizeof ( out->exe_base ) );
    }

    snprintf ( path, sizeof ( path ), "%s/%d/cmdline", proc_root, (int) pid );
    int cfd = open ( path, O_RDONLY );
    if ( cfd >= 0 )
    {
        char    buf[ 1024 ];
        ssize_t n = read ( cfd, buf, sizeof ( buf ) - 1 );
        close ( cfd );
        if ( n > 0 )
        {
            buf[ n ] = '\0';
            // Inspect null-separated args; prefer first .exe arg if Proton/Wine, else argv[0]
            size_t pos          = 0;
            char   first[ 256 ] = "";
            while ( pos < (size_t) n )
            {
                const char* arg  = buf + pos;
                size_t      alen = strlen ( arg );
                if ( alen > 0 )
                {
                    const char* base = sv_path_basename ( arg );
                    if ( !first[ 0 ] )
                        sv_strlcpy ( first, base, sizeof ( first ) );
                    size_t bl = strlen ( base );
                    if ( bl > 4 && sv_strcasecmp ( base + bl - 4, ".exe" ) == 0 )
                    {
                        sv_strlcpy ( out->cmd_base, base, sizeof ( out->cmd_base ) );
                        break;
                    }
                }
                pos += alen + 1;
            }
            if ( !out->cmd_base[ 0 ] && first[ 0 ] )
                sv_strlcpy ( out->cmd_base, first, sizeof ( out->cmd_base ) );
        }
    }
    return out->comm[ 0 ] || out->exe_base[ 0 ] || out->cmd_base[ 0 ];
}

static bool proc_matches_exe ( const ProcInfo* pi, const char* target_exe )
{
    if ( !target_exe || !target_exe[ 0 ] )
        return false;
    const char* tb = sv_path_basename ( target_exe );
    if ( pi->comm[ 0 ] && sv_strcasecmp ( pi->comm, tb ) == 0 )
        return true;
    if ( pi->exe_base[ 0 ] && sv_strcasecmp ( pi->exe_base, tb ) == 0 )
        return true;
    if ( pi->cmd_base[ 0 ] && sv_strcasecmp ( pi->cmd_base, tb ) == 0 )
        return true;
    return false;
}

static bool pid_is_alive_for_session ( const char* proc_root, const ActiveSession* s )
{
    char pdir[ SV_MAX_PATH ];
    snprintf ( pdir, sizeof ( pdir ), "%s/%d", proc_root, (int) s->pid );
    if ( !sv_dir_exists ( pdir ) )
        return false;
    ProcInfo pi;
    if ( !read_proc_info ( proc_root, s->pid, &pi ) )
        return false;
    return proc_matches_exe ( &pi, s->exe_name );
}

static void perform_post_exit_backup ( const char* game_id, const char* game_title, int settle_ms )
{
    SvConfig cfg_copy;
    sv_config_load ( &cfg_copy, nullptr );
    SvLauncherInfo l_copy;
    sv_launcher_init ( &l_copy );
    sv_launcher_detect ( &l_copy );
    SvGameDb db_copy;
    sv_gamedb_init ( &db_copy );
    sv_gamedb_load ( &db_copy, cfg_copy.db_path );
    SvGameEntry* custom     = nullptr;
    size_t       custom_cnt = 0;
    sv_custom_games_load ( nullptr, &custom, &custom_cnt );
    SvDetectedGame* games = nullptr;
    size_t          gcnt  = 0;
    sv_scan_games ( &db_copy, &l_copy, &cfg_copy, custom, custom_cnt, false, &games, &gcnt );

    SvDetectedGame* target = nullptr;
    for ( size_t i = 0; i < gcnt; ++i )
    {
        if ( strcmp ( games[ i ].entry.id, game_id ) == 0 )
        {
            target = &games[ i ];
            break;
        }
    }

    if ( target )
    {
        // Wait for write stability
        uint64_t deadline = sv_now_unix_ms () + (uint64_t) ( settle_ms > 200 ? settle_ms : 1000 );
        for ( ;; )
        {
            bool stable = true;
            for ( size_t p = 0; p < target->path_count; ++p )
            {
                if ( !sv_dir_write_stable ( target->paths[ p ].resolved ) )
                {
                    stable = false;
                    break;
                }
            }
            if ( stable || sv_now_unix_ms () >= deadline || atomic_load ( &g_agent.stop ) )
                break;
            usleep ( 200000 );
        }

        char     ver[ 32 ] = "", err[ 256 ] = "";
        bool     created = false;
        SvStatus st      = sv_backup_game_ex2 (
            &cfg_copy,
            target,
            ver,
            sizeof ( ver ),
            nullptr,
            nullptr,
            0,
            1,
            &created,
            true,
            err,
            sizeof ( err )
        );
        if ( st == SV_OK )
        {
            if ( created )
            {
                agent_log ( "Auto-backed up %s -> %s", game_title, ver );
                if ( cfg_copy.auto_sync_after_backup )
                {
                    int      up = 0, dn = 0;
                    char     cerr[ 256 ] = "";
                    SvStatus cst         = sv_cloud_sync_game_with_db (
                        &cfg_copy,
                        &db_copy,
                        &l_copy,
                        custom,
                        custom_cnt,
                        SV_CLOUD_NONE,
                        cfg_copy.sync_mode,
                        game_id,
                        nullptr,
                        nullptr,
                        &up,
                        &dn,
                        cerr,
                        sizeof ( cerr )
                    );
                    if ( cst == SV_OK && ( up > 0 || dn > 0 ) )
                    {
                        agent_log ( "Cloud synced %s (%d up, %d down)", game_title, up, dn );
                    }
                    else if ( cst != SV_OK )
                    {
                        agent_log ( "Cloud sync error for %s: %s", game_title, cerr );
                    }
                }
            }
            else
            {
                agent_log ( "Save unchanged for %s (deduplicated)", game_title );
            }
        }
        else
        {
            agent_log ( "Backup failed for %s: %s", game_title, err );
        }
    }

    sv_detected_games_free ( games, gcnt );
    sv_game_entries_free ( custom, custom_cnt );
    sv_gamedb_free ( &db_copy );
    sv_strlist_free ( &cfg_copy.install_override_ids );
    sv_strlist_free ( &cfg_copy.install_override_paths );
    sv_launcher_free ( &l_copy );
}

static void poll_processes_once ( void )
{
    if ( atomic_load ( &g_agent.paused ) )
        return;
    const char* proc_root = get_proc_root ();

    // 1. Check existing active sessions for exits
    for ( size_t i = 0; i < 64; ++i )
    {
        if ( !g_agent.sessions[ i ].active )
            continue;
        if ( !pid_is_alive_for_session ( proc_root, &g_agent.sessions[ i ] ) )
        {
            ActiveSession ended          = g_agent.sessions[ i ];
            g_agent.sessions[ i ].active = false;
            int settle                   = g_agent.cfg.monitor_settle_ms;
            agent_log ( "Game exited: %s (pid=%d)", ended.game_title, (int) ended.pid );
            perform_post_exit_backup ( ended.game_id, ended.game_title, settle );
        }
    }

    // 2. Scan /proc for newly started watched games
    DIR* pd = opendir ( proc_root );
    if ( !pd )
        return;
    struct dirent* ent;
    while ( ( ent = readdir ( pd ) ) != nullptr )
    {
        if ( !isdigit ( (unsigned char) ent->d_name[ 0 ] ) )
            continue;
        char* endp = nullptr;
        long  pval = strtol ( ent->d_name, &endp, 10 );
        if ( !endp || *endp != '\0' || pval <= 1 )
            continue;
        pid_t pid = (pid_t) pval;

        bool already = false;
        for ( size_t i = 0; i < 64; ++i )
        {
            if ( g_agent.sessions[ i ].active && g_agent.sessions[ i ].pid == pid )
            {
                already = true;
                break;
            }
        }
        if ( already )
            continue;

        ProcInfo pi;
        if ( !read_proc_info ( proc_root, pid, &pi ) )
            continue;

        pthread_mutex_lock ( &g_agent.lock );
        for ( size_t g = 0; g < g_agent.watched_count; ++g )
        {
            const SvGameEntry* e = &g_agent.watched[ g ].entry;
            if ( !e->auto_monitor )
                continue;
            const char* matched_exe = nullptr;
            for ( size_t x = 0; x < e->exe_names.count; ++x )
            {
                if ( proc_matches_exe ( &pi, e->exe_names.items[ x ] ) )
                {
                    matched_exe = e->exe_names.items[ x ];
                    break;
                }
            }
            if ( matched_exe )
            {
                for ( size_t s = 0; s < 64; ++s )
                {
                    if ( !g_agent.sessions[ s ].active )
                    {
                        g_agent.sessions[ s ].active = true;
                        g_agent.sessions[ s ].pid    = pid;
                        sv_strlcpy (
                            g_agent.sessions[ s ].exe_name,
                            matched_exe,
                            sizeof ( g_agent.sessions[ s ].exe_name )
                        );
                        sv_strlcpy ( g_agent.sessions[ s ].game_id, e->id, sizeof ( g_agent.sessions[ s ].game_id ) );
                        sv_strlcpy (
                            g_agent.sessions[ s ].game_title,
                            e->zh_cn[ 0 ] ? e->zh_cn : e->title,
                            sizeof ( g_agent.sessions[ s ].game_title )
                        );
                        g_agent.sessions[ s ].started_ms = sv_now_unix_ms ();
                        agent_log (
                            "Watching game: %s (pid=%d, exe=%s)",
                            g_agent.sessions[ s ].game_title,
                            (int) pid,
                            matched_exe
                        );
                        break;
                    }
                }
                break;
            }
        }
        pthread_mutex_unlock ( &g_agent.lock );
    }
    closedir ( pd );
}

static void handle_ipc_client ( int cfd )
{
    char    cmd[ 256 ] = "";
    ssize_t r          = read ( cfd, cmd, sizeof ( cmd ) - 1 );
    if ( r <= 0 )
    {
        close ( cfd );
        return;
    }
    cmd[ r ] = '\0';
    while ( r > 0 && ( cmd[ r - 1 ] == '\n' || cmd[ r - 1 ] == '\r' || cmd[ r - 1 ] == ' ' ) )
        cmd[ --r ] = '\0';

    char reply[ 4096 ] = "ERR\n";
    if ( strcmp ( cmd, "PING" ) == 0 )
    {
        sv_strlcpy ( reply, "PONG\n", sizeof ( reply ) );
    }
    else if ( strcmp ( cmd, "PAUSE" ) == 0 )
    {
        atomic_store ( &g_agent.paused, true );
        agent_log ( "Monitoring paused" );
        sv_strlcpy ( reply, "OK\n", sizeof ( reply ) );
    }
    else if ( strcmp ( cmd, "RESUME" ) == 0 )
    {
        atomic_store ( &g_agent.paused, false );
        agent_log ( "Monitoring resumed" );
        sv_strlcpy ( reply, "OK\n", sizeof ( reply ) );
    }
    else if ( strcmp ( cmd, "RELOAD" ) == 0 )
    {
        atomic_store ( &g_agent.reload_req, true );
        sv_strlcpy ( reply, "OK\n", sizeof ( reply ) );
    }
    else if ( strcmp ( cmd, "RUN_SCHED" ) == 0 )
    {
        atomic_store ( &g_agent.sched_force, true );
        sv_strlcpy ( reply, "OK\n", sizeof ( reply ) );
    }
    else if ( strcmp ( cmd, "STOP" ) == 0 )
    {
        atomic_store ( &g_agent.stop, true );
        sv_strlcpy ( reply, "OK\n", sizeof ( reply ) );
    }
    else if ( strcmp ( cmd, "STATUS" ) == 0 )
    {
        cJSON* root = cJSON_CreateObject ();
        pthread_mutex_lock ( &g_agent.lock );
        cJSON_AddBoolToObject ( root, "ready", atomic_load ( &g_agent.ready ) );
        cJSON_AddBoolToObject ( root, "paused", atomic_load ( &g_agent.paused ) );
        cJSON_AddBoolToObject ( root, "sched_running", atomic_load ( &g_agent.sched_busy ) );
        cJSON_AddNumberToObject ( root, "pid", (double) getpid () );
        cJSON_AddNumberToObject ( root, "working_set_kb", (double) read_self_rss_kb () );
        cJSON_AddNumberToObject ( root, "last_scheduled_run_unix", (double) g_agent.cfg.last_scheduled_run_unix );
        cJSON_AddNumberToObject ( root, "watched_games", (double) g_agent.watched_count );
        int  active_cnt         = 0;
        char active_list[ 512 ] = "";
        for ( size_t i = 0; i < 64; ++i )
        {
            if ( g_agent.sessions[ i ].active )
            {
                ++active_cnt;
                if ( active_list[ 0 ] )
                    strncat ( active_list, ", ", sizeof ( active_list ) - strlen ( active_list ) - 1 );
                strncat (
                    active_list,
                    g_agent.sessions[ i ].game_title,
                    sizeof ( active_list ) - strlen ( active_list ) - 1
                );
            }
        }
        cJSON_AddNumberToObject ( root, "active_games", active_cnt );
        cJSON_AddStringToObject ( root, "active_list", active_list );
        cJSON_AddStringToObject ( root, "recent_logs", g_agent.log_ring );
        pthread_mutex_unlock ( &g_agent.lock );

        char* printed = cJSON_PrintUnformatted ( root );
        cJSON_Delete ( root );
        if ( printed )
        {
            snprintf ( reply, sizeof ( reply ), "%s\n", printed );
            free ( printed );
        }
    }

    size_t  rlen   = strlen ( reply );
    ssize_t unused = write ( cfd, reply, rlen );
    (void) unused;
    close ( cfd );
}

static int setup_ipc_socket ( const char* sock_path )
{
    char parent[ SV_MAX_PATH ];
    sv_path_dirname ( parent, sizeof ( parent ), sock_path );
    if ( parent[ 0 ] )
        sv_ensure_dir ( parent );
    unlink ( sock_path );

    int fd = socket ( AF_UNIX, SOCK_STREAM, 0 );
    if ( fd < 0 )
        return -1;
    struct sockaddr_un addr = { 0 };
    addr.sun_family         = AF_UNIX;
    if ( strlen ( sock_path ) >= sizeof ( addr.sun_path ) )
    {
        close ( fd );
        return -1;
    }
    sv_strlcpy ( addr.sun_path, sock_path, sizeof ( addr.sun_path ) );
    if ( bind ( fd, (struct sockaddr*) &addr, sizeof ( addr ) ) != 0 || listen ( fd, 8 ) != 0 )
    {
        close ( fd );
        return -1;
    }
    int flags = fcntl ( fd, F_GETFL, 0 );
    if ( flags >= 0 )
        fcntl ( fd, F_SETFL, flags | O_NONBLOCK );
    return fd;
}

static void* ipc_thread_fn ( void* arg )
{
    int srv = *(int*) arg;
    while ( !atomic_load ( &g_agent.stop ) )
    {
        struct pollfd pfd = { .fd = srv, .events = POLLIN };
        int           pr  = poll ( &pfd, 1, 200 );
        if ( pr > 0 && ( pfd.revents & POLLIN ) )
        {
            int cfd = accept ( srv, nullptr, nullptr );
            if ( cfd >= 0 )
                handle_ipc_client ( cfd );
        }
    }
    return nullptr;
}

int main ( int argc, char** argv )
{
    // The compatibility symlink would otherwise leave the old process name in /proc.
    prctl ( PR_SET_NAME, "gs", 0, 0, 0 );
    bool once      = false;
    bool self_test = false;
    for ( int i = 1; i < argc; ++i )
    {
        if ( strcmp ( argv[ i ], "--version" ) == 0 )
        {
            printf ( "gs (GameSaver) %s (Linux x86_64 C23)\n", SV_APP_VERSION );
            return 0;
        }
        else if ( strcmp ( argv[ i ], "--once" ) == 0 )
        {
            once = true;
        }
        else if ( strcmp ( argv[ i ], "--self-test" ) == 0 )
        {
            self_test = true;
        }
    }

    if ( self_test )
    {
        SvConfig cfg;
        sv_config_load ( &cfg, nullptr );
        SvLauncherInfo li;
        sv_launcher_init ( &li );
        sv_launcher_detect ( &li );
        SvGameDb db;
        sv_gamedb_init ( &db );
        sv_gamedb_load ( &db, cfg.db_path );
        printf ( "gs self-test: ok (db_entries=%zu, steam_apps=%zu)\n", db.count, li.steam_app_ids.count );
        sv_gamedb_free ( &db );
        sv_launcher_free ( &li );
        return 0;
    }

    signal ( SIGINT, on_signal );
    signal ( SIGTERM, on_signal );
    signal ( SIGPIPE, SIG_IGN );

    char lock_path[ SV_MAX_PATH ], sock_path[ SV_MAX_PATH ];
    sv_agent_lock_path ( lock_path, sizeof ( lock_path ) );
    sv_agent_socket_path ( sock_path, sizeof ( sock_path ) );

    int lock_fd = sv_acquire_flock ( lock_path );
    if ( lock_fd < 0 )
    {
        fprintf ( stderr, "gs is already running.\n" );
        return 0;
    }

    int srv_fd = setup_ipc_socket ( sock_path );
    if ( srv_fd < 0 )
    {
        sv_release_flock ( lock_fd );
        fprintf ( stderr, "Failed to bind agent socket: %s\n", sock_path );
        return 1;
    }

    reload_watch_list ( true );
    atomic_store ( &g_agent.ready, true );
    agent_log ( "gs v%s started (pid=%d)", SV_APP_VERSION, (int) getpid () );

    if ( once )
    {
        poll_processes_once ();
        close ( srv_fd );
        unlink ( sock_path );
        sv_release_flock ( lock_fd );
        sv_detected_games_free ( g_agent.watched, g_agent.watched_count );
        sv_strlist_free ( &g_agent.cfg.install_override_ids );
        sv_strlist_free ( &g_agent.cfg.install_override_paths );
        return 0;
    }

    pthread_t ipc_th;
    bool      th_ok = pthread_create ( &ipc_th, nullptr, ipc_thread_fn, &srv_fd ) == 0;

    uint64_t last_reload = sv_now_unix_sec ();
    while ( !atomic_load ( &g_agent.stop ) )
    {
        if ( atomic_exchange ( &g_agent.reload_req, false ) )
        {
            reload_watch_list ( true );
        }
        else
        {
            uint64_t now_s = sv_now_unix_sec ();
            if ( now_s >= last_reload + 15 )
            {
                reload_watch_list ( false );
                last_reload = now_s;
            }
        }

        poll_processes_once ();

        bool run_sched = atomic_exchange ( &g_agent.sched_force, false );
        if ( !run_sched && g_agent.cfg.scheduled_sync_enabled
             && sv_schedule_is_due ( &g_agent.cfg, sv_now_unix_sec () ) )
        {
            run_sched = true;
        }
        if ( run_sched && !atomic_exchange ( &g_agent.sched_busy, true ) )
        {
            SvConfig scfg;
            sv_config_load ( &scfg, nullptr );
            SvLauncherInfo sl;
            sv_launcher_init ( &sl );
            sv_launcher_detect ( &sl );
            SvGameDb sdb;
            sv_gamedb_init ( &sdb );
            sv_gamedb_load ( &sdb, scfg.db_path );
            SvGameEntry* scust     = nullptr;
            size_t       scust_cnt = 0;
            sv_custom_games_load ( nullptr, &scust, &scust_cnt );
            SvScheduleResult sres            = { 0 };
            char             err[ 256 ]      = "";
            SvStatus         schedule_status = sv_run_scheduled_task (
                &scfg,
                &sdb,
                &sl,
                scust,
                scust_cnt,
                nullptr,
                nullptr,
                &sres,
                err,
                sizeof ( err )
            );
            if ( schedule_status != SV_OK )
                agent_log ( "Scheduled task failed: %s", err );
            pthread_mutex_lock ( &g_agent.lock );
            g_agent.cfg.last_scheduled_run_unix = scfg.last_scheduled_run_unix;
            pthread_mutex_unlock ( &g_agent.lock );
            sv_strlist_free ( &scfg.install_override_ids );
            sv_strlist_free ( &scfg.install_override_paths );
            sv_game_entries_free ( scust, scust_cnt );
            sv_gamedb_free ( &sdb );
            sv_launcher_free ( &sl );
            atomic_store ( &g_agent.sched_busy, false );
        }

        int poll_ms = g_agent.cfg.monitor_poll_ms >= 500 ? g_agent.cfg.monitor_poll_ms : 2000;
        for ( int elapsed = 0; elapsed < poll_ms && !atomic_load ( &g_agent.stop ); elapsed += 200 )
        {
            usleep ( 200000 );
        }
    }

    if ( th_ok )
        pthread_join ( ipc_th, nullptr );
    close ( srv_fd );
    unlink ( sock_path );
    sv_release_flock ( lock_fd );
    sv_detected_games_free ( g_agent.watched, g_agent.watched_count );
    sv_strlist_free ( &g_agent.cfg.install_override_ids );
    sv_strlist_free ( &g_agent.cfg.install_override_paths );
    return 0;
}
