#pragma once

#include "sv_types.h"

typedef enum SvLogLevel
{
    SV_LOG_LVL_INFO = 0,
    SV_LOG_LVL_WARN = 1,
    SV_LOG_LVL_ERR  = 2,
} SvLogLevel;

void  sv_log_get_dir ( char* out_dir, size_t cap );
void  sv_log_get_path ( char* out_path, size_t cap );
void  sv_log_set_retention ( int max_days, int max_total_mb );
void  sv_log_get_retention ( int* out_max_days, int* out_max_total_mb );
void  sv_log_prune_now ( void );
void  sv_log_write ( SvLogLevel lvl, const char* category, const char* fmt, ... );
bool  sv_log_clear ( void );
char* sv_log_read_tail ( size_t max_bytes );

#define SV_LOG_INFO( cat, ... ) sv_log_write ( SV_LOG_LVL_INFO, ( cat ), __VA_ARGS__ )
#define SV_LOG_WARN( cat, ... ) sv_log_write ( SV_LOG_LVL_WARN, ( cat ), __VA_ARGS__ )
#define SV_LOG_ERR( cat, ... )  sv_log_write ( SV_LOG_LVL_ERR, ( cat ), __VA_ARGS__ )
