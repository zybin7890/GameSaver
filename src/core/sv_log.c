#include "sv_log.h"

#include <shlobj.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static SRWLOCK s_log_lock         = SRWLOCK_INIT;
static int     s_log_max_days     = 7;
static int     s_log_max_total_mb = 10;
static bool    s_pruned_once      = false;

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

    // 1. Explicit log dir override (used by tests/tools)
    wchar_t env_log[ SV_MAX_PATH ] = { 0 };
    DWORD   n                      = GetEnvironmentVariableW ( L"GAMESAVER_LOG_DIR", env_log, SV_MAX_PATH );
    if ( n > 0 && n < SV_MAX_PATH )
    {
        sv_wide_to_utf8_buf ( env_log, out_dir, cap );
        sv_path_normalize_win ( out_dir );
        sv_ensure_dir ( out_dir );
        return;
    }

    // 2. Test isolation: if GAMESAVER_APPDATA_DIR is overridden, keep logs under it
    wchar_t env_app[ SV_MAX_PATH ] = { 0 };
    n                              = GetEnvironmentVariableW ( L"GAMESAVER_APPDATA_DIR", env_app, SV_MAX_PATH );
    if ( n > 0 && n < SV_MAX_PATH )
    {
        char app_u8[ SV_MAX_PATH ];
        sv_wide_to_utf8_buf ( env_app, app_u8, sizeof ( app_u8 ) );
        sv_path_join ( out_dir, cap, app_u8, "logs" );
        sv_ensure_dir ( out_dir );
        return;
    }

    // 3. Default production location: ~/GameSaver/logs (%USERPROFILE%\GameSaver\logs)
    wchar_t profile[ SV_MAX_PATH ] = { 0 };
    bool    has_prof               = false;
    if ( SUCCEEDED ( SHGetFolderPathW ( nullptr, CSIDL_PROFILE, nullptr, SHGFP_TYPE_CURRENT, profile ) )
         && profile[ 0 ] )
    {
        has_prof = true;
    }
    else
    {
        DWORD pn = GetEnvironmentVariableW ( L"USERPROFILE", profile, SV_MAX_PATH );
        if ( pn > 0 && pn < SV_MAX_PATH )
            has_prof = true;
    }
    if ( has_prof )
    {
        char prof_u8[ SV_MAX_PATH ], gs_dir[ SV_MAX_PATH ];
        sv_wide_to_utf8_buf ( profile, prof_u8, sizeof ( prof_u8 ) );
        sv_path_join ( gs_dir, sizeof ( gs_dir ), prof_u8, "GameSaver" );
        sv_path_join ( out_dir, cap, gs_dir, "logs" );
        sv_ensure_dir ( out_dir );
        return;
    }

    char appdata[ SV_MAX_PATH ];
    sv_get_appdata_dir ( appdata, sizeof ( appdata ) );
    sv_path_join ( out_dir, cap, appdata, "logs" );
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
    AcquireSRWLockExclusive ( &s_log_lock );
    s_log_max_days     = clamp_int ( max_days, 1, 90 );
    s_log_max_total_mb = clamp_int ( max_total_mb, 1, 100 );
    ReleaseSRWLockExclusive ( &s_log_lock );
}

void sv_log_get_retention ( int* out_max_days, int* out_max_total_mb )
{
    AcquireSRWLockShared ( &s_log_lock );
    if ( out_max_days )
        *out_max_days = s_log_max_days;
    if ( out_max_total_mb )
        *out_max_total_mb = s_log_max_total_mb;
    ReleaseSRWLockShared ( &s_log_lock );
}

typedef struct LogFileEntry
{
    char     path[ SV_MAX_PATH ];
    uint64_t size;
    uint64_t mtime_100ns;
    bool     is_active;
} LogFileEntry;

static int cmp_log_entry_oldest ( const void* a, const void* b )
{
    const LogFileEntry* ea = (const LogFileEntry*) a;
    const LogFileEntry* eb = (const LogFileEntry*) b;
    if ( ea->mtime_100ns < eb->mtime_100ns )
        return -1;
    if ( ea->mtime_100ns > eb->mtime_100ns )
        return 1;
    return sv_strcasecmp ( ea->path, eb->path );
}

static uint64_t ft_to_u64 ( const FILETIME* ft )
{
    return ( (uint64_t) ft->dwHighDateTime << 32 ) | (uint64_t) ft->dwLowDateTime;
}

static void prune_logs_locked ( const char* dir )
{
    if ( !dir || !dir[ 0 ] )
        return;
    char pat[ SV_MAX_PATH ];
    sv_path_join ( pat, sizeof ( pat ), dir, "gamesaver*.log" );
    wchar_t* wpat = sv_utf8_to_wide ( pat );
    if ( !wpat )
        return;

    LogFileEntry* entries = nullptr;
    size_t        count = 0, cap = 0;

    WIN32_FIND_DATAW fd;
    HANDLE           h = FindFirstFileW ( wpat, &fd );
    free ( wpat );
    if ( h == INVALID_HANDLE_VALUE )
        return;

    do
    {
        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
            continue;
        char name[ SV_MAX_NAME ];
        sv_wide_to_utf8_buf ( fd.cFileName, name, sizeof ( name ) );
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
        sv_path_join ( e->path, sizeof ( e->path ), dir, name );
        e->size        = ( (uint64_t) fd.nFileSizeHigh << 32 ) | (uint64_t) fd.nFileSizeLow;
        e->mtime_100ns = ft_to_u64 ( &fd.ftLastWriteTime );
        e->is_active   = ( sv_strcasecmp ( name, "gamesaver.log" ) == 0 );
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );

    if ( count == 0 )
    {
        free ( entries );
        return;
    }

    FILETIME now_ft;
    GetSystemTimeAsFileTime ( &now_ft );
    uint64_t now_100ns       = ft_to_u64 ( &now_ft );
    uint64_t max_age_100ns   = (uint64_t) s_log_max_days * 86400ULL * 10000000ULL;
    uint64_t max_total_bytes = (uint64_t) s_log_max_total_mb * 1024ULL * 1024ULL;

    // Pass 1: Delete archived log files older than max_days
    uint64_t total_bytes = 0;
    for ( size_t i = 0; i < count; ++i )
    {
        if ( !entries[ i ].is_active && now_100ns > entries[ i ].mtime_100ns
             && ( now_100ns - entries[ i ].mtime_100ns ) > max_age_100ns )
        {
            wchar_t* wp = sv_utf8_to_wide ( entries[ i ].path );
            if ( wp )
            {
                DeleteFileW ( wp );
                free ( wp );
            }
            entries[ i ].size      = 0;
            entries[ i ].path[ 0 ] = '\0';
        }
        else
        {
            total_bytes += entries[ i ].size;
        }
    }

    // Pass 2: Enforce total volume cap by deleting oldest archived logs first
    if ( total_bytes > max_total_bytes )
    {
        qsort ( entries, count, sizeof ( LogFileEntry ), cmp_log_entry_oldest );
        for ( size_t i = 0; i < count && total_bytes > max_total_bytes; ++i )
        {
            if ( !entries[ i ].path[ 0 ] || entries[ i ].is_active )
                continue;
            wchar_t* wp = sv_utf8_to_wide ( entries[ i ].path );
            if ( wp )
            {
                if ( DeleteFileW ( wp ) )
                {
                    total_bytes = ( total_bytes >= entries[ i ].size ) ? ( total_bytes - entries[ i ].size ) : 0;
                }
                free ( wp );
            }
        }
    }
    free ( entries );
}

void sv_log_prune_now ( void )
{
    char dir[ SV_MAX_PATH ];
    sv_log_get_dir ( dir, sizeof ( dir ) );
    AcquireSRWLockExclusive ( &s_log_lock );
    prune_logs_locked ( dir );
    s_pruned_once = true;
    ReleaseSRWLockExclusive ( &s_log_lock );
}

static bool filetime_same_local_day ( const FILETIME* ft, const SYSTEMTIME* today_local )
{
    FILETIME   lft;
    SYSTEMTIME st;
    if ( !FileTimeToLocalFileTime ( ft, &lft ) )
        return true;
    if ( !FileTimeToSystemTime ( &lft, &st ) )
        return true;
    return st.wYear == today_local->wYear && st.wMonth == today_local->wMonth && st.wDay == today_local->wDay;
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

    SYSTEMTIME st;
    GetLocalTime ( &st );
    const char* lvl_str = ( lvl == SV_LOG_LVL_ERR ) ? "ERROR" : ( ( lvl == SV_LOG_LVL_WARN ) ? "WARN" : "INFO" );
    const char* cat     = ( category && category[ 0 ] ) ? category : "系统";

    char line[ 1400 ];
    int  n = snprintf (
        line,
        sizeof ( line ),
        "[%04d-%02d-%02d %02d:%02d:%02d] [%s] [%s] %s\r\n",
        st.wYear,
        st.wMonth,
        st.wDay,
        st.wHour,
        st.wMinute,
        st.wSecond,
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
    wchar_t* wp = sv_utf8_to_wide ( log_path );
    if ( !wp )
        return;

    AcquireSRWLockExclusive ( &s_log_lock );

    uint64_t per_file_cap = 2ULL * 1024ULL * 1024ULL;
    uint64_t half_total   = ( (uint64_t) s_log_max_total_mb * 1024ULL * 1024ULL ) / 2ULL;
    if ( half_total < per_file_cap )
        per_file_cap = half_total;
    if ( per_file_cap < 256ULL * 1024ULL )
        per_file_cap = 256ULL * 1024ULL;

    bool                      rotated = false;
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if ( GetFileAttributesExW ( wp, GetFileExInfoStandard, &fad ) )
    {
        uint64_t sz          = ( (uint64_t) fad.nFileSizeHigh << 32 ) | fad.nFileSizeLow;
        bool     day_changed = ( sz > 0 ) && !filetime_same_local_day ( &fad.ftLastWriteTime, &st );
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
                        st.wYear,
                        st.wMonth,
                        st.wDay,
                        st.wHour,
                        st.wMinute,
                        st.wSecond
                    );
                }
                else
                {
                    snprintf (
                        arch_name,
                        sizeof ( arch_name ),
                        "gamesaver-%04d-%02d-%02d_%02d%02d%02d_%d.log",
                        st.wYear,
                        st.wMonth,
                        st.wDay,
                        st.wHour,
                        st.wMinute,
                        st.wSecond,
                        seq
                    );
                }
                sv_path_join ( arch_path, sizeof ( arch_path ), dir, arch_name );
                if ( !sv_file_exists ( arch_path ) )
                    break;
            }
            wchar_t* wa = sv_utf8_to_wide ( arch_path );
            if ( wa )
            {
                if ( MoveFileExW ( wp, wa, MOVEFILE_REPLACE_EXISTING ) )
                {
                    rotated = true;
                }
                free ( wa );
            }
        }
    }

    if ( rotated || !s_pruned_once )
    {
        prune_logs_locked ( dir );
        s_pruned_once = true;
    }

    HANDLE h = CreateFileW (
        wp,
        FILE_APPEND_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if ( h != INVALID_HANDLE_VALUE )
    {
        DWORD wr = 0;
        WriteFile ( h, line, (DWORD) n, &wr, nullptr );
        CloseHandle ( h );
    }

    ReleaseSRWLockExclusive ( &s_log_lock );
    free ( wp );
}

bool sv_log_clear ( void )
{
    char dir[ SV_MAX_PATH ], log_path[ SV_MAX_PATH ];
    sv_log_get_dir ( dir, sizeof ( dir ) );
    sv_path_join ( log_path, sizeof ( log_path ), dir, "gamesaver.log" );
    wchar_t* wp = sv_utf8_to_wide ( log_path );
    if ( !wp )
        return false;

    AcquireSRWLockExclusive ( &s_log_lock );
    // Delete rotated archives
    char pat[ SV_MAX_PATH ];
    sv_path_join ( pat, sizeof ( pat ), dir, "gamesaver-*.log" );
    wchar_t* wpat = sv_utf8_to_wide ( pat );
    if ( wpat )
    {
        WIN32_FIND_DATAW fd;
        HANDLE           fh = FindFirstFileW ( wpat, &fd );
        free ( wpat );
        if ( fh != INVALID_HANDLE_VALUE )
        {
            do
            {
                if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
                    continue;
                char name[ SV_MAX_NAME ], full[ SV_MAX_PATH ];
                sv_wide_to_utf8_buf ( fd.cFileName, name, sizeof ( name ) );
                sv_path_join ( full, sizeof ( full ), dir, name );
                wchar_t* wf = sv_utf8_to_wide ( full );
                if ( wf )
                {
                    DeleteFileW ( wf );
                    free ( wf );
                }
            }
            while ( FindNextFileW ( fh, &fd ) );
            FindClose ( fh );
        }
    }
    HANDLE h = CreateFileW (
        wp,
        GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    bool ok = ( h != INVALID_HANDLE_VALUE );
    if ( ok )
        CloseHandle ( h );
    ReleaseSRWLockExclusive ( &s_log_lock );
    free ( wp );
    return ok;
}

char* sv_log_read_tail ( size_t max_bytes )
{
    if ( max_bytes < 1024 )
        max_bytes = 1024;
    char log_path[ SV_MAX_PATH ];
    sv_log_get_path ( log_path, sizeof ( log_path ) );
    wchar_t* wp = sv_utf8_to_wide ( log_path );
    if ( !wp )
        return nullptr;

    HANDLE h = CreateFileW (
        wp,
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    free ( wp );
    if ( h == INVALID_HANDLE_VALUE )
        return nullptr;

    LARGE_INTEGER li;
    if ( !GetFileSizeEx ( h, &li ) || li.QuadPart <= 0 )
    {
        CloseHandle ( h );
        char* empty = (char*) calloc ( 1, 1 );
        return empty;
    }

    uint64_t total   = (uint64_t) li.QuadPart;
    uint64_t start   = total > max_bytes ? ( total - max_bytes ) : 0;
    size_t   to_read = (size_t) ( total - start );

    LARGE_INTEGER ofs = { .QuadPart = (LONGLONG) start };
    SetFilePointerEx ( h, ofs, nullptr, FILE_BEGIN );

    char* buf = (char*) malloc ( to_read + 1 );
    if ( !buf )
    {
        CloseHandle ( h );
        return nullptr;
    }
    DWORD rd = 0;
    if ( !ReadFile ( h, buf, (DWORD) to_read, &rd, nullptr ) )
    {
        free ( buf );
        CloseHandle ( h );
        return nullptr;
    }
    CloseHandle ( h );
    buf[ rd ] = '\0';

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
