#include "sv_log.h"

#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static pthread_mutex_t s_log_lock         = PTHREAD_MUTEX_INITIALIZER;
static int             s_log_max_days     = 7;
static int             s_log_max_total_mb = 10;
static bool            s_pruned_once      = false;

static int clamp_int ( int v, int lo, int hi )
{
    if ( v < lo )
        return lo;
    if ( v > hi )
        return hi;
    return v;
}

void sv_log_get_dir ( char* out_dir, size_t cap )
{
    if ( !out_dir || cap == 0 )
        return;
    out_dir[ 0 ] = '\0';

    const char* env_log = getenv ( "GAMESAVER_LOG_DIR" );
    if ( env_log && env_log[ 0 ] )
    {
        sv_strlcpy ( out_dir, env_log, cap );
        sv_path_normalize ( out_dir );
        sv_ensure_dir ( out_dir );
        return;
    }

    const char* env_app = getenv ( "GAMESAVER_APPDATA_DIR" );
    if ( env_app && env_app[ 0 ] )
    {
        sv_path_join ( out_dir, cap, env_app, "logs" );
        sv_ensure_dir ( out_dir );
        return;
    }

    char home[ SV_MAX_PATH ];
    sv_get_home_dir ( home, sizeof ( home ) );
    sv_path_join ( out_dir, cap, home, "GameSaver/logs" );
    sv_ensure_dir ( out_dir );
}

void sv_log_get_path ( char* out_path, size_t cap )
{
    if ( !out_path || cap == 0 )
        return;
    char dir[ SV_MAX_PATH ];
    sv_log_get_dir ( dir, sizeof ( dir ) );
    sv_path_join ( out_path, cap, dir, "gamesaver.log" );
}

void sv_log_set_retention ( int max_days, int max_total_mb )
{
    pthread_mutex_lock ( &s_log_lock );
    s_log_max_days     = clamp_int ( max_days, 1, 90 );
    s_log_max_total_mb = clamp_int ( max_total_mb, 1, 100 );
    pthread_mutex_unlock ( &s_log_lock );
}

void sv_log_get_retention ( int* out_max_days, int* out_max_total_mb )
{
    pthread_mutex_lock ( &s_log_lock );
    if ( out_max_days )
        *out_max_days = s_log_max_days;
    if ( out_max_total_mb )
        *out_max_total_mb = s_log_max_total_mb;
    pthread_mutex_unlock ( &s_log_lock );
}

typedef struct LogFileEntry
{
    char     path[ SV_MAX_PATH ];
    uint64_t size;
    time_t   mtime;
    bool     is_active;
} LogFileEntry;

static int cmp_log_entry_oldest ( const void* a, const void* b )
{
    const LogFileEntry* ea = (const LogFileEntry*) a;
    const LogFileEntry* eb = (const LogFileEntry*) b;
    if ( ea->mtime < eb->mtime )
        return -1;
    if ( ea->mtime > eb->mtime )
        return 1;
    return sv_strcasecmp ( ea->path, eb->path );
}

static bool is_gamesaver_log_name ( const char* name )
{
    size_t len = strlen ( name );
    if ( len < 13 )
        return false;
    return strncasecmp ( name, "gamesaver", 9 ) == 0 && strcasecmp ( name + len - 4, ".log" ) == 0;
}

static void prune_logs_locked ( const char* dir )
{
    if ( !dir || !dir[ 0 ] )
        return;
    DIR* d = opendir ( dir );
    if ( !d )
        return;

    LogFileEntry*  entries = nullptr;
    size_t         count = 0, cap = 0;
    struct dirent* ent;
    while ( ( ent = readdir ( d ) ) != nullptr )
    {
        if ( strcmp ( ent->d_name, "." ) == 0 || strcmp ( ent->d_name, ".." ) == 0 )
            continue;
        if ( !is_gamesaver_log_name ( ent->d_name ) )
            continue;
        char full[ SV_MAX_PATH ];
        sv_path_join ( full, sizeof ( full ), dir, ent->d_name );
        struct stat st;
        if ( stat ( full, &st ) != 0 || !S_ISREG ( st.st_mode ) )
            continue;
        if ( count == cap )
        {
            size_t        ncap = cap ? cap * 2 : 16;
            LogFileEntry* ne   = (LogFileEntry*) realloc ( entries, ncap * sizeof ( LogFileEntry ) );
            if ( !ne )
                break;
            entries = ne;
            cap     = ncap;
        }
        LogFileEntry* e = &entries[ count++ ];
        sv_strlcpy ( e->path, full, sizeof ( e->path ) );
        e->size      = (uint64_t) st.st_size;
        e->mtime     = st.st_mtime;
        e->is_active = ( strcasecmp ( ent->d_name, "gamesaver.log" ) == 0 );
    }
    closedir ( d );

    if ( count == 0 )
    {
        free ( entries );
        return;
    }

    time_t   now             = time ( nullptr );
    time_t   max_age_sec     = (time_t) s_log_max_days * 86400;
    uint64_t max_total_bytes = (uint64_t) s_log_max_total_mb * 1024ULL * 1024ULL;

    uint64_t total_bytes = 0;
    for ( size_t i = 0; i < count; ++i )
    {
        if ( !entries[ i ].is_active && now > entries[ i ].mtime && ( now - entries[ i ].mtime ) > max_age_sec )
        {
            unlink ( entries[ i ].path );
            entries[ i ].size      = 0;
            entries[ i ].path[ 0 ] = '\0';
        }
        else
        {
            total_bytes += entries[ i ].size;
        }
    }

    if ( total_bytes > max_total_bytes )
    {
        qsort ( entries, count, sizeof ( LogFileEntry ), cmp_log_entry_oldest );
        for ( size_t i = 0; i < count && total_bytes > max_total_bytes; ++i )
        {
            if ( !entries[ i ].path[ 0 ] || entries[ i ].is_active )
                continue;
            if ( unlink ( entries[ i ].path ) == 0 )
            {
                total_bytes = ( total_bytes >= entries[ i ].size ) ? ( total_bytes - entries[ i ].size ) : 0;
            }
        }
    }
    free ( entries );
}

void sv_log_prune_now ( void )
{
    char dir[ SV_MAX_PATH ];
    sv_log_get_dir ( dir, sizeof ( dir ) );
    pthread_mutex_lock ( &s_log_lock );
    prune_logs_locked ( dir );
    s_pruned_once = true;
    pthread_mutex_unlock ( &s_log_lock );
}

static bool same_local_day ( time_t t, const struct tm* today_local )
{
    struct tm lt;
    if ( !localtime_r ( &t, &lt ) )
        return true;
    return lt.tm_year == today_local->tm_year && lt.tm_mon == today_local->tm_mon && lt.tm_mday == today_local->tm_mday;
}

void sv_log_write ( SvLogLevel lvl, const char* category, const char* fmt, ... )
{
    if ( !fmt )
        return;
    char    msg[ 1024 ];
    va_list ap;
    va_start ( ap, fmt );
    vsnprintf ( msg, sizeof ( msg ), fmt, ap );
    va_end ( ap );

    for ( char* p = msg; *p; ++p )
    {
        if ( *p == '\r' || *p == '\n' )
            *p = ' ';
    }

    time_t    now = time ( nullptr );
    struct tm st;
    localtime_r ( &now, &st );
    const char* lvl_str = ( lvl == SV_LOG_LVL_ERR ) ? "ERROR" : ( ( lvl == SV_LOG_LVL_WARN ) ? "WARN" : "INFO" );
    const char* cat     = ( category && category[ 0 ] ) ? category : "system";

    char line[ 1400 ];
    int  n = snprintf (
        line,
        sizeof ( line ),
        "[%04d-%02d-%02d %02d:%02d:%02d] [%s] [%s] %s\n",
        st.tm_year + 1900,
        st.tm_mon + 1,
        st.tm_mday,
        st.tm_hour,
        st.tm_min,
        st.tm_sec,
        lvl_str,
        cat,
        msg
    );
    if ( n <= 0 )
        return;
    if ( (size_t) n >= sizeof ( line ) )
        n = (int) ( sizeof ( line ) - 1 );

    char dir[ SV_MAX_PATH ], log_path[ SV_MAX_PATH ];
    sv_log_get_dir ( dir, sizeof ( dir ) );
    sv_path_join ( log_path, sizeof ( log_path ), dir, "gamesaver.log" );

    pthread_mutex_lock ( &s_log_lock );

    uint64_t per_file_cap = 2ULL * 1024ULL * 1024ULL;
    uint64_t half_total   = ( (uint64_t) s_log_max_total_mb * 1024ULL * 1024ULL ) / 2ULL;
    if ( half_total < per_file_cap )
        per_file_cap = half_total;
    if ( per_file_cap < 256ULL * 1024ULL )
        per_file_cap = 256ULL * 1024ULL;

    bool        rotated = false;
    struct stat fst;
    if ( stat ( log_path, &fst ) == 0 && S_ISREG ( fst.st_mode ) )
    {
        uint64_t sz          = (uint64_t) fst.st_size;
        bool     day_changed = ( sz > 0 ) && !same_local_day ( fst.st_mtime, &st );
        if ( sz >= per_file_cap || day_changed )
        {
            char arch_name[ 96 ], arch_path[ SV_MAX_PATH ];
            for ( int seq = 0; seq < 100; ++seq )
            {
                if ( seq == 0 )
                {
                    snprintf (
                        arch_name,
                        sizeof ( arch_name ),
                        "gamesaver-%04d-%02d-%02d_%02d%02d%02d.log",
                        st.tm_year + 1900,
                        st.tm_mon + 1,
                        st.tm_mday,
                        st.tm_hour,
                        st.tm_min,
                        st.tm_sec
                    );
                }
                else
                {
                    snprintf (
                        arch_name,
                        sizeof ( arch_name ),
                        "gamesaver-%04d-%02d-%02d_%02d%02d%02d_%d.log",
                        st.tm_year + 1900,
                        st.tm_mon + 1,
                        st.tm_mday,
                        st.tm_hour,
                        st.tm_min,
                        st.tm_sec,
                        seq
                    );
                }
                sv_path_join ( arch_path, sizeof ( arch_path ), dir, arch_name );
                if ( !sv_file_exists ( arch_path ) )
                    break;
            }
            if ( rename ( log_path, arch_path ) == 0 )
            {
                rotated = true;
            }
        }
    }

    if ( rotated || !s_pruned_once )
    {
        prune_logs_locked ( dir );
        s_pruned_once = true;
    }

    int fd = open ( log_path, O_WRONLY | O_CREAT | O_APPEND, 0644 );
    if ( fd >= 0 )
    {
        ssize_t unused = write ( fd, line, (size_t) n );
        (void) unused;
        close ( fd );
    }

    pthread_mutex_unlock ( &s_log_lock );
}

bool sv_log_clear ( void )
{
    char dir[ SV_MAX_PATH ], log_path[ SV_MAX_PATH ];
    sv_log_get_dir ( dir, sizeof ( dir ) );
    sv_path_join ( log_path, sizeof ( log_path ), dir, "gamesaver.log" );

    pthread_mutex_lock ( &s_log_lock );
    DIR* d = opendir ( dir );
    if ( d )
    {
        struct dirent* ent;
        while ( ( ent = readdir ( d ) ) != nullptr )
        {
            if ( strncasecmp ( ent->d_name, "gamesaver-", 10 ) == 0 )
            {
                char full[ SV_MAX_PATH ];
                sv_path_join ( full, sizeof ( full ), dir, ent->d_name );
                unlink ( full );
            }
        }
        closedir ( d );
    }
    int  fd = open ( log_path, O_WRONLY | O_CREAT | O_TRUNC, 0644 );
    bool ok = ( fd >= 0 );
    if ( ok )
        close ( fd );
    pthread_mutex_unlock ( &s_log_lock );
    return ok;
}

char* sv_log_read_tail ( size_t max_bytes )
{
    if ( max_bytes < 1024 )
        max_bytes = 1024;
    char log_path[ SV_MAX_PATH ];
    sv_log_get_path ( log_path, sizeof ( log_path ) );
    int fd = open ( log_path, O_RDONLY );
    if ( fd < 0 )
        return nullptr;

    struct stat st;
    if ( fstat ( fd, &st ) != 0 || st.st_size <= 0 )
    {
        close ( fd );
        return (char*) calloc ( 1, 1 );
    }

    uint64_t total   = (uint64_t) st.st_size;
    uint64_t start   = total > max_bytes ? ( total - max_bytes ) : 0;
    size_t   to_read = (size_t) ( total - start );
    if ( lseek ( fd, (off_t) start, SEEK_SET ) < 0 )
    {
        close ( fd );
        return nullptr;
    }
    char* buf = (char*) malloc ( to_read + 1 );
    if ( !buf )
    {
        close ( fd );
        return nullptr;
    }
    size_t rd_total = 0;
    while ( rd_total < to_read )
    {
        ssize_t r = read ( fd, buf + rd_total, to_read - rd_total );
        if ( r <= 0 )
            break;
        rd_total += (size_t) r;
    }
    close ( fd );
    buf[ rd_total ] = '\0';

    if ( start > 0 )
    {
        char* nl = strchr ( buf, '\n' );
        if ( nl && nl[ 1 ] )
        {
            size_t rem = strlen ( nl + 1 );
            memmove ( buf, nl + 1, rem + 1 );
        }
    }
    return buf;
}
