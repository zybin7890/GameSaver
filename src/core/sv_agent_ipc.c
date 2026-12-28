#include "sv_agent_ipc.h"

#include "cJSON.h"

#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void sv_agent_scoped_name ( const char* base, char* out, size_t cap )
{
    wchar_t profile[ SV_MAX_PATH ];
    DWORD   length = GetEnvironmentVariableW ( L"GAMESAVER_APPDATA_DIR", profile, SV_MAX_PATH );
    if ( !length )
        length = GetEnvironmentVariableW ( L"SAVEVAULT_APPDATA_DIR", profile, SV_MAX_PATH );
    if ( !length || length >= SV_MAX_PATH )
    {
        sv_strlcpy ( out, base, cap );
        return;
    }
    unsigned long long hash = 14695981039346656037ULL;
    for ( DWORD i = 0; i < length; ++i )
    {
        hash ^= profile[ i ];
        hash *= 1099511628211ULL;
    }
    snprintf ( out, cap, "%s-%016llx", base, hash );
}

bool sv_agent_send_cmd ( const char* cmd, char* out_reply, size_t reply_cap )
{
    if ( !cmd )
        return false;
    if ( out_reply && reply_cap > 0 )
        out_reply[ 0 ] = '\0';

    char pipe_name[ 128 ];
    sv_agent_scoped_name ( SV_AGENT_PIPE_NAME, pipe_name, sizeof ( pipe_name ) );
    // The agent creates a new instance between commands. Retry only the open,
    // never a command that may already have been executed.
    const ULONGLONG deadline = GetTickCount64 () + 300;
    HANDLE          pipe;
    for ( ;; )
    {
        pipe = CreateFileA ( pipe_name, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr );
        if ( pipe != INVALID_HANDLE_VALUE )
            break;
        DWORD err = GetLastError ();
        if ( err != ERROR_PIPE_BUSY && err != ERROR_FILE_NOT_FOUND )
            return false;
        if ( GetTickCount64 () >= deadline )
            return false;
        Sleep ( 10 );
    }

    DWORD mode = PIPE_READMODE_MESSAGE;
    SetNamedPipeHandleState ( pipe, &mode, nullptr, nullptr );

    DWORD wr = 0, rd = 0;
    BOOL  ok = WriteFile ( pipe, cmd, (DWORD) strlen ( cmd ), &wr, nullptr );
    if ( ok && out_reply && reply_cap > 1 )
    {
        if ( ReadFile ( pipe, out_reply, (DWORD) ( reply_cap - 1 ), &rd, nullptr ) )
        {
            out_reply[ rd ] = '\0';
        }
    }
    CloseHandle ( pipe );
    return ok != FALSE;
}

bool sv_agent_query_status ( SvAgentStatus* out_status )
{
    if ( !out_status )
        return false;
    memset ( out_status, 0, sizeof ( *out_status ) );

    char reply[ 8192 ] = { 0 };
    if ( !sv_agent_send_cmd ( "STATUS", reply, sizeof ( reply ) ) || !reply[ 0 ] )
    {
        return false;
    }

    cJSON* j = cJSON_Parse ( reply );
    if ( !j )
        return false;
    out_status->connected = true;

    const cJSON* rd           = cJSON_GetObjectItemCaseSensitive ( j, "ready" );
    out_status->ready         = cJSON_IsBool ( rd ) && cJSON_IsTrue ( rd );
    const cJSON* ps           = cJSON_GetObjectItemCaseSensitive ( j, "paused" );
    out_status->paused        = cJSON_IsBool ( ps ) && cJSON_IsTrue ( ps );
    const cJSON* sr           = cJSON_GetObjectItemCaseSensitive ( j, "sched_running" );
    out_status->sched_running = cJSON_IsBool ( sr ) && cJSON_IsTrue ( sr );
    const cJSON* pid          = cJSON_GetObjectItemCaseSensitive ( j, "pid" );
    if ( cJSON_IsNumber ( pid ) )
        out_status->pid = (uint32_t) pid->valuedouble;
    const cJSON* mkb = cJSON_GetObjectItemCaseSensitive ( j, "mem_kb" );
    if ( cJSON_IsNumber ( mkb ) )
        out_status->working_set_kb = (uint64_t) mkb->valuedouble;
    const cJSON* lsr = cJSON_GetObjectItemCaseSensitive ( j, "last_scheduled_run_unix" );
    if ( cJSON_IsNumber ( lsr ) && lsr->valuedouble > 0 )
        out_status->last_scheduled_run_unix = (uint64_t) lsr->valuedouble;
    const cJSON* wg = cJSON_GetObjectItemCaseSensitive ( j, "watched_games" );
    if ( cJSON_IsNumber ( wg ) )
        out_status->watched_games = wg->valueint;
    const cJSON* ag = cJSON_GetObjectItemCaseSensitive ( j, "active_games" );
    if ( cJSON_IsNumber ( ag ) )
        out_status->active_games = ag->valueint;
    const cJSON* al = cJSON_GetObjectItemCaseSensitive ( j, "active_list" );
    if ( cJSON_IsString ( al ) && al->valuestring )
        sv_strlcpy ( out_status->active_list, al->valuestring, sizeof ( out_status->active_list ) );
    const cJSON* rl = cJSON_GetObjectItemCaseSensitive ( j, "recent_logs" );
    if ( cJSON_IsString ( rl ) && rl->valuestring )
        sv_strlcpy ( out_status->recent_logs, rl->valuestring, sizeof ( out_status->recent_logs ) );

    cJSON_Delete ( j );
    return true;
}

bool sv_agent_launch_if_needed ( void )
{
    char mutex_name[ 128 ];
    sv_agent_scoped_name ( SV_AGENT_MUTEX_NAME, mutex_name, sizeof ( mutex_name ) );
    HANDLE m = OpenMutexA ( SYNCHRONIZE, FALSE, mutex_name );
    if ( m )
    {
        CloseHandle ( m );
        return true; // Already running
    }
    char exe_dir[ SV_MAX_PATH ], agent_exe[ SV_MAX_PATH ];
    sv_get_exe_dir ( exe_dir, sizeof ( exe_dir ) );
    sv_path_join ( agent_exe, sizeof ( agent_exe ), exe_dir, "gs.exe" );
    if ( !sv_file_exists ( agent_exe ) )
    {
        sv_path_join ( agent_exe, sizeof ( agent_exe ), exe_dir, "gamesaver_agent.exe" );
        if ( !sv_file_exists ( agent_exe ) )
            return false;
    }

    wchar_t* wa = sv_utf8_to_wide ( agent_exe );
    if ( !wa )
        return false;
    HINSTANCE hi = ShellExecuteW ( nullptr, L"open", wa, nullptr, nullptr, SW_HIDE );
    free ( wa );
    return (INT_PTR) hi > 32;
}
