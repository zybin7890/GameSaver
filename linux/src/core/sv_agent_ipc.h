#pragma once

#include "sv_types.h"

typedef struct SvAgentStatus
{
    bool     connected;
    bool     ready;
    bool     paused;
    bool     sched_running;
    uint32_t pid;
    uint64_t working_set_kb;
    uint64_t last_scheduled_run_unix;
    int      watched_games;
    int      active_games;
    char     active_list[ 512 ];
    char     recent_logs[ 2048 ];
} SvAgentStatus;

void sv_agent_socket_path ( char* out, size_t cap );
void sv_agent_lock_path ( char* out, size_t cap );
void sv_ui_socket_path ( char* out, size_t cap );
void sv_ui_lock_path ( char* out, size_t cap );

// Single-instance flock helper (returns lock fd >= 0 on success, -1 if already locked)
int  sv_acquire_flock ( const char* lock_path );
void sv_release_flock ( int fd );

bool sv_agent_query_status ( SvAgentStatus* out_status );
bool sv_agent_send_cmd ( const char* cmd, char* out_reply, size_t reply_cap );
bool sv_agent_executable ( char* out, size_t cap );
bool sv_agent_launch_if_needed ( void );
bool sv_ui_send_raise ( void );
