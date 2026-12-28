#define _GNU_SOURCE
#include "cJSON.h"
#include "sv_gamedb.h"
#include "sv_progress.h"
#include "sv_types.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <poll.h>
#include <pthread.h>
#include <pwd.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>

void sv_secure_zero ( void* ptr, size_t len )
{
    if ( !ptr || len == 0 )
        return;
    volatile uint8_t* p = (volatile uint8_t*) ptr;
    while ( len-- )
        *p++ = 0;
}

// cJSON's parse error state is global, even for successful parses.
cJSON* sv_json_parse ( const char* text, size_t length )
{
    if ( !text )
        return nullptr;
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock ( &lock );
    cJSON* result = length ? cJSON_ParseWithLength ( text, length ) : cJSON_Parse ( text );
    pthread_mutex_unlock ( &lock );
    return result;
}

typedef struct WorkBatch
{
    size_t        count;
    atomic_size_t next;
    void ( *work ) ( void*, size_t );
    void* context;
} WorkBatch;

static void* run_batch ( void* data )
{
    WorkBatch* batch = data;
    for ( ;; )
    {
        size_t i = atomic_fetch_add ( &batch->next, 1 );
        if ( i >= batch->count )
            break;
        batch->work ( batch->context, i );
    }
    return nullptr;
}

void sv_parallel_for ( size_t count, int limit, void ( *work ) ( void*, size_t ), void* context )
{
    if ( !count )
        return;
    WorkBatch batch = { .count = count, .work = work, .context = context };
    atomic_init ( &batch.next, 0 );
    pthread_t workers[ 31 ];
    size_t    n = 0;
    while ( n + 1 < count && (int) n + 1 < limit && n < sizeof ( workers ) / sizeof ( workers[ 0 ] ) )
    {
        if ( pthread_create ( &workers[ n ], nullptr, run_batch, &batch ) )
            break;
        ++n;
    }
    run_batch ( &batch );
    for ( size_t i = 0; i < n; ++i )
        pthread_join ( workers[ i ], nullptr );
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

void sv_path_normalize ( char* path )
{
    if ( !path )
        return;
    for ( char* p = path; *p; ++p )
    {
        if ( *p == '\\' )
            *p = '/';
    }
    size_t len = strlen ( path );
    size_t w   = 0;
    for ( size_t r = 0; r < len; ++r )
    {
        if ( path[ r ] == '/' && r > 0 && path[ r - 1 ] == '/' )
        {
            continue;
        }
        path[ w++ ] = path[ r ];
    }
    path[ w ] = '\0';
    while ( w > 1 && path[ w - 1 ] == '/' )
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
        sv_path_normalize ( out );
        return;
    }
    if ( !b || !b[ 0 ] )
    {
        sv_strlcpy ( out, a, cap );
        sv_path_normalize ( out );
        return;
    }
    size_t alen  = strlen ( a );
    bool   a_sep = ( alen > 0 && ( a[ alen - 1 ] == '/' || a[ alen - 1 ] == '\\' ) );
    bool   b_sep = ( b[ 0 ] == '/' || b[ 0 ] == '\\' );
    if ( a_sep && b_sep )
    {
        snprintf ( out, cap, "%s%s", a, b + 1 );
    }
    else if ( !a_sep && !b_sep )
    {
        snprintf ( out, cap, "%s/%s", a, b );
    }
    else
    {
        snprintf ( out, cap, "%s%s", a, b );
    }
    sv_path_normalize ( out );
}

void sv_path_dirname ( char* out, size_t cap, const char* path )
{
    sv_strlcpy ( out, path ? path : "", cap );
    sv_path_normalize ( out );
    char* slash = strrchr ( out, '/' );
    if ( !slash )
    {
        out[ 0 ] = '\0';
        return;
    }
    if ( slash == out )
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
    const char* s1 = strrchr ( path, '/' );
    const char* s2 = strrchr ( path, '\\' );
    const char* s  = s1 > s2 ? s1 : s2;
    return s ? s + 1 : path;
}

void sv_get_home_dir ( char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    const char* env = getenv ( "GAMESAVER_HOME" );
    if ( !env || !env[ 0 ] )
        env = getenv ( "HOME" );
    if ( env && env[ 0 ] )
    {
        sv_strlcpy ( out, env, cap );
        sv_path_normalize ( out );
        return;
    }
    struct passwd* pw = getpwuid ( getuid () );
    if ( pw && pw->pw_dir && pw->pw_dir[ 0 ] )
    {
        sv_strlcpy ( out, pw->pw_dir, cap );
        sv_path_normalize ( out );
        return;
    }
    sv_strlcpy ( out, "/tmp", cap );
}

void sv_get_config_dir ( char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    const char* env = getenv ( "GAMESAVER_CONFIG_DIR" );
    if ( !env || !env[ 0 ] )
        env = getenv ( "GAMESAVER_APPDATA_DIR" );
    if ( env && env[ 0 ] )
    {
        sv_strlcpy ( out, env, cap );
        sv_path_normalize ( out );
        sv_ensure_dir ( out );
        return;
    }
    const char* xdg = getenv ( "XDG_CONFIG_HOME" );
    if ( xdg && xdg[ 0 ] )
    {
        sv_path_join ( out, cap, xdg, "GameSaver" );
    }
    else
    {
        char home[ SV_MAX_PATH ];
        sv_get_home_dir ( home, sizeof ( home ) );
        sv_path_join ( out, cap, home, ".config/GameSaver" );
    }
    sv_ensure_dir ( out );
}

void sv_get_data_dir ( char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    const char* env = getenv ( "GAMESAVER_DATA_DIR" );
    if ( !env || !env[ 0 ] )
        env = getenv ( "GAMESAVER_APPDATA_DIR" );
    if ( env && env[ 0 ] )
    {
        sv_strlcpy ( out, env, cap );
        sv_path_normalize ( out );
        sv_ensure_dir ( out );
        return;
    }
    const char* xdg = getenv ( "XDG_DATA_HOME" );
    if ( xdg && xdg[ 0 ] )
    {
        sv_path_join ( out, cap, xdg, "GameSaver" );
    }
    else
    {
        char home[ SV_MAX_PATH ];
        sv_get_home_dir ( home, sizeof ( home ) );
        sv_path_join ( out, cap, home, ".local/share/GameSaver" );
    }
    sv_ensure_dir ( out );
}

void sv_get_cache_dir ( char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    const char* env = getenv ( "GAMESAVER_CACHE_DIR" );
    if ( env && env[ 0 ] )
    {
        sv_strlcpy ( out, env, cap );
        sv_path_normalize ( out );
        sv_ensure_dir ( out );
        return;
    }
    const char* xdg = getenv ( "XDG_CACHE_HOME" );
    if ( xdg && xdg[ 0 ] )
    {
        sv_path_join ( out, cap, xdg, "GameSaver" );
    }
    else
    {
        char home[ SV_MAX_PATH ];
        sv_get_home_dir ( home, sizeof ( home ) );
        sv_path_join ( out, cap, home, ".cache/GameSaver" );
    }
    sv_ensure_dir ( out );
}

void sv_get_appdata_dir ( char* out, size_t cap )
{
    sv_get_config_dir ( out, cap );
}

void sv_get_runtime_dir ( char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    const char* env = getenv ( "GAMESAVER_RUNTIME_DIR" );
    if ( !env || !env[ 0 ] )
        env = getenv ( "GAMESAVER_APPDATA_DIR" );
    if ( !env || !env[ 0 ] )
        env = getenv ( "XDG_RUNTIME_DIR" );
    if ( env && env[ 0 ] && sv_dir_exists ( env ) )
    {
        sv_strlcpy ( out, env, cap );
        sv_path_normalize ( out );
        return;
    }
    snprintf ( out, cap, "/tmp" );
}

void sv_get_exe_dir ( char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    char    exe[ SV_MAX_PATH ] = "";
    ssize_t n                  = readlink ( "/proc/self/exe", exe, sizeof ( exe ) - 1 );
    if ( n > 0 )
    {
        exe[ n ] = '\0';
        sv_path_dirname ( out, cap, exe );
    }
    else
    {
        sv_strlcpy ( out, "/usr/bin", cap );
    }
}

bool sv_file_exists ( const char* path )
{
    if ( !path || !path[ 0 ] )
        return false;
    struct stat st;
    return stat ( path, &st ) == 0 && S_ISREG ( st.st_mode );
}

bool sv_dir_exists ( const char* path )
{
    if ( !path || !path[ 0 ] )
        return false;
    struct stat st;
    return stat ( path, &st ) == 0 && S_ISDIR ( st.st_mode );
}

bool sv_path_exists ( const char* path )
{
    if ( !path || !path[ 0 ] )
        return false;
    struct stat st;
    return lstat ( path, &st ) == 0;
}

bool sv_ensure_dir ( const char* path )
{
    if ( !path || !path[ 0 ] )
        return false;
    char tmp[ SV_MAX_PATH ];
    sv_strlcpy ( tmp, path, sizeof ( tmp ) );
    sv_path_normalize ( tmp );
    if ( sv_dir_exists ( tmp ) )
        return true;

    size_t len = strlen ( tmp );
    for ( size_t i = 1; i < len; ++i )
    {
        if ( tmp[ i ] == '/' )
        {
            tmp[ i ] = '\0';
            if ( tmp[ 0 ] && !sv_dir_exists ( tmp ) )
            {
                mkdir ( tmp, 0755 );
            }
            tmp[ i ] = '/';
        }
    }
    if ( mkdir ( tmp, 0755 ) != 0 && errno != EEXIST )
    {
        return sv_dir_exists ( tmp );
    }
    return true;
}

bool sv_ensure_writable_tree ( const char* path )
{
    if ( !path || !path[ 0 ] )
        return false;
    struct stat st;
    if ( lstat ( path, &st ) != 0 )
        return true;
    if ( S_ISLNK ( st.st_mode ) )
        return true;
    if ( S_ISDIR ( st.st_mode ) )
    {
        chmod ( path, ( st.st_mode & 0777 ) | 0700 );
        DIR* d = opendir ( path );
        if ( !d )
            return false;
        struct dirent* ent;
        while ( ( ent = readdir ( d ) ) != nullptr )
        {
            if ( strcmp ( ent->d_name, "." ) == 0 || strcmp ( ent->d_name, ".." ) == 0 )
                continue;
            char child[ SV_MAX_PATH ];
            sv_path_join ( child, sizeof ( child ), path, ent->d_name );
            sv_ensure_writable_tree ( child );
        }
        closedir ( d );
        return true;
    }
    chmod ( path, ( st.st_mode & 0777 ) | 0600 );
    return true;
}

bool sv_copy_file ( const char* src, const char* dst )
{
    if ( !src || !dst )
        return false;
    char parent[ SV_MAX_PATH ];
    sv_path_dirname ( parent, sizeof ( parent ), dst );
    if ( parent[ 0 ] )
        sv_ensure_dir ( parent );

    int in_fd = open ( src, O_RDONLY );
    if ( in_fd < 0 )
        return false;
    struct stat st;
    mode_t      mode = 0644;
    if ( fstat ( in_fd, &st ) == 0 )
        mode = ( st.st_mode & 0777 ) ? ( st.st_mode & 0777 ) : 0644;

    int out_fd = open ( dst, O_WRONLY | O_CREAT | O_TRUNC, mode );
    if ( out_fd < 0 )
    {
        close ( in_fd );
        return false;
    }

    uint8_t buf[ 65536 ];
    bool    ok = true;
    ssize_t r;
    while ( ( r = read ( in_fd, buf, sizeof ( buf ) ) ) > 0 )
    {
        size_t off = 0;
        while ( off < (size_t) r )
        {
            ssize_t w = write ( out_fd, buf + off, (size_t) r - off );
            if ( w <= 0 )
            {
                if ( w < 0 && errno == EINTR )
                    continue;
                ok = false;
                break;
            }
            off += (size_t) w;
        }
        if ( !ok )
            break;
    }
    if ( r < 0 )
        ok = false;
    close ( in_fd );
    if ( close ( out_fd ) != 0 )
        ok = false;
    return ok;
}

static atomic_uint_fast64_t g_atomic_seq = 0;

bool sv_copy_file_atomic_sync ( const char* src, const char* dst, char* out_sha256, size_t hex_cap )
{
    if ( !src || !dst )
        return false;
    char parent[ SV_MAX_PATH ];
    sv_path_dirname ( parent, sizeof ( parent ), dst );
    if ( parent[ 0 ] && !sv_ensure_dir ( parent ) )
        return false;

    char src_hex[ 65 ] = "";
    if ( !sv_sha256_file_hex ( src, src_hex ) )
        return false;

    uint64_t seq = atomic_fetch_add ( &g_atomic_seq, 1 );
    char     tmp[ SV_MAX_PATH ];
    if ( parent[ 0 ] )
    {
        snprintf (
            tmp,
            sizeof ( tmp ),
            "%s/.uploading_%d_%llu.tmp",
            parent,
            (int) getpid (),
            (unsigned long long) seq
        );
    }
    else
    {
        snprintf ( tmp, sizeof ( tmp ), ".uploading_%d_%llu.tmp", (int) getpid (), (unsigned long long) seq );
    }

    int in_fd = open ( src, O_RDONLY );
    if ( in_fd < 0 )
        return false;
    int out_fd = open ( tmp, O_WRONLY | O_CREAT | O_EXCL, 0644 );
    if ( out_fd < 0 )
    {
        close ( in_fd );
        return false;
    }

    EVP_MD_CTX* ctx     = EVP_MD_CTX_new ();
    bool        hash_ok = ctx && EVP_DigestInit_ex ( ctx, EVP_sha256 (), nullptr ) == 1;

    uint8_t buf[ 65536 ];
    bool    ok = hash_ok;
    ssize_t r  = 0;
    while ( ok && ( r = read ( in_fd, buf, sizeof ( buf ) ) ) > 0 )
    {
        EVP_DigestUpdate ( ctx, buf, (size_t) r );
        size_t off = 0;
        while ( off < (size_t) r )
        {
            ssize_t w = write ( out_fd, buf + off, (size_t) r - off );
            if ( w <= 0 )
            {
                if ( w < 0 && errno == EINTR )
                    continue;
                ok = false;
                break;
            }
            off += (size_t) w;
        }
    }
    if ( r < 0 )
        ok = false;
    close ( in_fd );

    if ( ok && fsync ( out_fd ) != 0 )
        ok = false;
    if ( close ( out_fd ) != 0 )
        ok = false;

    uint8_t      digest[ 32 ] = { 0 };
    unsigned int dlen         = 0;
    if ( ok && ( !EVP_DigestFinal_ex ( ctx, digest, &dlen ) || dlen != 32 ) )
        ok = false;
    if ( ctx )
        EVP_MD_CTX_free ( ctx );

    if ( ok )
    {
        char tmp_hex[ 65 ] = "";
        sv_bytes_to_hex ( digest, 32, tmp_hex );
        if ( strcmp ( src_hex, tmp_hex ) != 0 )
            ok = false;
        if ( ok && out_sha256 && hex_cap >= 65 )
            sv_strlcpy ( out_sha256, tmp_hex, hex_cap );
    }

    if ( ok )
    {
        if ( rename ( tmp, dst ) != 0 )
            ok = false;
    }
    if ( !ok )
    {
        unlink ( tmp );
    }
    return ok;
}

bool sv_copy_tree ( const char* src_dir, const char* dst_dir )
{
    if ( !src_dir || !dst_dir )
        return false;
    if ( !sv_dir_exists ( src_dir ) )
        return false;
    if ( !sv_ensure_dir ( dst_dir ) )
        return false;

    DIR* d = opendir ( src_dir );
    if ( !d )
        return false;
    bool           ok = true;
    struct dirent* ent;
    while ( ( ent = readdir ( d ) ) != nullptr )
    {
        if ( strcmp ( ent->d_name, "." ) == 0 || strcmp ( ent->d_name, ".." ) == 0 )
            continue;
        char s_child[ SV_MAX_PATH ], d_child[ SV_MAX_PATH ];
        sv_path_join ( s_child, sizeof ( s_child ), src_dir, ent->d_name );
        sv_path_join ( d_child, sizeof ( d_child ), dst_dir, ent->d_name );
        struct stat st;
        if ( lstat ( s_child, &st ) != 0 || S_ISLNK ( st.st_mode ) )
            continue;
        if ( S_ISDIR ( st.st_mode ) )
        {
            if ( !sv_copy_tree ( s_child, d_child ) )
            {
                ok = false;
                break;
            }
        }
        else if ( S_ISREG ( st.st_mode ) )
        {
            if ( !sv_copy_file ( s_child, d_child ) )
            {
                ok = false;
                break;
            }
        }
    }
    closedir ( d );
    return ok;
}

bool sv_remove_tree ( const char* path )
{
    if ( !path || !path[ 0 ] )
        return false;
    struct stat st;
    if ( lstat ( path, &st ) != 0 )
        return true;
    if ( S_ISDIR ( st.st_mode ) )
    {
        DIR* d = opendir ( path );
        if ( !d )
            return false;
        bool           ok = true;
        struct dirent* ent;
        while ( ( ent = readdir ( d ) ) != nullptr )
        {
            if ( strcmp ( ent->d_name, "." ) == 0 || strcmp ( ent->d_name, ".." ) == 0 )
                continue;
            char child[ SV_MAX_PATH ];
            sv_path_join ( child, sizeof ( child ), path, ent->d_name );
            if ( !sv_remove_tree ( child ) )
                ok = false;
        }
        closedir ( d );
        if ( rmdir ( path ) != 0 )
            ok = false;
        return ok;
    }
    return unlink ( path ) == 0;
}

static uint64_t timespec_to_ms ( const struct timespec* ts )
{
    return (uint64_t) ts->tv_sec * 1000ULL + (uint64_t) ( ts->tv_nsec / 1000000ULL );
}

uint64_t sv_file_mtime_ms ( const char* path )
{
    if ( !path || !path[ 0 ] )
        return 0;
    struct stat st;
    if ( stat ( path, &st ) != 0 )
        return 0;
    return timespec_to_ms ( &st.st_mtim );
}

static void walk_stats_rec (
    const char*      path,
    bool             ignore_backup_info,
    bool             gameplay_only,
    const char*      game_id,
    const char*      logical,
    SvGameplayStats* stats,
    int              depth
)
{
    if ( depth > 32 || ( gameplay_only && sv_is_non_save_child ( sv_path_basename ( path ) ) ) )
        return;
    struct stat st;
    if ( lstat ( path, &st ) || S_ISLNK ( st.st_mode ) )
        return;
    if ( S_ISREG ( st.st_mode ) )
    {
        SvProgressRole role = game_id ? sv_progress_role ( game_id, logical ? logical : path ) : SV_PROGRESS_MAIN;
        if ( role == SV_PROGRESS_IGNORE || ( game_id && role == SV_PROGRESS_MAIN && !st.st_size ) )
            return;
        ++stats->selected;
        if ( role != SV_PROGRESS_MAIN )
            return;
        stats->size += (uint64_t) st.st_size;
        ++stats->files;
        uint64_t ms = timespec_to_ms ( &st.st_mtim );
        if ( ms > stats->mtime )
            stats->mtime = ms;
        return;
    }
    if ( !S_ISDIR ( st.st_mode ) )
        return;
    DIR* d = opendir ( path );
    if ( !d )
        return;
    struct dirent* ent;
    while ( ( ent = readdir ( d ) ) )
    {
        if ( !strcmp ( ent->d_name, "." ) || !strcmp ( ent->d_name, ".." ) )
            continue;
        if ( ignore_backup_info && !sv_strcasecmp ( ent->d_name, "backup_info.json" ) )
            continue;
        char child[ SV_MAX_PATH ], mapped[ SV_MAX_PATH ];
        if ( strlen ( path ) + strlen ( ent->d_name ) + 2 > sizeof ( child ) )
            continue;
        sv_path_join ( child, sizeof ( child ), path, ent->d_name );
        if ( logical )
        {
            if ( strlen ( logical ) + strlen ( ent->d_name ) + 2 > sizeof ( mapped ) )
                continue;
            sv_path_join ( mapped, sizeof ( mapped ), logical, ent->d_name );
        }
        walk_stats_rec (
            child,
            ignore_backup_info,
            gameplay_only,
            game_id,
            logical ? mapped : nullptr,
            stats,
            depth + 1
        );
    }
    closedir ( d );
}

void sv_walk_stats ( const char* path, bool ignore_backup_info, uint64_t* size, uint64_t* mtime, uint64_t* files )
{
    SvGameplayStats stats = { 0 };
    if ( path && path[ 0 ] )
        walk_stats_rec ( path, ignore_backup_info, false, nullptr, nullptr, &stats, 0 );
    if ( size )
        *size = stats.size;
    if ( mtime )
        *mtime = stats.mtime;
    if ( files )
        *files = stats.files;
}

SvGameplayStats sv_walk_progress_stats ( const char* game_id, const char* path, const char* logical_path )
{
    SvGameplayStats stats = { 0 };
    if ( path && path[ 0 ] )
        walk_stats_rec ( path, true, true, game_id, logical_path, &stats, 0 );
    return stats;
}

void sv_walk_gameplay_stats ( const char* path, uint64_t* size, uint64_t* mtime, uint64_t* files )
{
    SvGameplayStats stats = sv_walk_progress_stats ( nullptr, path, nullptr );
    if ( size )
        *size = stats.size;
    if ( mtime )
        *mtime = stats.mtime;
    if ( files )
        *files = stats.files;
}

bool sv_read_entire_file ( const char* path, char** out_buf, size_t* out_len )
{
    if ( out_buf )
        *out_buf = nullptr;
    if ( out_len )
        *out_len = 0;
    if ( !path || !path[ 0 ] )
        return false;
    FILE* fp = fopen ( path, "rb" );
    if ( !fp )
        return false;
    if ( fseek ( fp, 0, SEEK_END ) != 0 )
    {
        fclose ( fp );
        return false;
    }
    long sz = ftell ( fp );
    if ( sz < 0 || (uint64_t) sz > ( 256ULL * 1024ULL * 1024ULL ) )
    {
        fclose ( fp );
        return false;
    }
    rewind ( fp );
    char* buf = (char*) malloc ( (size_t) sz + 1 );
    if ( !buf )
    {
        fclose ( fp );
        return false;
    }
    size_t rd = sz > 0 ? fread ( buf, 1, (size_t) sz, fp ) : 0;
    fclose ( fp );
    buf[ rd ] = '\0';
    if ( out_buf )
        *out_buf = buf;
    else
        free ( buf );
    if ( out_len )
        *out_len = rd;
    return true;
}

bool sv_write_entire_file ( const char* path, const void* data, size_t len )
{
    if ( !path || !path[ 0 ] )
        return false;
    char parent[ SV_MAX_PATH ];
    sv_path_dirname ( parent, sizeof ( parent ), path );
    if ( parent[ 0 ] )
        sv_ensure_dir ( parent );
    FILE* fp = fopen ( path, "wb" );
    if ( !fp )
        return false;
    bool ok = ( len == 0 ) || ( fwrite ( data, 1, len, fp ) == len );
    if ( fclose ( fp ) != 0 )
        ok = false;
    return ok;
}

bool sv_write_entire_file_atomic ( const char* path, const void* data, size_t len )
{
    if ( !path || !path[ 0 ] )
        return false;
    char parent[ SV_MAX_PATH ];
    sv_path_dirname ( parent, sizeof ( parent ), path );
    if ( parent[ 0 ] && !sv_ensure_dir ( parent ) )
        return false;

    uint64_t seq = atomic_fetch_add ( &g_atomic_seq, 1 );
    char     tmp[ SV_MAX_PATH ];
    if ( parent[ 0 ] )
    {
        snprintf ( tmp, sizeof ( tmp ), "%s/.tmp_%d_%llu", parent, (int) getpid (), (unsigned long long) seq );
    }
    else
    {
        snprintf ( tmp, sizeof ( tmp ), ".tmp_%d_%llu", (int) getpid (), (unsigned long long) seq );
    }
    int fd = open ( tmp, O_WRONLY | O_CREAT | O_EXCL, 0644 );
    if ( fd < 0 )
        return false;
    const uint8_t* p   = (const uint8_t*) data;
    size_t         off = 0;
    bool           ok  = true;
    while ( off < len )
    {
        ssize_t w = write ( fd, p + off, len - off );
        if ( w <= 0 )
        {
            if ( w < 0 && errno == EINTR )
                continue;
            ok = false;
            break;
        }
        off += (size_t) w;
    }
    if ( ok && fsync ( fd ) != 0 )
        ok = false;
    if ( close ( fd ) != 0 )
        ok = false;
    if ( ok && rename ( tmp, path ) != 0 )
        ok = false;
    if ( !ok )
        unlink ( tmp );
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
        snprintf ( out, cap, "%.1f MB", (double) bytes / ( 1024.0 * 1024.0 ) );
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
        sv_strlcpy ( out, "--", cap );
        return;
    }
    time_t    sec = (time_t) ( unix_ms / 1000ULL );
    struct tm tm_loc;
    if ( !localtime_r ( &sec, &tm_loc ) )
    {
        sv_strlcpy ( out, "--", cap );
        return;
    }
    snprintf (
        out,
        cap,
        "%04d-%02d-%02d %02d:%02d:%02d",
        tm_loc.tm_year + 1900,
        tm_loc.tm_mon + 1,
        tm_loc.tm_mday,
        tm_loc.tm_hour,
        tm_loc.tm_min,
        tm_loc.tm_sec
    );
}

void sv_format_version_now ( char* out, size_t cap )
{
    sv_format_timestamp_id ( sv_now_unix_ms (), out, cap );
}

void sv_format_timestamp_id ( uint64_t unix_ms, char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    time_t    sec = (time_t) ( unix_ms / 1000ULL );
    struct tm tm_loc;
    if ( !localtime_r ( &sec, &tm_loc ) )
    {
        sv_strlcpy ( out, "1970-01-01_00-00-00", cap );
        return;
    }
    snprintf (
        out,
        cap,
        "%04d-%02d-%02d_%02d-%02d-%02d",
        tm_loc.tm_year + 1900,
        tm_loc.tm_mon + 1,
        tm_loc.tm_mday,
        tm_loc.tm_hour,
        tm_loc.tm_min,
        tm_loc.tm_sec
    );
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
    size_t len = strlen ( out );
    if ( len >= 19 && out[ 4 ] == '-' && out[ 7 ] == '-' && out[ 10 ] == '_' && out[ 13 ] == '-' && out[ 16 ] == '-' )
    {
        out[ 10 ] = ' ';
        out[ 13 ] = ':';
        out[ 16 ] = ':';
    }
}

uint64_t sv_now_unix_ms ( void )
{
    struct timespec ts;
    clock_gettime ( CLOCK_REALTIME, &ts );
    return timespec_to_ms ( &ts );
}

uint64_t sv_now_unix_sec ( void )
{
    struct timespec ts;
    clock_gettime ( CLOCK_REALTIME, &ts );
    return (uint64_t) ts.tv_sec;
}

bool sv_glob_match_ci ( const char* pattern, const char* text )
{
    if ( !pattern || !text )
        return false;
    const char *p = pattern, *t = text;
    const char *star_p = nullptr, *star_t = nullptr;
    while ( *t )
    {
        if ( *p == '*' )
        {
            star_p = p++;
            star_t = t;
        }
        else if ( *p == '?' || tolower ( (unsigned char) *p ) == tolower ( (unsigned char) *t ) )
        {
            ++p;
            ++t;
        }
        else if ( star_p )
        {
            p = star_p + 1;
            t = ++star_t;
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

typedef struct GlobSeg
{
    char seg[ 256 ];
} GlobSeg;

static void glob_expand_segs (
    const char*    cur_dir,
    const GlobSeg* segs,
    size_t         idx,
    size_t         count,
    SvStrList*     out_paths,
    int            depth
)
{
    if ( depth > 32 )
        return;
    if ( idx == count )
    {
        if ( sv_path_exists ( cur_dir ) )
        {
            sv_strlist_push_unique_ci ( out_paths, cur_dir );
        }
        return;
    }
    const char* seg = segs[ idx ].seg;
    if ( strcmp ( seg, "**" ) == 0 )
    {
        glob_expand_segs ( cur_dir, segs, idx + 1, count, out_paths, depth + 1 );
        DIR* d = opendir ( cur_dir );
        if ( !d )
            return;
        struct dirent* ent;
        while ( ( ent = readdir ( d ) ) != nullptr )
        {
            if ( strcmp ( ent->d_name, "." ) == 0 || strcmp ( ent->d_name, ".." ) == 0 )
                continue;
            char child[ SV_MAX_PATH ];
            sv_path_join ( child, sizeof ( child ), cur_dir, ent->d_name );
            if ( sv_dir_exists ( child ) )
            {
                glob_expand_segs ( child, segs, idx, count, out_paths, depth + 1 );
            }
        }
        closedir ( d );
        return;
    }

    bool has_wc = ( strchr ( seg, '*' ) != nullptr || strchr ( seg, '?' ) != nullptr );
    if ( !has_wc )
    {
        char direct[ SV_MAX_PATH ];
        sv_path_join ( direct, sizeof ( direct ), cur_dir, seg );
        if ( sv_path_exists ( direct ) )
        {
            glob_expand_segs ( direct, segs, idx + 1, count, out_paths, depth + 1 );
            return;
        }
    }

    DIR* d = opendir ( cur_dir );
    if ( !d )
        return;
    struct dirent* ent;
    while ( ( ent = readdir ( d ) ) != nullptr )
    {
        if ( strcmp ( ent->d_name, "." ) == 0 || strcmp ( ent->d_name, ".." ) == 0 )
            continue;
        if ( sv_glob_match_ci ( seg, ent->d_name ) )
        {
            char child[ SV_MAX_PATH ];
            sv_path_join ( child, sizeof ( child ), cur_dir, ent->d_name );
            glob_expand_segs ( child, segs, idx + 1, count, out_paths, depth + 1 );
        }
    }
    closedir ( d );
}

void sv_glob_expand ( const char* pattern, SvStrList* out_paths )
{
    if ( !pattern || !pattern[ 0 ] || !out_paths )
        return;
    char norm[ SV_MAX_PATH ];
    sv_strlcpy ( norm, pattern, sizeof ( norm ) );
    sv_path_normalize ( norm );

    if ( strchr ( norm, '*' ) == nullptr && strchr ( norm, '?' ) == nullptr && sv_path_exists ( norm ) )
    {
        sv_strlist_push_unique_ci ( out_paths, norm );
        return;
    }

    GlobSeg     segs[ 64 ];
    size_t      seg_cnt             = 0;
    const char* p                   = norm;
    char        root[ SV_MAX_PATH ] = "";
    if ( *p == '/' )
    {
        sv_strlcpy ( root, "/", sizeof ( root ) );
        ++p;
    }
    else
    {
        sv_strlcpy ( root, ".", sizeof ( root ) );
    }
    while ( *p && seg_cnt < 64 )
    {
        const char* slash = strchr ( p, '/' );
        size_t      len   = slash ? (size_t) ( slash - p ) : strlen ( p );
        if ( len > 0 )
        {
            if ( len >= sizeof ( segs[ seg_cnt ].seg ) )
                len = sizeof ( segs[ seg_cnt ].seg ) - 1;
            memcpy ( segs[ seg_cnt ].seg, p, len );
            segs[ seg_cnt ].seg[ len ] = '\0';
            ++seg_cnt;
        }
        if ( !slash )
            break;
        p = slash + 1;
    }
    if ( seg_cnt == 0 )
        return;
    glob_expand_segs ( root, segs, 0, seg_cnt, out_paths, 0 );
}

bool sv_sha256_bytes ( const void* data, size_t len, uint8_t out_hash[ 32 ] )
{
    if ( !out_hash )
        return false;
    EVP_MD_CTX* ctx = EVP_MD_CTX_new ();
    if ( !ctx )
        return false;
    unsigned int dlen = 0;
    bool         ok   = EVP_DigestInit_ex ( ctx, EVP_sha256 (), nullptr ) == 1
                     && ( len == 0 || EVP_DigestUpdate ( ctx, data, len ) == 1 )
                     && EVP_DigestFinal_ex ( ctx, out_hash, &dlen ) == 1 && dlen == 32;
    EVP_MD_CTX_free ( ctx );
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
    return sv_hash_file_hex ( SV_HASH_SHA256, path, out_hex, 65 );
}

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
        return "None";
    }
}

SvHashAlgo sv_hash_algo_from_id ( const char* id )
{
    if ( !id || !id[ 0 ] )
        return SV_HASH_SHA256;
    if ( sv_strcasecmp ( id, "none" ) == 0 )
        return SV_HASH_NONE;
    if ( sv_strcasecmp ( id, "crc32" ) == 0 )
        return SV_HASH_CRC32;
    if ( sv_strcasecmp ( id, "xxh64" ) == 0 )
        return SV_HASH_XXH64;
    if ( sv_strcasecmp ( id, "md5" ) == 0 )
        return SV_HASH_MD5;
    if ( sv_strcasecmp ( id, "sha1" ) == 0 )
        return SV_HASH_SHA1;
    if ( sv_strcasecmp ( id, "sha512" ) == 0 )
        return SV_HASH_SHA512;
    return SV_HASH_SHA256;
}

static inline uint64_t rotl64 ( uint64_t x, int r )
{
    return ( x << r ) | ( x >> ( 64 - r ) );
}
static inline uint64_t read64_le ( const uint8_t* p )
{
    uint64_t v = 0;
    for ( int i = 0; i < 8; ++i )
        v |= ( (uint64_t) p[ i ] ) << ( i * 8 );
    return v;
}
static inline uint32_t read32_le ( const uint8_t* p )
{
    return (uint32_t) p[ 0 ] | ( (uint32_t) p[ 1 ] << 8 ) | ( (uint32_t) p[ 2 ] << 16 ) | ( (uint32_t) p[ 3 ] << 24 );
}
static uint64_t xxh64_bytes ( const uint8_t* data, size_t len )
{
    static const uint64_t P1  = 0x9E3779B185EBCA87ULL;
    static const uint64_t P2  = 0xC2B2AE3D27D4EB4FULL;
    static const uint64_t P3  = 0x165667B19E3779F9ULL;
    static const uint64_t P4  = 0x85EBCA77C2B2AE63ULL;
    static const uint64_t P5  = 0x27D4EB2F165667C5ULL;
    const uint8_t*        p   = data;
    const uint8_t*        end = data + len;
    uint64_t              h64;
    if ( len >= 32 )
    {
        uint64_t       v1 = P1 + P2, v2 = P2, v3 = 0, v4 = 0ULL - P1;
        const uint8_t* limit = end - 32;
        while ( p <= limit )
        {
            v1 = rotl64 ( v1 + read64_le ( p ) * P2, 31 ) * P1;
            p += 8;
            v2 = rotl64 ( v2 + read64_le ( p ) * P2, 31 ) * P1;
            p += 8;
            v3 = rotl64 ( v3 + read64_le ( p ) * P2, 31 ) * P1;
            p += 8;
            v4 = rotl64 ( v4 + read64_le ( p ) * P2, 31 ) * P1;
            p += 8;
        }
        h64              = rotl64 ( v1, 1 ) + rotl64 ( v2, 7 ) + rotl64 ( v3, 12 ) + rotl64 ( v4, 18 );
        uint64_t vs[ 4 ] = { v1, v2, v3, v4 };
        for ( int i = 0; i < 4; ++i )
        {
            uint64_t v = rotl64 ( vs[ i ] * P2, 31 ) * P1;
            h64        = ( h64 ^ v ) * P1 + P4;
        }
    }
    else
    {
        h64 = P5;
    }
    h64 += (uint64_t) len;
    while ( p + 8 <= end )
    {
        uint64_t k1 = rotl64 ( read64_le ( p ) * P2, 31 ) * P1;
        h64         = rotl64 ( h64 ^ k1, 27 ) * P1 + P4;
        p += 8;
    }
    if ( p + 4 <= end )
    {
        h64 ^= (uint64_t) read32_le ( p ) * P1;
        h64 = rotl64 ( h64, 23 ) * P2 + P3;
        p += 4;
    }
    while ( p < end )
    {
        h64 ^= (uint64_t) ( *p ) * P5;
        h64 = rotl64 ( h64, 11 ) * P1;
        ++p;
    }
    h64 ^= h64 >> 33;
    h64 *= P2;
    h64 ^= h64 >> 29;
    h64 *= P3;
    h64 ^= h64 >> 32;
    return h64;
}

static const EVP_MD* evp_for_algo ( SvHashAlgo algo )
{
    switch ( algo )
    {
    case SV_HASH_MD5:
        return EVP_md5 ();
    case SV_HASH_SHA1:
        return EVP_sha1 ();
    case SV_HASH_SHA256:
        return EVP_sha256 ();
    case SV_HASH_SHA512:
        return EVP_sha512 ();
    default:
        return nullptr;
    }
}

bool sv_hash_bytes_hex ( SvHashAlgo algo, const void* data, size_t len, char* out_hex, size_t hex_cap )
{
    if ( !out_hex || hex_cap == 0 )
        return false;
    out_hex[ 0 ] = '\0';
    if ( algo == SV_HASH_NONE )
        return true;
    if ( algo == SV_HASH_CRC32 )
    {
        if ( hex_cap < 9 )
            return false;
        uLong c = crc32 ( 0L, Z_NULL, 0 );
        if ( len > 0 && data )
            c = crc32 ( c, (const Bytef*) data, (uInt) len );
        snprintf ( out_hex, hex_cap, "%08lx", (unsigned long) ( c & 0xFFFFFFFFUL ) );
        return true;
    }
    if ( algo == SV_HASH_XXH64 )
    {
        if ( hex_cap < 17 )
            return false;
        uint64_t h = xxh64_bytes ( (const uint8_t*) data, len );
        snprintf ( out_hex, hex_cap, "%016llx", (unsigned long long) h );
        return true;
    }
    const EVP_MD* md = evp_for_algo ( algo );
    if ( !md )
        return false;
    uint8_t      digest[ EVP_MAX_MD_SIZE ];
    unsigned int dlen = 0;
    EVP_MD_CTX*  ctx  = EVP_MD_CTX_new ();
    if ( !ctx )
        return false;
    bool ok = EVP_DigestInit_ex ( ctx, md, nullptr ) == 1 && ( len == 0 || EVP_DigestUpdate ( ctx, data, len ) == 1 )
           && EVP_DigestFinal_ex ( ctx, digest, &dlen ) == 1 && (size_t) ( dlen * 2 + 1 ) <= hex_cap;
    EVP_MD_CTX_free ( ctx );
    if ( ok )
        sv_bytes_to_hex ( digest, dlen, out_hex );
    return ok;
}

bool sv_hash_file_hex ( SvHashAlgo algo, const char* path, char* out_hex, size_t hex_cap )
{
    if ( !out_hex || hex_cap == 0 || !path )
        return false;
    out_hex[ 0 ] = '\0';
    if ( algo == SV_HASH_NONE )
        return true;
    if ( algo == SV_HASH_XXH64 )
    {
        char*  buf = nullptr;
        size_t len = 0;
        if ( !sv_read_entire_file ( path, &buf, &len ) )
            return false;
        bool ok = sv_hash_bytes_hex ( SV_HASH_XXH64, buf, len, out_hex, hex_cap );
        free ( buf );
        return ok;
    }
    FILE* fp = fopen ( path, "rb" );
    if ( !fp )
        return false;
    if ( algo == SV_HASH_CRC32 )
    {
        if ( hex_cap < 9 )
        {
            fclose ( fp );
            return false;
        }
        uLong   c = crc32 ( 0L, Z_NULL, 0 );
        uint8_t buf[ 65536 ];
        size_t  rd;
        while ( ( rd = fread ( buf, 1, sizeof ( buf ), fp ) ) > 0 )
        {
            c = crc32 ( c, buf, (uInt) rd );
        }
        bool ok = !ferror ( fp );
        fclose ( fp );
        if ( ok )
            snprintf ( out_hex, hex_cap, "%08lx", (unsigned long) ( c & 0xFFFFFFFFUL ) );
        return ok;
    }
    const EVP_MD* md = evp_for_algo ( algo );
    if ( !md )
    {
        fclose ( fp );
        return false;
    }
    EVP_MD_CTX* ctx = EVP_MD_CTX_new ();
    if ( !ctx || EVP_DigestInit_ex ( ctx, md, nullptr ) != 1 )
    {
        if ( ctx )
            EVP_MD_CTX_free ( ctx );
        fclose ( fp );
        return false;
    }
    uint8_t buf[ 65536 ];
    size_t  rd;
    bool    ok = true;
    while ( ( rd = fread ( buf, 1, sizeof ( buf ), fp ) ) > 0 )
    {
        if ( EVP_DigestUpdate ( ctx, buf, rd ) != 1 )
        {
            ok = false;
            break;
        }
    }
    if ( ferror ( fp ) )
        ok = false;
    fclose ( fp );
    uint8_t      digest[ EVP_MAX_MD_SIZE ];
    unsigned int dlen = 0;
    if ( ok && ( EVP_DigestFinal_ex ( ctx, digest, &dlen ) != 1 || (size_t) ( dlen * 2 + 1 ) > hex_cap ) )
        ok = false;
    EVP_MD_CTX_free ( ctx );
    if ( ok )
        sv_bytes_to_hex ( digest, dlen, out_hex );
    return ok;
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
        uint32_t a   = data[ i ];
        uint32_t b   = ( i + 1 < len ) ? data[ i + 1 ] : 0;
        uint32_t c   = ( i + 2 < len ) ? data[ i + 2 ] : 0;
        uint32_t tri = ( a << 16 ) | ( b << 8 ) | c;
        out[ j++ ]   = tbl[ ( tri >> 18 ) & 0x3F ];
        out[ j++ ]   = tbl[ ( tri >> 12 ) & 0x3F ];
        out[ j++ ]   = ( i + 1 < len ) ? tbl[ ( tri >> 6 ) & 0x3F ] : '=';
        out[ j++ ]   = ( i + 2 < len ) ? tbl[ tri & 0x3F ] : '=';
    }
    out[ j ] = '\0';
    return out;
}

static int b64_val ( unsigned char c )
{
    if ( c >= 'A' && c <= 'Z' )
        return c - 'A';
    if ( c >= 'a' && c <= 'z' )
        return c - 'a' + 26;
    if ( c >= '0' && c <= '9' )
        return c - '0' + 52;
    if ( c == '+' || c == '-' )
        return 62;
    if ( c == '/' || c == '_' )
        return 63;
    return -1;
}

bool sv_base64_decode ( const char* b64, uint8_t** out_data, size_t* out_len )
{
    if ( out_data )
        *out_data = nullptr;
    if ( out_len )
        *out_len = 0;
    if ( !b64 )
        return false;
    size_t   len = strlen ( b64 );
    uint8_t* buf = (uint8_t*) malloc ( ( len * 3 ) / 4 + 4 );
    if ( !buf )
        return false;
    size_t   j    = 0;
    uint32_t acc  = 0;
    int      bits = 0;
    for ( size_t i = 0; i < len; ++i )
    {
        unsigned char c = (unsigned char) b64[ i ];
        if ( c == '=' || isspace ( c ) )
            continue;
        int v = b64_val ( c );
        if ( v < 0 )
        {
            free ( buf );
            return false;
        }
        acc = ( acc << 6 ) | (uint32_t) v;
        bits += 6;
        if ( bits >= 8 )
        {
            bits -= 8;
            buf[ j++ ] = (uint8_t) ( ( acc >> bits ) & 0xFF );
        }
    }
    if ( out_data )
        *out_data = buf;
    else
        free ( buf );
    if ( out_len )
        *out_len = j;
    return true;
}

void sv_url_encode ( const char* in, char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    static const char hex[] = "0123456789ABCDEF";
    size_t            w     = 0;
    for ( size_t i = 0; in && in[ i ] && w + 1 < cap; ++i )
    {
        unsigned char c = (unsigned char) in[ i ];
        if ( isalnum ( c ) || c == '-' || c == '_' || c == '.' || c == '~' )
        {
            out[ w++ ] = (char) c;
        }
        else
        {
            if ( w + 3 >= cap )
                break;
            out[ w++ ] = '%';
            out[ w++ ] = hex[ ( c >> 4 ) & 0xF ];
            out[ w++ ] = hex[ c & 0xF ];
        }
    }
    out[ w ] = '\0';
}

bool sv_random_bytes ( uint8_t* out, size_t len )
{
    if ( !out || len == 0 )
        return false;
    return RAND_bytes ( out, (int) len ) == 1;
}

static void derive_local_key ( uint8_t out_key[ 32 ] )
{
    char  mid[ 256 ] = "";
    FILE* fp         = fopen ( "/etc/machine-id", "rb" );
    if ( fp )
    {
        size_t r = fread ( mid, 1, sizeof ( mid ) - 1, fp );
        mid[ r ] = '\0';
        fclose ( fp );
    }
    char seed[ 512 ];
    snprintf ( seed, sizeof ( seed ), "GameSaver-Linux-%u-%s", (unsigned) getuid (), mid );
    sv_sha256_bytes ( seed, strlen ( seed ), out_key );
    sv_secure_zero ( seed, sizeof ( seed ) );
}

char* sv_secret_protect_str ( const char* plain )
{
    if ( !plain || !plain[ 0 ] )
        return strdup ( "" );
    uint8_t key[ 32 ], iv[ 12 ], tag[ 16 ];
    derive_local_key ( key );
    if ( !sv_random_bytes ( iv, sizeof ( iv ) ) )
    {
        sv_secure_zero ( key, sizeof ( key ) );
        return nullptr;
    }
    size_t   plen = strlen ( plain );
    uint8_t* blob = (uint8_t*) malloc ( 12 + 16 + plen );
    if ( !blob )
    {
        sv_secure_zero ( key, sizeof ( key ) );
        return nullptr;
    }
    memcpy ( blob, iv, 12 );

    EVP_CIPHER_CTX* ctx  = EVP_CIPHER_CTX_new ();
    int             outl = 0, finl = 0;
    bool            ok = ctx && EVP_EncryptInit_ex ( ctx, EVP_aes_256_gcm (), nullptr, nullptr, nullptr ) == 1
                      && EVP_CIPHER_CTX_ctrl ( ctx, EVP_CTRL_GCM_SET_IVLEN, 12, nullptr ) == 1
                      && EVP_EncryptInit_ex ( ctx, nullptr, nullptr, key, iv ) == 1
                      && EVP_EncryptUpdate ( ctx, blob + 28, &outl, (const uint8_t*) plain, (int) plen ) == 1
                      && EVP_EncryptFinal_ex ( ctx, blob + 28 + outl, &finl ) == 1
                      && EVP_CIPHER_CTX_ctrl ( ctx, EVP_CTRL_GCM_GET_TAG, 16, tag ) == 1;
    if ( ctx )
        EVP_CIPHER_CTX_free ( ctx );
    sv_secure_zero ( key, sizeof ( key ) );
    if ( !ok )
    {
        free ( blob );
        return nullptr;
    }
    memcpy ( blob + 12, tag, 16 );
    char* b64 = sv_base64_encode ( blob, 28 + (size_t) ( outl + finl ), false );
    free ( blob );
    if ( !b64 )
        return nullptr;
    size_t blen = strlen ( b64 );
    char*  res  = (char*) malloc ( 5 + blen + 1 );
    if ( res )
    {
        memcpy ( res, "ENC2:", 5 );
        memcpy ( res + 5, b64, blen + 1 );
    }
    free ( b64 );
    return res;
}

char* sv_secret_unprotect_str ( const char* cipher )
{
    if ( !cipher || !cipher[ 0 ] )
        return strdup ( "" );
    if ( strncmp ( cipher, "ENC2:", 5 ) != 0 )
    {
        return strdup ( cipher );
    }
    uint8_t* blob = nullptr;
    size_t   blen = 0;
    if ( !sv_base64_decode ( cipher + 5, &blob, &blen ) || blen < 28 )
    {
        free ( blob );
        return nullptr;
    }
    uint8_t key[ 32 ];
    derive_local_key ( key );
    const uint8_t* iv     = blob;
    const uint8_t* tag    = blob + 12;
    const uint8_t* ct     = blob + 28;
    size_t         ct_len = blen - 28;

    char* plain = (char*) malloc ( ct_len + 1 );
    if ( !plain )
    {
        sv_secure_zero ( key, sizeof ( key ) );
        free ( blob );
        return nullptr;
    }
    EVP_CIPHER_CTX* ctx  = EVP_CIPHER_CTX_new ();
    int             outl = 0, finl = 0;
    bool            ok = ctx && EVP_DecryptInit_ex ( ctx, EVP_aes_256_gcm (), nullptr, nullptr, nullptr ) == 1
                      && EVP_CIPHER_CTX_ctrl ( ctx, EVP_CTRL_GCM_SET_IVLEN, 12, nullptr ) == 1
                      && EVP_DecryptInit_ex ( ctx, nullptr, nullptr, key, iv ) == 1
                      && ( ct_len == 0 || EVP_DecryptUpdate ( ctx, (uint8_t*) plain, &outl, ct, (int) ct_len ) == 1 )
                      && EVP_CIPHER_CTX_ctrl ( ctx, EVP_CTRL_GCM_SET_TAG, 16, (void*) tag ) == 1
                      && EVP_DecryptFinal_ex ( ctx, (uint8_t*) plain + outl, &finl ) == 1;
    if ( ctx )
        EVP_CIPHER_CTX_free ( ctx );
    sv_secure_zero ( key, sizeof ( key ) );
    free ( blob );
    if ( !ok )
    {
        sv_secure_zero ( plain, ct_len + 1 );
        free ( plain );
        return nullptr;
    }
    plain[ outl + finl ] = '\0';
    return plain;
}

bool sv_which_exe ( const char* name, char* out, size_t cap )
{
    if ( !name || !name[ 0 ] )
        return false;
    if ( strchr ( name, '/' ) )
    {
        if ( access ( name, X_OK ) == 0 )
        {
            if ( out )
                sv_strlcpy ( out, name, cap );
            return true;
        }
        return false;
    }
    char exe_dir[ SV_MAX_PATH ], cand[ SV_MAX_PATH ];
    sv_get_exe_dir ( exe_dir, sizeof ( exe_dir ) );
    sv_path_join ( cand, sizeof ( cand ), exe_dir, name );
    if ( access ( cand, X_OK ) == 0 )
    {
        if ( out )
            sv_strlcpy ( out, cand, cap );
        return true;
    }
    const char* path_env = getenv ( "PATH" );
    if ( !path_env )
        return false;
    char* copy = strdup ( path_env );
    if ( !copy )
        return false;
    char* saveptr = nullptr;
    for ( char* tok = strtok_r ( copy, ":", &saveptr ); tok; tok = strtok_r ( nullptr, ":", &saveptr ) )
    {
        if ( !tok[ 0 ] )
            continue;
        sv_path_join ( cand, sizeof ( cand ), tok, name );
        if ( access ( cand, X_OK ) == 0 )
        {
            if ( out )
                sv_strlcpy ( out, cand, cap );
            free ( copy );
            return true;
        }
    }
    free ( copy );
    return false;
}

int sv_exec_capture ( const char* const argv[], char* out_buf, size_t out_cap, int timeout_ms )
{
    if ( out_buf && out_cap > 0 )
        out_buf[ 0 ] = '\0';
    if ( !argv || !argv[ 0 ] )
        return -1;

    int pipefd[ 2 ];
    if ( pipe2 ( pipefd, O_CLOEXEC ) != 0 )
        return -1;

    pid_t pid = fork ();
    if ( pid < 0 )
    {
        close ( pipefd[ 0 ] );
        close ( pipefd[ 1 ] );
        return -1;
    }
    if ( pid == 0 )
    {
        close ( pipefd[ 0 ] );
        dup2 ( pipefd[ 1 ], STDOUT_FILENO );
        dup2 ( pipefd[ 1 ], STDERR_FILENO );
        close ( pipefd[ 1 ] );
        execvp ( argv[ 0 ], (char* const*) argv );
        _exit ( 127 );
    }

    close ( pipefd[ 1 ] );
    int flags = fcntl ( pipefd[ 0 ], F_GETFL, 0 );
    if ( flags >= 0 )
        fcntl ( pipefd[ 0 ], F_SETFL, flags | O_NONBLOCK );

    uint64_t deadline = timeout_ms > 0 ? sv_now_unix_ms () + (uint64_t) timeout_ms : 0;
    size_t   used     = 0;
    bool     eof      = false;
    while ( !eof )
    {
        int wait_ms = 200;
        if ( deadline > 0 )
        {
            uint64_t now = sv_now_unix_ms ();
            if ( now >= deadline )
            {
                kill ( pid, SIGKILL );
                break;
            }
            if ( (uint64_t) wait_ms > deadline - now )
                wait_ms = (int) ( deadline - now );
        }
        struct pollfd pfd = { .fd = pipefd[ 0 ], .events = POLLIN };
        int           pr  = poll ( &pfd, 1, wait_ms );
        if ( pr > 0 )
        {
            char    tmp[ 2048 ];
            ssize_t r = read ( pipefd[ 0 ], tmp, sizeof ( tmp ) );
            if ( r > 0 )
            {
                if ( out_buf && out_cap > 1 && used + 1 < out_cap )
                {
                    size_t avail = out_cap - 1 - used;
                    size_t cp    = (size_t) r < avail ? (size_t) r : avail;
                    memcpy ( out_buf + used, tmp, cp );
                    used += cp;
                    out_buf[ used ] = '\0';
                }
            }
            else if ( r == 0 )
            {
                eof = true;
            }
            else if ( errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR )
            {
                eof = true;
            }
        }
        else if ( pr == 0 )
        {
            int st = 0;
            if ( waitpid ( pid, &st, WNOHANG ) == pid )
            {
                // Drain remaining
                char    tmp[ 2048 ];
                ssize_t r;
                while ( ( r = read ( pipefd[ 0 ], tmp, sizeof ( tmp ) ) ) > 0 )
                {
                    if ( out_buf && out_cap > 1 && used + 1 < out_cap )
                    {
                        size_t avail = out_cap - 1 - used;
                        size_t cp    = (size_t) r < avail ? (size_t) r : avail;
                        memcpy ( out_buf + used, tmp, cp );
                        used += cp;
                        out_buf[ used ] = '\0';
                    }
                }
                close ( pipefd[ 0 ] );
                return WIFEXITED ( st ) ? WEXITSTATUS ( st ) : -1;
            }
        }
        else if ( errno != EINTR )
        {
            break;
        }
    }
    close ( pipefd[ 0 ] );
    int st = 0;
    if ( waitpid ( pid, &st, 0 ) < 0 )
        return -1;
    return WIFEXITED ( st ) ? WEXITSTATUS ( st ) : -1;
}
