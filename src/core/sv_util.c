#include "sv_types.h"

// clang-format off
#include <bcrypt.h>
#include <shlobj.h>
#include <wincrypt.h>
// clang-format on

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

HANDLE sv_acquire_work_slot ( const char* operation, int limit )
{
    HANDLE slots[ 16 ] = { 0 }, acquired = nullptr;
    DWORD  count = (DWORD) ( limit < 1 ? 1 : ( limit > 16 ? 16 : limit ) );
    /* These slot mutexes are machine-wide so the GUI and the agent never exceed
       the configured cloud concurrency together. Tests point the namespace at a
       private name so a live instance sleeping through a long cloud operation
       cannot block the test suite forever. */
    char        slot_ns_buf[ 128 ];
    const char* slot_ns = "Local\\GameSaver";
    if ( GetEnvironmentVariableA ( "GAMESAVER_SLOT_NAMESPACE", slot_ns_buf, sizeof ( slot_ns_buf ) ) > 0 )
        slot_ns = slot_ns_buf;
    for ( DWORD i = 0; i < count; ++i )
    {
        char name[ 192 ];
        int  len = snprintf ( name, sizeof ( name ), "%s.%s.%lu", slot_ns, operation, (unsigned long) i );
        if ( len < 0 || (size_t) len >= sizeof ( name ) )
            break;
        slots[ i ] = CreateMutexA ( nullptr, FALSE, name );
        if ( !slots[ i ] )
            break;
    }
    if ( slots[ count - 1 ] )
    {
        DWORD result = WaitForMultipleObjects ( count, slots, FALSE, INFINITE );
        if ( result >= WAIT_ABANDONED_0 && result < WAIT_ABANDONED_0 + count )
            result -= WAIT_ABANDONED_0;
        if ( result < count )
            acquired = slots[ result ];
    }
    for ( DWORD i = 0; i < count; ++i )
    {
        if ( slots[ i ] && slots[ i ] != acquired )
            CloseHandle ( slots[ i ] );
    }
    return acquired;
}

void sv_release_work_slot ( HANDLE slot )
{
    ReleaseMutex ( slot );
    CloseHandle ( slot );
}

void sv_strlist_init ( SvStrList* list )
{
    if ( !list )
        return;
    list->items = nullptr;
    list->count = 0;
    list->cap   = 0;
}

void sv_strlist_free ( SvStrList* list )
{
    if ( !list )
        return;
    for ( size_t i = 0; i < list->count; ++i )
    {
        free ( list->items[ i ] );
    }
    free ( list->items );
    list->items = nullptr;
    list->count = 0;
    list->cap   = 0;
}

bool sv_strlist_push ( SvStrList* list, const char* s )
{
    if ( !list || !s )
        return false;
    if ( list->count == list->cap )
    {
        size_t next_cap = list->cap == 0 ? 8 : list->cap * 2;
        char** next     = (char**) realloc ( list->items, next_cap * sizeof ( char* ) );
        if ( !next )
            return false;
        list->items = next;
        list->cap   = next_cap;
    }
    size_t len  = strlen ( s );
    char*  copy = (char*) malloc ( len + 1 );
    if ( !copy )
        return false;
    memcpy ( copy, s, len + 1 );
    list->items[ list->count++ ] = copy;
    return true;
}

bool sv_strlist_contains_ci ( const SvStrList* list, const char* s )
{
    if ( !list || !s )
        return false;
    for ( size_t i = 0; i < list->count; ++i )
    {
        if ( sv_strcasecmp ( list->items[ i ], s ) == 0 )
            return true;
    }
    return false;
}

bool sv_strlist_push_unique_ci ( SvStrList* list, const char* s )
{
    if ( !list || !s || !s[ 0 ] )
        return false;
    if ( sv_strlist_contains_ci ( list, s ) )
        return true;
    return sv_strlist_push ( list, s );
}

wchar_t* sv_utf8_to_wide ( const char* utf8 )
{
    if ( !utf8 )
        return nullptr;
    int len = MultiByteToWideChar ( CP_UTF8, 0, utf8, -1, nullptr, 0 );
    if ( len <= 0 )
    {
        wchar_t* empty = (wchar_t*) calloc ( 1, sizeof ( wchar_t ) );
        return empty;
    }
    wchar_t* w = (wchar_t*) malloc ( (size_t) len * sizeof ( wchar_t ) );
    if ( !w )
        return nullptr;
    MultiByteToWideChar ( CP_UTF8, 0, utf8, -1, w, len );
    return w;
}

char* sv_wide_to_utf8 ( const wchar_t* wide )
{
    if ( !wide )
        return nullptr;
    int len = WideCharToMultiByte ( CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr );
    if ( len <= 0 )
    {
        char* empty = (char*) calloc ( 1, 1 );
        return empty;
    }
    char* u = (char*) malloc ( (size_t) len );
    if ( !u )
        return nullptr;
    WideCharToMultiByte ( CP_UTF8, 0, wide, -1, u, len, nullptr, nullptr );
    return u;
}

void sv_utf8_to_wide_buf ( const char* utf8, wchar_t* out, size_t out_cch )
{
    if ( !out || out_cch == 0 )
        return;
    out[ 0 ] = L'\0';
    if ( !utf8 || !utf8[ 0 ] )
        return;
    MultiByteToWideChar ( CP_UTF8, 0, utf8, -1, out, (int) out_cch );
    out[ out_cch - 1 ] = L'\0';
}

void sv_wide_to_utf8_buf ( const wchar_t* wide, char* out, size_t out_cap )
{
    if ( !out || out_cap == 0 )
        return;
    out[ 0 ] = '\0';
    if ( !wide || !wide[ 0 ] )
        return;
    WideCharToMultiByte ( CP_UTF8, 0, wide, -1, out, (int) out_cap, nullptr, nullptr );
    out[ out_cap - 1 ] = '\0';
}

void sv_strlcpy ( char* dst, const char* src, size_t cap )
{
    if ( !dst || cap == 0 )
        return;
    if ( !src )
    {
        dst[ 0 ] = '\0';
        return;
    }
    size_t len = strlen ( src );
    if ( len >= cap )
        len = cap - 1;
    memcpy ( dst, src, len );
    dst[ len ] = '\0';
}

int sv_strcasecmp ( const char* a, const char* b )
{
    if ( !a && !b )
        return 0;
    if ( !a )
        return -1;
    if ( !b )
        return 1;
    while ( *a && *b )
    {
        unsigned char ca = (unsigned char) tolower ( (unsigned char) *a );
        unsigned char cb = (unsigned char) tolower ( (unsigned char) *b );
        if ( ca != cb )
            return (int) ca - (int) cb;
        ++a;
        ++b;
    }
    return (int) (unsigned char) tolower ( (unsigned char) *a ) - (int) (unsigned char) tolower ( (unsigned char) *b );
}

int sv_strncasecmp ( const char* a, const char* b, size_t n )
{
    if ( n == 0 )
        return 0;
    if ( !a && !b )
        return 0;
    if ( !a )
        return -1;
    if ( !b )
        return 1;
    for ( size_t i = 0; i < n; ++i )
    {
        unsigned char ca = (unsigned char) tolower ( (unsigned char) a[ i ] );
        unsigned char cb = (unsigned char) tolower ( (unsigned char) b[ i ] );
        if ( ca != cb || ca == 0 )
            return (int) ca - (int) cb;
    }
    return 0;
}

const char* sv_strcasestr ( const char* haystack, const char* needle )
{
    if ( !haystack || !needle )
        return nullptr;
    if ( !needle[ 0 ] )
        return haystack;
    size_t nlen = strlen ( needle );
    for ( const char* p = haystack; *p; ++p )
    {
        if ( sv_strncasecmp ( p, needle, nlen ) == 0 )
            return p;
    }
    return nullptr;
}

void sv_path_normalize_win ( char* path )
{
    if ( !path )
        return;
    for ( char* p = path; *p; ++p )
    {
        if ( *p == '/' )
            *p = '\\';
    }
    // Collapse duplicate backslashes except leading UNC "\\"
    size_t len = strlen ( path );
    size_t w   = 0;
    for ( size_t r = 0; r < len; ++r )
    {
        if ( path[ r ] == '\\' && r > 0 && path[ r - 1 ] == '\\' && !( r == 1 ) )
        {
            continue;
        }
        path[ w++ ] = path[ r ];
    }
    path[ w ] = '\0';
    while ( w > 3 && path[ w - 1 ] == '\\' )
    {
        path[ --w ] = '\0';
    }
}

void sv_path_join ( char* out, size_t cap, const char* a, const char* b )
{
    if ( !out || cap == 0 )
        return;
    if ( !a || !a[ 0 ] )
    {
        sv_strlcpy ( out, b ? b : "", cap );
        sv_path_normalize_win ( out );
        return;
    }
    if ( !b || !b[ 0 ] )
    {
        sv_strlcpy ( out, a, cap );
        sv_path_normalize_win ( out );
        return;
    }
    size_t alen  = strlen ( a );
    bool   a_sep = ( alen > 0 && ( a[ alen - 1 ] == '\\' || a[ alen - 1 ] == '/' ) );
    bool   b_sep = ( b[ 0 ] == '\\' || b[ 0 ] == '/' );
    if ( a_sep && b_sep )
    {
        snprintf ( out, cap, "%s%s", a, b + 1 );
    }
    else if ( !a_sep && !b_sep )
    {
        snprintf ( out, cap, "%s\\%s", a, b );
    }
    else
    {
        snprintf ( out, cap, "%s%s", a, b );
    }
    sv_path_normalize_win ( out );
}

void sv_path_dirname ( char* out, size_t cap, const char* path )
{
    sv_strlcpy ( out, path ? path : "", cap );
    sv_path_normalize_win ( out );
    char* slash = strrchr ( out, '\\' );
    if ( !slash )
    {
        out[ 0 ] = '\0';
        return;
    }
    if ( slash == out + 2 && out[ 1 ] == ':' )
    {
        slash[ 1 ] = '\0';
    }
    else
    {
        *slash = '\0';
    }
}

const char* sv_path_basename ( const char* path )
{
    if ( !path )
        return "";
    const char* s1 = strrchr ( path, '\\' );
    const char* s2 = strrchr ( path, '/' );
    const char* s  = s1 > s2 ? s1 : s2;
    return s ? s + 1 : path;
}

bool sv_file_exists ( const char* path )
{
    if ( !path || !path[ 0 ] )
        return false;
    wchar_t* w = sv_utf8_to_wide ( path );
    if ( !w )
        return false;
    DWORD attr = GetFileAttributesW ( w );
    free ( w );
    return ( attr != INVALID_FILE_ATTRIBUTES ) && !( attr & FILE_ATTRIBUTE_DIRECTORY );
}

bool sv_dir_exists ( const char* path )
{
    if ( !path || !path[ 0 ] )
        return false;
    wchar_t* w = sv_utf8_to_wide ( path );
    if ( !w )
        return false;
    DWORD attr = GetFileAttributesW ( w );
    free ( w );
    return ( attr != INVALID_FILE_ATTRIBUTES ) && ( attr & FILE_ATTRIBUTE_DIRECTORY );
}

bool sv_path_exists ( const char* path )
{
    if ( !path || !path[ 0 ] )
        return false;
    wchar_t* w = sv_utf8_to_wide ( path );
    if ( !w )
        return false;
    DWORD attr = GetFileAttributesW ( w );
    free ( w );
    return attr != INVALID_FILE_ATTRIBUTES;
}

bool sv_ensure_dir ( const char* path )
{
    if ( !path || !path[ 0 ] )
        return false;
    char tmp[ SV_MAX_PATH ];
    sv_strlcpy ( tmp, path, sizeof ( tmp ) );
    sv_path_normalize_win ( tmp );

    size_t len = strlen ( tmp );
    for ( size_t i = 0; i < len; ++i )
    {
        if ( tmp[ i ] == '\\' )
        {
            if ( i == 0 || ( i == 2 && tmp[ 1 ] == ':' ) )
                continue;
            if ( i == 1 && tmp[ 0 ] == '\\' )
                continue;
            tmp[ i ]   = '\0';
            wchar_t* w = sv_utf8_to_wide ( tmp );
            if ( w )
            {
                CreateDirectoryW ( w, nullptr );
                free ( w );
            }
            tmp[ i ] = '\\';
        }
    }
    wchar_t* wfinal = sv_utf8_to_wide ( tmp );
    if ( !wfinal )
        return false;
    BOOL  ok  = CreateDirectoryW ( wfinal, nullptr );
    DWORD err = GetLastError ();
    free ( wfinal );
    return ok || err == ERROR_ALREADY_EXISTS || sv_dir_exists ( tmp );
}

static void clear_readonly_w ( const wchar_t* wpath, DWORD attr )
{
    if ( attr != INVALID_FILE_ATTRIBUTES && ( attr & FILE_ATTRIBUTE_READONLY ) )
    {
        SetFileAttributesW ( wpath, attr & ~FILE_ATTRIBUTE_READONLY );
    }
}

static bool ensure_writable_w ( const wchar_t* wpath )
{
    DWORD attr = GetFileAttributesW ( wpath );
    if ( attr == INVALID_FILE_ATTRIBUTES )
        return true;
    clear_readonly_w ( wpath, attr );
    if ( !( attr & FILE_ATTRIBUTE_DIRECTORY ) )
        return true;

    wchar_t pattern[ SV_MAX_PATH ];
    _snwprintf ( pattern, SV_MAX_PATH, L"%ls\\*", wpath );
    WIN32_FIND_DATAW fd;
    HANDLE           h = FindFirstFileW ( pattern, &fd );
    if ( h == INVALID_HANDLE_VALUE )
        return true;
    do
    {
        if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
            continue;
        wchar_t child[ SV_MAX_PATH ];
        _snwprintf ( child, SV_MAX_PATH, L"%ls\\%ls", wpath, fd.cFileName );
        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
        {
            ensure_writable_w ( child );
        }
        else
        {
            clear_readonly_w ( child, fd.dwFileAttributes );
        }
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );
    return true;
}

bool sv_ensure_writable_tree ( const char* path )
{
    if ( !path || !path[ 0 ] )
        return false;
    wchar_t* w = sv_utf8_to_wide ( path );
    if ( !w )
        return false;
    bool ok = ensure_writable_w ( w );
    free ( w );
    return ok;
}

static wchar_t* alloc_long_win_path_w ( const wchar_t* wpath )
{
    if ( !wpath )
        return nullptr;
    size_t len    = wcslen ( wpath );
    bool   is_unc = ( len >= 2 && wpath[ 0 ] == L'\\' && wpath[ 1 ] == L'\\' );
    if ( len < 248
         || ( len >= 4 && wpath[ 0 ] == L'\\' && wpath[ 1 ] == L'\\' && wpath[ 2 ] == L'?' && wpath[ 3 ] == L'\\' ) )
    {
        wchar_t* copy = (wchar_t*) malloc ( ( len + 1 ) * sizeof ( wchar_t ) );
        if ( copy )
            wcscpy ( copy, wpath );
        return copy;
    }
    if ( is_unc )
    {
        size_t   cap = len + 8;
        wchar_t* lp  = (wchar_t*) malloc ( cap * sizeof ( wchar_t ) );
        if ( lp )
            _snwprintf ( lp, cap, L"\\\\?\\UNC\\%ls", wpath + 2 );
        return lp;
    }
    size_t   cap = len + 6;
    wchar_t* lp  = (wchar_t*) malloc ( cap * sizeof ( wchar_t ) );
    if ( lp )
        _snwprintf ( lp, cap, L"\\\\?\\%ls", wpath );
    return lp;
}

static bool copy_file_robust_w ( const wchar_t* ws_raw, const wchar_t* wd_raw )
{
    wchar_t* ws = alloc_long_win_path_w ( ws_raw );
    wchar_t* wd = alloc_long_win_path_w ( wd_raw );
    if ( !ws || !wd )
    {
        free ( ws );
        free ( wd );
        SetLastError ( ERROR_NOT_ENOUGH_MEMORY );
        return false;
    }
    DWORD dattr = GetFileAttributesW ( wd );
    clear_readonly_w ( wd, dattr );
    BOOL  ok    = CopyFileExW ( ws, wd, nullptr, nullptr, nullptr, COPY_FILE_ALLOW_DECRYPTED_DESTINATION );
    DWORD error = ok ? ERROR_SUCCESS : GetLastError ();
    if ( !ok )
    {
        HANDLE hs = CreateFileW (
            ws,
            GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,
            OPEN_EXISTING,
            FILE_FLAG_SEQUENTIAL_SCAN,
            nullptr
        );
        if ( hs == INVALID_HANDLE_VALUE )
        {
            error = GetLastError ();
        }
        else
        {
            HANDLE hd = CreateFileW ( wd, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr );
            if ( hd == INVALID_HANDLE_VALUE )
            {
                error = GetLastError ();
            }
            else
            {
                uint8_t* buf = (uint8_t*) malloc ( 262144 );
                if ( !buf )
                {
                    error = ERROR_NOT_ENOUGH_MEMORY;
                }
                else
                {
                    DWORD rd = 0;
                    for ( ;; )
                    {
                        if ( !ReadFile ( hs, buf, 262144, &rd, nullptr ) )
                        {
                            error = GetLastError ();
                            break;
                        }
                        if ( rd == 0 )
                        {
                            ok = TRUE;
                            break;
                        }
                        DWORD wr = 0;
                        if ( !WriteFile ( hd, buf, rd, &wr, nullptr ) )
                        {
                            error = GetLastError ();
                            break;
                        }
                        if ( wr != rd )
                        {
                            error = ERROR_WRITE_FAULT;
                            break;
                        }
                    }
                    if ( ok )
                    {
                        FILETIME ct = { 0 }, at = { 0 }, wt = { 0 };
                        if ( GetFileTime ( hs, &ct, &at, &wt ) )
                            SetFileTime ( hd, &ct, &at, &wt );
                    }
                    free ( buf );
                }
                CloseHandle ( hd );
                if ( !ok )
                    DeleteFileW ( wd );
            }
            CloseHandle ( hs );
        }
    }
    free ( ws );
    free ( wd );
    if ( !ok )
        SetLastError ( error );
    return ok != FALSE;
}

static bool is_ignorable_lock_file_w ( const wchar_t* fname )
{
    if ( !fname )
        return false;
    const wchar_t* dot = wcsrchr ( fname, L'.' );
    if ( dot && _wcsicmp ( dot, L".lock" ) == 0 )
        return true;
    return _wcsicmp ( fname, L"LOCK" ) == 0;
}

bool sv_copy_file ( const char* src, const char* dst )
{
    char parent[ SV_MAX_PATH ];
    sv_path_dirname ( parent, sizeof ( parent ), dst );
    if ( parent[ 0 ] )
        sv_ensure_dir ( parent );
    wchar_t* ws = sv_utf8_to_wide ( src );
    wchar_t* wd = sv_utf8_to_wide ( dst );
    if ( !ws || !wd )
    {
        free ( ws );
        free ( wd );
        return false;
    }
    bool ok = copy_file_robust_w ( ws, wd );
    free ( ws );
    free ( wd );
    return ok;
}

static bool copy_tree_w ( const wchar_t* src, const wchar_t* dst )
{
    wchar_t* wsrc_lp = alloc_long_win_path_w ( src );
    wchar_t* wdst_lp = alloc_long_win_path_w ( dst );
    if ( !wsrc_lp || !wdst_lp )
    {
        free ( wsrc_lp );
        free ( wdst_lp );
        SetLastError ( ERROR_NOT_ENOUGH_MEMORY );
        return false;
    }
    if ( !CreateDirectoryW ( wdst_lp, nullptr ) && GetLastError () != ERROR_ALREADY_EXISTS )
    {
        DWORD error = GetLastError ();
        free ( wsrc_lp );
        free ( wdst_lp );
        SetLastError ( error );
        return false;
    }
    size_t   pat_cap = ( wsrc_lp ? wcslen ( wsrc_lp ) : wcslen ( src ) ) + 4;
    wchar_t* pattern = (wchar_t*) malloc ( pat_cap * sizeof ( wchar_t ) );
    if ( !pattern )
    {
        free ( wsrc_lp );
        free ( wdst_lp );
        SetLastError ( ERROR_NOT_ENOUGH_MEMORY );
        return false;
    }
    _snwprintf ( pattern, pat_cap, L"%ls\\*", wsrc_lp ? wsrc_lp : src );
    free ( wsrc_lp );
    free ( wdst_lp );

    WIN32_FIND_DATAW fd;
    HANDLE           h = FindFirstFileW ( pattern, &fd );
    free ( pattern );
    if ( h == INVALID_HANDLE_VALUE )
        return GetLastError () == ERROR_FILE_NOT_FOUND;

    DWORD error = ERROR_SUCCESS;
    do
    {
        if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
            continue;
        size_t   s_cap   = wcslen ( src ) + wcslen ( fd.cFileName ) + 4;
        size_t   d_cap   = wcslen ( dst ) + wcslen ( fd.cFileName ) + 4;
        wchar_t* s_child = (wchar_t*) malloc ( s_cap * sizeof ( wchar_t ) );
        wchar_t* d_child = (wchar_t*) malloc ( d_cap * sizeof ( wchar_t ) );
        if ( !s_child || !d_child )
        {
            free ( s_child );
            free ( d_child );
            error = ERROR_NOT_ENOUGH_MEMORY;
            break;
        }
        _snwprintf ( s_child, s_cap, L"%ls\\%ls", src, fd.cFileName );
        _snwprintf ( d_child, d_cap, L"%ls\\%ls", dst, fd.cFileName );
        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
        {
            if ( !copy_tree_w ( s_child, d_child ) )
                error = GetLastError ();
        }
        else
        {
            if ( !copy_file_robust_w ( s_child, d_child ) )
            {
                DWORD cause = GetLastError ();
                if ( !is_ignorable_lock_file_w ( fd.cFileName ) )
                    error = cause;
            }
        }
        free ( s_child );
        free ( d_child );
        if ( error != ERROR_SUCCESS )
            break;
    }
    while ( FindNextFileW ( h, &fd ) );
    if ( error == ERROR_SUCCESS && GetLastError () != ERROR_NO_MORE_FILES )
        error = GetLastError ();
    FindClose ( h );
    if ( error != ERROR_SUCCESS )
        SetLastError ( error );
    return error == ERROR_SUCCESS;
}

bool sv_copy_tree ( const char* src_dir, const char* dst_dir )
{
    if ( !sv_dir_exists ( src_dir ) )
        return false;
    sv_ensure_dir ( dst_dir );
    wchar_t* ws = sv_utf8_to_wide ( src_dir );
    wchar_t* wd = sv_utf8_to_wide ( dst_dir );
    if ( !ws || !wd )
    {
        free ( ws );
        free ( wd );
        return false;
    }
    bool ok = copy_tree_w ( ws, wd );
    free ( ws );
    free ( wd );
    return ok;
}

static bool remove_tree_w ( const wchar_t* wpath )
{
    DWORD attr = GetFileAttributesW ( wpath );
    if ( attr == INVALID_FILE_ATTRIBUTES )
        return true;
    clear_readonly_w ( wpath, attr );
    if ( !( attr & FILE_ATTRIBUTE_DIRECTORY ) )
    {
        return DeleteFileW ( wpath ) != FALSE;
    }
    wchar_t pattern[ SV_MAX_PATH ];
    _snwprintf ( pattern, SV_MAX_PATH, L"%ls\\*", wpath );
    WIN32_FIND_DATAW fd;
    HANDLE           h = FindFirstFileW ( pattern, &fd );
    if ( h != INVALID_HANDLE_VALUE )
    {
        do
        {
            if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
                continue;
            wchar_t child[ SV_MAX_PATH ];
            _snwprintf ( child, SV_MAX_PATH, L"%ls\\%ls", wpath, fd.cFileName );
            remove_tree_w ( child );
        }
        while ( FindNextFileW ( h, &fd ) );
        FindClose ( h );
    }
    return RemoveDirectoryW ( wpath ) != FALSE;
}

bool sv_remove_tree ( const char* path )
{
    if ( !path || !path[ 0 ] )
        return false;
    wchar_t* w = sv_utf8_to_wide ( path );
    if ( !w )
        return false;
    bool ok = remove_tree_w ( w );
    free ( w );
    return ok;
}

static uint64_t filetime_to_unix_ms ( FILETIME ft )
{
    ULARGE_INTEGER uli;
    uli.LowPart               = ft.dwLowDateTime;
    uli.HighPart              = ft.dwHighDateTime;
    const uint64_t epoch_diff = 116444736000000000ULL;
    if ( uli.QuadPart < epoch_diff )
        return 0;
    return ( uli.QuadPart - epoch_diff ) / 10000ULL;
}

static void walk_stats_w (
    const wchar_t* wpath,
    bool           ignore_backup_info,
    uint64_t*      size,
    uint64_t*      mtime_ms,
    uint64_t*      files
)
{
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if ( !GetFileAttributesExW ( wpath, GetFileExInfoStandard, &fad ) )
        return;
    if ( !( fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) )
    {
        uint64_t fsz = ( (uint64_t) fad.nFileSizeHigh << 32 ) | fad.nFileSizeLow;
        uint64_t fmt = filetime_to_unix_ms ( fad.ftLastWriteTime );
        *size += fsz;
        if ( fmt > *mtime_ms )
            *mtime_ms = fmt;
        *files += 1;
        return;
    }
    wchar_t pattern[ SV_MAX_PATH ];
    _snwprintf ( pattern, SV_MAX_PATH, L"%ls\\*", wpath );
    WIN32_FIND_DATAW fd;
    HANDLE           h = FindFirstFileW ( pattern, &fd );
    if ( h == INVALID_HANDLE_VALUE )
        return;
    do
    {
        if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
            continue;
        if ( ignore_backup_info && _wcsicmp ( fd.cFileName, L"backup_info.json" ) == 0 )
            continue;
        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
        {
            wchar_t child[ SV_MAX_PATH ];
            _snwprintf ( child, SV_MAX_PATH, L"%ls\\%ls", wpath, fd.cFileName );
            walk_stats_w ( child, ignore_backup_info, size, mtime_ms, files );
        }
        else
        {
            uint64_t fsz = ( (uint64_t) fd.nFileSizeHigh << 32 ) | fd.nFileSizeLow;
            uint64_t fmt = filetime_to_unix_ms ( fd.ftLastWriteTime );
            *size += fsz;
            if ( fmt > *mtime_ms )
                *mtime_ms = fmt;
            *files += 1;
        }
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );
}

void sv_walk_stats (
    const char* path,
    bool        ignore_backup_info,
    uint64_t*   out_size,
    uint64_t*   out_mtime_ms,
    uint64_t*   out_files
)
{
    uint64_t sz = 0, mt = 0, fl = 0;
    wchar_t* w = sv_utf8_to_wide ( path );
    if ( w )
    {
        walk_stats_w ( w, ignore_backup_info, &sz, &mt, &fl );
        free ( w );
    }
    if ( out_size )
        *out_size = sz;
    if ( out_mtime_ms )
        *out_mtime_ms = mt;
    if ( out_files )
        *out_files = fl;
}

bool sv_read_entire_file ( const char* path, char** out_buf, size_t* out_len )
{
    if ( !path || !out_buf )
        return false;
    *out_buf = nullptr;
    if ( out_len )
        *out_len = 0;
    wchar_t* w = sv_utf8_to_wide ( path );
    if ( !w )
        return false;
    HANDLE h = CreateFileW (
        w,
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    free ( w );
    if ( h == INVALID_HANDLE_VALUE )
        return false;
    LARGE_INTEGER li;
    if ( !GetFileSizeEx ( h, &li ) || li.QuadPart < 0 || li.QuadPart > (LONGLONG) ( 2048LL * 1024 * 1024 ) )
    {
        CloseHandle ( h );
        return false;
    }
    size_t sz  = (size_t) li.QuadPart;
    char*  buf = (char*) malloc ( sz + 1 );
    if ( !buf )
    {
        CloseHandle ( h );
        return false;
    }
    size_t total = 0;
    while ( total < sz )
    {
        DWORD chunk      = (DWORD) ( ( sz - total ) > 0x1000000 ? 0x1000000 : ( sz - total ) );
        DWORD read_bytes = 0;
        if ( !ReadFile ( h, buf + total, chunk, &read_bytes, nullptr ) || read_bytes == 0 )
        {
            free ( buf );
            CloseHandle ( h );
            return false;
        }
        total += read_bytes;
    }
    buf[ sz ] = '\0';
    CloseHandle ( h );
    *out_buf = buf;
    if ( out_len )
        *out_len = sz;
    return true;
}

bool sv_write_entire_file ( const char* path, const void* data, size_t len )
{
    if ( !path )
        return false;
    char parent[ SV_MAX_PATH ];
    sv_path_dirname ( parent, sizeof ( parent ), path );
    if ( parent[ 0 ] )
        sv_ensure_dir ( parent );
    char tmp_path[ SV_MAX_PATH ];
    snprintf ( tmp_path, sizeof ( tmp_path ), "%s.tmp", path );

    wchar_t* wt = sv_utf8_to_wide ( tmp_path );
    wchar_t* wf = sv_utf8_to_wide ( path );
    if ( !wt || !wf )
    {
        free ( wt );
        free ( wf );
        return false;
    }
    HANDLE h = CreateFileW ( wt, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr );
    if ( h == INVALID_HANDLE_VALUE )
    {
        free ( wt );
        free ( wf );
        return false;
    }
    size_t         total = 0;
    const uint8_t* bytes = (const uint8_t*) data;
    bool           ok    = true;
    while ( total < len )
    {
        DWORD chunk   = (DWORD) ( ( len - total ) > 0x1000000 ? 0x1000000 : ( len - total ) );
        DWORD written = 0;
        if ( !WriteFile ( h, bytes + total, chunk, &written, nullptr ) || written == 0 )
        {
            ok = false;
            break;
        }
        total += written;
    }
    CloseHandle ( h );
    if ( ok )
    {
        ok = MoveFileExW ( wt, wf, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH ) != FALSE;
    }
    if ( !ok )
        DeleteFileW ( wt );
    free ( wt );
    free ( wf );
    return ok;
}

void sv_format_size ( uint64_t bytes, char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    if ( bytes < 1024ULL )
    {
        snprintf ( out, cap, "%llu B", (unsigned long long) bytes );
    }
    else if ( bytes < 1024ULL * 1024ULL )
    {
        snprintf ( out, cap, "%.1f KB", (double) bytes / 1024.0 );
    }
    else if ( bytes < 1024ULL * 1024ULL * 1024ULL )
    {
        snprintf ( out, cap, "%.2f MB", (double) bytes / ( 1024.0 * 1024.0 ) );
    }
    else
    {
        snprintf ( out, cap, "%.2f GB", (double) bytes / ( 1024.0 * 1024.0 * 1024.0 ) );
    }
}

void sv_format_time_ms ( uint64_t unix_ms, char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    if ( unix_ms == 0 )
    {
        sv_strlcpy ( out, "-", cap );
        return;
    }
    uint64_t   ft_val = unix_ms * 10000ULL + 116444736000000000ULL;
    FILETIME   ft     = { (DWORD) ( ft_val & 0xFFFFFFFFULL ), (DWORD) ( ft_val >> 32 ) };
    FILETIME   lft;
    SYSTEMTIME st;
    if ( FileTimeToLocalFileTime ( &ft, &lft ) && FileTimeToSystemTime ( &lft, &st ) )
    {
        snprintf ( out, cap, "%04d-%02d-%02d %02d:%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute );
    }
    else
    {
        sv_strlcpy ( out, "-", cap );
    }
}

void sv_format_version_now ( char* out, size_t cap )
{
    SYSTEMTIME st;
    GetLocalTime ( &st );
    snprintf (
        out,
        cap,
        "%04d-%02d-%02d_%02d-%02d-%02d",
        st.wYear,
        st.wMonth,
        st.wDay,
        st.wHour,
        st.wMinute,
        st.wSecond
    );
}

void sv_format_timestamp_id ( uint64_t unix_ms, char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    if ( unix_ms == 0 )
    {
        sv_format_version_now ( out, cap );
        return;
    }
    uint64_t   ft_val = unix_ms * 10000ULL + 116444736000000000ULL;
    FILETIME   ft     = { (DWORD) ( ft_val & 0xFFFFFFFFULL ), (DWORD) ( ft_val >> 32 ) };
    FILETIME   lft;
    SYSTEMTIME st;
    if ( FileTimeToLocalFileTime ( &ft, &lft ) && FileTimeToSystemTime ( &lft, &st ) )
    {
        snprintf (
            out,
            cap,
            "%04d-%02d-%02d_%02d-%02d-%02d",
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
        sv_format_version_now ( out, cap );
    }
}

void sv_format_version_display ( const char* ver_id, char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    if ( !ver_id || !ver_id[ 0 ] )
    {
        out[ 0 ] = '\0';
        return;
    }
    sv_strlcpy ( out, ver_id, cap );
    // "YYYY-MM-DD_HH-mm-ss" -> "YYYY-MM-DD HH:mm:ss"
    if ( strlen ( out ) >= 19 && out[ 4 ] == '-' && out[ 7 ] == '-' && out[ 10 ] == '_' && out[ 13 ] == '-'
         && out[ 16 ] == '-' )
    {
        out[ 10 ] = ' ';
        out[ 13 ] = ':';
        out[ 16 ] = ':';
    }
}

uint64_t sv_now_unix_ms ( void )
{
    FILETIME ft;
    GetSystemTimeAsFileTime ( &ft );
    return filetime_to_unix_ms ( ft );
}

uint64_t sv_now_unix_sec ( void )
{
    return sv_now_unix_ms () / 1000ULL;
}

bool sv_glob_match_ci ( const char* pattern, const char* text )
{
    const char *p = pattern, *t = text;
    const char *star = nullptr, *ss = nullptr;
    while ( *t )
    {
        if ( *p == '?' || tolower ( (unsigned char) *p ) == tolower ( (unsigned char) *t ) )
        {
            ++p;
            ++t;
        }
        else if ( *p == '*' )
        {
            star = p++;
            ss   = t;
        }
        else if ( star )
        {
            p = star + 1;
            t = ++ss;
        }
        else
        {
            return false;
        }
    }
    while ( *p == '*' )
        ++p;
    return *p == '\0';
}

static void glob_expand_segments (
    char**      segs,
    size_t      seg_count,
    size_t      idx,
    const char* curr_dir,
    SvStrList*  out_paths
)
{
    if ( idx >= seg_count )
    {
        if ( sv_path_exists ( curr_dir ) )
        {
            sv_strlist_push_unique_ci ( out_paths, curr_dir );
        }
        return;
    }
    const char* seg = segs[ idx ];
    if ( strcmp ( seg, "**" ) == 0 )
    {
        // Match zero directories
        glob_expand_segments ( segs, seg_count, idx + 1, curr_dir, out_paths );
        // Recurse into all subdirectories
        char pattern[ SV_MAX_PATH ];
        sv_path_join ( pattern, sizeof ( pattern ), curr_dir, "*" );
        wchar_t* wp = sv_utf8_to_wide ( pattern );
        if ( !wp )
            return;
        WIN32_FIND_DATAW fd;
        HANDLE           h = FindFirstFileW ( wp, &fd );
        free ( wp );
        if ( h == INVALID_HANDLE_VALUE )
            return;
        do
        {
            if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
                continue;
            if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
            {
                char name[ SV_MAX_NAME ];
                sv_wide_to_utf8_buf ( fd.cFileName, name, sizeof ( name ) );
                char next_dir[ SV_MAX_PATH ];
                sv_path_join ( next_dir, sizeof ( next_dir ), curr_dir, name );
                glob_expand_segments ( segs, seg_count, idx, next_dir, out_paths );
            }
        }
        while ( FindNextFileW ( h, &fd ) );
        FindClose ( h );
        return;
    }

    if ( strchr ( seg, '*' ) == nullptr && strchr ( seg, '?' ) == nullptr )
    {
        char next_path[ SV_MAX_PATH ];
        sv_path_join ( next_path, sizeof ( next_path ), curr_dir, seg );
        if ( sv_path_exists ( next_path ) )
        {
            glob_expand_segments ( segs, seg_count, idx + 1, next_path, out_paths );
        }
        return;
    }

    char pattern[ SV_MAX_PATH ];
    sv_path_join ( pattern, sizeof ( pattern ), curr_dir, "*" );
    wchar_t* wp = sv_utf8_to_wide ( pattern );
    if ( !wp )
        return;
    WIN32_FIND_DATAW fd;
    HANDLE           h = FindFirstFileW ( wp, &fd );
    free ( wp );
    if ( h == INVALID_HANDLE_VALUE )
        return;
    do
    {
        if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
            continue;
        char name[ SV_MAX_NAME ];
        sv_wide_to_utf8_buf ( fd.cFileName, name, sizeof ( name ) );
        if ( sv_glob_match_ci ( seg, name ) )
        {
            char next_path[ SV_MAX_PATH ];
            sv_path_join ( next_path, sizeof ( next_path ), curr_dir, name );
            if ( idx + 1 < seg_count )
            {
                if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
                {
                    glob_expand_segments ( segs, seg_count, idx + 1, next_path, out_paths );
                }
            }
            else
            {
                sv_strlist_push_unique_ci ( out_paths, next_path );
            }
        }
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );
}

void sv_glob_expand ( const char* pattern, SvStrList* out_paths )
{
    if ( !pattern || !pattern[ 0 ] || !out_paths )
        return;
    char norm[ SV_MAX_PATH ];
    sv_strlcpy ( norm, pattern, sizeof ( norm ) );
    sv_path_normalize_win ( norm );

    if ( strchr ( norm, '*' ) == nullptr && strchr ( norm, '?' ) == nullptr )
    {
        if ( sv_path_exists ( norm ) )
        {
            sv_strlist_push_unique_ci ( out_paths, norm );
        }
        return;
    }

    // Split drive root (e.g. "C:\") and remaining segments
    char  root[ SV_MAX_PATH ] = "";
    char* rest                = norm;
    if ( isalpha ( (unsigned char) norm[ 0 ] ) && norm[ 1 ] == ':' && norm[ 2 ] == '\\' )
    {
        snprintf ( root, sizeof ( root ), "%c:\\", norm[ 0 ] );
        rest = norm + 3;
    }
    else if ( norm[ 0 ] == '\\' && norm[ 1 ] == '\\' )
    {
        // UNC \\server\share
        char* s1 = strchr ( norm + 2, '\\' );
        char* s2 = s1 ? strchr ( s1 + 1, '\\' ) : nullptr;
        if ( !s2 )
            return;
        size_t rlen = (size_t) ( s2 - norm );
        if ( rlen >= sizeof ( root ) )
            return;
        memcpy ( root, norm, rlen );
        root[ rlen ] = '\0';
        rest         = s2 + 1;
    }
    else
    {
        return;
    }

    char*  segs[ 64 ];
    size_t seg_count = 0;
    char*  tok       = rest;
    while ( *tok && seg_count < 64 )
    {
        char* sep = strchr ( tok, '\\' );
        if ( sep )
            *sep = '\0';
        if ( *tok )
            segs[ seg_count++ ] = tok;
        if ( !sep )
            break;
        tok = sep + 1;
    }
    glob_expand_segments ( segs, seg_count, 0, root, out_paths );
}

bool sv_sha256_bytes ( const void* data, size_t len, uint8_t out_hash[ 32 ] )
{
    BCRYPT_ALG_HANDLE  alg  = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if ( BCryptOpenAlgorithmProvider ( &alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0 ) != 0 )
        return false;
    DWORD obj_len = 0, res_len = 0;
    BCryptGetProperty ( alg, BCRYPT_OBJECT_LENGTH, (PUCHAR) &obj_len, sizeof ( obj_len ), &res_len, 0 );
    uint8_t* obj = (uint8_t*) malloc ( obj_len );
    bool     ok  = false;
    if ( obj && BCryptCreateHash ( alg, &hash, obj, obj_len, nullptr, 0, 0 ) == 0 )
    {
        if ( BCryptHashData ( hash, (PUCHAR) data, (ULONG) len, 0 ) == 0
             && BCryptFinishHash ( hash, out_hash, 32, 0 ) == 0 )
        {
            ok = true;
        }
        BCryptDestroyHash ( hash );
    }
    free ( obj );
    BCryptCloseAlgorithmProvider ( alg, 0 );
    return ok;
}

void sv_bytes_to_hex ( const uint8_t* bytes, size_t len, char* out_hex )
{
    static const char hex[] = "0123456789abcdef";
    for ( size_t i = 0; i < len; ++i )
    {
        out_hex[ i * 2 ]     = hex[ ( bytes[ i ] >> 4 ) & 0xF ];
        out_hex[ i * 2 + 1 ] = hex[ bytes[ i ] & 0xF ];
    }
    out_hex[ len * 2 ] = '\0';
}

bool sv_sha256_file_hex ( const char* path, char out_hex[ 65 ] )
{
    wchar_t* w = sv_utf8_to_wide ( path );
    if ( !w )
        return false;
    HANDLE h =
        CreateFileW ( w, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr );
    free ( w );
    if ( h == INVALID_HANDLE_VALUE )
        return false;

    BCRYPT_ALG_HANDLE  alg  = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if ( BCryptOpenAlgorithmProvider ( &alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0 ) != 0 )
    {
        CloseHandle ( h );
        return false;
    }
    DWORD obj_len = 0, res_len = 0;
    BCryptGetProperty ( alg, BCRYPT_OBJECT_LENGTH, (PUCHAR) &obj_len, sizeof ( obj_len ), &res_len, 0 );
    uint8_t* obj          = (uint8_t*) malloc ( obj_len );
    uint8_t* buf          = (uint8_t*) malloc ( 65536 );
    uint8_t  digest[ 32 ] = { 0 };
    bool     ok           = false;
    if ( obj && buf && BCryptCreateHash ( alg, &hash, obj, obj_len, nullptr, 0, 0 ) == 0 )
    {
        DWORD rd = 0;
        ok       = true;
        while ( ReadFile ( h, buf, 65536, &rd, nullptr ) && rd > 0 )
        {
            if ( BCryptHashData ( hash, buf, rd, 0 ) != 0 )
            {
                ok = false;
                break;
            }
        }
        if ( ok && BCryptFinishHash ( hash, digest, 32, 0 ) != 0 )
            ok = false;
        BCryptDestroyHash ( hash );
    }
    free ( buf );
    free ( obj );
    BCryptCloseAlgorithmProvider ( alg, 0 );
    CloseHandle ( h );
    if ( ok )
        sv_bytes_to_hex ( digest, 32, out_hex );
    return ok;
}

// ---------------------------------------------------------------------
// Selectable checksum algorithms (CRC32 / XXH64 / MD5 / SHA-1 / SHA-256 / SHA-512)
// ---------------------------------------------------------------------
const char* sv_hash_algo_id ( SvHashAlgo algo )
{
    switch ( algo )
    {
    case SV_HASH_CRC32:
        return "crc32";
    case SV_HASH_XXH64:
        return "xxh64";
    case SV_HASH_MD5:
        return "md5";
    case SV_HASH_SHA1:
        return "sha1";
    case SV_HASH_SHA256:
        return "sha256";
    case SV_HASH_SHA512:
        return "sha512";
    default:
        return "none";
    }
}

const char* sv_hash_algo_label ( SvHashAlgo algo )
{
    switch ( algo )
    {
    case SV_HASH_CRC32:
        return "CRC32";
    case SV_HASH_XXH64:
        return "XXH64";
    case SV_HASH_MD5:
        return "MD5";
    case SV_HASH_SHA1:
        return "SHA-1";
    case SV_HASH_SHA256:
        return "SHA-256";
    case SV_HASH_SHA512:
        return "SHA-512";
    default:
        return "关闭";
    }
}

SvHashAlgo sv_hash_algo_from_id ( const char* id )
{
    if ( !id )
        return SV_HASH_NONE;
    for ( int a = SV_HASH_CRC32; a <= SV_HASH_SHA512; ++a )
    {
        if ( sv_strcasecmp ( id, sv_hash_algo_id ( (SvHashAlgo) a ) ) == 0 )
            return (SvHashAlgo) a;
    }
    return SV_HASH_NONE;
}

#define XXH_P1 11400714785074694791ULL
#define XXH_P2 14029467366897019727ULL
#define XXH_P3 1609587929392839161ULL
#define XXH_P4 9650029242287828579ULL
#define XXH_P5 2870177450012600261ULL

static uint64_t xxh_rotl ( uint64_t x, int r )
{
    return ( x << r ) | ( x >> ( 64 - r ) );
}
static uint64_t xxh_round ( uint64_t acc, uint64_t in )
{
    return xxh_rotl ( acc + in * XXH_P2, 31 ) * XXH_P1;
}
static uint64_t xxh_merge ( uint64_t acc, uint64_t v )
{
    return ( acc ^ xxh_round ( 0, v ) ) * XXH_P1 + XXH_P4;
}
static uint64_t xxh_rd64 ( const uint8_t* p )
{
    uint64_t v;
    memcpy ( &v, p, 8 );
    return v;
}
static uint32_t xxh_rd32 ( const uint8_t* p )
{
    uint32_t v;
    memcpy ( &v, p, 4 );
    return v;
}

typedef struct SvHasher
{
    SvHashAlgo         algo;
    size_t             digest_len;
    BCRYPT_ALG_HANDLE  alg;
    BCRYPT_HASH_HANDLE hash;
    uint8_t*           obj;
    uint32_t           crc;
    uint64_t           v1, v2, v3, v4, total;
    uint8_t            mem[ 32 ];
    size_t             memsize;
    bool               ok;
} SvHasher;

static uint32_t  g_crc_table[ 256 ];
static INIT_ONCE g_crc_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK crc_table_init ( PINIT_ONCE once, PVOID param, PVOID* ctx )
{
    (void) once;
    (void) param;
    (void) ctx;
    for ( uint32_t i = 0; i < 256; ++i )
    {
        uint32_t c = i;
        for ( int k = 0; k < 8; ++k )
            c = ( c & 1U ) ? ( 0xEDB88320U ^ ( c >> 1 ) ) : ( c >> 1 );
        g_crc_table[ i ] = c;
    }
    return TRUE;
}

static bool hasher_begin ( SvHasher* s, SvHashAlgo algo )
{
    memset ( s, 0, sizeof ( *s ) );
    s->algo = algo;
    s->ok   = true;
    switch ( algo )
    {
    case SV_HASH_CRC32:
        InitOnceExecuteOnce ( &g_crc_once, crc_table_init, nullptr, nullptr );
        s->crc        = 0xFFFFFFFFU;
        s->digest_len = 4;
        return true;
    case SV_HASH_XXH64:
        s->v1         = XXH_P1 + XXH_P2;
        s->v2         = XXH_P2;
        s->v3         = 0;
        s->v4         = (uint64_t) 0 - XXH_P1;
        s->digest_len = 8;
        return true;
    case SV_HASH_MD5:
        s->digest_len = 16;
        break;
    case SV_HASH_SHA1:
        s->digest_len = 20;
        break;
    case SV_HASH_SHA256:
        s->digest_len = 32;
        break;
    case SV_HASH_SHA512:
        s->digest_len = 64;
        break;
    default:
        return false;
    }
    LPCWSTR name = algo == SV_HASH_MD5    ? BCRYPT_MD5_ALGORITHM
                 : algo == SV_HASH_SHA1   ? BCRYPT_SHA1_ALGORITHM
                 : algo == SV_HASH_SHA256 ? BCRYPT_SHA256_ALGORITHM
                                          : BCRYPT_SHA512_ALGORITHM;
    if ( BCryptOpenAlgorithmProvider ( &s->alg, name, nullptr, 0 ) != 0 )
        return false;
    DWORD obj_len = 0, res_len = 0;
    BCryptGetProperty ( s->alg, BCRYPT_OBJECT_LENGTH, (PUCHAR) &obj_len, sizeof ( obj_len ), &res_len, 0 );
    s->obj = (uint8_t*) malloc ( obj_len ? obj_len : 1 );
    if ( !s->obj || BCryptCreateHash ( s->alg, &s->hash, s->obj, obj_len, nullptr, 0, 0 ) != 0 )
    {
        free ( s->obj );
        s->obj = nullptr;
        BCryptCloseAlgorithmProvider ( s->alg, 0 );
        s->alg = nullptr;
        return false;
    }
    return true;
}

static void xxh_stripe ( SvHasher* s, const uint8_t* p )
{
    s->v1 = xxh_round ( s->v1, xxh_rd64 ( p ) );
    s->v2 = xxh_round ( s->v2, xxh_rd64 ( p + 8 ) );
    s->v3 = xxh_round ( s->v3, xxh_rd64 ( p + 16 ) );
    s->v4 = xxh_round ( s->v4, xxh_rd64 ( p + 24 ) );
}

static void hasher_update ( SvHasher* s, const void* data, size_t len )
{
    const uint8_t* p = (const uint8_t*) data;
    if ( s->algo == SV_HASH_CRC32 )
    {
        uint32_t c = s->crc;
        for ( size_t i = 0; i < len; ++i )
            c = g_crc_table[ ( c ^ p[ i ] ) & 0xFFU ] ^ ( c >> 8 );
        s->crc = c;
    }
    else if ( s->algo == SV_HASH_XXH64 )
    {
        s->total += len;
        if ( s->memsize + len < 32 )
        {
            memcpy ( s->mem + s->memsize, p, len );
            s->memsize += len;
            return;
        }
        if ( s->memsize )
        {
            size_t fill = 32 - s->memsize;
            memcpy ( s->mem + s->memsize, p, fill );
            xxh_stripe ( s, s->mem );
            p += fill;
            len -= fill;
            s->memsize = 0;
        }
        while ( len >= 32 )
        {
            xxh_stripe ( s, p );
            p += 32;
            len -= 32;
        }
        if ( len )
        {
            memcpy ( s->mem, p, len );
            s->memsize = len;
        }
    }
    else
    {
        while ( len > 0 && s->ok )
        {
            ULONG chunk = len > 0x1000000U ? 0x1000000U : (ULONG) len;
            if ( BCryptHashData ( s->hash, (PUCHAR) p, chunk, 0 ) != 0 )
                s->ok = false;
            p += chunk;
            len -= chunk;
        }
    }
}

static bool hasher_finish_hex ( SvHasher* s, char* out_hex, size_t hex_cap )
{
    uint8_t digest[ 64 ] = { 0 };
    bool    ok           = s->ok;
    if ( s->algo == SV_HASH_CRC32 )
    {
        uint32_t c = ~s->crc;
        for ( int i = 0; i < 4; ++i )
            digest[ i ] = (uint8_t) ( c >> ( 24 - 8 * i ) );
    }
    else if ( s->algo == SV_HASH_XXH64 )
    {
        uint64_t h;
        if ( s->total >= 32 )
        {
            h = xxh_rotl ( s->v1, 1 ) + xxh_rotl ( s->v2, 7 ) + xxh_rotl ( s->v3, 12 ) + xxh_rotl ( s->v4, 18 );
            h = xxh_merge ( h, s->v1 );
            h = xxh_merge ( h, s->v2 );
            h = xxh_merge ( h, s->v3 );
            h = xxh_merge ( h, s->v4 );
        }
        else
        {
            h = XXH_P5;
        }
        h += s->total;
        const uint8_t* p   = s->mem;
        size_t         rem = s->memsize;
        while ( rem >= 8 )
        {
            h ^= xxh_round ( 0, xxh_rd64 ( p ) );
            h = xxh_rotl ( h, 27 ) * XXH_P1 + XXH_P4;
            p += 8;
            rem -= 8;
        }
        if ( rem >= 4 )
        {
            h ^= (uint64_t) xxh_rd32 ( p ) * XXH_P1;
            h = xxh_rotl ( h, 23 ) * XXH_P2 + XXH_P3;
            p += 4;
            rem -= 4;
        }
        while ( rem > 0 )
        {
            h ^= (uint64_t) ( *p++ ) * XXH_P5;
            h = xxh_rotl ( h, 11 ) * XXH_P1;
            --rem;
        }
        h ^= h >> 33;
        h *= XXH_P2;
        h ^= h >> 29;
        h *= XXH_P3;
        h ^= h >> 32;
        for ( int i = 0; i < 8; ++i )
            digest[ i ] = (uint8_t) ( h >> ( 56 - 8 * i ) );
    }
    else if ( ok )
    {
        if ( BCryptFinishHash ( s->hash, digest, (ULONG) s->digest_len, 0 ) != 0 )
            ok = false;
    }
    size_t dlen = s->digest_len;
    if ( s->hash )
        BCryptDestroyHash ( s->hash );
    if ( s->alg )
        BCryptCloseAlgorithmProvider ( s->alg, 0 );
    free ( s->obj );
    memset ( s, 0, sizeof ( *s ) );
    if ( !ok || !out_hex || hex_cap < dlen * 2 + 1 )
        return false;
    sv_bytes_to_hex ( digest, dlen, out_hex );
    return true;
}

bool sv_hash_bytes_hex ( SvHashAlgo algo, const void* data, size_t len, char* out_hex, size_t hex_cap )
{
    if ( algo == SV_HASH_NONE || !out_hex || ( !data && len ) )
        return false;
    SvHasher s;
    if ( !hasher_begin ( &s, algo ) )
        return false;
    if ( len )
        hasher_update ( &s, data, len );
    return hasher_finish_hex ( &s, out_hex, hex_cap );
}

bool sv_hash_file_hex ( SvHashAlgo algo, const char* path, char* out_hex, size_t hex_cap )
{
    if ( algo == SV_HASH_NONE || !path || !out_hex )
        return false;
    wchar_t* w  = sv_utf8_to_wide ( path );
    wchar_t* lp = w ? alloc_long_win_path_w ( w ) : nullptr;
    free ( w );
    if ( !lp )
        return false;
    HANDLE h = CreateFileW (
        lp,
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_SEQUENTIAL_SCAN,
        nullptr
    );
    free ( lp );
    if ( h == INVALID_HANDLE_VALUE )
        return false;
    SvHasher s;
    uint8_t* buf = (uint8_t*) malloc ( 262144 );
    if ( !buf || !hasher_begin ( &s, algo ) )
    {
        free ( buf );
        CloseHandle ( h );
        return false;
    }
    DWORD rd      = 0;
    bool  read_ok = true;
    for ( ;; )
    {
        if ( !ReadFile ( h, buf, 262144, &rd, nullptr ) )
        {
            read_ok = false;
            break;
        }
        if ( rd == 0 )
            break;
        hasher_update ( &s, buf, rd );
    }
    free ( buf );
    CloseHandle ( h );
    if ( !read_ok )
        s.ok = false;
    return hasher_finish_hex ( &s, out_hex, hex_cap );
}

char* sv_base64_encode ( const uint8_t* data, size_t len, bool url_safe )
{
    static const char std_tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    static const char url_tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    const char*       tbl       = url_safe ? url_tbl : std_tbl;
    size_t            out_len   = ( ( len + 2 ) / 3 ) * 4;
    char*             out       = (char*) malloc ( out_len + 1 );
    if ( !out )
        return nullptr;
    size_t j = 0;
    for ( size_t i = 0; i < len; i += 3 )
    {
        uint32_t a      = data[ i ];
        uint32_t b      = ( i + 1 < len ) ? data[ i + 1 ] : 0;
        uint32_t c      = ( i + 2 < len ) ? data[ i + 2 ] : 0;
        uint32_t triple = ( a << 16 ) | ( b << 8 ) | c;
        out[ j++ ]      = tbl[ ( triple >> 18 ) & 0x3F ];
        out[ j++ ]      = tbl[ ( triple >> 12 ) & 0x3F ];
        if ( i + 1 < len )
            out[ j++ ] = tbl[ ( triple >> 6 ) & 0x3F ];
        else if ( !url_safe )
            out[ j++ ] = '=';
        if ( i + 2 < len )
            out[ j++ ] = tbl[ triple & 0x3F ];
        else if ( !url_safe )
            out[ j++ ] = '=';
    }
    out[ j ] = '\0';
    return out;
}

bool sv_base64_decode ( const char* b64, uint8_t** out_data, size_t* out_len )
{
    if ( !b64 || !out_data )
        return false;
    *out_data = nullptr;
    if ( out_len )
        *out_len = 0;
    DWORD dec_len = 0;
    if ( !CryptStringToBinaryA ( b64, 0, CRYPT_STRING_BASE64, nullptr, &dec_len, nullptr, nullptr ) )
    {
        return false;
    }
    uint8_t* buf = (uint8_t*) malloc ( dec_len + 1 );
    if ( !buf )
        return false;
    if ( !CryptStringToBinaryA ( b64, 0, CRYPT_STRING_BASE64, buf, &dec_len, nullptr, nullptr ) )
    {
        free ( buf );
        return false;
    }
    buf[ dec_len ] = '\0';
    *out_data      = buf;
    if ( out_len )
        *out_len = dec_len;
    return true;
}

void sv_url_encode ( const char* in, char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    if ( !in )
    {
        out[ 0 ] = '\0';
        return;
    }
    static const char hex[] = "0123456789ABCDEF";
    size_t            w     = 0;
    for ( const unsigned char* p = (const unsigned char*) in; *p && w + 4 < cap; ++p )
    {
        unsigned char c = *p;
        if ( isalnum ( c ) || c == '-' || c == '_' || c == '.' || c == '~' )
        {
            out[ w++ ] = (char) c;
        }
        else
        {
            out[ w++ ] = '%';
            out[ w++ ] = hex[ ( c >> 4 ) & 0xF ];
            out[ w++ ] = hex[ c & 0xF ];
        }
    }
    out[ w ] = '\0';
}

bool sv_random_bytes ( uint8_t* out, size_t len )
{
    return BCryptGenRandom ( nullptr, out, (ULONG) len, BCRYPT_USE_SYSTEM_PREFERRED_RNG ) == 0;
}

char* sv_dpapi_protect_str ( const char* plain )
{
    if ( !plain || !plain[ 0 ] )
    {
        char* empty = (char*) calloc ( 1, 1 );
        return empty;
    }
    DATA_BLOB in_blob  = { (DWORD) strlen ( plain ), (BYTE*) plain };
    DATA_BLOB out_blob = { 0, nullptr };
    if ( !CryptProtectData ( &in_blob, L"GameSaver", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out_blob ) )
    {
        return nullptr;
    }
    char* b64 = sv_base64_encode ( out_blob.pbData, out_blob.cbData, false );
    LocalFree ( out_blob.pbData );
    return b64;
}

char* sv_dpapi_unprotect_str ( const char* b64_cipher )
{
    if ( !b64_cipher || !b64_cipher[ 0 ] )
    {
        char* empty = (char*) calloc ( 1, 1 );
        return empty;
    }
    uint8_t* raw     = nullptr;
    size_t   raw_len = 0;
    if ( !sv_base64_decode ( b64_cipher, &raw, &raw_len ) )
        return nullptr;
    DATA_BLOB in_blob  = { (DWORD) raw_len, raw };
    DATA_BLOB out_blob = { 0, nullptr };
    BOOL ok = CryptUnprotectData ( &in_blob, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out_blob );
    free ( raw );
    if ( !ok )
        return nullptr;
    char* plain = (char*) malloc ( out_blob.cbData + 1 );
    if ( plain )
    {
        memcpy ( plain, out_blob.pbData, out_blob.cbData );
        plain[ out_blob.cbData ] = '\0';
    }
    LocalFree ( out_blob.pbData );
    return plain;
}

bool sv_reg_parse_path ( const char* full_path, HKEY* out_root, char* out_subkey, size_t subkey_cap )
{
    if ( !full_path || !out_root || !out_subkey || subkey_cap == 0 )
        return false;
    char norm[ SV_MAX_PATH ];
    sv_strlcpy ( norm, full_path, sizeof ( norm ) );
    sv_path_normalize_win ( norm );

    const char* sep = strchr ( norm, '\\' );
    char        hive[ 64 ];
    if ( sep )
    {
        size_t hlen = (size_t) ( sep - norm );
        if ( hlen >= sizeof ( hive ) )
            return false;
        memcpy ( hive, norm, hlen );
        hive[ hlen ] = '\0';
        sv_strlcpy ( out_subkey, sep + 1, subkey_cap );
    }
    else
    {
        sv_strlcpy ( hive, norm, sizeof ( hive ) );
        out_subkey[ 0 ] = '\0';
    }

    if ( sv_strcasecmp ( hive, "HKEY_CURRENT_USER" ) == 0 || sv_strcasecmp ( hive, "HKCU" ) == 0 )
    {
        *out_root = HKEY_CURRENT_USER;
    }
    else if ( sv_strcasecmp ( hive, "HKEY_LOCAL_MACHINE" ) == 0 || sv_strcasecmp ( hive, "HKLM" ) == 0 )
    {
        *out_root = HKEY_LOCAL_MACHINE;
    }
    else if ( sv_strcasecmp ( hive, "HKEY_CLASSES_ROOT" ) == 0 || sv_strcasecmp ( hive, "HKCR" ) == 0 )
    {
        *out_root = HKEY_CLASSES_ROOT;
    }
    else if ( sv_strcasecmp ( hive, "HKEY_USERS" ) == 0 || sv_strcasecmp ( hive, "HKU" ) == 0 )
    {
        *out_root = HKEY_USERS;
    }
    else if ( sv_strcasecmp ( hive, "HKEY_CURRENT_CONFIG" ) == 0 )
    {
        *out_root = HKEY_CURRENT_CONFIG;
    }
    else
    {
        return false;
    }
    return true;
}

bool sv_reg_key_exists ( const char* full_path )
{
    HKEY root = nullptr;
    char sub[ SV_MAX_PATH ];
    if ( !sv_reg_parse_path ( full_path, &root, sub, sizeof ( sub ) ) )
        return false;
    wchar_t* ws = sv_utf8_to_wide ( sub );
    if ( !ws )
        return false;
    HKEY hk = nullptr;
    LONG rc = RegOpenKeyExW ( root, ws, 0, KEY_READ, &hk );
    free ( ws );
    if ( rc == ERROR_SUCCESS )
    {
        RegCloseKey ( hk );
        return true;
    }
    return false;
}

static bool reg_read_str_impl ( const char* full_path, const char* value_name, REGSAM sam, char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return false;
    out[ 0 ]  = '\0';
    HKEY root = nullptr;
    char sub[ SV_MAX_PATH ];
    if ( !sv_reg_parse_path ( full_path, &root, sub, sizeof ( sub ) ) )
        return false;
    wchar_t* ws = sv_utf8_to_wide ( sub );
    wchar_t* wv = value_name ? sv_utf8_to_wide ( value_name ) : nullptr;
    if ( !ws )
    {
        free ( wv );
        return false;
    }
    HKEY hk = nullptr;
    LONG rc = RegOpenKeyExW ( root, ws, 0, KEY_READ | sam, &hk );
    free ( ws );
    if ( rc != ERROR_SUCCESS )
    {
        free ( wv );
        return false;
    }
    DWORD type = 0, cb = 0;
    rc      = RegQueryValueExW ( hk, wv, nullptr, &type, nullptr, &cb );
    bool ok = false;
    if ( rc == ERROR_SUCCESS && ( type == REG_SZ || type == REG_EXPAND_SZ ) && cb > 0 && cb < 65536 )
    {
        wchar_t* wbuf = (wchar_t*) calloc ( cb / 2 + 2, sizeof ( wchar_t ) );
        if ( wbuf && RegQueryValueExW ( hk, wv, nullptr, &type, (LPBYTE) wbuf, &cb ) == ERROR_SUCCESS )
        {
            sv_wide_to_utf8_buf ( wbuf, out, cap );
            ok = true;
        }
        free ( wbuf );
    }
    else if ( rc == ERROR_SUCCESS && type == REG_DWORD && cb == sizeof ( DWORD ) )
    {
        DWORD dw = 0;
        if ( RegQueryValueExW ( hk, wv, nullptr, &type, (LPBYTE) &dw, &cb ) == ERROR_SUCCESS )
        {
            snprintf ( out, cap, "%lu", (unsigned long) dw );
            ok = true;
        }
    }
    RegCloseKey ( hk );
    free ( wv );
    return ok;
}

bool sv_reg_read_str ( const char* full_path, const char* value_name, char* out, size_t cap )
{
    return reg_read_str_impl ( full_path, value_name, 0, out, cap );
}

bool sv_reg_read_str_wow64 ( const char* full_path, const char* value_name, bool wow64_32, char* out, size_t cap )
{
    return reg_read_str_impl ( full_path, value_name, wow64_32 ? KEY_WOW64_32KEY : KEY_WOW64_64KEY, out, cap );
}

void sv_reg_enum_subkeys ( const char* full_path, SvStrList* out_names )
{
    if ( !out_names )
        return;
    HKEY root = nullptr;
    char sub[ SV_MAX_PATH ];
    if ( !sv_reg_parse_path ( full_path, &root, sub, sizeof ( sub ) ) )
        return;
    wchar_t* ws = sv_utf8_to_wide ( sub );
    if ( !ws )
        return;
    HKEY hk = nullptr;
    if ( RegOpenKeyExW ( root, ws, 0, KEY_READ, &hk ) == ERROR_SUCCESS )
    {
        wchar_t name[ 256 ];
        for ( DWORD idx = 0;; ++idx )
        {
            DWORD nlen = 256;
            LONG  rc   = RegEnumKeyExW ( hk, idx, name, &nlen, nullptr, nullptr, nullptr, nullptr );
            if ( rc != ERROR_SUCCESS )
                break;
            char utf8[ SV_MAX_NAME ];
            sv_wide_to_utf8_buf ( name, utf8, sizeof ( utf8 ) );
            sv_strlist_push_unique_ci ( out_names, utf8 );
        }
        RegCloseKey ( hk );
    }
    free ( ws );
}

static uint64_t reg_subtree_bytes_w ( HKEY hk )
{
    uint64_t total   = 64;
    DWORD    num_sub = 0, num_vals = 0, max_val_name = 0, max_val_data = 0, max_sub_len = 0;
    if ( RegQueryInfoKeyW (
             hk,
             nullptr,
             nullptr,
             nullptr,
             &num_sub,
             &max_sub_len,
             nullptr,
             &num_vals,
             &max_val_name,
             &max_val_data,
             nullptr,
             nullptr
         )
         != ERROR_SUCCESS )
    {
        return total;
    }
    wchar_t* vname = (wchar_t*) malloc ( ( max_val_name + 2 ) * sizeof ( wchar_t ) );
    if ( vname )
    {
        for ( DWORD i = 0; i < num_vals; ++i )
        {
            DWORD nlen = max_val_name + 1, vtype = 0, dlen = 0;
            if ( RegEnumValueW ( hk, i, vname, &nlen, nullptr, &vtype, nullptr, &dlen ) == ERROR_SUCCESS )
            {
                total += (uint64_t) nlen * 2 + (uint64_t) dlen * 2 + 16;
            }
        }
        free ( vname );
    }
    wchar_t* sname = (wchar_t*) malloc ( ( max_sub_len + 2 ) * sizeof ( wchar_t ) );
    if ( sname )
    {
        for ( DWORD i = 0; i < num_sub; ++i )
        {
            DWORD slen = max_sub_len + 1;
            if ( RegEnumKeyExW ( hk, i, sname, &slen, nullptr, nullptr, nullptr, nullptr ) == ERROR_SUCCESS )
            {
                HKEY child = nullptr;
                if ( RegOpenKeyExW ( hk, sname, 0, KEY_READ, &child ) == ERROR_SUCCESS )
                {
                    total += reg_subtree_bytes_w ( child );
                    RegCloseKey ( child );
                }
            }
        }
        free ( sname );
    }
    return total;
}

uint64_t sv_reg_export_size ( const char* full_path )
{
    HKEY root = nullptr;
    char sub[ SV_MAX_PATH ];
    if ( !sv_reg_parse_path ( full_path, &root, sub, sizeof ( sub ) ) )
        return 0;
    wchar_t* ws = sv_utf8_to_wide ( sub );
    if ( !ws )
        return 0;
    HKEY     hk    = nullptr;
    uint64_t total = 0;
    if ( RegOpenKeyExW ( root, ws, 0, KEY_READ, &hk ) == ERROR_SUCCESS )
    {
        total = 80 + reg_subtree_bytes_w ( hk );
        RegCloseKey ( hk );
    }
    free ( ws );
    return total;
}

static bool run_hidden_process_w ( const wchar_t* cmd_line )
{
    wchar_t buf[ 2048 ];
    wcsncpy ( buf, cmd_line, 2047 );
    buf[ 2047 ]            = L'\0';
    STARTUPINFOW        si = { .cb = sizeof ( si ), .dwFlags = STARTF_USESHOWWINDOW, .wShowWindow = SW_HIDE };
    PROCESS_INFORMATION pi = { 0 };
    if ( !CreateProcessW ( nullptr, buf, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi ) )
    {
        return false;
    }
    WaitForSingleObject ( pi.hProcess, 15000 );
    DWORD exit_code = 1;
    GetExitCodeProcess ( pi.hProcess, &exit_code );
    CloseHandle ( pi.hThread );
    CloseHandle ( pi.hProcess );
    return exit_code == 0;
}

bool sv_reg_export_file ( const char* full_path, const char* reg_file_path )
{
    char parent[ SV_MAX_PATH ];
    sv_path_dirname ( parent, sizeof ( parent ), reg_file_path );
    if ( parent[ 0 ] )
        sv_ensure_dir ( parent );
    wchar_t* wk = sv_utf8_to_wide ( full_path );
    wchar_t* wf = sv_utf8_to_wide ( reg_file_path );
    if ( !wk || !wf )
    {
        free ( wk );
        free ( wf );
        return false;
    }
    wchar_t cmd[ 2048 ];
    _snwprintf ( cmd, 2048, L"reg.exe export \"%ls\" \"%ls\" /y", wk, wf );
    bool ok = run_hidden_process_w ( cmd );
    free ( wk );
    free ( wf );
    return ok;
}

bool sv_reg_import_file ( const char* reg_file_path )
{
    if ( !sv_file_exists ( reg_file_path ) )
        return false;
    wchar_t* wf = sv_utf8_to_wide ( reg_file_path );
    if ( !wf )
        return false;
    wchar_t cmd[ 2048 ];
    _snwprintf ( cmd, 2048, L"reg.exe import \"%ls\"", wf );
    bool ok = run_hidden_process_w ( cmd );
    free ( wf );
    return ok;
}

void sv_get_appdata_dir ( char* out, size_t cap )
{
    wchar_t wovr[ SV_MAX_PATH ] = { 0 };
    DWORD   n                   = GetEnvironmentVariableW ( L"GAMESAVER_APPDATA_DIR", wovr, SV_MAX_PATH );
    if ( n == 0 || n >= SV_MAX_PATH )
    {
        n = GetEnvironmentVariableW ( L"SAVEVAULT_APPDATA_DIR", wovr, SV_MAX_PATH );
    }
    if ( n > 0 && n < SV_MAX_PATH )
    {
        sv_wide_to_utf8_buf ( wovr, out, cap );
        sv_path_normalize_win ( out );
        sv_ensure_dir ( out );
        return;
    }
    wchar_t wpath[ MAX_PATH ] = { 0 };
    if ( SUCCEEDED ( SHGetFolderPathW ( nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, wpath ) ) )
    {
        char base[ SV_MAX_PATH ];
        sv_wide_to_utf8_buf ( wpath, base, sizeof ( base ) );
        sv_path_join ( out, cap, base, "GameSaver" );
    }
    else
    {
        const char* env = getenv ( "APPDATA" );
        sv_path_join ( out, cap, env ? env : ".", "GameSaver" );
    }
    sv_ensure_dir ( out );
}

void sv_get_exe_dir ( char* out, size_t cap )
{
    wchar_t wpath[ SV_MAX_PATH ] = { 0 };
    GetModuleFileNameW ( nullptr, wpath, SV_MAX_PATH );
    char full[ SV_MAX_PATH ];
    sv_wide_to_utf8_buf ( wpath, full, sizeof ( full ) );
    sv_path_dirname ( out, cap, full );
}
