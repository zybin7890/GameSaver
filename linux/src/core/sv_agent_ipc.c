#include "sv_agent_ipc.h"

#include "cJSON.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static void scoped_runtime_file ( const char* filename, char* out, size_t cap )
{
    char rt[ SV_MAX_PATH ];
    sv_get_runtime_dir ( rt, sizeof ( rt ) );
    const char* app = getenv ( "GAMESAVER_APPDATA_DIR" );
    if ( app && app[ 0 ] )
    {
        sv_path_join ( out, cap, app, filename );
        return;
    }
    char name[ 128 ];
    snprintf ( name, sizeof ( name ), "gamesaver-%u-%s", (unsigned) getuid (), filename );
    sv_path_join ( out, cap, rt, name );
}

void sv_agent_socket_path ( char* out, size_t cap )
{
    const char* env = getenv ( "GAMESAVER_AGENT_SOCKET" );
    if ( env && env[ 0 ] )
    {
        sv_strlcpy ( out, env, cap );
        return;
    }
    scoped_runtime_file ( "agent.sock", out, cap );
}

void sv_agent_lock_path ( char* out, size_t cap )
{
    scoped_runtime_file ( "agent.lock", out, cap );
}

void sv_ui_socket_path ( char* out, size_t cap )
{
    const char* env = getenv ( "GAMESAVER_UI_SOCKET" );
    if ( env && env[ 0 ] )
    {
        sv_strlcpy ( out, env, cap );
        return;
    }
    scoped_runtime_file ( "ui.sock", out, cap );
}

void sv_ui_lock_path ( char* out, size_t cap )
{
    scoped_runtime_file ( "ui.lock", out, cap );
}

int sv_acquire_flock ( const char* lock_path )
{
    if ( !lock_path || !lock_path[ 0 ] )
        return -1;
    char parent[ SV_MAX_PATH ];
    sv_path_dirname ( parent, sizeof ( parent ), lock_path );
    if ( parent[ 0 ] )
        sv_ensure_dir ( parent );
    int fd = open ( lock_path, O_CREAT | O_RDWR, 0644 );
    if ( fd < 0 )
        return -1;
    if ( flock ( fd, LOCK_EX | LOCK_NB ) != 0 )
    {
        close ( fd );
        return -1;
    }
    ftruncate ( fd, 0 );
    char pidbuf[ 32 ];
    int  n = snprintf ( pidbuf, sizeof ( pidbuf ), "%d\n", (int) getpid () );
    if ( n > 0 )
    {
        ssize_t unused = write ( fd, pidbuf, (size_t) n );
        (void) unused;
    }
    return fd;
}

void sv_release_flock ( int fd )
{
    if ( fd < 0 )
        return;
    flock ( fd, LOCK_UN );
    close ( fd );
}

static bool unix_send_cmd ( const char* sock_path, const char* cmd, char* out_reply, size_t reply_cap )
{
    if ( out_reply && reply_cap > 0 )
        out_reply[ 0 ] = '\0';
    if ( !sock_path || !sock_path[ 0 ] || !cmd )
        return false;

    int fd = socket ( AF_UNIX, SOCK_STREAM, 0 );
    if ( fd < 0 )
        return false;

    struct timeval tv = { .tv_sec = 2, .tv_usec = 0 };
    setsockopt ( fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof ( tv ) );
    setsockopt ( fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof ( tv ) );

    struct sockaddr_un addr = { 0 };
    addr.sun_family         = AF_UNIX;
    if ( strlen ( sock_path ) >= sizeof ( addr.sun_path ) )
    {
        close ( fd );
        return false;
    }
    sv_strlcpy ( addr.sun_path, sock_path, sizeof ( addr.sun_path ) );

    if ( connect ( fd, (struct sockaddr*) &addr, sizeof ( addr ) ) != 0 )
    {
        close ( fd );
        return false;
    }

    char line[ 512 ];
    int  n = snprintf ( line, sizeof ( line ), "%s\n", cmd );
    if ( n > 0 )
    {
        ssize_t w = write ( fd, line, (size_t) n );
        (void) w;
    }

    if ( out_reply && reply_cap > 1 )
    {
        size_t total = 0;
        while ( total + 1 < reply_cap )
        {
            ssize_t r = read ( fd, out_reply + total, reply_cap - 1 - total );
            if ( r <= 0 )
                break;
            total += (size_t) r;
        }
        out_reply[ total ] = '\0';
    }
    close ( fd );
    return true;
}

bool sv_agent_send_cmd ( const char* cmd, char* out_reply, size_t reply_cap )
{
    char sock[ SV_MAX_PATH ];
    sv_agent_socket_path ( sock, sizeof ( sock ) );
    return unix_send_cmd ( sock, cmd, out_reply, reply_cap );
}

bool sv_agent_query_status ( SvAgentStatus* out_status )
{
    if ( !out_status )
        return false;
    memset ( out_status, 0, sizeof ( *out_status ) );
    char buf[ 4096 ] = "";
    if ( !sv_agent_send_cmd ( "STATUS", buf, sizeof ( buf ) ) || !buf[ 0 ] )
        return false;

    cJSON* root = sv_json_parse ( buf, 0 );
    if ( !cJSON_IsObject ( root ) )
    {
        cJSON_Delete ( root );
        return false;
    }
    out_status->connected = true;
    const cJSON* it;
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "ready" ) ) )
        out_status->ready = cJSON_IsTrue ( it );
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "paused" ) ) )
        out_status->paused = cJSON_IsTrue ( it );
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "sched_running" ) ) )
        out_status->sched_running = cJSON_IsTrue ( it );
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "pid" ) ) )
        out_status->pid = (uint32_t) it->valueint;
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "working_set_kb" ) ) )
        out_status->working_set_kb = (uint64_t) it->valuedouble;
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "last_scheduled_run_unix" ) ) )
        out_status->last_scheduled_run_unix = (uint64_t) it->valuedouble;
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "watched_games" ) ) )
        out_status->watched_games = it->valueint;
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "active_games" ) ) )
        out_status->active_games = it->valueint;
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "active_list" ) ) && cJSON_IsString ( it ) && it->valuestring )
        sv_strlcpy ( out_status->active_list, it->valuestring, sizeof ( out_status->active_list ) );
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "recent_logs" ) ) && cJSON_IsString ( it ) && it->valuestring )
        sv_strlcpy ( out_status->recent_logs, it->valuestring, sizeof ( out_status->recent_logs ) );
    cJSON_Delete ( root );
    return true;
}

// The public "gs" command belongs to Ghostscript. Only launch a GameSaver-specific path.
bool sv_agent_executable ( char* out, size_t cap )
{
    char dir[ SV_MAX_PATH ];
    sv_get_exe_dir ( dir, sizeof ( dir ) );
    sv_path_join ( out, cap, dir, "gamesaver-agent" );
    if ( access ( out, X_OK ) == 0 )
        return true;
    sv_strlcpy ( out, "/usr/lib/gamesaver/gs", cap );
    return access ( out, X_OK ) == 0 || sv_which_exe ( "gamesaver-agent", out, cap );
}

bool sv_agent_launch_if_needed ( void )
{
    char reply[ 128 ] = "";
    if ( sv_agent_send_cmd ( "PING", reply, sizeof ( reply ) ) && strncmp ( reply, "PONG", 4 ) == 0 )
    {
        return true;
    }
    char agent_exe[ SV_MAX_PATH ];
    if ( !sv_agent_executable ( agent_exe, sizeof ( agent_exe ) ) )
        return false;
    pid_t pid = fork ();
    if ( pid < 0 )
        return false;
    if ( pid == 0 )
    {
        setsid ();
        const char* argv[] = { agent_exe, nullptr };
        execv ( agent_exe, (char* const*) argv );
        _exit ( 127 );
    }
    for ( int i = 0; i < 20; ++i )
    {
        usleep ( 100000 );
        if ( sv_agent_send_cmd ( "PING", reply, sizeof ( reply ) ) && strncmp ( reply, "PONG", 4 ) == 0 )
        {
            return true;
        }
    }
    return false;
}

bool sv_ui_send_raise ( void )
{
    char sock[ SV_MAX_PATH ], reply[ 64 ] = "";
    sv_ui_socket_path ( sock, sizeof ( sock ) );
    return unix_send_cmd ( sock, "RAISE", reply, sizeof ( reply ) );
}
