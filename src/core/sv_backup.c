#include "sv_backup.h"

#include "cJSON.h"
#include "miniz.h"
#include "sv_config.h"
#include "sv_gamedb.h"
#include "sv_launcher.h"
#include "sv_log.h"
#include "sv_names.h"
#include "sv_progress.h"

// clang-format off
#include <bcrypt.h>
#include <tlhelp32.h>
// clang-format on

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint64_t backup_filetime_to_unix_ms ( FILETIME ft )
{
    ULARGE_INTEGER uli;
    uli.LowPart               = ft.dwLowDateTime;
    uli.HighPart              = ft.dwHighDateTime;
    const uint64_t epoch_diff = 116444736000000000ULL;
    if ( uli.QuadPart < epoch_diff )
        return 0;
    return ( uli.QuadPart - epoch_diff ) / 10000ULL;
}

static FILETIME backup_unix_ms_to_filetime ( uint64_t unix_ms )
{
    uint64_t ft_val = unix_ms * 10000ULL + 116444736000000000ULL;
    FILETIME ft     = { (DWORD) ( ft_val & 0xFFFFFFFFULL ), (DWORD) ( ft_val >> 32 ) };
    return ft;
}

uint64_t sv_parse_version_id_ms ( const char* ver_id )
{
    if ( !ver_id || !sv_is_timestamp_version_id ( ver_id ) )
        return 0;
    int yr = 0, mo = 0, dy = 0, hr = 0, mn = 0, sc = 0;
    if ( sscanf ( ver_id, "%4d-%2d-%2d_%2d-%2d-%2d", &yr, &mo, &dy, &hr, &mn, &sc ) != 6 )
        return 0;
    struct tm lt = { 0 };
    lt.tm_year   = yr - 1900;
    lt.tm_mon    = mo - 1;
    lt.tm_mday   = dy;
    lt.tm_hour   = hr;
    lt.tm_min    = mn;
    lt.tm_sec    = sc;
    lt.tm_isdst  = -1;
    time_t t     = mktime ( &lt );
    if ( t == (time_t) -1 || t <= 0 )
        return 0;
    return (uint64_t) t * 1000ULL;
}

static bool is_custom_game_id_ci ( const char* id )
{
    return id && ( sv_strncasecmp ( id, "custom_", 7 ) == 0 || sv_strncasecmp ( id, "custom:", 7 ) == 0 );
}

static bool is_custom_game_entry_ci ( const SvGameEntry* e )
{
    return e && ( e->is_custom || is_custom_game_id_ci ( e->id ) );
}

static bool make_stage ( const char* parent, char* out, size_t cap )
{
    static volatile LONG seq;
    if ( !parent[ 0 ] )
        parent = ".";
    if ( !sv_ensure_dir ( parent ) )
        return false;
    for ( ;; )
    {
        char leaf[ 64 ];
        snprintf (
            leaf,
            sizeof ( leaf ),
            ".gs-stage-%lu-%lu",
            GetCurrentProcessId (),
            (unsigned long) InterlockedIncrement ( &seq )
        );
        if ( strlen ( parent ) + strlen ( leaf ) + 2 > cap )
            return false;
        sv_path_join ( out, cap, parent, leaf );
        wchar_t* w = sv_utf8_to_wide ( out );
        if ( !w )
            return false;
        BOOL  ok    = CreateDirectoryW ( w, nullptr );
        DWORD error = GetLastError ();
        free ( w );
        if ( ok )
            return true;
        if ( error != ERROR_ALREADY_EXISTS )
            return false;
    }
}

static bool move_path ( const char* source, const char* target, DWORD flags )
{
    wchar_t *from = sv_utf8_to_wide ( source ), *to = sv_utf8_to_wide ( target );
    bool     ok = false;
    if ( from && to )
    {
        for ( int attempt = 0; attempt < 5; ++attempt )
        {
            if ( MoveFileExW ( from, to, flags ) )
            {
                ok = true;
                break;
            }
            DWORD err = GetLastError ();
            if ( err != ERROR_ACCESS_DENIED && err != ERROR_SHARING_VIOLATION )
                break;
            Sleep ( 15 );
        }
    }
    free ( from );
    free ( to );
    return ok;
}

static bool zip_writer_open_utf8 ( mz_zip_archive* zip, const char* utf8_path, FILE** out_fp )
{
    if ( !zip || !utf8_path || !out_fp )
        return false;
    *out_fp = nullptr;
    mz_zip_zero_struct ( zip );
    wchar_t* wp = sv_utf8_to_wide ( utf8_path );
    if ( !wp )
        return false;
    FILE* fp = _wfopen ( wp, L"wb+" );
    free ( wp );
    if ( !fp )
        return false;
    if ( !mz_zip_writer_init_cfile ( zip, fp, 0 ) )
    {
        fclose ( fp );
        return false;
    }
    *out_fp = fp;
    return true;
}

typedef struct ZipOutput
{
    mz_zip_archive zip;
    FILE*          file;
    char           stage[ SV_MAX_PATH ];
    char           path[ SV_MAX_PATH ];
} ZipOutput;

static bool open_zip_output ( ZipOutput* out, const char* dest )
{
    char parent[ SV_MAX_PATH ];
    sv_path_dirname ( parent, sizeof ( parent ), dest );
    if ( !make_stage ( parent, out->stage, sizeof ( out->stage ) ) )
        return false;
    sv_path_join ( out->path, sizeof ( out->path ), out->stage, "out.zip" );
    if ( zip_writer_open_utf8 ( &out->zip, out->path, &out->file ) )
        return true;
    sv_remove_tree ( out->stage );
    return false;
}

static bool finish_zip_output ( ZipOutput* out, bool complete, const char* dest )
{
    bool ok = complete && mz_zip_writer_finalize_archive ( &out->zip );
    if ( !mz_zip_writer_end ( &out->zip ) )
        ok = false;
    if ( fclose ( out->file ) )
        ok = false;
    if ( ok )
        ok = move_path ( out->path, dest, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH );
    sv_remove_tree ( out->stage );
    return ok;
}

static bool zip_reader_open_utf8 ( mz_zip_archive* zip, const char* utf8_path, FILE** out_fp )
{
    if ( !zip || !utf8_path || !out_fp )
        return false;
    *out_fp = nullptr;
    mz_zip_zero_struct ( zip );
    wchar_t* wp = sv_utf8_to_wide ( utf8_path );
    if ( !wp )
        return false;
    FILE* fp = _wfopen ( wp, L"rb" );
    free ( wp );
    if ( !fp )
        return false;
    if ( _fseeki64 ( fp, 0, SEEK_END ) != 0 )
    {
        fclose ( fp );
        return false;
    }
    int64_t fsz = _ftelli64 ( fp );
    _fseeki64 ( fp, 0, SEEK_SET );
    if ( fsz <= 0 || !mz_zip_reader_init_cfile ( zip, fp, (mz_uint64) fsz, 0 ) )
    {
        fclose ( fp );
        return false;
    }
    *out_fp = fp;
    return true;
}

static void sanitize_folder_id ( const char* id, char* out, size_t cap )
{
    sv_strlcpy ( out, id, cap );
    for ( char* p = out; *p; ++p )
    {
        if ( *p == ':' || *p == '/' || *p == '\\' || *p == '*' || *p == '?' || *p == '"' || *p == '<' || *p == '>'
             || *p == '|' )
        {
            *p = '_';
        }
    }
}

// ---------------------------------------------------------------------------
// Source fingerprint (存档内容去重)
// ---------------------------------------------------------------------------
// FNV-1a 64-bit over each game->paths entry in order:
//   - Registry paths contribute only a type tag (not fingerprinted).
//   - Directories are enumerated recursively; each entry contributes its
//     relative path (lowercase) + size + mtime (unix ms) for regular files.
// No backup target paths, timestamps or other unstable factors are included,
// so identical save content always yields the same fingerprint.
typedef struct SvSha256Ctx
{
    BCRYPT_ALG_HANDLE  alg;
    BCRYPT_HASH_HANDLE hash;
    uint8_t*           obj;
    bool               ok;
} SvSha256Ctx;

static bool sha256_init ( SvSha256Ctx* ctx )
{
    memset ( ctx, 0, sizeof ( *ctx ) );
    if ( BCryptOpenAlgorithmProvider ( &ctx->alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0 ) != 0 )
        return false;
    DWORD obj_len = 0, cb = 0;
    if ( BCryptGetProperty ( ctx->alg, BCRYPT_OBJECT_LENGTH, (PUCHAR) &obj_len, sizeof ( obj_len ), &cb, 0 ) != 0
         || obj_len == 0 )
    {
        BCryptCloseAlgorithmProvider ( ctx->alg, 0 );
        ctx->alg = nullptr;
        return false;
    }
    ctx->obj = (uint8_t*) malloc ( obj_len );
    if ( !ctx->obj || BCryptCreateHash ( ctx->alg, &ctx->hash, ctx->obj, obj_len, nullptr, 0, 0 ) != 0 )
    {
        free ( ctx->obj );
        ctx->obj = nullptr;
        BCryptCloseAlgorithmProvider ( ctx->alg, 0 );
        ctx->alg = nullptr;
        return false;
    }
    ctx->ok = true;
    return true;
}

static void sha256_update ( SvSha256Ctx* ctx, const void* data, size_t len )
{
    if ( !ctx || !ctx->ok || !data || len == 0 )
        return;
    if ( BCryptHashData ( ctx->hash, (PUCHAR) data, (ULONG) len, 0 ) != 0 )
        ctx->ok = false;
}

static void sha256_update_u64 ( SvSha256Ctx* ctx, uint64_t v )
{
    uint8_t buf[ 8 ];
    for ( int i = 0; i < 8; ++i )
        buf[ i ] = (uint8_t) ( ( v >> ( i * 8 ) ) & 0xFF );
    sha256_update ( ctx, buf, 8 );
}

static bool sha256_final_hex ( SvSha256Ctx* ctx, char* out_hex, size_t cap )
{
    if ( !ctx )
        return false;
    uint8_t digest[ 32 ] = { 0 };
    bool    ok = ctx->ok && cap >= 65 && ( BCryptFinishHash ( ctx->hash, digest, sizeof ( digest ), 0 ) == 0 );
    if ( ctx->hash )
        BCryptDestroyHash ( ctx->hash );
    if ( ctx->alg )
        BCryptCloseAlgorithmProvider ( ctx->alg, 0 );
    free ( ctx->obj );
    memset ( ctx, 0, sizeof ( *ctx ) );
    if ( ok )
        sv_bytes_to_hex ( digest, 32, out_hex );
    return ok;
}

static bool is_volatile_noise_rel ( const char* rel )
{
    if ( !rel || !rel[ 0 ] )
        return false;
    size_t                   n      = strlen ( rel );
    static const char* const exts[] = { ".log", ".tmp", ".temp", ".dmp", ".mdmp", ".lock", ".lck" };
    for ( size_t i = 0; i < sizeof ( exts ) / sizeof ( exts[ 0 ] ); ++i )
    {
        size_t el = strlen ( exts[ i ] );
        if ( n >= el && strcmp ( rel + n - el, exts[ i ] ) == 0 )
            return true;
    }
    const char* base = rel;
    for ( const char* p = rel; *p; ++p )
    {
        if ( *p == '/' || *p == '\\' )
            base = p + 1;
    }
    if ( strcmp ( base, "steam_autocloud.vdf" ) == 0 || strcmp ( base, "remotecache.vdf" ) == 0
         || strcmp ( base, "desktop.ini" ) == 0 || strcmp ( base, "thumbs.db" ) == 0 )
        return true;
    if ( strstr ( rel, "shadercache" ) || strstr ( rel, "pipelinecache" ) || strstr ( rel, "crashreport" ) )
        return true;
    return false;
}

typedef struct FpFileItem
{
    char*    rel;
    char*    full;
    uint64_t size;
} FpFileItem;

typedef struct FpFileList
{
    FpFileItem* items;
    size_t      count;
    size_t      cap;
} FpFileList;

static void fp_list_free ( FpFileList* list )
{
    if ( !list )
        return;
    for ( size_t i = 0; i < list->count; ++i )
    {
        free ( list->items[ i ].rel );
        free ( list->items[ i ].full );
    }
    free ( list->items );
    memset ( list, 0, sizeof ( *list ) );
}

static void fp_list_push ( FpFileList* list, const char* rel, const char* full, uint64_t size )
{
    if ( list->count == list->cap )
    {
        size_t      ncap = list->cap ? list->cap * 2 : 32;
        FpFileItem* ni   = (FpFileItem*) realloc ( list->items, ncap * sizeof ( FpFileItem ) );
        if ( !ni )
            return;
        list->items = ni;
        list->cap   = ncap;
    }
    list->items[ list->count ].rel  = _strdup ( rel );
    list->items[ list->count ].full = _strdup ( full );
    list->items[ list->count ].size = size;
    if ( list->items[ list->count ].rel && list->items[ list->count ].full )
    {
        list->count++;
    }
    else
    {
        free ( list->items[ list->count ].rel );
        free ( list->items[ list->count ].full );
    }
}

static int cmp_fp_item ( const void* a, const void* b )
{
    const FpFileItem* ia = (const FpFileItem*) a;
    const FpFileItem* ib = (const FpFileItem*) b;
    return strcmp ( ia->rel, ib->rel );
}

typedef enum
{
    HASH_PAYLOAD,  // Exact bytes saved by the original version, including companions.
    HASH_PROGRESS, // Current main files, for deduplication.
    HASH_TRANSFER  // Files selected for a new ZIP, including companions.
} BackupHashMode;

static void fp_collect_dir (
    const char*    game_id,
    FpFileList*    list,
    const char*    root_dir,
    const char*    cur_dir,
    size_t         root_len,
    BackupHashMode mode
)
{
    char pat[ SV_MAX_PATH ];
    sv_path_join ( pat, sizeof ( pat ), cur_dir, "*" );
    wchar_t* wpat = sv_utf8_to_wide ( pat );
    if ( !wpat )
        return;
    WIN32_FIND_DATAW fd;
    HANDLE           h = FindFirstFileW ( wpat, &fd );
    free ( wpat );
    if ( h == INVALID_HANDLE_VALUE )
        return;
    do
    {
        if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
            continue;
        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT )
            continue;
        char name[ SV_MAX_NAME ], child[ SV_MAX_PATH ];
        sv_wide_to_utf8_buf ( fd.cFileName, name, sizeof ( name ) );
        sv_path_join ( child, sizeof ( child ), cur_dir, name );
        const char* rptr = child + root_len;
        while ( *rptr == '\\' || *rptr == '/' )
            ++rptr;
        char   rel[ SV_MAX_PATH ];
        size_t n = 0;
        for ( ; rptr[ n ] && n + 1 < sizeof ( rel ); ++n )
        {
            unsigned char c = (unsigned char) rptr[ n ];
            if ( c == '\\' )
                rel[ n ] = '/';
            else if ( c >= 'A' && c <= 'Z' )
                rel[ n ] = (char) ( c - 'A' + 'a' );
            else
                rel[ n ] = (char) c;
        }
        rel[ n ] = '\0';
        if ( is_volatile_noise_rel ( rel ) )
            continue;
        if ( mode != HASH_PAYLOAD && sv_is_non_save_child ( rel ) )
            continue;
        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
        {
            fp_collect_dir ( game_id, list, root_dir, child, root_len, mode );
        }
        else
        {
            uint64_t       fsz  = ( (uint64_t) fd.nFileSizeHigh << 32 ) | fd.nFileSizeLow;
            SvProgressRole role = sv_progress_role ( game_id, rel );
            if ( ( role == SV_PROGRESS_MAIN && ( !game_id || fsz > 0 ) )
                 || ( mode == HASH_TRANSFER && role == SV_PROGRESS_SUPPORT ) )
                fp_list_push ( list, rel, child, fsz );
        }
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );
}

static bool sha256_hash_file_contents ( SvSha256Ctx* ctx, const char* path, uint8_t* io_buf, size_t io_cap )
{
    wchar_t* wp = sv_utf8_to_wide ( path );
    if ( !wp )
        return false;
    HANDLE h = CreateFileW (
        wp,
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_SEQUENTIAL_SCAN,
        nullptr
    );
    free ( wp );
    if ( h == INVALID_HANDLE_VALUE )
        return false;
    for ( ;; )
    {
        DWORD rd = 0;
        if ( !ReadFile ( h, io_buf, (DWORD) io_cap, &rd, nullptr ) )
        {
            CloseHandle ( h );
            return false;
        }
        if ( rd == 0 )
            break;
        sha256_update ( ctx, io_buf, rd );
    }
    CloseHandle ( h );
    return ctx->ok;
}

static void sha256_mix_dir_contents (
    const char*    game_id,
    SvSha256Ctx*   ctx,
    const char*    dir_path,
    uint8_t*       io_buf,
    size_t         io_cap,
    BackupHashMode mode
)
{
    char root[ SV_MAX_PATH ];
    sv_strlcpy ( root, dir_path, sizeof ( root ) );
    sv_path_normalize_win ( root );
    size_t rlen = strlen ( root );
    while ( rlen > 0 && ( root[ rlen - 1 ] == '\\' || root[ rlen - 1 ] == '/' ) )
        root[ --rlen ] = '\0';

    FpFileList list = { 0 };
    fp_collect_dir ( game_id, &list, root, root, rlen, mode );
    if ( list.count > 1 )
    {
        qsort ( list.items, list.count, sizeof ( FpFileItem ), cmp_fp_item );
    }
    sha256_update_u64 ( ctx, (uint64_t) list.count );
    for ( size_t i = 0; i < list.count; ++i )
    {
        unsigned char tag = 'F';
        sha256_update ( ctx, &tag, 1 );
        sha256_update ( ctx, list.items[ i ].rel, strlen ( list.items[ i ].rel ) + 1 );
        sha256_update_u64 ( ctx, list.items[ i ].size );
        if ( !sha256_hash_file_contents ( ctx, list.items[ i ].full, io_buf, io_cap ) )
            ctx->ok = false;
    }
    fp_list_free ( &list );
}

static void sha256_mix_single_file_as (
    SvSha256Ctx* ctx,
    const char*  file_path,
    const char*  override_name,
    uint8_t*     io_buf,
    size_t       io_cap,
    bool         gameplay_only
)
{
    const char* base = override_name ? override_name : sv_path_basename ( file_path );
    char        rel[ SV_MAX_NAME ];
    size_t      n = 0;
    for ( ; base[ n ] && n + 1 < sizeof ( rel ); ++n )
    {
        unsigned char c = (unsigned char) base[ n ];
        rel[ n ]        = ( c >= 'A' && c <= 'Z' ) ? (char) ( c - 'A' + 'a' ) : (char) c;
    }
    rel[ n ] = '\0';
    if ( !override_name && is_volatile_noise_rel ( rel ) )
        return;
    if ( !override_name && gameplay_only && sv_is_non_save_filename ( base ) )
        return;
    wchar_t* wp = sv_utf8_to_wide ( file_path );
    if ( !wp )
        return;
    WIN32_FILE_ATTRIBUTE_DATA fad;
    bool                      ok = GetFileAttributesExW ( wp, GetFileExInfoStandard, &fad )
                                && !( fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY );
    free ( wp );
    if ( !ok )
        return;
    uint64_t      fsz = ( (uint64_t) fad.nFileSizeHigh << 32 ) | fad.nFileSizeLow;
    unsigned char tag = 'F';
    sha256_update ( ctx, &tag, 1 );
    sha256_update ( ctx, rel, n + 1 );
    sha256_update_u64 ( ctx, fsz );
    if ( !sha256_hash_file_contents ( ctx, file_path, io_buf, io_cap ) )
        ctx->ok = false;
}

static void sha256_mix_single_file (
    SvSha256Ctx* ctx,
    const char*  file_path,
    uint8_t*     io_buf,
    size_t       io_cap,
    bool         gameplay_only
)
{
    sha256_mix_single_file_as ( ctx, file_path, nullptr, io_buf, io_cap, gameplay_only );
}

static SvGameplayStats live_path_stats ( const char* game_id, const SvResolvedPath* rp )
{
    if ( sv_is_pure_config_template ( rp->template_str ) )
        return (SvGameplayStats) { 0 };
    if ( rp->type == SV_PATH_REG )
    {
        // Audited games keep their progress on disk. Registry keys can contain preferences only.
        uint64_t count = !game_id && sv_reg_key_exists ( rp->resolved ) ? 1 : 0;
        return (SvGameplayStats) { .files = count, .main_files = count, .mtime_ms = rp->mtime_ms };
    }
    return sv_gameplay_stats ( sv_progress_scope ( game_id, rp->template_str ), rp->resolved );
}

static SvGameplayStats live_gameplay_stats ( const SvDetectedGame* game )
{
    SvGameplayStats all     = { 0 };
    const char*     game_id = sv_progress_scoped ( game->entry.id ) ? game->entry.id : nullptr;
    for ( size_t i = 0; i < game->path_count; ++i )
    {
        SvGameplayStats stats = live_path_stats ( game_id, &game->paths[ i ] );
        all.main_files += stats.main_files;
        all.files += stats.files;
        all.size_bytes += stats.size_bytes;
        if ( stats.main_files && stats.mtime_ms > all.mtime_ms )
            all.mtime_ms = stats.mtime_ms;
    }
    return all;
}

// Computes a deterministic true-content SHA-256 fingerprint of the current save
// files (sorted UTF-8 relative paths + actual bytes + exported registry values;
// never mtime). Manual, automatic and custom saves use the same selection.
static bool sv_compute_source_fingerprint ( const SvDetectedGame* game, char* out_hex, size_t cap )
{
    if ( !game || !out_hex || cap < 65 )
        return false;
    SvSha256Ctx ctx;
    if ( !sha256_init ( &ctx ) )
        return false;
    uint8_t* io_buf = (uint8_t*) malloc ( 65536 );
    if ( !io_buf )
    {
        sha256_final_hex ( &ctx, out_hex, cap );
        return false;
    }

    const char* id     = sv_progress_scoped ( game->entry.id ) ? game->entry.id : nullptr;
    bool*       active = (bool*) calloc ( game->path_count ? game->path_count : 1, sizeof ( bool ) );
    if ( !active )
    {
        free ( io_buf );
        sha256_final_hex ( &ctx, out_hex, cap );
        return false;
    }
    size_t active_cnt = 0;
    for ( size_t i = 0; i < game->path_count; ++i )
    {
        const SvResolvedPath* rp = &game->paths[ i ];
        active[ i ]              = live_path_stats ( id, rp ).main_files > 0;
        if ( active[ i ] )
            ++active_cnt;
    }
    if ( active_cnt == 0 )
        ctx.ok = false;
    sha256_update ( &ctx, "SV_CONTENT_SHA256_V2", 20 );
    sha256_update_u64 ( &ctx, (uint64_t) active_cnt );
    for ( size_t i = 0; i < game->path_count; ++i )
    {
        if ( !active[ i ] )
            continue;
        const SvResolvedPath* rp   = &game->paths[ i ];
        unsigned char         ttag = ( rp->type == SV_PATH_REG ) ? 'R' : ( rp->type == SV_PATH_DIR ? 'D' : 'L' );
        sha256_update ( &ctx, &ttag, 1 );
        if ( rp->type == SV_PATH_REG )
        {
            char    tmp_dir[ SV_MAX_PATH ], leaf[ 64 ], tmp_reg[ SV_MAX_PATH ];
            wchar_t wtmp[ MAX_PATH ] = { 0 };
            if ( GetTempPathW ( MAX_PATH, wtmp ) )
            {
                sv_wide_to_utf8_buf ( wtmp, tmp_dir, sizeof ( tmp_dir ) );
                snprintf (
                    leaf,
                    sizeof ( leaf ),
                    "gs_regfp_%lu_%u.reg",
                    (unsigned long) GetCurrentProcessId (),
                    (unsigned) ( i & 0xFFFFu )
                );
                sv_path_join ( tmp_reg, sizeof ( tmp_reg ), tmp_dir, leaf );
                if ( sv_reg_export_file ( rp->resolved, tmp_reg ) )
                {
                    sha256_mix_single_file_as ( &ctx, tmp_reg, "registry_backup.reg", io_buf, 65536, false );
                    wchar_t* wr = sv_utf8_to_wide ( tmp_reg );
                    if ( wr )
                    {
                        DeleteFileW ( wr );
                        free ( wr );
                    }
                }
            }
            continue;
        }
        if ( rp->type == SV_PATH_DIR )
        {
            if ( sv_dir_exists ( rp->resolved ) )
            {
                sha256_mix_dir_contents (
                    sv_progress_scope ( id, rp->template_str ),
                    &ctx,
                    rp->resolved,
                    io_buf,
                    65536,
                    HASH_PROGRESS
                );
            }
        }
        else
        {
            if ( sv_file_exists ( rp->resolved ) )
            {
                sha256_mix_single_file ( &ctx, rp->resolved, io_buf, 65536, true );
            }
        }
    }
    free ( active );
    free ( io_buf );
    return sha256_final_hex ( &ctx, out_hex, cap );
}

static bool valid_cloud_component ( const char* part, size_t len );
static bool find_backed_up_single_file (
    const char* src_dir,
    const char* preferred_basename,
    char*       out_file,
    size_t      out_cap
);

// A version has two different digests. The progress fingerprint intentionally
// excludes companions. The payload digest covers them too, for restore integrity.
static bool hash_backup_paths ( const char* vdir, const cJSON* root, BackupHashMode mode, char* out_hex, size_t cap )
{
    if ( !vdir || !root || !out_hex || cap < 65 )
        return false;
    const char*  gid           = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( root, "game_id" ) );
    const bool   progress_only = mode == HASH_PROGRESS;
    const cJSON* arr           = cJSON_GetObjectItemCaseSensitive ( root, "backup_paths" );
    int          count         = cJSON_GetArraySize ( arr );
    if ( !cJSON_IsArray ( arr ) || count <= 0 )
        return false;
    bool* active = (bool*) calloc ( (size_t) count, sizeof ( bool ) );
    if ( !active )
        return false;
    size_t       selected = 0;
    int          i        = 0;
    const cJSON* item     = nullptr;
    cJSON_ArrayForEach ( item, arr )
    {
        const char* folder = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( item, "folder_name" ) );
        const char* type   = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( item, "type" ) );
        const char* tpl    = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( item, "template" ) );
        if ( !folder || !valid_cloud_component ( folder, strlen ( folder ) ) )
        {
            free ( active );
            return false;
        }
        bool include = true;
        if ( progress_only )
        {
            char pdir[ SV_MAX_PATH ];
            sv_path_join ( pdir, sizeof ( pdir ), vdir, folder );
            const char* scope = sv_progress_scope ( gid, tpl );
            include           = !( type && strcmp ( type, "reg" ) == 0 ) && !sv_is_pure_config_template ( tpl )
                             && sv_gameplay_stats ( scope, pdir ).main_files > 0;
        }
        active[ i++ ] = include;
        if ( include )
            ++selected;
    }
    SvSha256Ctx ctx;
    if ( !selected || !sha256_init ( &ctx ) )
    {
        free ( active );
        return false;
    }
    uint8_t* io_buf = (uint8_t*) malloc ( 65536 );
    if ( !io_buf )
    {
        free ( active );
        sha256_final_hex ( &ctx, out_hex, cap );
        return false;
    }
    sha256_update ( &ctx, "SV_CONTENT_SHA256_V2", 20 );
    sha256_update_u64 ( &ctx, (uint64_t) selected );
    i = 0;
    cJSON_ArrayForEach ( item, arr )
    {
        if ( !active[ i++ ] )
            continue;
        const char*   folder = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( item, "folder_name" ) );
        const char*   type   = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( item, "type" ) );
        const char*   tpl    = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( item, "template" ) );
        const char*   id     = mode != HASH_PAYLOAD ? sv_progress_scope ( gid, tpl ) : nullptr;
        unsigned char tag =
            type && strcmp ( type, "reg" ) == 0 ? 'R' : ( type && strcmp ( type, "file" ) == 0 ? 'L' : 'D' );
        sha256_update ( &ctx, &tag, 1 );
        char pdir[ SV_MAX_PATH ], file[ SV_MAX_PATH ];
        sv_path_join ( pdir, sizeof ( pdir ), vdir, folder );
        if ( !sv_dir_exists ( pdir ) )
        {
            ctx.ok = false;
            break;
        }
        if ( tag == 'D' )
            sha256_mix_dir_contents ( id, &ctx, pdir, io_buf, 65536, mode );
        else
        {
            if ( tag == 'R' )
                sv_path_join ( file, sizeof ( file ), pdir, "registry_backup.reg" );
            else if ( !find_backed_up_single_file (
                          pdir,
                          tpl ? sv_path_basename ( tpl ) : nullptr,
                          file,
                          sizeof ( file )
                      ) )
            {
                ctx.ok = false;
                break;
            }
            if ( !sv_file_exists ( file )
                 || ( id && progress_only && sv_progress_role ( id, sv_path_basename ( file ) ) != SV_PROGRESS_MAIN ) )
            {
                ctx.ok = false;
                break;
            }
            sha256_mix_single_file ( &ctx, file, io_buf, 65536, tag != 'R' && mode != HASH_PAYLOAD );
        }
    }
    free ( active );
    free ( io_buf );
    return sha256_final_hex ( &ctx, out_hex, cap );
}

static cJSON* read_version_metadata ( const char* dir )
{
    char  path[ SV_MAX_PATH ];
    char* text = nullptr;
    sv_path_join ( path, sizeof ( path ), dir, "backup_info.json" );
    if ( !sv_read_entire_file ( path, &text, nullptr ) )
    {
        sv_path_join ( path, sizeof ( path ), dir, "savevault_meta.json" );
        if ( !sv_read_entire_file ( path, &text, nullptr ) )
            return nullptr;
    }
    cJSON* root = cJSON_Parse ( text );
    free ( text );
    return root;
}

static bool metadata_progress_fingerprint ( const char* dir, const cJSON* root, char* out, size_t cap )
{
    if ( !cJSON_IsObject ( root ) || cap < 65 )
        return false;
    const char* gid = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( root, "game_id" ) );
    const char* fp  = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( root, "source_fingerprint" ) );
    if ( fp && !fp[ 0 ] )
        return false; // Explicit request to create a fresh version.
    bool         scoped = sv_progress_scoped ( gid );
    const cJSON* schema = cJSON_GetObjectItemCaseSensitive ( root, "progress_schema" );
    // A legacy digest includes settings and indices. Rebuild without editing the archive.
    if ( scoped && ( !cJSON_IsNumber ( schema ) || schema->valueint != 1 ) )
        return hash_backup_paths ( dir, root, HASH_PROGRESS, out, cap );
    if ( !fp || strlen ( fp ) != 64 )
        fp = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( root, "fingerprint" ) );
    if ( !scoped && ( !fp || strlen ( fp ) != 64 ) )
        fp = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( root, "content_sha256" ) );
    if ( fp && strlen ( fp ) == 64 )
    {
        sv_strlcpy ( out, fp, cap );
        return true;
    }
    return hash_backup_paths ( dir, root, scoped ? HASH_PROGRESS : HASH_TRANSFER, out, cap );
}

bool sv_compute_live_fingerprint ( const SvDetectedGame* game, char* out_hex, size_t cap )
{
    return sv_compute_source_fingerprint ( game, out_hex, cap );
}

bool sv_compute_backup_version_fingerprint ( const SvBackupVersion* ver, char* out_hex, size_t cap )
{
    if ( !ver || !out_hex || cap < 65 )
        return false;
    out_hex[ 0 ] = '\0';
    if ( ( ver->progress_schema == 1 || !sv_progress_scoped ( ver->game_id ) )
         && strlen ( ver->source_fingerprint ) == 64 )
    {
        sv_strlcpy ( out_hex, ver->source_fingerprint, cap );
        return true;
    }
    if ( !ver->full_path[ 0 ] )
        return false;
    cJSON* root = read_version_metadata ( ver->full_path );
    bool   ok   = metadata_progress_fingerprint ( ver->full_path, root, out_hex, cap );
    cJSON_Delete ( root );
    return ok;
}

// Compare against the newest version, never against configuration timestamps.
static bool sv_read_latest_source_fingerprint ( const char* game_dir, char* out_fp, size_t cap )
{
    if ( !game_dir || !game_dir[ 0 ] || !out_fp || cap < 65 )
        return false;
    out_fp[ 0 ] = '\0';
    wchar_t pat[ SV_MAX_PATH ];
    char    pattern[ SV_MAX_PATH ];
    sv_path_join ( pattern, sizeof ( pattern ), game_dir, "*" );
    wchar_t* wp = sv_utf8_to_wide ( pattern );
    if ( !wp )
        return false;
    _snwprintf ( pat, SV_MAX_PATH, L"%ls", wp );
    free ( wp );
    WIN32_FIND_DATAW fd;
    HANDLE           h = FindFirstFileW ( pat, &fd );
    if ( h == INVALID_HANDLE_VALUE )
        return false;
    char best[ 64 ];
    best[ 0 ] = '\0';
    do
    {
        if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
            continue;
        if ( !( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) )
            continue;
        char name[ 64 ];
        sv_wide_to_utf8_buf ( fd.cFileName, name, sizeof ( name ) );
        if ( !name[ 0 ] || name[ 0 ] == '.' )
            continue;
        if ( !sv_is_timestamp_version_id ( name ) )
            continue;
        if ( !best[ 0 ] || sv_compare_version_ids_asc ( name, best ) > 0 )
        {
            sv_strlcpy ( best, name, sizeof ( best ) );
        }
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );
    if ( !best[ 0 ] )
        return false;

    char vdir[ SV_MAX_PATH ];
    sv_path_join ( vdir, sizeof ( vdir ), game_dir, best );
    cJSON* root = read_version_metadata ( vdir );
    bool   ok   = metadata_progress_fingerprint ( vdir, root, out_fp, cap );
    cJSON_Delete ( root );
    return ok;
}

static bool write_backup_info_json ( const char* dir, const SvBackupVersion* ver )
{
    cJSON* root = cJSON_CreateObject ();
    cJSON_AddStringToObject ( root, "game_id", ver->game_id );
    cJSON_AddStringToObject ( root, "title", ver->game_title );
    cJSON_AddNumberToObject ( root, "backup_size", (double) ver->size_bytes );
    cJSON_AddNumberToObject ( root, "created_ms", (double) ver->created_ms );
    if ( ver->latest_save_mtime_ms )
        cJSON_AddNumberToObject ( root, "latest_save_mtime_ms", (double) ver->latest_save_mtime_ms );
    cJSON_AddBoolToObject ( root, "is_permanent", ver->is_permanent );
    cJSON_AddStringToObject ( root, "note", ver->note );
    if ( ver->source_fingerprint[ 0 ] )
    {
        cJSON_AddStringToObject ( root, "source_fingerprint", ver->source_fingerprint );
        cJSON_AddStringToObject ( root, "fingerprint", ver->source_fingerprint );
        if ( !ver->progress_schema )
            cJSON_AddStringToObject ( root, "content_sha256", ver->source_fingerprint );
    }

    cJSON* arr = cJSON_AddArrayToObject ( root, "backup_paths" );
    for ( size_t i = 0; i < ver->path_count; ++i )
    {
        cJSON* p = cJSON_CreateObject ();
        cJSON_AddStringToObject ( p, "folder_name", ver->paths[ i ].folder_name );
        cJSON_AddStringToObject ( p, "template", ver->paths[ i ].template_str );
        if ( ver->paths[ i ].source_template[ 0 ] )
        {
            cJSON_AddStringToObject ( p, "source_template", ver->paths[ i ].source_template );
        }
        cJSON_AddStringToObject ( p, "install_folder", ver->paths[ i ].install_folder );
        const char* tstr =
            ver->paths[ i ].type == SV_PATH_REG ? "reg" : ( ver->paths[ i ].type == SV_PATH_DIR ? "folder" : "file" );
        cJSON_AddStringToObject ( p, "type", tstr );
        cJSON_AddItemToArray ( arr, p );
    }

    if ( ver->progress_schema )
    {
        cJSON_AddNumberToObject ( root, "progress_schema", ver->progress_schema );
        if ( ver->mixed_progress || sv_progress_mixed ( ver->game_id ) )
            cJSON_AddBoolToObject ( root, "mixed_progress", true );
        char payload[ 65 ] = { 0 };
        if ( ver->content_sha256[ 0 ] )
            sv_strlcpy ( payload, ver->content_sha256, sizeof ( payload ) ); // Pin/note only.
        else
        {
            char staged[ 65 ] = { 0 };
            if ( !hash_backup_paths ( dir, root, HASH_PROGRESS, staged, sizeof ( staged ) )
                 || strcmp ( staged, ver->source_fingerprint ) != 0
                 || !hash_backup_paths ( dir, root, HASH_PAYLOAD, payload, sizeof ( payload ) ) )
            {
                cJSON_Delete ( root );
                return false;
            }
        }
        cJSON_AddStringToObject ( root, "content_sha256", payload );
    }
    char* printed = cJSON_Print ( root );
    cJSON_Delete ( root );
    if ( !printed )
        return false;
    size_t plen = strlen ( printed );
    char   info_path[ SV_MAX_PATH ], meta_path[ SV_MAX_PATH ];
    sv_path_join ( info_path, sizeof ( info_path ), dir, "backup_info.json" );
    sv_path_join ( meta_path, sizeof ( meta_path ), dir, "savevault_meta.json" );
    bool ok = sv_write_entire_file ( info_path, printed, plen );
    if ( ok )
        (void) sv_write_entire_file ( meta_path, printed, plen );
    free ( printed );
    return ok;
}

static uint64_t json_read_u64_field ( const cJSON* obj, const char* key )
{
    const cJSON* it = cJSON_GetObjectItemCaseSensitive ( obj, key );
    if ( cJSON_IsNumber ( it ) && it->valuedouble > 0 )
        return (uint64_t) it->valuedouble;
    if ( cJSON_IsString ( it ) && it->valuestring && it->valuestring[ 0 ] )
        return strtoull ( it->valuestring, nullptr, 10 );
    return 0;
}

static bool read_backup_info_json (
    const char*      info_path,
    const char*      game_id_fallback,
    const char*      ver_dir,
    const char*      ver_name,
    SvBackupVersion* out
)
{
    char* text = nullptr;
    if ( !sv_read_entire_file ( info_path, &text, nullptr ) )
        return false;
    cJSON* root = cJSON_Parse ( text );
    free ( text );
    if ( !cJSON_IsObject ( root ) )
    {
        cJSON_Delete ( root );
        return false;
    }
    memset ( out, 0, sizeof ( *out ) );
    sv_strlcpy ( out->version_id, ver_name, sizeof ( out->version_id ) );
    sv_strlcpy ( out->full_path, ver_dir, sizeof ( out->full_path ) );

    const cJSON* gid = cJSON_GetObjectItemCaseSensitive ( root, "game_id" );
    sv_strlcpy (
        out->game_id,
        ( cJSON_IsString ( gid ) && gid->valuestring ) ? gid->valuestring : game_id_fallback,
        sizeof ( out->game_id )
    );
    const cJSON* tt = cJSON_GetObjectItemCaseSensitive ( root, "title" );
    sv_strlcpy (
        out->game_title,
        ( cJSON_IsString ( tt ) && tt->valuestring ) ? tt->valuestring : out->game_id,
        sizeof ( out->game_title )
    );
    out->size_bytes           = json_read_u64_field ( root, "backup_size" );
    out->created_ms           = json_read_u64_field ( root, "created_ms" );
    out->latest_save_mtime_ms = json_read_u64_field ( root, "latest_save_mtime_ms" );
    if ( out->created_ms == 0 )
        out->created_ms = sv_parse_version_id_ms ( ver_name );
    const cJSON* pm   = cJSON_GetObjectItemCaseSensitive ( root, "is_permanent" );
    out->is_permanent = cJSON_IsBool ( pm ) && cJSON_IsTrue ( pm );
    const cJSON* nt   = cJSON_GetObjectItemCaseSensitive ( root, "note" );
    if ( cJSON_IsString ( nt ) && nt->valuestring )
        sv_strlcpy ( out->note, nt->valuestring, sizeof ( out->note ) );
    out->progress_schema = (int) json_read_u64_field ( root, "progress_schema" );
    out->mixed_progress  = sv_progress_mixed ( out->game_id )
                        || cJSON_IsTrue ( cJSON_GetObjectItemCaseSensitive ( root, "mixed_progress" ) );
    const char* payload  = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( root, "content_sha256" ) );
    if ( payload && strlen ( payload ) == 64 )
        sv_strlcpy ( out->content_sha256, payload, sizeof ( out->content_sha256 ) );
    // Legacy backups have no source_fingerprint: left as empty string.
    const cJSON* fpf = cJSON_GetObjectItemCaseSensitive ( root, "source_fingerprint" );
    if ( !cJSON_IsString ( fpf ) || !fpf->valuestring || !fpf->valuestring[ 0 ] )
        fpf = cJSON_GetObjectItemCaseSensitive ( root, "fingerprint" );
    if ( !out->progress_schema && ( !cJSON_IsString ( fpf ) || !fpf->valuestring || !fpf->valuestring[ 0 ] ) )
        fpf = cJSON_GetObjectItemCaseSensitive ( root, "content_sha256" );
    if ( cJSON_IsString ( fpf ) && fpf->valuestring )
        sv_strlcpy ( out->source_fingerprint, fpf->valuestring, sizeof ( out->source_fingerprint ) );

    const cJSON* bps = cJSON_GetObjectItemCaseSensitive ( root, "backup_paths" );
    if ( cJSON_IsArray ( bps ) )
    {
        int n = cJSON_GetArraySize ( bps );
        if ( n > 0 )
        {
            out->paths = (SvBackupPathMeta*) calloc ( (size_t) n, sizeof ( SvBackupPathMeta ) );
            if ( out->paths )
            {
                size_t       idx = 0;
                const cJSON* el  = nullptr;
                cJSON_ArrayForEach ( el, bps )
                {
                    SvBackupPathMeta* m   = &out->paths[ idx ];
                    const cJSON*      fn  = cJSON_GetObjectItemCaseSensitive ( el, "folder_name" );
                    const cJSON*      tp  = cJSON_GetObjectItemCaseSensitive ( el, "template" );
                    const cJSON*      stp = cJSON_GetObjectItemCaseSensitive ( el, "source_template" );
                    const cJSON*      inf = cJSON_GetObjectItemCaseSensitive ( el, "install_folder" );
                    const cJSON*      ty  = cJSON_GetObjectItemCaseSensitive ( el, "type" );
                    if ( cJSON_IsString ( fn ) && fn->valuestring )
                        sv_strlcpy ( m->folder_name, fn->valuestring, sizeof ( m->folder_name ) );
                    if ( cJSON_IsString ( tp ) && tp->valuestring )
                        sv_strlcpy ( m->template_str, tp->valuestring, sizeof ( m->template_str ) );
                    if ( cJSON_IsString ( stp ) && stp->valuestring )
                        sv_strlcpy ( m->source_template, stp->valuestring, sizeof ( m->source_template ) );
                    if ( cJSON_IsString ( inf ) && inf->valuestring )
                        sv_strlcpy ( m->install_folder, inf->valuestring, sizeof ( m->install_folder ) );
                    if ( cJSON_IsString ( ty ) && ty->valuestring )
                    {
                        if ( strcmp ( ty->valuestring, "reg" ) == 0 )
                            m->type = SV_PATH_REG;
                        else if ( strcmp ( ty->valuestring, "folder" ) == 0 )
                            m->type = SV_PATH_DIR;
                        else
                            m->type = SV_PATH_FILE;
                    }
                    if ( sv_progress_scoped ( out->game_id ) && !sv_progress_scope ( out->game_id, m->template_str ) )
                        out->mixed_progress = true;
                    ++idx;
                }
                out->path_count = idx;
            }
        }
    }
    cJSON_Delete ( root );
    if ( out->size_bytes == 0 )
    {
        sv_walk_stats ( ver_dir, true, &out->size_bytes, nullptr, nullptr );
    }
    return true;
}

bool sv_is_timestamp_version_id ( const char* ver_id )
{
    if ( !ver_id )
        return false;
    // Expected prefix: YYYY-MM-DD_HH-mm-ss (19 chars), optional _N suffix
    if ( strlen ( ver_id ) < 19 )
        return false;
    for ( int i = 0; i < 19; ++i )
    {
        if ( i == 4 || i == 7 || i == 13 || i == 16 )
        {
            if ( ver_id[ i ] != '-' )
                return false;
        }
        else if ( i == 10 )
        {
            if ( ver_id[ i ] != '_' )
                return false;
        }
        else
        {
            if ( !isdigit ( (unsigned char) ver_id[ i ] ) )
                return false;
        }
    }
    return true;
}

static long parse_ver_suffix_num ( const char* suf )
{
    if ( !suf || !suf[ 0 ] )
        return 1;
    if ( suf[ 0 ] != '_' || !isdigit ( (unsigned char) suf[ 1 ] ) )
        return 0;
    const char* p = suf + 1;
    while ( *p )
    {
        if ( !isdigit ( (unsigned char) *p ) )
            return 0;
        ++p;
    }
    return strtol ( suf + 1, nullptr, 10 );
}

int sv_compare_version_ids_asc ( const char* a, const char* b )
{
    if ( !a && !b )
        return 0;
    if ( !a )
        return -1;
    if ( !b )
        return 1;
    bool ta = sv_is_timestamp_version_id ( a );
    bool tb = sv_is_timestamp_version_id ( b );
    if ( ta != tb )
        return ta ? 1 : -1;
    if ( ta && tb )
    {
        int c = strncmp ( a, b, 19 );
        if ( c != 0 )
            return c;
        long sa = parse_ver_suffix_num ( a + 19 );
        long sb = parse_ver_suffix_num ( b + 19 );
        if ( sa > 0 && sb > 0 && sa != sb )
            return ( sa < sb ) ? -1 : 1;
    }
    return strcmp ( a, b );
}

static int cmp_str_asc ( const void* a, const void* b )
{
    const char* sa = *(const char* const*) a;
    const char* sb = *(const char* const*) b;
    return sv_compare_version_ids_asc ( sa, sb );
}

static void prune_old_backups ( const char* game_backup_dir, int max_backups )
{
    if ( max_backups <= 0 || !sv_dir_exists ( game_backup_dir ) )
        return;
    char pat[ SV_MAX_PATH ];
    sv_path_join ( pat, sizeof ( pat ), game_backup_dir, "*" );
    wchar_t* wp = sv_utf8_to_wide ( pat );
    if ( !wp )
        return;
    WIN32_FIND_DATAW fd;
    HANDLE           h = FindFirstFileW ( wp, &fd );
    free ( wp );
    if ( h == INVALID_HANDLE_VALUE )
        return;

    SvStrList non_perm;
    sv_strlist_init ( &non_perm );
    size_t pinned_count = 0;
    do
    {
        if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
            continue;
        if ( !( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) )
            continue;
        char vname[ 64 ];
        sv_wide_to_utf8_buf ( fd.cFileName, vname, sizeof ( vname ) );
        if ( vname[ 0 ] == '.' )
            continue;
        char vdir[ SV_MAX_PATH ], info[ SV_MAX_PATH ];
        sv_path_join ( vdir, sizeof ( vdir ), game_backup_dir, vname );
        sv_path_join ( info, sizeof ( info ), vdir, "backup_info.json" );
        if ( !sv_file_exists ( info ) )
        {
            sv_path_join ( info, sizeof ( info ), vdir, "savevault_meta.json" );
            if ( !sv_file_exists ( info ) )
                continue;
        }
        bool            pinned = false;
        SvBackupVersion tmp;
        if ( read_backup_info_json ( info, "", vdir, vname, &tmp ) )
        {
            // Do not rotate an old, potentially mixed archive out as a side effect of upgrading.
            pinned = tmp.is_permanent || ( sv_progress_scoped ( tmp.game_id ) && tmp.progress_schema == 0 );
            free ( tmp.paths );
        }
        if ( pinned )
            ++pinned_count;
        else
            sv_strlist_push ( &non_perm, vname );
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );

    if ( (int) non_perm.count > max_backups )
    {
        qsort ( non_perm.items, non_perm.count, sizeof ( char* ), cmp_str_asc );
        size_t to_del = non_perm.count - (size_t) max_backups;
        for ( size_t i = 0; i < to_del; ++i )
        {
            char vdir[ SV_MAX_PATH ];
            sv_path_join ( vdir, sizeof ( vdir ), game_backup_dir, non_perm.items[ i ] );
            sv_remove_tree ( vdir );
        }
    }
    if ( pinned_count == 0 && non_perm.count == 0 )
    {
        sv_remove_tree ( game_backup_dir );
    }
    sv_strlist_free ( &non_perm );
}

void sv_prune_game_backups ( const SvConfig* cfg, const char* game_id )
{
    if ( !cfg || !cfg->backup_dir[ 0 ] || !game_id || !game_id[ 0 ] || game_id[ 0 ] == '.' )
        return;
    char safe_id[ SV_MAX_ID ], game_dir[ SV_MAX_PATH ];
    sanitize_folder_id ( game_id, safe_id, sizeof ( safe_id ) );
    sv_path_join ( game_dir, sizeof ( game_dir ), cfg->backup_dir, safe_id );
    prune_old_backups ( game_dir, cfg->max_backups );
}

void sv_prune_all_backups ( const SvConfig* cfg )
{
    if ( !cfg || cfg->max_backups <= 0 || !cfg->backup_dir[ 0 ] || !sv_dir_exists ( cfg->backup_dir ) )
        return;
    char pat[ SV_MAX_PATH ];
    sv_path_join ( pat, sizeof ( pat ), cfg->backup_dir, "*" );
    wchar_t* wp = sv_utf8_to_wide ( pat );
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
        if ( !( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) )
            continue;
        char gid[ SV_MAX_ID ];
        sv_wide_to_utf8_buf ( fd.cFileName, gid, sizeof ( gid ) );
        if ( !sv_names_is_excluded_game_id ( gid ) )
            sv_prune_game_backups ( cfg, gid );
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );
}

void sv_enforce_retention ( const SvConfig* cfg )
{
    sv_prune_all_backups ( cfg );
}

static bool dir_write_stable_w ( const wchar_t* dir, int depth )
{
    if ( depth > 8 )
        return true;
    WIN32_FIND_DATAW fd;
    wchar_t          pat[ SV_MAX_PATH ];
    _snwprintf ( pat, SV_MAX_PATH, L"%ls\\*", dir );
    HANDLE h = FindFirstFileW ( pat, &fd );
    if ( h == INVALID_HANDLE_VALUE )
        return true;
    bool ok = true;
    do
    {
        if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
            continue;
        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT )
            continue;
        wchar_t child[ SV_MAX_PATH ];
        _snwprintf ( child, SV_MAX_PATH, L"%ls\\%ls", dir, fd.cFileName );
        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
        {
            if ( !dir_write_stable_w ( child, depth + 1 ) )
            {
                ok = false;
                break;
            }
        }
        else
        {
            HANDLE fh = CreateFileW (
                child,
                GENERIC_READ,
                FILE_SHARE_READ,
                nullptr,
                OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_NO_RECALL,
                nullptr
            );
            if ( fh == INVALID_HANDLE_VALUE )
            {
                DWORD err = GetLastError ();
                if ( err == ERROR_SHARING_VIOLATION || err == ERROR_LOCK_VIOLATION )
                {
                    ok = false;
                    break;
                }
            }
            else
            {
                CloseHandle ( fh );
            }
        }
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );
    return ok;
}

bool sv_dir_write_stable ( const char* path )
{
    if ( !path || !path[ 0 ] )
        return true;
    wchar_t* w = sv_utf8_to_wide ( path );
    if ( !w )
        return true;
    DWORD attr = GetFileAttributesW ( w );
    bool  ok   = true;
    if ( attr != INVALID_FILE_ATTRIBUTES )
    {
        if ( attr & FILE_ATTRIBUTE_DIRECTORY )
        {
            ok = dir_write_stable_w ( w, 0 );
        }
        else
        {
            HANDLE fh = CreateFileW (
                w,
                GENERIC_READ,
                FILE_SHARE_READ,
                nullptr,
                OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_NO_RECALL,
                nullptr
            );
            if ( fh == INVALID_HANDLE_VALUE )
            {
                DWORD err = GetLastError ();
                if ( err == ERROR_SHARING_VIOLATION || err == ERROR_LOCK_VIOLATION )
                    ok = false;
            }
            else
            {
                CloseHandle ( fh );
            }
        }
    }
    free ( w );
    return ok;
}

SvStatus sv_backup_game_ex2 (
    const SvConfig*       cfg,
    const SvDetectedGame* game,
    char*                 out_version_id,
    size_t                version_cap,
    SvProgressFn          prog_fn,
    void*                 prog_ctx,
    int                   games_done_so_far,
    int                   games_total,
    bool*                 out_created,
    bool                  quiet_unchanged,
    char*                 err_buf,
    size_t                err_cap
)
{
    if ( out_created )
        *out_created = false;
    if ( !cfg || !game || game->path_count == 0 )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "No save paths found for game.", err_cap );
        return SV_ERR_INVALID;
    }
    if ( sv_detected_game_running ( game ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "请先退出游戏再备份存档。", err_cap );
        return SV_ERR_BUSY;
    }
    const char*     id   = sv_progress_scoped ( game->entry.id ) ? game->entry.id : nullptr;
    SvGameplayStats live = live_gameplay_stats ( game );
    if ( live.main_files == 0 )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "未找到有效的游戏进度存档文件（已排除设置与日志）", err_cap );
        return SV_ERR_NOT_FOUND;
    }

    char safe_id[ SV_MAX_ID ];
    sanitize_folder_id ( game->entry.id, safe_id, sizeof ( safe_id ) );

    char game_dir[ SV_MAX_PATH ];
    sv_path_join ( game_dir, sizeof ( game_dir ), cfg->backup_dir, safe_id );

    // Dedup: skip backup when source content is unchanged since the latest
    // existing version. Missing fingerprint (legacy backups) falls through to
    // a normal backup.
    char cur_fp[ 65 ] = { 0 };
    if ( sv_compute_source_fingerprint ( game, cur_fp, sizeof ( cur_fp ) ) )
    {
        char latest_fp[ 65 ];
        if ( sv_read_latest_source_fingerprint ( game_dir, latest_fp, sizeof ( latest_fp ) )
             && strcmp ( cur_fp, latest_fp ) == 0 )
        {
            char latest_ver[ 64 ];
            char pattern[ SV_MAX_PATH ];
            sv_path_join ( pattern, sizeof ( pattern ), game_dir, "*" );
            wchar_t* wp     = sv_utf8_to_wide ( pattern );
            latest_ver[ 0 ] = '\0';
            if ( wp )
            {
                WIN32_FIND_DATAW fd;
                HANDLE           h = FindFirstFileW ( wp, &fd );
                free ( wp );
                if ( h != INVALID_HANDLE_VALUE )
                {
                    do
                    {
                        if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
                            continue;
                        if ( !( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) )
                            continue;
                        char name[ 64 ];
                        sv_wide_to_utf8_buf ( fd.cFileName, name, sizeof ( name ) );
                        if ( !name[ 0 ] || name[ 0 ] == '.' )
                            continue;
                        if ( !sv_is_timestamp_version_id ( name ) )
                            continue;
                        if ( !latest_ver[ 0 ] || sv_compare_version_ids_asc ( name, latest_ver ) > 0 )
                        {
                            sv_strlcpy ( latest_ver, name, sizeof ( latest_ver ) );
                        }
                    }
                    while ( FindNextFileW ( h, &fd ) );
                    FindClose ( h );
                }
            }
            if ( !quiet_unchanged )
            {
                SV_LOG_INFO (
                    "备份",
                    "存档无变化, 跳过备份 [%s]",
                    game->entry.zh_cn[ 0 ] ? game->entry.zh_cn : game->entry.title
                );
            }
            if ( out_version_id && latest_ver[ 0 ] )
                sv_strlcpy ( out_version_id, latest_ver, version_cap );
            if ( out_created )
                *out_created = false;
            return SV_OK;
        }
    }

    else if ( id )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "无法读取主存档，已取消本次备份。", err_cap );
        return SV_ERR_IO;
    }
    char ver_dir[ SV_MAX_PATH ];
    if ( !make_stage ( game_dir, ver_dir, sizeof ( ver_dir ) ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Failed to create backup directory.", err_cap );
        return SV_ERR_IO;
    }

    SvBackupVersion ver = { 0 };
    sv_strlcpy ( ver.game_id, safe_id, sizeof ( ver.game_id ) );
    sv_strlcpy ( ver.source_fingerprint, cur_fp, sizeof ( ver.source_fingerprint ) );
    ver.progress_schema = id ? 1 : 0;
    ver.mixed_progress  = sv_game_has_mixed_progress ( game );
    sv_strlcpy (
        ver.game_title,
        game->entry.zh_cn[ 0 ] ? game->entry.zh_cn : game->entry.title,
        sizeof ( ver.game_title )
    );
    ver.created_ms           = sv_now_unix_ms ();
    ver.latest_save_mtime_ms = live.mtime_ms;
    ver.paths                = (SvBackupPathMeta*) calloc ( game->path_count, sizeof ( SvBackupPathMeta ) );
    if ( !ver.paths )
    {
        sv_remove_tree ( ver_dir );
        return SV_ERR_IO;
    }

    uint64_t total_copied_items = 0;
    for ( size_t i = 0; i < game->path_count; ++i )
    {
        if ( prog_fn )
        {
            SvProgressInfo pinfo = { 0 };
            pinfo.phase          = SV_PROG_LOCAL_BACKUP;
            sv_strlcpy ( pinfo.mode_label, "本地存档备份", sizeof ( pinfo.mode_label ) );
            sv_strlcpy ( pinfo.cur_game_title, ver.game_title, sizeof ( pinfo.cur_game_title ) );
            sv_strlcpy ( pinfo.cur_provider, "本地存储", sizeof ( pinfo.cur_provider ) );
            pinfo.cur_done            = (int) i;
            pinfo.cur_total           = (int) game->path_count;
            pinfo.overall_games_done  = games_done_so_far;
            pinfo.overall_games_total = games_total > 0 ? games_total : 1;
            pinfo.overall_items_done  = games_done_so_far;
            pinfo.overall_items_total = games_total > 0 ? games_total : 1;
            prog_fn ( prog_ctx, &pinfo );
        }
        const SvResolvedPath* rp    = &game->paths[ i ];
        const char*           scope = sv_progress_scope ( id, rp->template_str );
        if ( ( rp->type == SV_PATH_REG && id ) || sv_is_pure_config_template ( rp->template_str ) )
            continue;
        if ( rp->type == SV_PATH_FILE )
        {
            const char* name = sv_path_basename ( rp->resolved );
            if ( sv_is_non_save_filename ( name ) || ( scope && !sv_gameplay_stats ( scope, rp->resolved ).files ) )
                continue;
        }
        char pfolder[ 64 ];
        snprintf ( pfolder, sizeof ( pfolder ), "path%zu", ver.path_count + 1 );
        char target_dir[ SV_MAX_PATH ];
        sv_path_join ( target_dir, sizeof ( target_dir ), ver_dir, pfolder );

        SvBackupPathMeta* meta = &ver.paths[ ver.path_count ];
        memset ( meta, 0, sizeof ( *meta ) );
        sv_strlcpy ( meta->folder_name, pfolder, sizeof ( meta->folder_name ) );
        sv_strlcpy (
            meta->template_str,
            rp->final_template[ 0 ] ? rp->final_template : rp->template_str,
            sizeof ( meta->template_str )
        );
        if ( rp->template_str[ 0 ] && ( strchr ( rp->template_str, '*' ) || strchr ( rp->template_str, '?' ) ) )
        {
            sv_strlcpy ( meta->source_template, rp->template_str, sizeof ( meta->source_template ) );
        }
        sv_strlcpy ( meta->install_folder, game->entry.install_folder, sizeof ( meta->install_folder ) );
        meta->type = rp->type;

        bool     copied     = false;
        uint64_t dir_copied = 0;
        if ( rp->type == SV_PATH_REG )
        {
            char reg_dst[ SV_MAX_PATH ];
            sv_path_join ( reg_dst, sizeof ( reg_dst ), target_dir, "registry_backup.reg" );
            copied = sv_reg_export_file ( rp->resolved, reg_dst );
            if ( copied )
                total_copied_items += 1;
        }
        else if ( rp->type == SV_PATH_DIR )
        {
            copied = sv_copy_progress_tree ( scope, rp->resolved, target_dir, &dir_copied );
            if ( copied && dir_copied == 0 )
            {
                sv_remove_tree ( target_dir );
                continue;
            }
            total_copied_items += dir_copied;
        }
        else
        {
            char dst_file[ SV_MAX_PATH ];
            sv_path_join ( dst_file, sizeof ( dst_file ), target_dir, sv_path_basename ( rp->resolved ) );
            copied = sv_copy_file ( rp->resolved, dst_file );
            if ( copied )
                total_copied_items += 1;
        }
        if ( !copied )
        {
            DWORD cause = GetLastError ();
            char  detail[ SV_MAX_PATH + 128 ];
            if ( rp->type == SV_PATH_REG )
            {
                snprintf (
                    detail,
                    sizeof ( detail ),
                    "注册表导出失败（%zu/%zu）：%s",
                    i + 1,
                    game->path_count,
                    rp->resolved
                );
            }
            else
            {
                snprintf (
                    detail,
                    sizeof ( detail ),
                    "复制失败（%zu/%zu，Win32 %lu）：%s",
                    i + 1,
                    game->path_count,
                    cause,
                    rp->resolved
                );
            }
            if ( err_buf )
                sv_strlcpy ( err_buf, detail, err_cap );
            SV_LOG_ERR ( "备份", "备份失败 [%s]: %s", ver.game_title, detail );
            free ( ver.paths );
            sv_remove_tree ( ver_dir );
            return SV_ERR_IO;
        }
        ++ver.path_count;
        if ( prog_fn )
        {
            SvProgressInfo pinfo = { 0 };
            pinfo.phase          = SV_PROG_LOCAL_BACKUP;
            sv_strlcpy ( pinfo.mode_label, "本地存档备份", sizeof ( pinfo.mode_label ) );
            sv_strlcpy ( pinfo.cur_game_title, ver.game_title, sizeof ( pinfo.cur_game_title ) );
            sv_strlcpy ( pinfo.cur_provider, "本地存储", sizeof ( pinfo.cur_provider ) );
            pinfo.cur_done            = (int) ( i + 1 );
            pinfo.cur_total           = (int) game->path_count;
            pinfo.overall_games_done  = games_done_so_far;
            pinfo.overall_games_total = games_total > 0 ? games_total : 1;
            pinfo.overall_items_done  = games_done_so_far;
            pinfo.overall_items_total = games_total > 0 ? games_total : 1;
            prog_fn ( prog_ctx, &pinfo );
        }
    }

    if ( total_copied_items == 0 || ver.path_count == 0 )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "未找到有效的游戏进度存档文件（已排除设置与日志）", err_cap );
        free ( ver.paths );
        sv_remove_tree ( ver_dir );
        return SV_ERR_NOT_FOUND;
    }

    sv_walk_stats ( ver_dir, true, &ver.size_bytes, nullptr, nullptr );
    if ( !write_backup_info_json ( ver_dir, &ver ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "无法写入备份清单。", err_cap );
        free ( ver.paths );
        sv_remove_tree ( ver_dir );
        return SV_ERR_IO;
    }

    char timestamp[ 32 ], ver_id[ 40 ], dest[ SV_MAX_PATH ];
    sv_format_version_now ( timestamp, sizeof ( timestamp ) );
    bool published = false;
    for ( int suffix = 1; suffix <= 99; ++suffix )
    {
        if ( suffix == 1 )
            sv_strlcpy ( ver_id, timestamp, sizeof ( ver_id ) );
        else
            snprintf ( ver_id, sizeof ( ver_id ), "%s_%d", timestamp, suffix );
        sv_path_join ( dest, sizeof ( dest ), game_dir, ver_id );
        if ( move_path ( ver_dir, dest, MOVEFILE_WRITE_THROUGH ) )
        {
            published = true;
            break;
        }
        if ( !sv_dir_exists ( dest ) )
            break;
    }
    if ( !published )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "无法保存备份版本目录。", err_cap );
        free ( ver.paths );
        sv_remove_tree ( ver_dir );
        return SV_ERR_IO;
    }
    SV_LOG_INFO ( "备份", "备份成功 [%s] 版本=%s 路径数=%zu", ver.game_title, ver_id, ver.path_count );
    free ( ver.paths );

    prune_old_backups ( game_dir, cfg->max_backups );
    if ( out_version_id )
        sv_strlcpy ( out_version_id, ver_id, version_cap );
    if ( out_created )
        *out_created = true;
    return SV_OK;
}

SvStatus sv_backup_game_ex (
    const SvConfig*       cfg,
    const SvDetectedGame* game,
    char*                 out_version_id,
    size_t                version_cap,
    SvProgressFn          prog_fn,
    void*                 prog_ctx,
    int                   games_done_so_far,
    int                   games_total,
    char*                 err_buf,
    size_t                err_cap
)
{
    return sv_backup_game_ex2 (
        cfg,
        game,
        out_version_id,
        version_cap,
        prog_fn,
        prog_ctx,
        games_done_so_far,
        games_total,
        nullptr,
        false,
        err_buf,
        err_cap
    );
}

SvStatus sv_backup_game (
    const SvConfig*       cfg,
    const SvDetectedGame* game,
    char*                 out_version_id,
    size_t                version_cap,
    char*                 err_buf,
    size_t                err_cap
)
{
    return sv_backup_game_ex ( cfg, game, out_version_id, version_cap, nullptr, nullptr, 0, 1, err_buf, err_cap );
}

static int cmp_ver_desc ( const void* a, const void* b )
{
    const SvBackupVersion* va = (const SvBackupVersion*) a;
    const SvBackupVersion* vb = (const SvBackupVersion*) b;
    return sv_compare_version_ids_asc ( vb->version_id, va->version_id );
}

static int cmp_group_title ( const void* a, const void* b )
{
    const SvBackupGameGroup* ga = (const SvBackupGameGroup*) a;
    const SvBackupGameGroup* gb = (const SvBackupGameGroup*) b;
    return sv_strcasecmp ( ga->game_title, gb->game_title );
}

bool sv_backup_has_progress ( const SvBackupVersion* ver )
{
    if ( !ver )
        return false;
    // Very early archives can have a path1 directory without a path table.
    if ( !ver->path_count )
    {
        char path[ SV_MAX_PATH ];
        sv_path_join ( path, sizeof ( path ), ver->full_path, "path1" );
        return sv_gameplay_stats ( sv_progress_scope ( ver->game_id, nullptr ), path ).main_files > 0;
    }
    for ( size_t i = 0; i < ver->path_count; ++i )
    {
        const SvBackupPathMeta* m = &ver->paths[ i ];
        if ( !m->template_str[ 0 ] || sv_is_pure_config_template ( m->template_str )
             || !valid_cloud_component ( m->folder_name, strlen ( m->folder_name ) ) )
            continue;
        char path[ SV_MAX_PATH ];
        sv_path_join ( path, sizeof ( path ), ver->full_path, m->folder_name );
        if ( m->type == SV_PATH_REG )
        {
            char reg[ SV_MAX_PATH ];
            sv_path_join ( reg, sizeof ( reg ), path, "registry_backup.reg" );
            if ( !sv_progress_scoped ( ver->game_id ) && sv_file_exists ( reg ) )
                return true;
            continue;
        }
        if ( sv_gameplay_stats ( sv_progress_scope ( ver->game_id, m->template_str ), path ).main_files > 0 )
            return true;
    }
    return false;
}

bool sv_list_backups ( const SvConfig* cfg, SvBackupGameGroup** out_groups, size_t* out_count )
{
    *out_groups = nullptr;
    *out_count  = 0;
    if ( !cfg || !cfg->backup_dir[ 0 ] )
        return false;
    sv_ensure_dir ( cfg->backup_dir );

    char pat[ SV_MAX_PATH ];
    sv_path_join ( pat, sizeof ( pat ), cfg->backup_dir, "*" );
    wchar_t* wp = sv_utf8_to_wide ( pat );
    if ( !wp )
        return false;
    WIN32_FIND_DATAW fd;
    HANDLE           h = FindFirstFileW ( wp, &fd );
    free ( wp );
    if ( h == INVALID_HANDLE_VALUE )
        return true;

    size_t             gcap = 16, gcnt = 0;
    SvBackupGameGroup* groups = (SvBackupGameGroup*) calloc ( gcap, sizeof ( SvBackupGameGroup ) );
    if ( !groups )
    {
        FindClose ( h );
        return false;
    }

    do
    {
        if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
            continue;
        if ( !( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) )
            continue;
        char gid[ SV_MAX_ID ], gdir[ SV_MAX_PATH ];
        sv_wide_to_utf8_buf ( fd.cFileName, gid, sizeof ( gid ) );
        sv_path_join ( gdir, sizeof ( gdir ), cfg->backup_dir, gid );

        char vpat[ SV_MAX_PATH ];
        sv_path_join ( vpat, sizeof ( vpat ), gdir, "*" );
        wchar_t* wvp = sv_utf8_to_wide ( vpat );
        if ( !wvp )
            continue;
        WIN32_FIND_DATAW vfd;
        HANDLE           vh = FindFirstFileW ( wvp, &vfd );
        free ( wvp );
        if ( vh == INVALID_HANDLE_VALUE )
            continue;

        size_t           vcap = 8, vcnt = 0;
        SvBackupVersion* vers = (SvBackupVersion*) calloc ( vcap, sizeof ( SvBackupVersion ) );
        if ( !vers )
        {
            FindClose ( vh );
            continue;
        }
        do
        {
            if ( wcscmp ( vfd.cFileName, L"." ) == 0 || wcscmp ( vfd.cFileName, L".." ) == 0 )
                continue;
            if ( !( vfd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) )
                continue;
            char vname[ 32 ], vdir[ SV_MAX_PATH ], info[ SV_MAX_PATH ];
            sv_wide_to_utf8_buf ( vfd.cFileName, vname, sizeof ( vname ) );
            sv_path_join ( vdir, sizeof ( vdir ), gdir, vname );
            sv_path_join ( info, sizeof ( info ), vdir, "backup_info.json" );
            if ( !sv_file_exists ( info ) )
            {
                sv_path_join ( info, sizeof ( info ), vdir, "savevault_meta.json" );
                if ( !sv_file_exists ( info ) )
                    continue;
            }

            SvBackupVersion ver;
            if ( read_backup_info_json ( info, gid, vdir, vname, &ver ) )
            {
                if ( vcnt == vcap )
                {
                    vcap *= 2;
                    SvBackupVersion* nv = (SvBackupVersion*) realloc ( vers, vcap * sizeof ( SvBackupVersion ) );
                    if ( !nv )
                    {
                        free ( ver.paths );
                        continue;
                    }
                    vers = nv;
                }
                vers[ vcnt++ ] = ver;
            }
        }
        while ( FindNextFileW ( vh, &vfd ) );
        FindClose ( vh );

        if ( vcnt == 0 )
        {
            free ( vers );
            continue;
        }
        qsort ( vers, vcnt, sizeof ( SvBackupVersion ), cmp_ver_desc );

        if ( gcnt == gcap )
        {
            gcap *= 2;
            SvBackupGameGroup* ng = (SvBackupGameGroup*) realloc ( groups, gcap * sizeof ( SvBackupGameGroup ) );
            if ( !ng )
            {
                for ( size_t i = 0; i < vcnt; ++i )
                    free ( vers[ i ].paths );
                free ( vers );
                continue;
            }
            groups = ng;
        }
        SvBackupGameGroup* g = &groups[ gcnt++ ];
        memset ( g, 0, sizeof ( *g ) );
        sv_strlcpy ( g->game_id, gid, sizeof ( g->game_id ) );
        sv_strlcpy ( g->game_title, vers[ 0 ].game_title, sizeof ( g->game_title ) );
        g->versions      = vers;
        g->version_count = vcnt;
        for ( size_t i = 0; i < vcnt; ++i )
            g->total_size += vers[ i ].size_bytes;
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );

    if ( gcnt > 1 )
        qsort ( groups, gcnt, sizeof ( SvBackupGameGroup ), cmp_group_title );
    *out_groups = groups;
    *out_count  = gcnt;
    return true;
}

void sv_backup_groups_free ( SvBackupGameGroup* groups, size_t count )
{
    if ( !groups )
        return;
    for ( size_t i = 0; i < count; ++i )
    {
        for ( size_t j = 0; j < groups[ i ].version_count; ++j )
        {
            free ( groups[ i ].versions[ j ].paths );
        }
        free ( groups[ i ].versions );
    }
    free ( groups );
}

bool sv_set_backup_pin ( SvBackupVersion* ver, bool is_permanent )
{
    if ( !ver )
        return false;
    ver->is_permanent = is_permanent;
    return write_backup_info_json ( ver->full_path, ver );
}

bool sv_set_backup_note ( SvBackupVersion* ver, const char* note )
{
    if ( !ver )
        return false;
    sv_strlcpy ( ver->note, note ? note : "", sizeof ( ver->note ) );
    return write_backup_info_json ( ver->full_path, ver );
}

bool sv_delete_backup_version ( const SvBackupVersion* ver )
{
    if ( !ver || !ver->full_path[ 0 ] )
        return false;
    return sv_remove_tree ( ver->full_path );
}

static bool parse_steam_digits_from_id ( const char* game_id, char* out_steam_id, size_t cap )
{
    if ( !out_steam_id || cap == 0 )
        return false;
    out_steam_id[ 0 ] = '\0';
    if ( !game_id )
        return false;
    if ( sv_strncasecmp ( game_id, "steam_", 6 ) != 0 && sv_strncasecmp ( game_id, "steam:", 6 ) != 0 )
        return false;
    const char* digits = game_id + 6;
    if ( !digits[ 0 ] )
        return false;
    for ( const char* p = digits; *p; ++p )
    {
        if ( !isdigit ( (unsigned char) *p ) )
            return false;
    }
    sv_strlcpy ( out_steam_id, digits, cap );
    return true;
}

static bool same_game_id_normalized ( const char* a, const char* b )
{
    if ( !a || !b )
        return false;
    char sa[ SV_MAX_ID ], sb[ SV_MAX_ID ];
    sanitize_folder_id ( a, sa, sizeof ( sa ) );
    sanitize_folder_id ( b, sb, sizeof ( sb ) );
    return sv_strcasecmp ( sa, sb ) == 0;
}

static bool template_uses_game_placeholder ( const char* tpl )
{
    return tpl
        && ( sv_strcasestr ( tpl, "{{p|game}}" ) != nullptr || sv_strcasestr ( tpl, "<base>" ) != nullptr
             || sv_strcasestr ( tpl, "<game>" ) != nullptr );
}

static bool any_game_exe_running ( const SvStrList* exes, bool is_custom, char* out_exe, size_t out_cap )
{
    if ( exes->count == 0 )
    {
        return false;
    }

    HANDLE snap = CreateToolhelp32Snapshot ( TH32CS_SNAPPROCESS, 0 );
    if ( snap == INVALID_HANDLE_VALUE )
    {
        return false;
    }
    DWORD           self_pid = GetCurrentProcessId ();
    PROCESSENTRY32W pe       = { .dwSize = sizeof ( pe ) };
    bool            running  = false;
    if ( Process32FirstW ( snap, &pe ) )
    {
        do
        {
            if ( pe.th32ProcessID == self_pid )
                continue;
            char proc_exe[ SV_MAX_NAME ];
            sv_wide_to_utf8_buf ( pe.szExeFile, proc_exe, sizeof ( proc_exe ) );
            if ( !is_custom && sv_is_ignored_helper_exe ( proc_exe ) )
                continue;
            if ( sv_strlist_contains_ci ( exes, proc_exe ) )
            {
                if ( out_exe && out_cap > 0 )
                    sv_strlcpy ( out_exe, proc_exe, out_cap );
                running = true;
                break;
            }
        }
        while ( Process32NextW ( snap, &pe ) );
    }
    CloseHandle ( snap );
    return running;
}

bool sv_detected_game_running ( const SvDetectedGame* game )
{
    return game
        && ( game->running_now
             || any_game_exe_running ( &game->entry.exe_names, is_custom_game_entry_ci ( &game->entry ), nullptr, 0 ) );
}

bool sv_is_game_running (
    const SvConfig*       cfg,
    const SvLauncherInfo* launcher,
    const char*           game_id,
    char*                 out_exe,
    size_t                out_cap
)
{
    if ( out_exe && out_cap > 0 )
        out_exe[ 0 ] = '\0';
    if ( !game_id || !game_id[ 0 ] )
        return false;

    bool      is_custom = is_custom_game_id_ci ( game_id );
    SvStrList exes;
    sv_strlist_init ( &exes );
    char install_dir[ SV_MAX_PATH ] = "";

    if ( cfg && cfg->install_override_ids.count == cfg->install_override_paths.count )
    {
        for ( size_t i = 0; i < cfg->install_override_ids.count; ++i )
        {
            if ( same_game_id_normalized ( cfg->install_override_ids.items[ i ], game_id )
                 && sv_dir_exists ( cfg->install_override_paths.items[ i ] ) )
            {
                sv_strlcpy ( install_dir, cfg->install_override_paths.items[ i ], sizeof ( install_dir ) );
                break;
            }
        }
    }

    if ( is_custom )
    {
        SvGameEntry* cgames = nullptr;
        size_t       ccnt   = 0;
        sv_custom_games_load ( nullptr, &cgames, &ccnt );
        for ( size_t i = 0; i < ccnt; ++i )
        {
            if ( same_game_id_normalized ( cgames[ i ].id, game_id ) )
            {
                for ( size_t x = 0; x < cgames[ i ].exe_names.count; ++x )
                    sv_strlist_push_unique_ci ( &exes, cgames[ i ].exe_names.items[ x ] );
                if ( !install_dir[ 0 ] && cgames[ i ].install_path[ 0 ] && sv_dir_exists ( cgames[ i ].install_path ) )
                    sv_strlcpy ( install_dir, cgames[ i ].install_path, sizeof ( install_dir ) );
                else if ( !install_dir[ 0 ] && launcher && cgames[ i ].install_folder[ 0 ] )
                    sv_launcher_find_install (
                        launcher,
                        cgames[ i ].install_folder,
                        nullptr,
                        install_dir,
                        sizeof ( install_dir )
                    );
                break;
            }
        }
        sv_game_entries_free ( cgames, ccnt );
    }
    else
    {
        char steam_id[ 32 ] = "";
        parse_steam_digits_from_id ( game_id, steam_id, sizeof ( steam_id ) );

        SvGameDb db;
        sv_gamedb_init ( &db );
        if ( sv_gamedb_load ( &db, cfg ? cfg->db_path : nullptr ) )
        {
            for ( size_t i = 0; i < db.count; ++i )
            {
                const SvGameEntry* e = &db.entries[ i ];
                if ( same_game_id_normalized ( e->id, game_id )
                     || ( steam_id[ 0 ] && strcmp ( e->steam_id, steam_id ) == 0 ) )
                {
                    for ( size_t x = 0; x < e->exe_names.count; ++x )
                    {
                        if ( !sv_is_ignored_helper_exe ( e->exe_names.items[ x ] ) )
                            sv_strlist_push_unique_ci ( &exes, e->exe_names.items[ x ] );
                    }
                    if ( install_dir[ 0 ] && !sv_validate_game_install_dir ( install_dir, &e->win_templates, &exes ) )
                    {
                        install_dir[ 0 ] = '\0';
                    }
                    if ( !install_dir[ 0 ] && launcher )
                    {
                        sv_launcher_find_install_for_entry (
                            launcher,
                            e->install_folder,
                            e->steam_id[ 0 ] ? e->steam_id : steam_id,
                            &e->win_templates,
                            install_dir,
                            sizeof ( install_dir )
                        );
                    }
                    break;
                }
            }
        }
        sv_gamedb_free ( &db );

        if ( !install_dir[ 0 ] && steam_id[ 0 ] && launcher )
        {
            sv_launcher_find_install ( launcher, nullptr, steam_id, install_dir, sizeof ( install_dir ) );
        }
    }

    if ( install_dir[ 0 ] && sv_dir_exists ( install_dir ) )
    {
        sv_discover_game_exes ( install_dir, &exes );
    }
    bool running = any_game_exe_running ( &exes, is_custom, out_exe, out_cap );
    sv_strlist_free ( &exes );
    return running;
}

static bool resolve_restore_target (
    const SvConfig*         cfg,
    const SvLauncherInfo*   launcher,
    const SvBackupVersion*  ver,
    const SvBackupPathMeta* m,
    char*                   out_dst,
    size_t                  dst_cap,
    char*                   err_buf,
    size_t                  err_cap
)
{
    if ( !ver || !m || !out_dst || dst_cap == 0 )
        return false;
    out_dst[ 0 ] = '\0';

    bool      uses_game                   = template_uses_game_placeholder ( m->template_str );
    bool      is_custom                   = is_custom_game_id_ci ( ver->game_id );
    char      install_path[ SV_MAX_PATH ] = "";
    SvStrList tpl_list;
    sv_strlist_init ( &tpl_list );
    sv_strlist_push ( &tpl_list, m->template_str );
    if ( m->source_template[ 0 ] )
        sv_strlist_push_unique_ci ( &tpl_list, m->source_template );

    // (1) cfg install_path_overrides for ver->game_id if exists (validated against {{p|game}} subpath if non-custom)
    char fallback_ovr[ SV_MAX_PATH ] = "";
    if ( cfg && cfg->install_override_ids.count == cfg->install_override_paths.count )
    {
        for ( size_t i = 0; i < cfg->install_override_ids.count; ++i )
        {
            if ( same_game_id_normalized ( cfg->install_override_ids.items[ i ], ver->game_id ) )
            {
                const char* ovr = cfg->install_override_paths.items[ i ];
                if ( ovr && sv_dir_exists ( ovr ) )
                {
                    if ( is_custom || !uses_game || sv_validate_game_install_dir ( ovr, &tpl_list, nullptr ) )
                    {
                        sv_strlcpy ( install_path, ovr, sizeof ( install_path ) );
                    }
                    else
                    {
                        sv_strlcpy ( fallback_ovr, ovr, sizeof ( fallback_ovr ) );
                    }
                }
                break;
            }
        }
    }

    // (2) steam_id parsed from steam_<digits> via sv_launcher_find_install
    if ( !install_path[ 0 ] && launcher )
    {
        char steam_id[ 32 ] = "";
        if ( parse_steam_digits_from_id ( ver->game_id, steam_id, sizeof ( steam_id ) ) )
        {
            char cand[ SV_MAX_PATH ] = "";
            if ( sv_launcher_find_install ( launcher, nullptr, steam_id, cand, sizeof ( cand ) )
                 && sv_dir_exists ( cand ) )
            {
                sv_strlcpy ( install_path, cand, sizeof ( install_path ) );
            }
        }
    }

    // (3) m->install_folder
    if ( !install_path[ 0 ] && launcher && m->install_folder[ 0 ] )
    {
        char cand[ SV_MAX_PATH ] = "";
        if ( sv_launcher_find_install ( launcher, m->install_folder, nullptr, cand, sizeof ( cand ) )
             && sv_dir_exists ( cand ) )
        {
            sv_strlcpy ( install_path, cand, sizeof ( install_path ) );
        }
    }

    // (4) {{p|game}}\<seg1> subpath probe across launcher->installed_paths / install_roots
    if ( !install_path[ 0 ] && uses_game && launcher )
    {
        char cand[ SV_MAX_PATH ] = "";
        if ( sv_launcher_find_install_for_entry ( launcher, nullptr, nullptr, &tpl_list, cand, sizeof ( cand ) )
             && sv_dir_exists ( cand ) )
        {
            sv_strlcpy ( install_path, cand, sizeof ( install_path ) );
        }
    }

    // If steps 2-4 didn't find a relocated folder, accept an existing override directory (e.g. fresh install before
    // first save)
    if ( !install_path[ 0 ] && fallback_ovr[ 0 ] && sv_dir_exists ( fallback_ovr ) )
    {
        sv_strlcpy ( install_path, fallback_ovr, sizeof ( install_path ) );
    }

    sv_strlist_free ( &tpl_list );

    if ( uses_game && ( !install_path[ 0 ] || !sv_dir_exists ( install_path ) ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "未找到该游戏的安装目录，请确认游戏已安装", err_cap );
        return false;
    }

    if ( !sv_resolve_restore_path_with_install ( m->template_str, install_path, launcher, out_dst, dst_cap ) )
    {
        if ( err_buf )
            snprintf ( err_buf, err_cap, "无法解析还原目标路径: %s", m->template_str );
        return false;
    }
    return true;
}

static bool find_backed_up_single_file (
    const char* src_dir,
    const char* preferred_basename,
    char*       out_file,
    size_t      out_cap
)
{
    if ( preferred_basename && preferred_basename[ 0 ] && !strchr ( preferred_basename, '*' )
         && !strchr ( preferred_basename, '?' ) )
    {
        char cand[ SV_MAX_PATH ];
        sv_path_join ( cand, sizeof ( cand ), src_dir, preferred_basename );
        if ( sv_file_exists ( cand ) )
        {
            sv_strlcpy ( out_file, cand, out_cap );
            return true;
        }
    }
    char pat[ SV_MAX_PATH ];
    sv_path_join ( pat, sizeof ( pat ), src_dir, "*" );
    wchar_t* wp = sv_utf8_to_wide ( pat );
    if ( !wp )
        return false;
    WIN32_FIND_DATAW fd;
    HANDLE           h = FindFirstFileW ( wp, &fd );
    free ( wp );
    if ( h == INVALID_HANDLE_VALUE )
        return false;
    bool found = false;
    do
    {
        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
            continue;
        char fname[ SV_MAX_NAME ];
        sv_wide_to_utf8_buf ( fd.cFileName, fname, sizeof ( fname ) );
        if ( sv_strcasecmp ( fname, "backup_info.json" ) == 0 )
            continue;
        sv_path_join ( out_file, out_cap, src_dir, fname );
        found = true;
        break;
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );
    return found;
}

static bool version_payload_matches ( const SvBackupVersion* ver )
{
    if ( !sv_progress_scoped ( ver->game_id ) || !ver->progress_schema )
        return true;
    if ( ver->progress_schema != 1 || strlen ( ver->content_sha256 ) != 64 || strlen ( ver->source_fingerprint ) != 64 )
        return false;
    cJSON*      root       = read_version_metadata ( ver->full_path );
    const char* id         = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( root, "game_id" ) );
    char        full[ 65 ] = { 0 }, primary[ 65 ] = { 0 };
    bool        ok = id && same_game_id_normalized ( id, ver->game_id )
                  && hash_backup_paths ( ver->full_path, root, HASH_PAYLOAD, full, sizeof ( full ) )
                  && sv_strcasecmp ( full, ver->content_sha256 ) == 0
                  && hash_backup_paths ( ver->full_path, root, HASH_PROGRESS, primary, sizeof ( primary ) )
                  && sv_strcasecmp ( primary, ver->source_fingerprint ) == 0;
    cJSON_Delete ( root );
    return ok;
}

bool sv_restore_check_conflict ( const SvConfig* cfg, const SvLauncherInfo* launcher, const SvBackupVersion* ver )
{
    if ( !ver || ver->path_count == 0 || ver->path_count > 64 )
        return false;
    uint64_t max_src_mt = 0, max_dst_mt = 0;
    for ( size_t i = 0; i < ver->path_count; ++i )
    {
        const SvBackupPathMeta* m = &ver->paths[ i ];
        if ( sv_is_pure_config_template ( m->template_str ) )
            continue;
        char dst[ SV_MAX_PATH ];
        if ( !resolve_restore_target ( cfg, launcher, ver, m, dst, sizeof ( dst ), nullptr, 0 ) )
            continue;
        if ( m->type != SV_PATH_REG )
        {
            char src[ SV_MAX_PATH ];
            sv_path_join ( src, sizeof ( src ), ver->full_path, m->folder_name );
            uint64_t    smt = 0, dmt = 0;
            const char* id = sv_progress_scope ( ver->game_id, m->template_str );
            smt            = sv_gameplay_stats ( id, src ).mtime_ms;
            dmt            = sv_gameplay_stats ( id, dst ).mtime_ms;
            if ( smt > max_src_mt )
                max_src_mt = smt;
            if ( dmt > max_dst_mt )
                max_dst_mt = dmt;
        }
    }
    return ( max_dst_mt / 60000ULL ) > ( max_src_mt / 60000ULL );
}

static bool preserve_live_non_save_children_rec (
    const char* game_id,
    bool        preserve_missing,
    const char* cur_live,
    size_t      live_root_len,
    const char* stage_root
)
{
    char pat[ SV_MAX_PATH ];
    sv_path_join ( pat, sizeof ( pat ), cur_live, "*" );
    wchar_t* wp = sv_utf8_to_wide ( pat );
    if ( !wp )
        return false;
    WIN32_FIND_DATAW fd;
    HANDLE           h = FindFirstFileW ( wp, &fd );
    free ( wp );
    if ( h == INVALID_HANDLE_VALUE )
        return GetLastError () == ERROR_FILE_NOT_FOUND;
    bool ok = true;
    do
    {
        if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
            continue;
        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT )
        {
            // Never replace a directory if the swap would drop a link or junction.
            ok = false;
            break;
        }
        char name[ SV_MAX_NAME ], live_child[ SV_MAX_PATH ];
        sv_wide_to_utf8_buf ( fd.cFileName, name, sizeof ( name ) );
        sv_path_join ( live_child, sizeof ( live_child ), cur_live, name );
        const char* rel = live_child + live_root_len;
        while ( *rel == '\\' || *rel == '/' )
            ++rel;
        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
        {
            ok = preserve_live_non_save_children_rec (
                game_id,
                preserve_missing,
                live_child,
                live_root_len,
                stage_root
            );
        }
        else
        {
            // A full rollback may remove obsolete game slots, never unclassified
            // files, missing companions, or files belonging to a mixed save.
            SvProgressRole role = sv_progress_role ( game_id, rel );
            bool           keep_local =
                sv_progress_keep_local ( game_id, rel ) || sv_is_non_save_child ( rel ) || role == SV_PROGRESS_IGNORE;
            if ( keep_local || preserve_missing || role == SV_PROGRESS_SUPPORT )
            {
                char stage_child[ SV_MAX_PATH ];
                sv_path_join ( stage_child, sizeof ( stage_child ), stage_root, rel );
                if ( keep_local || !sv_path_exists ( stage_child ) )
                    ok = sv_copy_file ( live_child, stage_child );
            }
        }
    }
    while ( ok && FindNextFileW ( h, &fd ) );
    ok = ok && GetLastError () == ERROR_NO_MORE_FILES;
    FindClose ( h );
    return ok;
}

static bool remove_gameplay_children_in_place_rec (
    const char* game_id,
    const char* cur_dir,
    size_t      root_len,
    bool*       out_has_remaining
)
{
    char pat[ SV_MAX_PATH ];
    sv_path_join ( pat, sizeof ( pat ), cur_dir, "*" );
    wchar_t* wp = sv_utf8_to_wide ( pat );
    if ( !wp )
        return false;
    WIN32_FIND_DATAW fd;
    HANDLE           h = FindFirstFileW ( wp, &fd );
    free ( wp );
    if ( h == INVALID_HANDLE_VALUE )
        return GetLastError () == ERROR_FILE_NOT_FOUND;

    bool ok            = true;
    bool has_remaining = false;
    do
    {
        if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
            continue;
        char name[ SV_MAX_NAME ], child[ SV_MAX_PATH ];
        sv_wide_to_utf8_buf ( fd.cFileName, name, sizeof ( name ) );
        sv_path_join ( child, sizeof ( child ), cur_dir, name );
        const char* rel = child + root_len;
        while ( *rel == '\\' || *rel == '/' )
            ++rel;
        if ( ( fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT ) || sv_is_non_save_child ( rel )
             || ( !( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
                  && sv_progress_role ( game_id, rel ) != SV_PROGRESS_MAIN ) )
        {
            has_remaining = true;
            continue;
        }
        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
        {
            bool sub_rem = false;
            if ( !remove_gameplay_children_in_place_rec ( game_id, child, root_len, &sub_rem ) )
            {
                ok = false;
                break;
            }
            if ( sub_rem )
            {
                has_remaining = true;
            }
            else
            {
                wchar_t* wc = sv_utf8_to_wide ( child );
                if ( wc )
                {
                    SetFileAttributesW ( wc, FILE_ATTRIBUTE_NORMAL );
                    RemoveDirectoryW ( wc );
                    free ( wc );
                }
            }
        }
        else
        {
            wchar_t* wc = sv_utf8_to_wide ( child );
            if ( wc )
            {
                SetFileAttributesW ( wc, FILE_ATTRIBUTE_NORMAL );
                if ( !DeleteFileW ( wc ) && GetLastError () != ERROR_FILE_NOT_FOUND )
                    ok = false;
                free ( wc );
            }
            if ( !ok )
                break;
        }
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );
    if ( out_has_remaining )
        *out_has_remaining = has_remaining;
    return ok;
}

static bool restore_dir_full_replacement (
    const char* game_id,
    bool        preserve_missing,
    const char* src_dir,
    const char* dst_dir
)
{
    char norm_dst[ SV_MAX_PATH ];
    sv_strlcpy ( norm_dst, dst_dir, sizeof ( norm_dst ) );
    sv_path_normalize_win ( norm_dst );
    size_t dlen = strlen ( norm_dst );
    while ( dlen > 3 && norm_dst[ dlen - 1 ] == '\\' )
        norm_dst[ --dlen ] = '\0';

    char parent[ SV_MAX_PATH ];
    sv_path_dirname ( parent, sizeof ( parent ), norm_dst );
    if ( parent[ 0 ] && !sv_ensure_dir ( parent ) )
        return false;

    DWORD pid = GetCurrentProcessId ();
    char  stage_dir[ SV_MAX_PATH + 32 ], prev_dir[ SV_MAX_PATH + 32 ];
    snprintf ( stage_dir, sizeof ( stage_dir ), "%s.sv_stage_%lu", norm_dst, (unsigned long) pid );
    snprintf ( prev_dir, sizeof ( prev_dir ), "%s.sv_prev_%lu", norm_dst, (unsigned long) pid );
    sv_remove_tree ( stage_dir );
    sv_remove_tree ( prev_dir );
    if ( !sv_ensure_dir ( stage_dir ) )
        return false;

    uint64_t copied    = 0;
    bool     staged_ok = sv_copy_progress_tree ( game_id, src_dir, stage_dir, &copied ) && copied > 0;
    if ( !staged_ok )
    {
        sv_remove_tree ( stage_dir );
        return false;
    }

    if ( sv_dir_exists ( norm_dst )
         && !preserve_live_non_save_children_rec ( game_id, preserve_missing, norm_dst, dlen, stage_dir ) )
    {
        sv_remove_tree ( stage_dir );
        return false;
    }

    if ( !sv_dir_exists ( norm_dst ) )
    {
        if ( move_path ( stage_dir, norm_dst, MOVEFILE_WRITE_THROUGH ) )
            return true;
        bool ok = sv_copy_tree ( stage_dir, norm_dst );
        sv_remove_tree ( stage_dir );
        return ok;
    }

    sv_ensure_writable_tree ( norm_dst );
    if ( move_path ( norm_dst, prev_dir, MOVEFILE_WRITE_THROUGH ) )
    {
        if ( move_path ( stage_dir, norm_dst, MOVEFILE_WRITE_THROUGH ) && sv_dir_exists ( norm_dst ) )
        {
            sv_remove_tree ( prev_dir );
            return true;
        }
        // Rollback atomic swap
        move_path ( prev_dir, norm_dst, MOVEFILE_WRITE_THROUGH );
        sv_remove_tree ( stage_dir );
        return false;
    }

    // Fallback when an open folder handle blocks renaming norm_dst itself
    if ( !sv_copy_tree ( norm_dst, prev_dir ) )
    {
        sv_remove_tree ( stage_dir );
        return false;
    }
    bool dummy_rem = false;
    bool ok = ( preserve_missing || remove_gameplay_children_in_place_rec ( game_id, norm_dst, dlen, &dummy_rem ) )
           && sv_copy_tree ( stage_dir, norm_dst );
    if ( !ok )
    {
        (void) sv_copy_tree ( prev_dir, norm_dst );
    }
    sv_remove_tree ( stage_dir );
    sv_remove_tree ( prev_dir );
    return ok;
}

static bool restore_file_atomic ( const char* src_file, const char* dst_file )
{
    char parent[ SV_MAX_PATH ];
    sv_path_dirname ( parent, sizeof ( parent ), dst_file );
    if ( parent[ 0 ] && !sv_ensure_dir ( parent ) )
        return false;
    if ( sv_file_exists ( dst_file ) )
        sv_ensure_writable_tree ( dst_file );

    char tmp_file[ SV_MAX_PATH + 32 ];
    if ( strlen ( dst_file ) >= SV_MAX_PATH )
        return false;
    snprintf (
        tmp_file,
        sizeof ( tmp_file ),
        "%.*s.sv_tmp_%lu",
        SV_MAX_PATH - 1,
        dst_file,
        (unsigned long) GetCurrentProcessId ()
    );
    if ( !sv_copy_file ( src_file, tmp_file ) )
        return false;
    if ( move_path ( tmp_file, dst_file, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH ) )
        return true;
    sv_remove_tree ( tmp_file );
    return false;
}

typedef struct WildcardCleanupRule
{
    char parent_dir[ SV_MAX_PATH ];
    char pattern[ SV_MAX_NAME ];
} WildcardCleanupRule;

static void add_wildcard_rule (
    WildcardCleanupRule* rules,
    size_t*              rule_cnt,
    size_t               max_rules,
    const char*          parent_dir,
    const char*          pattern
)
{
    if ( !parent_dir || !parent_dir[ 0 ] || !pattern || !pattern[ 0 ] || strcmp ( pattern, "**" ) == 0 )
        return;
    if ( !strchr ( pattern, '*' ) && !strchr ( pattern, '?' ) )
        return;
    for ( size_t i = 0; i < *rule_cnt; ++i )
    {
        if ( sv_strcasecmp ( rules[ i ].parent_dir, parent_dir ) == 0
             && sv_strcasecmp ( rules[ i ].pattern, pattern ) == 0 )
        {
            return;
        }
    }
    if ( *rule_cnt < max_rules )
    {
        sv_strlcpy ( rules[ *rule_cnt ].parent_dir, parent_dir, sizeof ( rules[ *rule_cnt ].parent_dir ) );
        sv_strlcpy ( rules[ *rule_cnt ].pattern, pattern, sizeof ( rules[ *rule_cnt ].pattern ) );
        ( *rule_cnt )++;
    }
}

static void prune_prerestore_snapshots ( const char* game_snap_root, int keep_max )
{
    if ( keep_max <= 0 || !sv_dir_exists ( game_snap_root ) )
        return;
    char pat[ SV_MAX_PATH ];
    sv_path_join ( pat, sizeof ( pat ), game_snap_root, "*" );
    wchar_t* wp = sv_utf8_to_wide ( pat );
    if ( !wp )
        return;
    WIN32_FIND_DATAW fd;
    HANDLE           h = FindFirstFileW ( wp, &fd );
    free ( wp );
    if ( h == INVALID_HANDLE_VALUE )
        return;

    SvStrList snaps;
    sv_strlist_init ( &snaps );
    do
    {
        if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
            continue;
        if ( !( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) )
            continue;
        char name[ 64 ];
        sv_wide_to_utf8_buf ( fd.cFileName, name, sizeof ( name ) );
        if ( name[ 0 ] && name[ 0 ] != '.' )
            sv_strlist_push ( &snaps, name );
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );

    if ( (int) snaps.count > keep_max )
    {
        qsort ( snaps.items, snaps.count, sizeof ( char* ), cmp_str_asc );
        size_t del_cnt = snaps.count - (size_t) keep_max;
        for ( size_t i = 0; i < del_cnt; ++i )
        {
            char sdir[ SV_MAX_PATH ];
            sv_path_join ( sdir, sizeof ( sdir ), game_snap_root, snaps.items[ i ] );
            sv_remove_tree ( sdir );
        }
    }
    sv_strlist_free ( &snaps );
}

static bool create_prerestore_safety_snapshot (
    const SvBackupVersion*     ver,
    const bool                 path_active[ 64 ],
    const char                 resolved_dsts[ 64 ][ SV_MAX_PATH ],
    const WildcardCleanupRule* wc_rules,
    size_t                     wc_cnt
)
{
    bool any_live = false;
    for ( size_t i = 0; i < ver->path_count && !any_live; ++i )
    {
        if ( !path_active[ i ] )
            continue;
        const SvBackupPathMeta* m = &ver->paths[ i ];
        if ( m->type == SV_PATH_REG )
        {
            any_live = sv_reg_key_exists ( resolved_dsts[ i ] );
        }
        else if ( m->type == SV_PATH_DIR )
        {
            uint64_t fl =
                sv_gameplay_stats ( sv_progress_scope ( ver->game_id, m->template_str ), resolved_dsts[ i ] ).files;
            any_live = ( fl > 0 );
        }
        else
        {
            any_live = sv_file_exists ( resolved_dsts[ i ] );
        }
    }
    for ( size_t r = 0; r < wc_cnt && !any_live; ++r )
    {
        if ( sv_dir_exists ( wc_rules[ r ].parent_dir ) )
            any_live = true;
    }
    if ( !any_live )
        return true;

    char appdata[ SV_MAX_PATH ], pre_root[ SV_MAX_PATH ], safe_id[ SV_MAX_ID ], game_snap_root[ SV_MAX_PATH ];
    sv_get_appdata_dir ( appdata, sizeof ( appdata ) );
    sv_path_join ( pre_root, sizeof ( pre_root ), appdata, "PreRestore" );
    sanitize_folder_id ( ver->game_id, safe_id, sizeof ( safe_id ) );
    sv_path_join ( game_snap_root, sizeof ( game_snap_root ), pre_root, safe_id );
    if ( !sv_ensure_dir ( game_snap_root ) )
        return false;

    char ts[ 32 ], snap_id[ 48 ], snap_dir[ SV_MAX_PATH ];
    sv_format_version_now ( ts, sizeof ( ts ) );
    bool created_dir = false;
    for ( int suf = 1; suf <= 99; ++suf )
    {
        if ( suf == 1 )
            sv_strlcpy ( snap_id, ts, sizeof ( snap_id ) );
        else
            snprintf ( snap_id, sizeof ( snap_id ), "%s_%d", ts, suf );
        sv_path_join ( snap_dir, sizeof ( snap_dir ), game_snap_root, snap_id );
        if ( !sv_path_exists ( snap_dir ) && sv_ensure_dir ( snap_dir ) )
        {
            created_dir = true;
            break;
        }
    }
    if ( !created_dir )
        return false;

    uint64_t saved_items = 0;
    bool     complete    = true;
    for ( size_t i = 0; i < ver->path_count; ++i )
    {
        if ( !path_active[ i ] )
            continue;
        const SvBackupPathMeta* m = &ver->paths[ i ];
        char                    pdir[ SV_MAX_PATH ];
        sv_path_join ( pdir, sizeof ( pdir ), snap_dir, m->folder_name[ 0 ] ? m->folder_name : "path1" );
        if ( m->type == SV_PATH_REG )
        {
            if ( sv_reg_key_exists ( resolved_dsts[ i ] ) )
            {
                char reg_dst[ SV_MAX_PATH ];
                sv_path_join ( reg_dst, sizeof ( reg_dst ), pdir, "registry_backup.reg" );
                if ( !sv_reg_export_file ( resolved_dsts[ i ], reg_dst ) )
                    complete = false;
                else
                    saved_items += 1;
            }
        }
        else if ( m->type == SV_PATH_DIR )
        {
            if ( sv_dir_exists ( resolved_dsts[ i ] ) )
            {
                uint64_t cnt = 0;
                if ( !sv_copy_progress_tree (
                         sv_progress_scope ( ver->game_id, m->template_str ),
                         resolved_dsts[ i ],
                         pdir,
                         &cnt
                     ) )
                    complete = false;
                if ( cnt == 0 )
                    sv_remove_tree ( pdir );
                saved_items += cnt;
            }
        }
        else
        {
            if ( sv_file_exists ( resolved_dsts[ i ] ) )
            {
                char dst_f[ SV_MAX_PATH ];
                sv_path_join ( dst_f, sizeof ( dst_f ), pdir, sv_path_basename ( resolved_dsts[ i ] ) );
                if ( !sv_copy_file ( resolved_dsts[ i ], dst_f ) )
                    complete = false;
                else
                    saved_items += 1;
            }
        }
    }

    // Also snapshot any extra wildcard-matching live gameplay files before cleanup
    for ( size_t r = 0; r < wc_cnt; ++r )
    {
        char pat[ SV_MAX_PATH ];
        sv_path_join ( pat, sizeof ( pat ), wc_rules[ r ].parent_dir, "*" );
        wchar_t* wp = sv_utf8_to_wide ( pat );
        if ( !wp )
        {
            complete = false;
            continue;
        }
        WIN32_FIND_DATAW fd;
        HANDLE           h = FindFirstFileW ( wp, &fd );
        free ( wp );
        if ( h == INVALID_HANDLE_VALUE )
        {
            DWORD err = GetLastError ();
            if ( err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND )
                complete = false;
            continue;
        }
        char wdir[ SV_MAX_PATH ], name[ 40 ];
        snprintf ( name, sizeof ( name ), "wildcard%zu", r + 1 );
        sv_path_join ( wdir, sizeof ( wdir ), snap_dir, name );
        do
        {
            if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
                continue;
            char fname[ SV_MAX_NAME ];
            sv_wide_to_utf8_buf ( fd.cFileName, fname, sizeof ( fname ) );
            if ( sv_is_non_save_filename ( fname ) || sv_progress_role ( ver->game_id, fname ) != SV_PROGRESS_MAIN )
                continue;
            if ( sv_glob_match_ci ( wc_rules[ r ].pattern, fname ) )
            {
                char sfile[ SV_MAX_PATH ], dfile[ SV_MAX_PATH ];
                sv_path_join ( sfile, sizeof ( sfile ), wc_rules[ r ].parent_dir, fname );
                sv_path_join ( dfile, sizeof ( dfile ), wdir, fname );
                if ( !sv_copy_file ( sfile, dfile ) )
                    complete = false;
                else
                    saved_items += 1;
            }
        }
        while ( FindNextFileW ( h, &fd ) );
        if ( GetLastError () != ERROR_NO_MORE_FILES )
            complete = false;
        FindClose ( h );
    }

    if ( !complete || saved_items == 0 )
    {
        sv_remove_tree ( snap_dir );
        return complete;
    }
    prune_prerestore_snapshots ( game_snap_root, 3 );
    return true;
}

// Automatic sync may write only to this game's locally detected save paths. An
// imported path or registry backup that needs a decision stays in the library.
static bool is_local_sync_target ( const SvDetectedGame* game, const SvBackupPathMeta* meta, const char* dst )
{
    if ( meta->type == SV_PATH_REG )
        return false;
    for ( size_t i = 0; i < game->path_count; ++i )
    {
        const SvResolvedPath* path = &game->paths[ i ];
        if ( path->type != meta->type )
            continue;
        if ( meta->source_template[ 0 ] && sv_strcasecmp ( path->template_str, meta->source_template ) != 0 )
            continue;
        if ( sv_strcasecmp ( path->resolved, dst ) == 0 )
            return true;
        // A new wildcard slot may not exist on this machine yet.
        if ( path->type == SV_PATH_FILE && meta->source_template[ 0 ] )
        {
            char parent[ SV_MAX_PATH ], local_parent[ SV_MAX_PATH ];
            sv_path_dirname ( parent, sizeof ( parent ), dst );
            sv_path_dirname ( local_parent, sizeof ( local_parent ), path->resolved );
            if ( sv_strcasecmp ( parent, local_parent ) == 0
                 && sv_glob_match_ci ( sv_path_basename ( path->template_str ), sv_path_basename ( dst ) ) )
                return true;
        }
    }
    return false;
}

static SvStatus restore_game_internal (
    const SvDetectedGame*  sync_game,
    const SvConfig*        cfg,
    const SvLauncherInfo*  launcher,
    const SvBackupVersion* ver,
    bool                   force_overwrite,
    bool*                  out_local_newer_conflict,
    char*                  err_buf,
    size_t                 err_cap
)
{
    if ( out_local_newer_conflict )
        *out_local_newer_conflict = false;
    if ( !ver || ver->path_count == 0 )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Backup contains no restorable paths.", err_cap );
        return SV_ERR_INVALID;
    }
    if ( ver->path_count > 64 )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Too many paths in backup.", err_cap );
        return SV_ERR_INVALID;
    }

    if ( sync_game && !same_game_id_normalized ( sync_game->entry.id, ver->game_id ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "备份与当前游戏不匹配，已取消自动还原。", err_cap );
        return SV_ERR_INVALID;
    }

    const bool scoped = sv_progress_scoped ( ver->game_id );
    const bool mixed  = ver->mixed_progress || sv_progress_mixed ( ver->game_id );
    if ( sync_game && ( mixed || sv_game_has_mixed_progress ( sync_game ) || ( scoped && ver->progress_schema != 1 ) ) )
    {
        if ( err_buf )
            sv_strlcpy (
                err_buf,
                mixed ? "混合档只能手动还原，本机进度已保留。" : "旧版备份的进度时间不可靠，请手动还原。",
                err_cap
            );
        return SV_ERR_CONFLICT;
    }

    // 1. Live running-process guard
    char running_exe[ SV_MAX_NAME ] = "";
    if ( ( sync_game && sv_detected_game_running ( sync_game ) )
         || sv_is_game_running ( cfg, launcher, ver->game_id, running_exe, sizeof ( running_exe ) ) )
    {
        if ( err_buf )
        {
            sv_strlcpy ( err_buf, "游戏正在运行，请先关闭游戏再还原存档。", err_cap );
        }
        SV_LOG_WARN ( "还原", "还原阻止 [%s]: 游戏正在运行 (%s)", ver->game_id, running_exe );
        return SV_ERR_BUSY;
    }

    // 2. Legacy pure-config filtering & restorable gameplay count
    bool     is_custom         = is_custom_game_id_ci ( ver->game_id );
    bool     path_active[ 64 ] = { 0 };
    bool     has_primary[ 64 ] = { 0 };
    char     src_files[ 64 ][ SV_MAX_PATH ];
    uint64_t restorable_gameplay_items = 0;

    memset ( src_files, 0, sizeof ( src_files ) );
    for ( size_t i = 0; i < ver->path_count; ++i )
    {
        const SvBackupPathMeta* m = &ver->paths[ i ];
        if ( !valid_cloud_component ( m->folder_name, strlen ( m->folder_name ) ) || !m->template_str[ 0 ] )
        {
            if ( err_buf )
                sv_strlcpy ( err_buf, "存档路径信息无效，已取消还原。", err_cap );
            return SV_ERR_INVALID;
        }
        if ( sv_is_pure_config_template ( m->template_str ) )
            continue;

        const char* id = sv_progress_scope ( ver->game_id, m->template_str );
        char        src[ SV_MAX_PATH ];
        sv_path_join ( src, sizeof ( src ), ver->full_path, m->folder_name );
        if ( m->type == SV_PATH_REG )
        {
            if ( scoped )
                continue;
            sv_path_join ( src_files[ i ], sizeof ( src_files[ i ] ), src, "registry_backup.reg" );
            has_primary[ i ] = path_active[ i ] = sv_file_exists ( src_files[ i ] );
        }
        else if ( m->type == SV_PATH_DIR )
        {
            if ( !sv_dir_exists ( src ) )
                continue;
            SvGameplayStats stats = sv_gameplay_stats ( id, src );
            path_active[ i ]      = stats.files > 0;
            has_primary[ i ]      = stats.main_files > 0;
        }
        else
        {
            const char* pref_bn = sv_path_basename ( m->template_str );
            if ( !find_backed_up_single_file ( src, pref_bn, src_files[ i ], sizeof ( src_files[ i ] ) ) )
                continue;
            SvGameplayStats stats = sv_gameplay_stats ( id, src_files[ i ] );
            path_active[ i ]      = stats.files > 0;
            has_primary[ i ]      = stats.main_files > 0;
        }
        if ( has_primary[ i ] )
            ++restorable_gameplay_items;
    }

    if ( restorable_gameplay_items == 0 )
    {
        if ( err_buf )
        {
            sv_strlcpy ( err_buf, "该历史备份仅包含游戏设置文件，无游玩进度数据，已阻止覆盖当前存档", err_cap );
        }
        SV_LOG_WARN ( "还原", "已拒绝纯设置备份还原 [%s] 版本=%s", ver->game_id, ver->version_id );
        return SV_ERR_NOT_FOUND;
    }

    if ( !version_payload_matches ( ver ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "主档或配套文件校验失败，未改动本机存档。", err_cap );
        return SV_ERR_IO;
    }

    // 3. Smart target path resolution + timestamp conflict check
    char                resolved_dsts[ 64 ][ SV_MAX_PATH ];
    WildcardCleanupRule wc_rules[ 64 ];
    size_t              wc_cnt     = 0;
    uint64_t            max_src_mt = 0, max_dst_mt = 0;
    memset ( resolved_dsts, 0, sizeof ( resolved_dsts ) );

    for ( size_t i = 0; i < ver->path_count; ++i )
    {
        if ( !path_active[ i ] )
            continue;
        const SvBackupPathMeta* m = &ver->paths[ i ];
        if ( !resolve_restore_target (
                 cfg,
                 launcher,
                 ver,
                 m,
                 resolved_dsts[ i ],
                 sizeof ( resolved_dsts[ i ] ),
                 err_buf,
                 err_cap
             ) )
        {
            return SV_ERR_NOT_FOUND;
        }
        if ( m->type == SV_PATH_FILE )
        {
            const char* dst_bn = sv_path_basename ( resolved_dsts[ i ] );
            if ( strchr ( dst_bn, '*' ) || strchr ( dst_bn, '?' ) )
            {
                char pdir[ SV_MAX_PATH ], pattern[ SV_MAX_NAME ];
                sv_strlcpy ( pattern, dst_bn, sizeof ( pattern ) );
                sv_path_dirname ( pdir, sizeof ( pdir ), resolved_dsts[ i ] );
                if ( has_primary[ i ] && !mixed )
                    add_wildcard_rule ( wc_rules, &wc_cnt, 64, pdir, pattern );
                sv_path_join (
                    resolved_dsts[ i ],
                    sizeof ( resolved_dsts[ i ] ),
                    pdir,
                    sv_path_basename ( src_files[ i ] )
                );
            }
            else if ( has_primary[ i ] && !mixed && m->source_template[ 0 ] )
            {
                const char* pat_bn = sv_path_basename ( m->source_template );
                if ( strchr ( pat_bn, '*' ) || strchr ( pat_bn, '?' ) )
                {
                    char pdir[ SV_MAX_PATH ];
                    sv_path_dirname ( pdir, sizeof ( pdir ), resolved_dsts[ i ] );
                    add_wildcard_rule ( wc_rules, &wc_cnt, 64, pdir, pat_bn );
                }
            }
        }
        if ( m->type == SV_PATH_FILE && sv_is_non_save_filename ( sv_path_basename ( resolved_dsts[ i ] ) ) )
            return SV_ERR_INVALID;
        if ( scoped && m->type == SV_PATH_FILE )
        {
            const char* id   = sv_progress_scope ( ver->game_id, m->template_str );
            const char* dest = sv_path_basename ( resolved_dsts[ i ] );
            if ( sv_strcasecmp ( dest, sv_path_basename ( src_files[ i ] ) ) != 0 || sv_is_non_save_filename ( dest )
                 || sv_progress_role ( id, dest ) == SV_PROGRESS_IGNORE )
            {
                if ( err_buf )
                    sv_strlcpy ( err_buf, "备份文件名与目标不一致，未改动本机存档。", err_cap );
                return SV_ERR_INVALID;
            }
            if ( sv_progress_keep_local ( id, dest ) && sv_file_exists ( resolved_dsts[ i ] ) )
            {
                path_active[ i ] = false;
                continue;
            }
        }
        if ( sync_game && !is_local_sync_target ( sync_game, m, resolved_dsts[ i ] ) )
        {
            if ( err_buf )
                sv_strlcpy (
                    err_buf,
                    "已下载备份，但目标与本机存档路径不符或需导入注册表，请手动检查后还原。",
                    err_cap
                );
            return SV_ERR_CONFLICT;
        }
        if ( m->type != SV_PATH_REG )
        {
            char src[ SV_MAX_PATH ];
            sv_path_join ( src, sizeof ( src ), ver->full_path, m->folder_name );
            uint64_t    smt = 0, dmt = 0;
            const char* id = sv_progress_scope ( ver->game_id, m->template_str );
            smt            = sv_gameplay_stats ( id, src ).mtime_ms;
            dmt            = sv_gameplay_stats ( id, resolved_dsts[ i ] ).mtime_ms;
            if ( smt > max_src_mt )
                max_src_mt = smt;
            if ( dmt > max_dst_mt )
                max_dst_mt = dmt;
        }
    }

    // A game or another process may have written a newer save during the download.
    if ( sync_game && max_dst_mt > sync_game->latest_mtime_ms )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "同步过程中本机存档已更新，已取消自动还原。", err_cap );
        return SV_ERR_CONFLICT;
    }
    // Round down to minute comparison like GSM to avoid jitter
    if ( !force_overwrite && ( max_dst_mt / 60000ULL ) > ( max_src_mt / 60000ULL ) )
    {
        if ( out_local_newer_conflict )
            *out_local_newer_conflict = true;
        if ( err_buf )
            sv_strlcpy ( err_buf, "Local save files are newer than this backup.", err_cap );
        SV_LOG_WARN (
            "还原",
            "还原阻塞 [%s] 版本=%s: 本地存档较新",
            ver->game_title[ 0 ] ? ver->game_title : ver->game_id,
            ver->version_id
        );
        return SV_ERR_CONFLICT;
    }

    // Also recover wildcard SV_PATH_FILE patterns from SvGameDb for legacy backups without source_template
    if ( !is_custom && !sync_game && !mixed )
    {
        bool any_file_without_wc = false;
        for ( size_t i = 0; i < ver->path_count; ++i )
        {
            if ( path_active[ i ] && ver->paths[ i ].type == SV_PATH_FILE && !ver->paths[ i ].source_template[ 0 ] )
            {
                any_file_without_wc = true;
                break;
            }
        }
        if ( any_file_without_wc )
        {
            SvGameDb db;
            sv_gamedb_init ( &db );
            if ( sv_gamedb_load ( &db, cfg ? cfg->db_path : nullptr ) )
            {
                char steam_id[ 32 ] = "";
                parse_steam_digits_from_id ( ver->game_id, steam_id, sizeof ( steam_id ) );
                for ( size_t k = 0; k < db.count; ++k )
                {
                    const SvGameEntry* e = &db.entries[ k ];
                    if ( !same_game_id_normalized ( e->id, ver->game_id )
                         && !( steam_id[ 0 ] && strcmp ( e->steam_id, steam_id ) == 0 ) )
                    {
                        continue;
                    }
                    for ( size_t t = 0; t < e->win_templates.count; ++t )
                    {
                        const char* db_tpl = e->win_templates.items[ t ];
                        const char* pat_bn = sv_path_basename ( db_tpl );
                        if ( !strchr ( pat_bn, '*' ) && !strchr ( pat_bn, '?' ) )
                            continue;
                        for ( size_t i = 0; i < ver->path_count; ++i )
                        {
                            if ( !path_active[ i ] || !has_primary[ i ] || ver->paths[ i ].type != SV_PATH_FILE )
                                continue;
                            const char* fbn = sv_path_basename ( resolved_dsts[ i ] );
                            if ( sv_glob_match_ci ( pat_bn, fbn ) )
                            {
                                char pdir[ SV_MAX_PATH ];
                                sv_path_dirname ( pdir, sizeof ( pdir ), resolved_dsts[ i ] );
                                add_wildcard_rule ( wc_rules, &wc_cnt, 64, pdir, pat_bn );
                            }
                        }
                    }
                    break;
                }
            }
            sv_gamedb_free ( &db );
        }
    }

    // 4. Pre-restore safety snapshot (%APPDATA%\GameSaver\PreRestore\<safe_game_id>\<ts>\path<i>, max 3)
    if ( !create_prerestore_safety_snapshot ( ver, path_active, resolved_dsts, wc_rules, wc_cnt ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "无法完整备份当前进度，已取消还原。请检查可用空间和文件占用。", err_cap );
        SV_LOG_ERR ( "还原", "创建还原前快照失败 [%s]", ver->game_id );
        return SV_ERR_IO;
    }

    // 5. Transactional full-replacement restore
    SvStrList restored_files;
    sv_strlist_init ( &restored_files );

    for ( size_t i = 0; i < ver->path_count; ++i )
    {
        if ( !path_active[ i ] )
            continue;
        const SvBackupPathMeta* m = &ver->paths[ i ];
        char                    src[ SV_MAX_PATH ];
        sv_path_join ( src, sizeof ( src ), ver->full_path, m->folder_name );
        if ( m->type == SV_PATH_REG )
        {
            if ( !sv_reg_import_file ( src_files[ i ] ) )
            {
                if ( err_buf )
                    sv_strlcpy ( err_buf, "Failed to import registry backup.", err_cap );
                SV_LOG_ERR ( "还原", "注册表恢复失败 [%s]: %s", ver->game_id, src_files[ i ] );
                sv_strlist_free ( &restored_files );
                return SV_ERR_IO;
            }
        }
        else if ( m->type == SV_PATH_DIR )
        {
            if ( !restore_dir_full_replacement (
                     sv_progress_scope ( ver->game_id, m->template_str ),
                     mixed || !has_primary[ i ],
                     src,
                     resolved_dsts[ i ]
                 ) )
            {
                if ( err_buf )
                    snprintf ( err_buf, err_cap, "Failed to restore folder: %s", resolved_dsts[ i ] );
                SV_LOG_ERR ( "还原", "目录恢复失败 [%s]: %s", ver->game_id, resolved_dsts[ i ] );
                sv_strlist_free ( &restored_files );
                return SV_ERR_IO;
            }
        }
        else
        {
            if ( !restore_file_atomic ( src_files[ i ], resolved_dsts[ i ] ) )
            {
                if ( err_buf )
                    snprintf ( err_buf, err_cap, "Failed to restore file: %s", resolved_dsts[ i ] );
                SV_LOG_ERR ( "还原", "文件恢复失败 [%s]: %s", ver->game_id, resolved_dsts[ i ] );
                sv_strlist_free ( &restored_files );
                return SV_ERR_IO;
            }
            sv_strlist_push_unique_ci ( &restored_files, resolved_dsts[ i ] );
        }
    }

    // 6. Wildcard SV_PATH_FILE extra gameplay file cleanup
    if ( !is_custom && wc_cnt > 0 )
    {
        for ( size_t r = 0; r < wc_cnt; ++r )
        {
            char pat[ SV_MAX_PATH ];
            sv_path_join ( pat, sizeof ( pat ), wc_rules[ r ].parent_dir, "*" );
            wchar_t* wp = sv_utf8_to_wide ( pat );
            if ( !wp )
                continue;
            WIN32_FIND_DATAW fd;
            HANDLE           h = FindFirstFileW ( wp, &fd );
            free ( wp );
            if ( h == INVALID_HANDLE_VALUE )
                continue;
            do
            {
                if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
                    continue;
                char fname[ SV_MAX_NAME ], full[ SV_MAX_PATH ];
                sv_wide_to_utf8_buf ( fd.cFileName, fname, sizeof ( fname ) );
                if ( ( fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT ) || sv_is_non_save_filename ( fname )
                     || sv_progress_role ( ver->game_id, fname ) != SV_PROGRESS_MAIN )
                    continue;
                if ( !sv_glob_match_ci ( wc_rules[ r ].pattern, fname ) )
                    continue;
                sv_path_join ( full, sizeof ( full ), wc_rules[ r ].parent_dir, fname );
                if ( sv_strlist_contains_ci ( &restored_files, full ) )
                    continue;
                wchar_t* wf = sv_utf8_to_wide ( full );
                if ( wf )
                {
                    SetFileAttributesW ( wf, FILE_ATTRIBUTE_NORMAL );
                    DeleteFileW ( wf );
                    free ( wf );
                }
            }
            while ( FindNextFileW ( h, &fd ) );
            FindClose ( h );
        }
    }

    sv_strlist_free ( &restored_files );
    SV_LOG_INFO (
        "还原",
        "还原成功 [%s] 版本=%s",
        ver->game_title[ 0 ] ? ver->game_title : ver->game_id,
        ver->version_id
    );
    return SV_OK;
}

SvStatus sv_restore_game (
    const SvConfig*        cfg,
    const SvLauncherInfo*  launcher,
    const SvBackupVersion* ver,
    bool                   force_overwrite,
    bool*                  out_local_newer_conflict,
    char*                  err_buf,
    size_t                 err_cap
)
{
    return restore_game_internal (
        nullptr,
        cfg,
        launcher,
        ver,
        force_overwrite,
        out_local_newer_conflict,
        err_buf,
        err_cap
    );
}

SvStatus sv_restore_synced_game (
    const SvConfig*        cfg,
    const SvLauncherInfo*  launcher,
    const SvBackupVersion* ver,
    const SvDetectedGame*  game,
    char*                  err_buf,
    size_t                 err_cap
)
{
    if ( !game )
        return SV_ERR_INVALID;
    return restore_game_internal ( game, cfg, launcher, ver, true, nullptr, err_buf, err_cap );
}

// Re-evaluate the members of older versions without rewriting the on-disk history.
// The same projection is used for the export dialog, individual ZIPs and cloud uploads.
typedef struct
{
    const char*     scope;
    size_t          root_len;
    bool            registry;
    bool            filtered;
    SvGameplayStats stats;
} ZipSelection;

static bool zip_add_dir_recursive (
    mz_zip_archive* zip,
    const char*     disk_dir,
    const char*     zip_prefix,
    ZipSelection*   selection
)
{
    char pat[ SV_MAX_PATH ];
    sv_path_join ( pat, sizeof ( pat ), disk_dir, "*" );
    wchar_t* wp = sv_utf8_to_wide ( pat );
    if ( !wp )
        return false;
    WIN32_FIND_DATAW fd;
    HANDLE           h = FindFirstFileW ( wp, &fd );
    free ( wp );
    if ( h == INVALID_HANDLE_VALUE )
        return false;
    bool ok = true;
    do
    {
        if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
            continue;

        char* name = sv_wide_to_utf8 ( fd.cFileName );
        if ( !name )
        {
            ok = false;
            break;
        }
        char disk_child[ SV_MAX_PATH ], zip_child[ SV_MAX_PATH ];
        int  n = snprintf ( zip_child, sizeof ( zip_child ), "%s/%s", zip_prefix, name );
        if ( n < 0 || (size_t) n >= sizeof ( zip_child )
             || strlen ( disk_dir ) + strlen ( name ) + 2 > sizeof ( disk_child ) )
        {
            free ( name );
            ok = false;
            break;
        }
        sv_path_join ( disk_child, sizeof ( disk_child ), disk_dir, name );
        free ( name );
        const char* rel = disk_child + selection->root_len;
        while ( *rel == '/' || *rel == '\\' )
            ++rel;
        if ( ( fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT ) || sv_is_non_save_child ( rel )
             || !sv_strcasecmp ( rel, "backup_info.json" )
             || ( selection->registry && sv_strcasecmp ( rel, "registry_backup.reg" ) ) )
        {
            selection->filtered = true;
            continue;
        }
        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
        {
            ok = zip_add_dir_recursive ( zip, disk_child, zip_child, selection );
        }
        else
        {
            SvProgressRole role = sv_progress_role ( selection->scope, rel );
            if ( role == SV_PROGRESS_IGNORE
                 || ( selection->scope && role == SV_PROGRESS_MAIN && !fd.nFileSizeHigh && !fd.nFileSizeLow ) )
            {
                selection->filtered = true;
                continue;
            }
            wchar_t* wc  = sv_utf8_to_wide ( disk_child );
            FILE*    sfp = wc ? _wfopen ( wc, L"rb" ) : nullptr;
            free ( wc );
            if ( !sfp )
            {
                ok = false;
            }
            else
            {
                uint64_t  fsz   = ( (uint64_t) fd.nFileSizeHigh << 32 ) | fd.nFileSizeLow;
                uint64_t  mt_ms = backup_filetime_to_unix_ms ( fd.ftLastWriteTime );
                MZ_TIME_T mzt   = (MZ_TIME_T) ( mt_ms / 1000ULL );
                ok              = mz_zip_writer_add_cfile (
                    zip,
                    zip_child,
                    sfp,
                    fsz,
                    mt_ms > 0 ? &mzt : nullptr,
                    nullptr,
                    0,
                    MZ_DEFAULT_COMPRESSION,
                    nullptr,
                    0,
                    nullptr,
                    0
                );
                fclose ( sfp );
                if ( ok )
                {
                    ++selection->stats.files;
                    selection->stats.size_bytes += fsz;
                    if ( role == SV_PROGRESS_MAIN )
                    {
                        ++selection->stats.main_files;
                        if ( mt_ms > selection->stats.mtime_ms )
                            selection->stats.mtime_ms = mt_ms;
                    }
                }
            }
        }
    }
    while ( ok && FindNextFileW ( h, &fd ) );
    if ( ok && GetLastError () != ERROR_NO_MORE_FILES )
        ok = false;
    FindClose ( h );
    return ok;
}

static bool zip_add_version ( mz_zip_archive* zip, const SvBackupVersion* ver, const char* prefix )
{
    cJSON*      root  = read_version_metadata ( ver->full_path );
    cJSON*      paths = cJSON_GetObjectItemCaseSensitive ( root, "backup_paths" );
    const char* gid   = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( root, "game_id" ) );
    bool        ok =
        cJSON_IsObject ( root ) && cJSON_IsArray ( paths ) && gid && same_game_id_normalized ( gid, ver->game_id );
    ZipSelection selection = { 0 };
    int          count     = cJSON_GetArraySize ( paths );
    // Empty path tables were used by early single-directory snapshots.
    for ( int i = count ? count - 1 : 0; ok && i >= 0; --i )
    {
        const cJSON* item = cJSON_GetArrayItem ( paths, i );
        const char*  folder =
            count ? cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( item, "folder_name" ) ) : "path1";
        const char* tpl  = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( item, "template" ) );
        const char* type = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( item, "type" ) );
        if ( !folder || !valid_cloud_component ( folder, strlen ( folder ) ) || ( count && ( !tpl || !*tpl ) ) )
        {
            ok = false;
            break;
        }
        char disk[ SV_MAX_PATH ], archive[ SV_MAX_PATH ];
        sv_path_join ( disk, sizeof ( disk ), ver->full_path, folder );
        int len = snprintf ( archive, sizeof ( archive ), "%s/%s", prefix, folder );
        if ( len < 0 || (size_t) len >= sizeof ( archive ) )
        {
            ok = false;
            break;
        }
        selection.scope    = sv_progress_scope ( gid, tpl );
        selection.root_len = strlen ( disk );
        selection.registry = type && !strcmp ( type, "reg" );
        uint64_t before    = selection.stats.files;
        if ( !sv_is_pure_config_template ( tpl ) && !( selection.registry && sv_progress_scoped ( gid ) ) )
        {
            wchar_t* path = sv_utf8_to_wide ( disk );
            DWORD    attr = path ? GetFileAttributesW ( path ) : INVALID_FILE_ATTRIBUTES;
            free ( path );
            ok = attr != INVALID_FILE_ATTRIBUTES && ( attr & FILE_ATTRIBUTE_DIRECTORY )
              && !( attr & FILE_ATTRIBUTE_REPARSE_POINT ) && zip_add_dir_recursive ( zip, disk, archive, &selection );
        }
        if ( before == selection.stats.files )
        {
            selection.filtered = true;
            if ( count )
                cJSON_DeleteItemFromArray ( paths, i );
        }
    }
    ok = ok && selection.stats.main_files > 0;
    if ( ok && selection.filtered )
    {
        cJSON_DeleteItemFromObjectCaseSensitive ( root, "backup_size" );
        cJSON_AddNumberToObject ( root, "backup_size", (double) selection.stats.size_bytes );
        if ( json_read_u64_field ( root, "progress_schema" ) )
        {
            // Validate the original separately. Never bless a corrupt backup with a new checksum.
            char hash[ 65 ] = { 0 };
            ok              = ver->progress_schema == 1 && version_payload_matches ( ver )
                           && hash_backup_paths ( ver->full_path, root, HASH_TRANSFER, hash, sizeof ( hash ) );
            if ( ok )
            {
                cJSON_DeleteItemFromObjectCaseSensitive ( root, "content_sha256" );
                ok = cJSON_AddStringToObject ( root, "content_sha256", hash ) != nullptr;
            }
        }
        else
        {
            // An old fingerprint or wall clock may describe settings. Keep the legacy
            // restore policy and let readers derive equality from the selected payload.
            cJSON_DeleteItemFromObjectCaseSensitive ( root, "source_fingerprint" );
            cJSON_DeleteItemFromObjectCaseSensitive ( root, "fingerprint" );
            cJSON_DeleteItemFromObjectCaseSensitive ( root, "content_sha256" );
            cJSON_DeleteItemFromObjectCaseSensitive ( root, "latest_save_mtime_ms" );
        }
    }
    char* meta = ok ? cJSON_Print ( root ) : nullptr;
    cJSON_Delete ( root );
    if ( !meta )
        return false;
    const char* names[] = { "backup_info.json", "savevault_meta.json" };
    for ( size_t j = 0; ok && j < 2; ++j )
    {
        char entry[ SV_MAX_PATH ];
        int  n = snprintf ( entry, sizeof ( entry ), "%s/%s", prefix, names[ j ] );
        ok     = n > 0 && (size_t) n < sizeof ( entry )
              && mz_zip_writer_add_mem ( zip, entry, meta, strlen ( meta ), MZ_DEFAULT_COMPRESSION );
    }
    free ( meta );
    return ok;
}

static bool id_in_selection ( const char* id, const char** game_ids, size_t count )
{
    if ( !game_ids || count == 0 )
        return true;
    for ( size_t i = 0; i < count; ++i )
    {
        if ( game_ids[ i ] && sv_strcasecmp ( id, game_ids[ i ] ) == 0 )
            return true;
    }
    return false;
}

SvStatus sv_export_archive (
    const SvConfig* cfg,
    const char**    game_ids,
    size_t          game_id_count,
    int             max_per_game,
    bool            include_config,
    bool            include_secrets,
    const char*     out_zip_path,
    char*           err_buf,
    size_t          err_cap
)
{
    if ( !cfg || !out_zip_path || !out_zip_path[ 0 ] )
        return SV_ERR_INVALID;

    char parent[ SV_MAX_PATH ];
    sv_path_dirname ( parent, sizeof ( parent ), out_zip_path );
    if ( parent[ 0 ] )
        sv_ensure_dir ( parent );

    ZipOutput out;
    if ( !open_zip_output ( &out, out_zip_path ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "无法创建导出压缩包文件", err_cap );
        SV_LOG_ERR ( "导出", "创建压缩包失败: %s", out_zip_path );
        return SV_ERR_IO;
    }

    SvBackupGameGroup* groups       = nullptr;
    size_t             gcount       = 0;
    bool               ok           = sv_list_backups ( cfg, &groups, &gcount );
    bool               has_versions = false;

    for ( size_t i = 0; ok && i < gcount; ++i )
    {
        const SvBackupGameGroup* g = &groups[ i ];
        if ( !id_in_selection ( g->game_id, game_ids, game_id_count ) )
            continue;
        int non_perm_added = 0;
        for ( size_t j = 0; ok && j < g->version_count; ++j )
        {
            const SvBackupVersion* v = &g->versions[ j ];
            if ( !sv_backup_has_progress ( v ) )
                continue;
            if ( !v->is_permanent )
            {
                if ( max_per_game > 0 && non_perm_added >= max_per_game )
                    continue;
                ++non_perm_added;
            }
            char zprefix[ SV_MAX_PATH ];
            snprintf ( zprefix, sizeof ( zprefix ), "backups/%s/%s", g->game_id, v->version_id );
            ok = zip_add_version ( &out.zip, v, zprefix );
            has_versions |= ok;
        }
    }
    sv_backup_groups_free ( groups, gcount );

    char appdata[ SV_MAX_PATH ], custom_path[ SV_MAX_PATH ];
    sv_get_appdata_dir ( appdata, sizeof ( appdata ) );
    sv_path_join ( custom_path, sizeof ( custom_path ), appdata, "custom_games.json" );
    if ( ok && !has_versions && !include_config )
    {
        finish_zip_output ( &out, false, out_zip_path );
        if ( err_buf )
            sv_strlcpy ( err_buf, "没有可导出的游戏进度，已排除仅含设置的备份。", err_cap );
        return SV_ERR_NOT_FOUND;
    }
    if ( ok && include_config && sv_file_exists ( custom_path ) )
    {
        char*  buf = nullptr;
        size_t len = 0;
        ok         = sv_read_entire_file ( custom_path, &buf, &len )
                  && mz_zip_writer_add_mem ( &out.zip, "custom_games.json", buf, len, MZ_DEFAULT_COMPRESSION );
        free ( buf );
    }
    if ( ok && include_config )
    {
        char   path[ SV_MAX_PATH ], *buf = nullptr;
        size_t len = 0;
        sv_path_join ( path, sizeof ( path ), out.stage, "config.json" );
        ok = sv_config_export ( cfg, path, include_secrets ) && sv_read_entire_file ( path, &buf, &len )
          && mz_zip_writer_add_mem ( &out.zip, "config.json", buf, len, MZ_DEFAULT_COMPRESSION );
        free ( buf );
    }
    ok = finish_zip_output ( &out, ok, out_zip_path );
    if ( !ok )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "写入导出压缩包失败", err_cap );
        SV_LOG_ERR ( "导出", "写入导出压缩包失败: %s", out_zip_path );
        return SV_ERR_IO;
    }
    SV_LOG_INFO ( "导出", "导出压缩包完成: %s", out_zip_path );
    return SV_OK;
}

SvStatus sv_export_version_zip ( const SvBackupVersion* ver, const char* out_zip_path, char* err_buf, size_t err_cap )
{
    if ( !ver || !ver->full_path[ 0 ] || !out_zip_path || !out_zip_path[ 0 ] )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "无效的备份版本或输出路径", err_cap );
        return SV_ERR_INVALID;
    }
    char parent[ SV_MAX_PATH ];
    sv_path_dirname ( parent, sizeof ( parent ), out_zip_path );
    if ( parent[ 0 ] )
        sv_ensure_dir ( parent );

    ZipOutput out;
    if ( !open_zip_output ( &out, out_zip_path ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "无法创建版本导出压缩包", err_cap );
        SV_LOG_ERR ( "导出", "创建版本 ZIP 失败: %s", out_zip_path );
        return SV_ERR_IO;
    }

    char safe_id[ SV_MAX_ID ];
    sanitize_folder_id ( ver->game_id, safe_id, sizeof ( safe_id ) );
    char zprefix[ SV_MAX_PATH ];
    snprintf ( zprefix, sizeof ( zprefix ), "backups/%s/%s", safe_id, ver->version_id );
    bool added = zip_add_version ( &out.zip, ver, zprefix );
    if ( !finish_zip_output ( &out, added, out_zip_path ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "导出版本压缩包失败", err_cap );
        SV_LOG_ERR ( "导出", "版本 ZIP 写入失败 [%s]: %s", ver->version_id, out_zip_path );
        return SV_ERR_IO;
    }
    SV_LOG_INFO (
        "导出",
        "已导出历史版本 ZIP [%s/%s] -> %s",
        ver->game_title[ 0 ] ? ver->game_title : ver->game_id,
        ver->version_id,
        out_zip_path
    );
    return SV_OK;
}

SvStatus sv_export_live_game_zip (
    const SvConfig*       cfg,
    const SvDetectedGame* game,
    const char*           out_zip_path,
    char*                 err_buf,
    size_t                err_cap
)
{
    (void) cfg;
    if ( !game || !out_zip_path || !out_zip_path[ 0 ] || game->path_count == 0 )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "当前游戏无可导出的存档路径", err_cap );
        return SV_ERR_INVALID;
    }
    char parent[ SV_MAX_PATH ];
    sv_path_dirname ( parent, sizeof ( parent ), out_zip_path );
    if ( parent[ 0 ] )
        sv_ensure_dir ( parent );

    // Use the same staging, filters and metadata for live export as for a
    // normal backup. A private temporary root keeps history and retention intact.
    char appdata[ SV_MAX_PATH ], stage_root[ SV_MAX_PATH ], stage_dir[ SV_MAX_PATH ];
    sv_get_appdata_dir ( appdata, sizeof ( appdata ) );
    sv_path_join ( stage_root, sizeof ( stage_root ), appdata, "ExportTemp" );
    if ( !make_stage ( stage_root, stage_dir, sizeof ( stage_dir ) ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "无法创建临时导出目录", err_cap );
        return SV_ERR_IO;
    }
    SvConfig* scratch = (SvConfig*) calloc ( 1, sizeof ( SvConfig ) );
    if ( !scratch )
    {
        sv_remove_tree ( stage_dir );
        return SV_ERR_IO;
    }
    sv_strlcpy ( scratch->backup_dir, stage_dir, sizeof ( scratch->backup_dir ) );
    scratch->max_backups = 1;
    SvBackupVersion ver  = { 0 };
    SvStatus status = sv_backup_game ( scratch, game, ver.version_id, sizeof ( ver.version_id ), err_buf, err_cap );
    if ( status == SV_OK )
    {
        char game_dir[ SV_MAX_PATH ];
        sanitize_folder_id ( game->entry.id, ver.game_id, sizeof ( ver.game_id ) );
        sv_path_join ( game_dir, sizeof ( game_dir ), stage_dir, ver.game_id );
        sv_path_join ( ver.full_path, sizeof ( ver.full_path ), game_dir, ver.version_id );
        status = sv_export_version_zip ( &ver, out_zip_path, err_buf, err_cap );
    }
    free ( scratch );
    sv_remove_tree ( stage_dir );
    return status;
}

static bool zip_extract_entry_to_path ( mz_zip_archive* zip, mz_uint idx, const char* dst_path )
{
    char parent[ SV_MAX_PATH ];
    sv_path_dirname ( parent, sizeof ( parent ), dst_path );
    if ( parent[ 0 ] )
        sv_ensure_dir ( parent );
    wchar_t* wd  = sv_utf8_to_wide ( dst_path );
    FILE*    dfp = wd ? _wfopen ( wd, L"wb" ) : nullptr;
    free ( wd );
    if ( !dfp )
        return false;
    mz_bool ok = mz_zip_reader_extract_to_cfile ( zip, idx, dfp, 0 );
    fclose ( dfp );
    if ( !ok )
        sv_remove_tree ( dst_path );
    return ok != MZ_FALSE;
}

SvStatus sv_import_archive (
    SvConfig*   cfg,
    const char* zip_path,
    bool        import_config,
    int*        out_imported_versions,
    char*       err_buf,
    size_t      err_cap
)
{
    if ( out_imported_versions )
        *out_imported_versions = 0;
    if ( !cfg || !zip_path || !sv_file_exists ( zip_path ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Archive file not found.", err_cap );
        return SV_ERR_NOT_FOUND;
    }

    mz_zip_archive zip;
    FILE*          zfp = nullptr;
    if ( !zip_reader_open_utf8 ( &zip, zip_path, &zfp ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "压缩包无效或已损坏", err_cap );
        SV_LOG_ERR ( "导入", "读取压缩包失败: %s", zip_path );
        return SV_ERR_PARSE;
    }

    char appdata[ SV_MAX_PATH ];
    sv_get_appdata_dir ( appdata, sizeof ( appdata ) );
    SvStrList imported_ver_dirs;
    sv_strlist_init ( &imported_ver_dirs );
    char single_ver_stage[ SV_MAX_PATH ] = "";
    bool has_single_ver                  = false;

    mz_uint num = mz_zip_reader_get_num_files ( &zip );
    for ( mz_uint i = 0; i < num; ++i )
    {
        mz_zip_archive_file_stat st;
        if ( !mz_zip_reader_file_stat ( &zip, i, &st ) )
            continue;
        if ( st.m_is_directory )
            continue;
        if ( strstr ( st.m_filename, ".." ) != nullptr )
            continue; // Path traversal guard

        if ( strcmp ( st.m_filename, "custom_games.json" ) == 0 )
        {
            size_t uncomp_sz = 0;
            void*  data      = mz_zip_reader_extract_to_heap ( &zip, i, &uncomp_sz, 0 );
            if ( !data )
                continue;
            // Merge custom games without overwriting existing IDs
            char tmp_custom[ SV_MAX_PATH ];
            sv_path_join ( tmp_custom, sizeof ( tmp_custom ), appdata, "import_custom_tmp.json" );
            sv_write_entire_file ( tmp_custom, data, uncomp_sz );
            mz_free ( data );

            SvGameEntry *imp = nullptr, *cur = nullptr;
            size_t       imp_cnt = 0, cur_cnt = 0;
            sv_custom_games_load ( tmp_custom, &imp, &imp_cnt );
            sv_custom_games_load ( nullptr, &cur, &cur_cnt );
            sv_remove_tree ( tmp_custom );

            if ( imp_cnt > 0 )
            {
                SvGameEntry* merged = (SvGameEntry*) calloc ( cur_cnt + imp_cnt, sizeof ( SvGameEntry ) );
                size_t       mcnt   = 0;
                if ( merged )
                {
                    for ( size_t c = 0; c < cur_cnt; ++c )
                        merged[ mcnt++ ] = cur[ c ];
                    for ( size_t k = 0; k < imp_cnt; ++k )
                    {
                        bool exists = false;
                        for ( size_t c = 0; c < cur_cnt; ++c )
                        {
                            if ( strcmp ( cur[ c ].id, imp[ k ].id ) == 0 )
                            {
                                exists = true;
                                break;
                            }
                        }
                        if ( !exists )
                            merged[ mcnt++ ] = imp[ k ];
                        else
                            sv_game_entry_free ( &imp[ k ] );
                    }
                    sv_custom_games_save ( nullptr, merged, mcnt );
                    for ( size_t c = 0; c < mcnt; ++c )
                        sv_game_entry_free ( &merged[ c ] );
                    free ( merged );
                }
                free ( cur );
                free ( imp );
            }
            else
            {
                sv_game_entries_free ( cur, cur_cnt );
                sv_game_entries_free ( imp, imp_cnt );
            }
        }
        else if ( strcmp ( st.m_filename, "config.json" ) == 0 && import_config )
        {
            size_t uncomp_sz = 0;
            void*  data      = mz_zip_reader_extract_to_heap ( &zip, i, &uncomp_sz, 0 );
            if ( !data )
                continue;
            char tmp_cfg[ SV_MAX_PATH ];
            sv_path_join ( tmp_cfg, sizeof ( tmp_cfg ), appdata, "import_cfg_tmp.json" );
            sv_write_entire_file ( tmp_cfg, data, uncomp_sz );
            mz_free ( data );
            char keep_backup_dir[ SV_MAX_PATH ];
            sv_strlcpy ( keep_backup_dir, cfg->backup_dir, sizeof ( keep_backup_dir ) );
            sv_config_import ( cfg, tmp_cfg );
            if ( !sv_dir_exists ( cfg->backup_dir ) )
                sv_strlcpy ( cfg->backup_dir, keep_backup_dir, sizeof ( cfg->backup_dir ) );
            sv_config_save ( cfg, nullptr );
            sv_remove_tree ( tmp_cfg );
        }
        else if ( strncmp ( st.m_filename, "backups/", 8 ) == 0 )
        {
            const char* rel = st.m_filename + 8;
            char        dst[ SV_MAX_PATH ];
            sv_path_join ( dst, sizeof ( dst ), cfg->backup_dir, rel );
            if ( !sv_file_exists ( dst ) && zip_extract_entry_to_path ( &zip, i, dst ) )
            {
                // Track unique game/version folders
                const char* s1 = strchr ( rel, '/' );
                const char* s2 = s1 ? strchr ( s1 + 1, '/' ) : nullptr;
                if ( s2 )
                {
                    char   vkey[ 128 ];
                    size_t klen = (size_t) ( s2 - rel );
                    if ( klen < sizeof ( vkey ) )
                    {
                        memcpy ( vkey, rel, klen );
                        vkey[ klen ] = '\0';
                        sv_strlist_push_unique_ci ( &imported_ver_dirs, vkey );
                    }
                }
            }
        }
        else if ( strncmp ( st.m_filename, "version/", 8 ) == 0 )
        {
            const char* rel = st.m_filename + 8;
            if ( !single_ver_stage[ 0 ] )
            {
                sv_path_join ( single_ver_stage, sizeof ( single_ver_stage ), appdata, "ImportVerTemp" );
                sv_remove_tree ( single_ver_stage );
                sv_ensure_dir ( single_ver_stage );
            }
            char dst[ SV_MAX_PATH ];
            sv_path_join ( dst, sizeof ( dst ), single_ver_stage, rel );
            if ( zip_extract_entry_to_path ( &zip, i, dst ) )
                has_single_ver = true;
        }
    }

    mz_zip_reader_end ( &zip );
    if ( zfp )
        fclose ( zfp );

    if ( has_single_ver && single_ver_stage[ 0 ] )
    {
        char info_p[ SV_MAX_PATH ], gid[ SV_MAX_ID ] = "", vid[ 48 ] = "";
        sv_path_join ( info_p, sizeof ( info_p ), single_ver_stage, "backup_info.json" );
        char*  ibuf = nullptr;
        size_t ilen = 0;
        if ( sv_read_entire_file ( info_p, &ibuf, &ilen ) )
        {
            cJSON* j = cJSON_Parse ( ibuf );
            if ( j )
            {
                const cJSON* jg = cJSON_GetObjectItemCaseSensitive ( j, "game_id" );
                const cJSON* jc = cJSON_GetObjectItemCaseSensitive ( j, "created_ms" );
                if ( cJSON_IsString ( jg ) && jg->valuestring )
                    sanitize_folder_id ( jg->valuestring, gid, sizeof ( gid ) );
                if ( cJSON_IsNumber ( jc ) && jc->valuedouble > 0 )
                    sv_format_timestamp_id ( (int64_t) jc->valuedouble, vid, sizeof ( vid ) );
                cJSON_Delete ( j );
            }
            free ( ibuf );
        }
        if ( gid[ 0 ] )
        {
            if ( !vid[ 0 ] )
                sv_format_timestamp_id ( sv_now_unix_ms (), vid, sizeof ( vid ) );
            char gdir[ SV_MAX_PATH ], vdir[ SV_MAX_PATH ];
            sv_path_join ( gdir, sizeof ( gdir ), cfg->backup_dir, gid );
            sv_path_join ( vdir, sizeof ( vdir ), gdir, vid );
            if ( !sv_dir_exists ( vdir ) && sv_copy_tree ( single_ver_stage, vdir ) )
            {
                char vkey[ 128 ];
                snprintf ( vkey, sizeof ( vkey ), "%s/%s", gid, vid );
                sv_strlist_push_unique_ci ( &imported_ver_dirs, vkey );
            }
        }
        sv_remove_tree ( single_ver_stage );
    }

    if ( out_imported_versions )
        *out_imported_versions = (int) imported_ver_dirs.count;
    SV_LOG_INFO ( "导入", "导入压缩包完成: %s (新增 %zu 个版本)", zip_path, imported_ver_dirs.count );
    sv_strlist_free ( &imported_ver_dirs );
    return SV_OK;
}

bool sv_pack_version_zip ( const SvBackupVersion* ver, const char* out_zip_path )
{
    if ( !ver || !out_zip_path )
        return false;
    mz_zip_archive zip;
    FILE*          zfp = nullptr;
    if ( !zip_writer_open_utf8 ( &zip, out_zip_path, &zfp ) )
        return false;
    bool    ok  = zip_add_version ( &zip, ver, "version" );
    mz_bool fin = mz_zip_writer_finalize_archive ( &zip );
    mz_zip_writer_end ( &zip );
    if ( zfp )
        fclose ( zfp );
    if ( !ok || !fin )
    {
        wchar_t* path = sv_utf8_to_wide ( out_zip_path );
        if ( path )
        {
            DeleteFileW ( path );
            free ( path );
        }
        return false;
    }
    return true;
}

// ======================================================================
// Re-usable version ZIP cache (cloud sync upload path)
//
// Every sync used to re-compress each version directory from scratch: for a 897 MB
// save that is minutes of CPU and disk on every upload. The cache keeps
// <game>_<version>_<hash>.zip plus a <same>.json sidecar recording the source tree
// stats (byte size / newest mtime / file count) the archive was built from. The
// archive is re-used only while those stats still match, so ANY change inside the
// version directory forces a repack.
// ======================================================================

typedef struct PackCacheMeta
{
    char     game_id[ SV_MAX_ID ];
    char     version_id[ 32 ];
    uint64_t size;
    uint64_t mtime_ms;
    uint64_t files;
    uint64_t zip_bytes;
    char     fingerprint[ 65 ];
} PackCacheMeta;

typedef struct PackCacheEntry
{
    wchar_t  name[ 300 ];
    uint64_t bytes;
    FILETIME ft;
} PackCacheEntry;

static int pack_cache_cmp_age ( const void* a, const void* b )
{
    const PackCacheEntry* x = (const PackCacheEntry*) a;
    const PackCacheEntry* y = (const PackCacheEntry*) b;
    return CompareFileTime ( &x->ft, &y->ft );
}

static uint64_t pack_cache_hash ( const char* s )
{
    uint64_t h = 1469598103934665603ULL; // FNV-1a 64
    for ( const unsigned char* p = (const unsigned char*) ( s ? s : "" ); *p; ++p )
    {
        h ^= (uint64_t) ( *p );
        h *= 1099511628211ULL;
    }
    return h;
}

static void pack_cache_safe_name ( const char* src, char* out, size_t cap )
{
    size_t j = 0;
    if ( !out || cap == 0 )
        return;
    for ( size_t i = 0; src && src[ i ] && j + 1 < cap; ++i )
    {
        unsigned char c = (unsigned char) src[ i ];
        out[ j++ ]      = ( isalnum ( c ) || c == '-' || c == '_' ) ? (char) c : '_';
    }
    out[ j ] = '\0';
}

static void pack_cache_paths (
    const SvBackupVersion* ver,
    const char*            cache_dir,
    char*                  out_zip,
    size_t                 zip_cap,
    char*                  out_meta,
    size_t                 meta_cap
)
{
    char safe_game[ SV_MAX_ID * 2 ], safe_ver[ 64 ];
    pack_cache_safe_name ( ver->game_id, safe_game, sizeof ( safe_game ) );
    pack_cache_safe_name ( ver->version_id[ 0 ] ? ver->version_id : "ver", safe_ver, sizeof ( safe_ver ) );
    // Do not reuse a ZIP packed by the pre-filter whole-directory exporter.
    uint64_t h = pack_cache_hash ( ver->game_id ) ^ pack_cache_hash ( "progress-export-v1" );
    char     leaf[ 256 ];
    snprintf ( leaf, sizeof ( leaf ), "%s_%s_%016llx.zip", safe_game, safe_ver, (unsigned long long) h );
    sv_path_join ( out_zip, zip_cap, cache_dir, leaf );
    snprintf ( leaf, sizeof ( leaf ), "%s_%s_%016llx.json", safe_game, safe_ver, (unsigned long long) h );
    sv_path_join ( out_meta, meta_cap, cache_dir, leaf );
}

static uint64_t pack_cache_meta_num ( const cJSON* root, const char* key )
{
    const cJSON* v = cJSON_GetObjectItemCaseSensitive ( root, key );
    if ( cJSON_IsString ( v ) && v->valuestring )
        return strtoull ( v->valuestring, nullptr, 10 );
    if ( cJSON_IsNumber ( v ) )
        return (uint64_t) v->valuedouble;
    return 0;
}

static bool pack_cache_read_meta ( const char* path, PackCacheMeta* out )
{
    char*  buf = nullptr;
    size_t len = 0;
    if ( !path || !sv_read_entire_file ( path, &buf, &len ) || !buf )
        return false;
    cJSON* root = cJSON_Parse ( buf );
    free ( buf );
    if ( !root )
        return false;
    memset ( out, 0, sizeof ( *out ) );
    const cJSON* g  = cJSON_GetObjectItemCaseSensitive ( root, "game_id" );
    const cJSON* v  = cJSON_GetObjectItemCaseSensitive ( root, "version_id" );
    bool         ok = cJSON_IsString ( g ) && cJSON_IsString ( v );
    if ( ok )
    {
        sv_strlcpy ( out->game_id, g->valuestring, sizeof ( out->game_id ) );
        sv_strlcpy ( out->version_id, v->valuestring, sizeof ( out->version_id ) );
        out->size       = pack_cache_meta_num ( root, "size" );
        out->mtime_ms   = pack_cache_meta_num ( root, "mtime_ms" );
        out->files      = pack_cache_meta_num ( root, "files" );
        out->zip_bytes  = pack_cache_meta_num ( root, "zip_bytes" );
        const cJSON* fp = cJSON_GetObjectItemCaseSensitive ( root, "fingerprint" );
        if ( cJSON_IsString ( fp ) && fp->valuestring )
            sv_strlcpy ( out->fingerprint, fp->valuestring, sizeof ( out->fingerprint ) );
    }
    cJSON_Delete ( root );
    return ok;
}

static bool pack_cache_write_meta ( const char* path, const PackCacheMeta* meta )
{
    cJSON* root = cJSON_CreateObject ();
    if ( !root )
        return false;
    char num[ 32 ];
    cJSON_AddStringToObject ( root, "game_id", meta->game_id );
    cJSON_AddStringToObject ( root, "version_id", meta->version_id );
    snprintf ( num, sizeof ( num ), "%llu", (unsigned long long) meta->size );
    cJSON_AddStringToObject ( root, "size", num );
    snprintf ( num, sizeof ( num ), "%llu", (unsigned long long) meta->mtime_ms );
    cJSON_AddStringToObject ( root, "mtime_ms", num );
    snprintf ( num, sizeof ( num ), "%llu", (unsigned long long) meta->files );
    cJSON_AddStringToObject ( root, "files", num );
    snprintf ( num, sizeof ( num ), "%llu", (unsigned long long) meta->zip_bytes );
    cJSON_AddStringToObject ( root, "zip_bytes", num );
    if ( meta->fingerprint[ 0 ] )
        cJSON_AddStringToObject ( root, "fingerprint", meta->fingerprint );
    char* js = cJSON_PrintUnformatted ( root );
    cJSON_Delete ( root );
    if ( !js )
        return false;
    bool ok = sv_write_entire_file ( path, js, strlen ( js ) );
    free ( js );
    return ok;
}

// True only when the cached archive exists and was built from the current source tree.
static bool pack_cache_valid (
    const SvBackupVersion* ver,
    const char*            cache_dir,
    char*                  out_zip,
    size_t                 zip_cap,
    uint64_t*              out_bytes
)
{
    char meta_path[ SV_MAX_PATH ];
    pack_cache_paths ( ver, cache_dir, out_zip, zip_cap, meta_path, sizeof ( meta_path ) );
    uint64_t size = 0, mtime = 0, files = 0;
    sv_walk_stats ( ver->full_path, false, &size, &mtime, &files );
    if ( files == 0 )
        return false;
    PackCacheMeta meta;
    if ( !pack_cache_read_meta ( meta_path, &meta ) )
        return false;
    if ( strcmp ( meta.game_id, ver->game_id ) != 0 )
        return false;
    if ( strcmp ( meta.version_id, ver->version_id ) != 0 )
        return false;
    if ( meta.size != size || meta.mtime_ms != mtime || meta.files != files )
        return false;
    if ( ver->source_fingerprint[ 0 ] && meta.fingerprint[ 0 ]
         && strcmp ( ver->source_fingerprint, meta.fingerprint ) != 0 )
        return false;
    uint64_t zsize = 0, zmt = 0, zfiles = 0;
    sv_walk_stats ( out_zip, false, &zsize, &zmt, &zfiles );
    if ( zfiles != 1 || zsize == 0 || zsize != meta.zip_bytes )
        return false;
    if ( out_bytes )
        *out_bytes = zsize;
    return true;
}

uint64_t sv_pack_cache_trim ( const char* cache_dir, uint64_t max_bytes )
{
    if ( !cache_dir || !cache_dir[ 0 ] )
        return 0;
    char pattern[ SV_MAX_PATH ];
    sv_path_join ( pattern, sizeof ( pattern ), cache_dir, "*.zip" );
    wchar_t* wp = sv_utf8_to_wide ( pattern );
    if ( !wp )
        return 0;
    WIN32_FIND_DATAW fd;
    HANDLE           h = FindFirstFileW ( wp, &fd );
    free ( wp );
    if ( h == INVALID_HANDLE_VALUE )
        return 0;

    PackCacheEntry* entries = nullptr;
    size_t          count = 0, cap = 0;
    uint64_t        total = 0;
    do
    {
        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
            continue;
        uint64_t sz = ( (uint64_t) fd.nFileSizeHigh << 32 ) | (uint64_t) fd.nFileSizeLow;
        if ( count == cap )
        {
            size_t          ncap = cap ? cap * 2 : 64;
            PackCacheEntry* nb   = (PackCacheEntry*) realloc ( entries, ncap * sizeof ( PackCacheEntry ) );
            if ( !nb )
                break;
            entries = nb;
            cap     = ncap;
        }
        size_t nl = wcslen ( fd.cFileName );
        if ( nl >= sizeof ( entries[ count ].name ) / sizeof ( wchar_t ) )
            nl = sizeof ( entries[ count ].name ) / sizeof ( wchar_t ) - 1;
        memcpy ( entries[ count ].name, fd.cFileName, nl * sizeof ( wchar_t ) );
        entries[ count ].name[ nl ] = L'\0';
        entries[ count ].bytes      = sz;
        entries[ count ].ft         = fd.ftLastWriteTime;
        total += sz;
        ++count;
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );

    uint64_t removed = 0;
    if ( count > 1 )
    {
        qsort ( entries, count, sizeof ( PackCacheEntry ), pack_cache_cmp_age );
    }
    for ( size_t i = 0; i < count && total > max_bytes; ++i )
    {
        char leaf[ 600 ];
        sv_wide_to_utf8_buf ( entries[ i ].name, leaf, sizeof ( leaf ) );
        char zip_path[ SV_MAX_PATH ];
        sv_path_join ( zip_path, sizeof ( zip_path ), cache_dir, leaf );
        char meta_path[ SV_MAX_PATH + 8 ];
        sv_strlcpy ( meta_path, zip_path, sizeof ( meta_path ) );
        size_t zl = strlen ( meta_path );
        if ( zl > 4 )
            memcpy ( meta_path + zl - 4, ".json", 6 );
        if ( sv_remove_tree ( zip_path ) )
        {
            removed += entries[ i ].bytes;
            total -= entries[ i ].bytes;
        }
        sv_remove_tree ( meta_path );
    }
    free ( entries );
    return removed;
}

bool sv_pack_cache_expected_zip_size ( const SvBackupVersion* ver, const char* cache_dir, uint64_t* out_zip_bytes )
{
    if ( out_zip_bytes )
        *out_zip_bytes = 0;
    if ( !ver || !cache_dir || !cache_dir[ 0 ] )
        return false;
    char     zip_path[ SV_MAX_PATH ];
    uint64_t bytes = 0;
    if ( !pack_cache_valid ( ver, cache_dir, zip_path, sizeof ( zip_path ), &bytes ) )
        return false;
    if ( out_zip_bytes )
        *out_zip_bytes = bytes;
    return true;
}

bool sv_pack_version_zip_cached (
    const SvBackupVersion* ver,
    const char*            cache_dir,
    char*                  out_zip,
    size_t                 out_cap,
    uint64_t*              out_zip_bytes,
    bool*                  out_reused
)
{
    if ( out_reused )
        *out_reused = false;
    if ( out_zip_bytes )
        *out_zip_bytes = 0;
    if ( !ver || !out_zip || out_cap == 0 )
        return false;
    if ( !cache_dir || !cache_dir[ 0 ] )
        return out_zip[ 0 ] != '\0' && sv_pack_version_zip ( ver, out_zip );
    out_zip[ 0 ] = '\0';
    if ( !sv_ensure_dir ( cache_dir ) )
        return false;

    char zip_path[ SV_MAX_PATH ], meta_path[ SV_MAX_PATH ];
    pack_cache_paths ( ver, cache_dir, zip_path, sizeof ( zip_path ), meta_path, sizeof ( meta_path ) );

    // Serialize concurrent packers (cloud_upload_concurrency threads, and a second
    // gs.exe run) so one thread packs while the others wait and then
    // re-use the finished archive.
    char mutex_name[ 128 ];
    snprintf (
        mutex_name,
        sizeof ( mutex_name ),
        "Local\\GameSaver.Pack.%016llx",
        (unsigned long long) pack_cache_hash ( zip_path )
    );
    wchar_t* wm    = sv_utf8_to_wide ( mutex_name );
    HANDLE   mutex = wm ? CreateMutexW ( nullptr, FALSE, wm ) : nullptr;
    free ( wm );
    if ( mutex )
        (void) WaitForSingleObject ( mutex, 600000 );

    bool     ok           = false;
    uint64_t cached_bytes = 0;
    if ( pack_cache_valid ( ver, cache_dir, zip_path, sizeof ( zip_path ), &cached_bytes ) )
    {
        sv_strlcpy ( out_zip, zip_path, out_cap );
        if ( out_zip_bytes )
            *out_zip_bytes = cached_bytes;
        if ( out_reused )
            *out_reused = true;
        ok = true;
    }
    else
    {
        uint64_t pre_size = 0, pre_mtime = 0, pre_files = 0;
        sv_walk_stats ( ver->full_path, false, &pre_size, &pre_mtime, &pre_files );
        char tmp_path[ SV_MAX_PATH + 64 ];
        snprintf (
            tmp_path,
            sizeof ( tmp_path ),
            "%s.tmp_%lu_%lu.zip",
            zip_path,
            (unsigned long) GetCurrentProcessId (),
            (unsigned long) GetCurrentThreadId ()
        );
        if ( sv_pack_version_zip ( ver, tmp_path ) )
        {
            uint64_t post_size = 0, post_mtime = 0, post_files = 0;
            sv_walk_stats ( ver->full_path, false, &post_size, &post_mtime, &post_files );
            bool stable = ( pre_files == post_files && pre_size == post_size && pre_mtime == post_mtime );
            if ( stable && move_path ( tmp_path, zip_path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH ) )
            {
                uint64_t zsize = 0, zmt = 0, zfiles = 0;
                sv_walk_stats ( zip_path, false, &zsize, &zmt, &zfiles );
                PackCacheMeta meta;
                memset ( &meta, 0, sizeof ( meta ) );
                sv_strlcpy ( meta.game_id, ver->game_id, sizeof ( meta.game_id ) );
                sv_strlcpy ( meta.version_id, ver->version_id, sizeof ( meta.version_id ) );
                meta.size      = post_size;
                meta.mtime_ms  = post_mtime;
                meta.files     = post_files;
                meta.zip_bytes = zsize;
                if ( ver->source_fingerprint[ 0 ] )
                    sv_strlcpy ( meta.fingerprint, ver->source_fingerprint, sizeof ( meta.fingerprint ) );
                (void) pack_cache_write_meta ( meta_path, &meta );
                sv_strlcpy ( out_zip, zip_path, out_cap );
                if ( out_zip_bytes )
                    *out_zip_bytes = zsize;
                ok = true;
            }
            else if ( stable )
            {
                // Keep the already-valid packed archive when replacing the cached slot fails
                // (for example, another reader still holds zip_path open).
                uint64_t zsize = 0, zmt = 0, zfiles = 0;
                sv_walk_stats ( tmp_path, false, &zsize, &zmt, &zfiles );
                sv_strlcpy ( out_zip, tmp_path, out_cap );
                if ( out_zip_bytes )
                    *out_zip_bytes = zsize;
                ok = true;
            }
            else
            {
                // Source changed while packing: do not cache a possibly mixed archive,
                // but still hand the caller a freshly packed file at a valid path.
                sv_remove_tree ( tmp_path );
                char once_path[ SV_MAX_PATH + 64 ];
                snprintf (
                    once_path,
                    sizeof ( once_path ),
                    "%s.once_%lu_%lu.zip",
                    zip_path,
                    (unsigned long) GetCurrentProcessId (),
                    (unsigned long) GetCurrentThreadId ()
                );
                if ( sv_pack_version_zip ( ver, once_path ) )
                {
                    uint64_t zsize = 0, zmt = 0, zfiles = 0;
                    sv_walk_stats ( once_path, false, &zsize, &zmt, &zfiles );
                    sv_strlcpy ( out_zip, once_path, out_cap );
                    if ( out_zip_bytes )
                        *out_zip_bytes = zsize;
                    ok = true;
                }
            }
        }
    }

    if ( mutex )
    {
        ReleaseMutex ( mutex );
        CloseHandle ( mutex );
    }
    return ok;
}

static bool valid_cloud_component ( const char* part, size_t len )
{
    return len && part[ len - 1 ] != '.' && part[ len - 1 ] != ' ' && strcspn ( part, "\\/:*?\"<>|" ) >= len;
}

bool sv_unpack_version_zip_ex (
    const char* zip_path,
    const char* backup_dir,
    const char* game_id,
    const char* version_id,
    bool        allow_replace
)
{
    if ( !zip_path || !backup_dir || !game_id || !version_id || !valid_cloud_component ( game_id, strlen ( game_id ) )
         || !valid_cloud_component ( version_id, strlen ( version_id ) ) )
        return false;

    char gdir[ SV_MAX_PATH ], version[ SV_MAX_PATH ], stage[ SV_MAX_PATH ];
    if ( strlen ( backup_dir ) + strlen ( game_id ) + strlen ( version_id ) + 3 > sizeof ( version ) )
        return false;
    sv_path_join ( gdir, sizeof ( gdir ), backup_dir, game_id );
    sv_path_join ( version, sizeof ( version ), gdir, version_id );
    if ( ( !allow_replace && sv_dir_exists ( version ) ) || !sv_ensure_dir ( gdir ) )
        return false;

    uint8_t rnd[ 8 ];
    if ( !sv_random_bytes ( rnd, sizeof ( rnd ) ) )
        return false;
    char rnd_hex[ 17 ];
    sv_bytes_to_hex ( rnd, sizeof ( rnd ), rnd_hex );
    char suffix[ 72 ];
    snprintf ( suffix, sizeof ( suffix ), ".incoming-%s", rnd_hex );
    if ( strlen ( backup_dir ) + strlen ( suffix ) + 2 > sizeof ( stage ) )
        return false;
    sv_path_join ( stage, sizeof ( stage ), backup_dir, suffix );

    mz_zip_archive zip;
    FILE*          zfp = nullptr;
    if ( !zip_reader_open_utf8 ( &zip, zip_path, &zfp ) )
        return false;
    wchar_t* wstage   = sv_utf8_to_wide ( stage );
    bool     owned    = wstage && CreateDirectoryW ( wstage, nullptr );
    bool     ok       = owned;
    bool     has_info = false, has_meta = false;
    for ( mz_uint i = 0; ok && i < mz_zip_reader_get_num_files ( &zip ); ++i )
    {
        mz_zip_archive_file_stat st;
        if ( !mz_zip_reader_file_stat ( &zip, i, &st ) )
        {
            ok = false;
            break;
        }
        char* rel = st.m_filename;
        if ( strncmp ( rel, "version/", 8 ) == 0 )
            rel += 8;
        if ( st.m_is_directory )
        {
            // The staging root already exists. Validate every other directory
            // like a file, excluding only its final ZIP path separator.
            if ( !*rel && rel != st.m_filename )
                continue;
            size_t n = strlen ( rel );
            if ( n && ( rel[ n - 1 ] == '/' || rel[ n - 1 ] == '\\' ) )
                rel[ n - 1 ] = '\0';
        }
        const char* part = rel;
        for ( ;; )
        {
            size_t len = strcspn ( part, "/\\" );
            if ( !valid_cloud_component ( part, len ) )
            {
                ok = false;
                break;
            }
            if ( !part[ len ] )
                break;
            part += len + 1;
        }
        if ( !ok || strlen ( stage ) + strlen ( rel ) + 2 > SV_MAX_PATH )
        {
            ok = false;
            break;
        }
        char dst[ SV_MAX_PATH ];
        sv_path_join ( dst, sizeof ( dst ), stage, rel );
        if ( st.m_is_directory )
        {
            ok = sv_ensure_dir ( dst ) && sv_dir_exists ( dst );
            continue;
        }
        ok = zip_extract_entry_to_path ( &zip, i, dst );
        if ( ok && (int64_t) st.m_time > 315619200LL )
        {
            wchar_t* wd = sv_utf8_to_wide ( dst );
            if ( wd )
            {
                HANDLE hf = CreateFileW (
                    wd,
                    FILE_WRITE_ATTRIBUTES,
                    FILE_SHARE_READ | FILE_SHARE_WRITE,
                    nullptr,
                    OPEN_EXISTING,
                    0,
                    nullptr
                );
                if ( hf != INVALID_HANDLE_VALUE )
                {
                    FILETIME ft = backup_unix_ms_to_filetime ( (uint64_t) st.m_time * 1000ULL );
                    SetFileTime ( hf, nullptr, nullptr, &ft );
                    CloseHandle ( hf );
                }
                free ( wd );
            }
        }
        if ( ok && sv_strcasecmp ( rel, "backup_info.json" ) == 0 )
            has_info = true;
        if ( ok && sv_strcasecmp ( rel, "savevault_meta.json" ) == 0 )
            has_meta = true;
    }
    mz_zip_reader_end ( &zip );
    fclose ( zfp );

    if ( ok && ( has_info || has_meta ) )
    {
        char info_p[ SV_MAX_PATH ], meta_p[ SV_MAX_PATH ];
        sv_path_join ( info_p, sizeof ( info_p ), stage, "backup_info.json" );
        sv_path_join ( meta_p, sizeof ( meta_p ), stage, "savevault_meta.json" );
        if ( has_meta && !has_info )
            has_info = sv_copy_file ( meta_p, info_p );
        else if ( has_info && !has_meta )
            (void) sv_copy_file ( info_p, meta_p );
    }

    bool     metadata = has_info;
    wchar_t* wdest    = sv_utf8_to_wide ( version );
    if ( ok && metadata && wdest )
    {
        if ( allow_replace && sv_dir_exists ( version ) )
        {
            char prev_dir[ SV_MAX_PATH + 80 ];
            snprintf ( prev_dir, sizeof ( prev_dir ), "%s.prev-%s", version, rnd_hex );
            if ( move_path ( version, prev_dir, MOVEFILE_WRITE_THROUGH ) )
            {
                if ( MoveFileW ( wstage, wdest ) )
                {
                    sv_remove_tree ( prev_dir );
                    ok = true;
                }
                else
                {
                    (void) move_path ( prev_dir, version, MOVEFILE_WRITE_THROUGH );
                    ok = false;
                }
            }
            else
            {
                ok = false;
            }
        }
        else
        {
            // MoveFileW publishes the complete directory once, even across processes.
            ok = MoveFileW ( wstage, wdest ) != FALSE;
        }
    }
    else
    {
        ok = false;
    }
    if ( owned && !ok )
        sv_remove_tree ( stage );
    free ( wstage );
    free ( wdest );
    return ok;
}

bool sv_unpack_version_zip ( const char* zip_path, const char* backup_dir, const char* game_id, const char* version_id )
{
    return sv_unpack_version_zip_ex ( zip_path, backup_dir, game_id, version_id, false );
}
