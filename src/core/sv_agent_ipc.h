#pragma once

#include "sv_types.h"

#define SV_AGENT_PIPE_NAME  "\\\\.\\pipe\\GameSaverAgent"
#define SV_AGENT_MUTEX_NAME "Local\\GameSaverAgentMutex"

// An explicit data directory gets its own monitor, including integration tests.
void sv_agent_scoped_name ( const char* base, char* out, size_t cap );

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

bool sv_agent_query_status ( SvAgentStatus* out_status );
bool sv_agent_send_cmd ( const char* cmd, char* out_reply, size_t reply_cap );
bool sv_agent_launch_if_needed ( void );
