#define _GNU_SOURCE
#include "sv_backup.h"

#include "cJSON.h"
#include "miniz.h"
#include "sv_config.h"
#include "sv_gamedb.h"
#include "sv_launcher.h"
#include "sv_log.h"
#include "sv_names.h"
#include "sv_progress.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <openssl/evp.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static atomic_uint_fast64_t g_stage_seq = 0;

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

static bool make_stage ( const char* parent, char* out, size_t cap )
{
    if ( !parent || !parent[ 0 ] )
        parent = ".";
    if ( !sv_ensure_dir ( parent ) )
        return false;
    for ( ;; )
    {
        uint64_t seq = atomic_fetch_add ( &g_stage_seq, 1 );
        char     leaf[ 64 ];
        snprintf ( leaf, sizeof ( leaf ), ".gs-stage-%d-%llu", (int) getpid (), (unsigned long long) seq );
        if ( strlen ( parent ) + strlen ( leaf ) + 2 > cap )
            return false;
        sv_path_join ( out, cap, parent, leaf );
        if ( mkdir ( out, 0755 ) == 0 )
            return true;
        if ( errno != EEXIST )
            return false;
    }
}

static bool is_volatile_noise_rel ( const char* rel )
{
    if ( !rel || !rel[ 0 ] )
        return false;
    char   low[ SV_MAX_PATH ];
    size_t n = strlen ( rel );
    if ( n >= sizeof ( low ) )
        n = sizeof ( low ) - 1;
    for ( size_t i = 0; i < n; ++i )
    {
        char c   = (char) tolower ( (unsigned char) rel[ i ] );
        low[ i ] = ( c == '\\' ) ? '/' : c;
    }
    low[ n ] = '\0';

    static const char* const exts[] = { ".log", ".tmp", ".temp", ".dmp", ".mdmp", ".lock", ".lck" };
    for ( size_t i = 0; i < sizeof ( exts ) / sizeof ( exts[ 0 ] ); ++i )
    {
        size_t el = strlen ( exts[ i ] );
        if ( n >= el && strcmp ( low + n - el, exts[ i ] ) == 0 )
            return true;
    }
    const char* base = strrchr ( low, '/' );
    base             = base ? base + 1 : low;
    if ( strcmp ( base, "steam_autocloud.vdf" ) == 0 || strcmp ( base, "remotecache.vdf" ) == 0
         || strcmp ( base, "desktop.ini" ) == 0 || strcmp ( base, "thumbs.db" ) == 0 )
    {
        return true;
    }
    if ( strstr ( low, "shadercache" ) || strstr ( low, "pipelinecache" ) || strstr ( low, "crashreport" ) )
    {
        return true;
    }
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
    bool        failed;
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
        {
            list->failed = true;
            return;
        }
        list->items = ni;
        list->cap   = ncap;
    }
    list->items[ list->count ].rel  = strdup ( rel );
    list->items[ list->count ].full = strdup ( full );
    list->items[ list->count ].size = size;
    if ( list->items[ list->count ].rel && list->items[ list->count ].full )
    {
        list->count++;
    }
    else
    {
        free ( list->items[ list->count ].rel );
        free ( list->items[ list->count ].full );
        list->failed = true;
    }
}

static int cmp_fp_item ( const void* a, const void* b )
{
    const FpFileItem* ia = (const FpFileItem*) a;
    const FpFileItem* ib = (const FpFileItem*) b;
    return strcmp ( ia->rel, ib->rel );
}

// Archive roots are named path1, path2, ... . Use the logical template so that
// e.g. system/data.sav and save01/data.sav retain their original meaning.
static SvProgressRole file_role ( const char* id, const char* logical_root, const char* relative )
{
    const char* check = logical_root ? relative : sv_path_basename ( relative );
    if ( is_volatile_noise_rel ( check ) || sv_is_non_save_child ( check ) )
        return SV_PROGRESS_IGNORE;
    if ( !id )
        return SV_PROGRESS_MAIN;
    if ( !logical_root || !logical_root[ 0 ] )
        return sv_progress_role ( id, relative );
    char path[ SV_MAX_PATH * 2 + 2 ];
    sv_path_join ( path, sizeof ( path ), logical_root, relative );
    return sv_progress_role ( id, path );
}

static void fp_collect_dir (
    FpFileList* list,
    const char* cur_dir,
    size_t      root_len,
    int         depth,
    bool        gameplay,
    const char* id,
    const char* logical_root
)
{
    if ( depth > 32 )
    {
        list->failed = true;
        return;
    }
    DIR* d = opendir ( cur_dir );
    if ( !d )
    {
        list->failed = true;
        return;
    }
    struct dirent* ent;
    while ( ( ent = readdir ( d ) ) != nullptr )
    {
        if ( strcmp ( ent->d_name, "." ) == 0 || strcmp ( ent->d_name, ".." ) == 0 )
            continue;
        char full[ SV_MAX_PATH ];
        if ( strlen ( cur_dir ) + strlen ( ent->d_name ) + 2 > sizeof ( full ) )
        {
            list->failed = true;
            break;
        }
        sv_path_join ( full, sizeof ( full ), cur_dir, ent->d_name );
        struct stat st;
        if ( lstat ( full, &st ) )
        {
            list->failed = true;
            break;
        }
        if ( S_ISLNK ( st.st_mode ) )
            continue;
        if ( S_ISDIR ( st.st_mode ) )
        {
            fp_collect_dir ( list, full, root_len, depth + 1, gameplay, id, logical_root );
        }
        else if ( S_ISREG ( st.st_mode ) )
        {
            const char* rel_raw = full + root_len;
            while ( *rel_raw == '/' )
                ++rel_raw;
            char   rel_low[ SV_MAX_PATH ];
            size_t rlen = strlen ( rel_raw );
            if ( rlen >= sizeof ( rel_low ) )
                rlen = sizeof ( rel_low ) - 1;
            for ( size_t i = 0; i < rlen; ++i )
                rel_low[ i ] = (char) tolower ( (unsigned char) rel_raw[ i ] );
            rel_low[ rlen ] = '\0';
            if ( gameplay ? ( file_role ( id, logical_root, rel_raw ) != SV_PROGRESS_MAIN || ( id && !st.st_size ) )
                          : is_volatile_noise_rel ( rel_low ) )
                continue;
            fp_list_push ( list, rel_low, full, (uint64_t) st.st_size );
        }
    }
    closedir ( d );
}

static void sha256_update_u64 ( EVP_MD_CTX* ctx, uint64_t v )
{
    uint8_t buf[ 8 ];
    for ( int i = 0; i < 8; ++i )
        buf[ i ] = (uint8_t) ( ( v >> ( i * 8 ) ) & 0xFF );
    EVP_DigestUpdate ( ctx, buf, 8 );
}

static bool sha256_mix_file ( EVP_MD_CTX* ctx, const char* path, uint8_t* io_buf, size_t io_cap )
{
    FILE* fp = fopen ( path, "rb" );
    if ( !fp )
        return false;
    size_t rd;
    while ( ( rd = fread ( io_buf, 1, io_cap, fp ) ) > 0 )
    {
        EVP_DigestUpdate ( ctx, io_buf, rd );
    }
    bool ok = !ferror ( fp );
    fclose ( fp );
    return ok;
}

static bool compute_source_fingerprint ( const SvDetectedGame* game, char* out_hex, size_t cap, bool legacy, bool raw )
{
    if ( !game || !out_hex || cap < 65 )
        return false;
    out_hex[ 0 ]    = '\0';
    EVP_MD_CTX* ctx = EVP_MD_CTX_new ();
    if ( !ctx || EVP_DigestInit_ex ( ctx, EVP_sha256 (), nullptr ) != 1 )
    {
        if ( ctx )
            EVP_MD_CTX_free ( ctx );
        return false;
    }
    uint8_t* io_buf = (uint8_t*) malloc ( 65536 );
    if ( !io_buf )
    {
        EVP_MD_CTX_free ( ctx );
        return false;
    }

    const char* id    = sv_game_progress_id ( &game->entry );
    FpFileList* lists = calloc ( game->path_count, sizeof ( *lists ) );
    if ( !lists )
    {
        free ( io_buf );
        EVP_MD_CTX_free ( ctx );
        return false;
    }
    bool   readable = true;
    size_t active   = 0;
    for ( size_t i = 0; i < game->path_count; ++i )
    {
        const SvResolvedPath* rp      = &game->paths[ i ];
        const char*           logical = rp->final_template[ 0 ] ? rp->final_template : rp->resolved;
        if ( rp->type == SV_PATH_DIR )
        {
            fp_collect_dir ( &lists[ i ], rp->resolved, strlen ( rp->resolved ), 0, !raw, id, logical );
            if ( lists[ i ].failed )
                readable = false;
        }
        else if ( id && rp->type == SV_PATH_FILE && file_role ( id, nullptr, logical ) == SV_PROGRESS_MAIN )
        {
            struct stat st;
            if ( lstat ( rp->resolved, &st ) || !S_ISREG ( st.st_mode ) )
                readable = false;
            else if ( st.st_size > 0 )
                fp_list_push ( &lists[ i ], sv_path_basename ( rp->resolved ), rp->resolved, (uint64_t) st.st_size );
            if ( lists[ i ].failed )
                readable = false;
        }
        if ( !id || lists[ i ].count )
            ++active;
    }
    if ( !active )
        readable = false;
    if ( !legacy )
    {
        EVP_DigestUpdate ( ctx, "SV_CONTENT_SHA256_V2", 20 );
        sha256_update_u64 ( ctx, active );
    }
    for ( size_t i = 0; i < game->path_count; ++i )
    {
        const SvResolvedPath* rp = &game->paths[ i ];
        if ( id && !lists[ i ].count )
            continue;
        uint8_t tag = legacy ? (uint8_t) rp->type : ( rp->type == SV_PATH_DIR ? 'D' : 'L' );
        EVP_DigestUpdate ( ctx, &tag, 1 );
        if ( rp->type == SV_PATH_REG )
            continue;
        if ( rp->type == SV_PATH_DIR )
        {
            FpFileList fl = lists[ i ];
            if ( fl.count > 1 )
                qsort ( fl.items, fl.count, sizeof ( FpFileItem ), cmp_fp_item );
            sha256_update_u64 ( ctx, fl.count );
            for ( size_t k = 0; k < fl.count; ++k )
            {
                size_t rl = strlen ( fl.items[ k ].rel );
                if ( legacy )
                    sha256_update_u64 ( ctx, rl );
                else
                    EVP_DigestUpdate ( ctx, "F", 1 );
                EVP_DigestUpdate ( ctx, fl.items[ k ].rel, rl + ( legacy ? 0 : 1 ) );
                sha256_update_u64 ( ctx, fl.items[ k ].size );
                readable &= sha256_mix_file ( ctx, fl.items[ k ].full, io_buf, 65536 );
            }
        }
        else if ( sv_file_exists ( rp->resolved ) )
        {
            struct stat st;
            uint64_t    sz = ( stat ( rp->resolved, &st ) == 0 ) ? (uint64_t) st.st_size : 0;
            if ( !legacy )
            {
                char name[ SV_MAX_NAME ];
                sv_strlcpy ( name, sv_path_basename ( rp->resolved ), sizeof ( name ) );
                for ( char* c = name; *c; ++c )
                    if ( *c >= 'A' && *c <= 'Z' )
                        *c = (char) ( *c + 32 );
                EVP_DigestUpdate ( ctx, "F", 1 );
                EVP_DigestUpdate ( ctx, name, strlen ( name ) + 1 );
            }
            sha256_update_u64 ( ctx, sz );
            readable &= sha256_mix_file ( ctx, rp->resolved, io_buf, 65536 );
        }
    }
    for ( size_t i = 0; i < game->path_count; ++i )
        fp_list_free ( &lists[ i ] );
    free ( lists );
    free ( io_buf );

    uint8_t      digest[ 32 ] = { 0 };
    unsigned int dlen         = 0;
    bool         ok           = readable && EVP_DigestFinal_ex ( ctx, digest, &dlen ) == 1 && dlen == 32;
    EVP_MD_CTX_free ( ctx );
    if ( ok )
        sv_bytes_to_hex ( digest, 32, out_hex );
    return ok;
}

bool sv_compute_source_fingerprint ( const SvDetectedGame* game, char* out_hex, size_t cap )
{
    return compute_source_fingerprint ( game, out_hex, cap, false, false );
}

static bool same_progress ( const SvDetectedGame* game, const char* current, const char* stored )
{
    if ( !strcmp ( current, stored ) )
        return true;
    if ( sv_game_progress_id ( &game->entry ) )
        return false;
    char old[ 65 ];
    return compute_source_fingerprint ( game, old, sizeof ( old ), true, false ) && !strcmp ( old, stored );
}

static bool compute_tree_checksum ( const char* ver_dir, SvHashAlgo algo, char* out_hex, size_t cap )
{
    if ( !ver_dir || !out_hex || cap == 0 )
        return false;
    out_hex[ 0 ] = '\0';
    if ( algo == SV_HASH_NONE )
        return true;

    FpFileList fl = { 0 };
    DIR*       d  = opendir ( ver_dir );
    if ( !d )
        return false;
    struct dirent* ent;
    while ( ( ent = readdir ( d ) ) != nullptr )
    {
        if ( strncmp ( ent->d_name, "path", 4 ) != 0 )
            continue;
        char pdir[ SV_MAX_PATH ];
        sv_path_join ( pdir, sizeof ( pdir ), ver_dir, ent->d_name );
        if ( sv_dir_exists ( pdir ) )
        {
            fp_collect_dir ( &fl, pdir, strlen ( ver_dir ), 0, false, nullptr, nullptr );
        }
    }
    closedir ( d );
    if ( fl.failed )
    {
        fp_list_free ( &fl );
        return false;
    }
    if ( fl.count > 1 )
        qsort ( fl.items, fl.count, sizeof ( FpFileItem ), cmp_fp_item );

    // Build deterministic manifest of (rel_path, size, file_hash) and hash the manifest
    size_t man_cap = 4096, man_len = 0;
    char*  man = (char*) malloc ( man_cap );
    if ( !man )
    {
        fp_list_free ( &fl );
        return false;
    }
    man[ 0 ] = '\0';

    for ( size_t i = 0; i < fl.count; ++i )
    {
        char fh[ 132 ] = "";
        if ( !sv_hash_file_hex ( algo, fl.items[ i ].full, fh, sizeof ( fh ) ) )
        {
            free ( man );
            fp_list_free ( &fl );
            return false;
        }
        char line[ SV_MAX_PATH + 192 ];
        int  ln = snprintf (
            line,
            sizeof ( line ),
            "%s|%llu|%s\n",
            fl.items[ i ].rel,
            (unsigned long long) fl.items[ i ].size,
            fh
        );
        if ( ln > 0 )
        {
            if ( man_len + (size_t) ln + 1 > man_cap )
            {
                while ( man_len + (size_t) ln + 1 > man_cap )
                    man_cap *= 2;
                char* nm = (char*) realloc ( man, man_cap );
                if ( !nm )
                {
                    free ( man );
                    fp_list_free ( &fl );
                    return false;
                }
                man = nm;
            }
            memcpy ( man + man_len, line, (size_t) ln );
            man_len += (size_t) ln;
            man[ man_len ] = '\0';
        }
    }
    fp_list_free ( &fl );

    bool ok = sv_hash_bytes_hex ( algo, man, man_len, out_hex, cap );
    free ( man );
    return ok;
}

static bool copy_save_file ( const char* src, const char* dst )
{
    struct stat st;
    if ( lstat ( src, &st ) != 0 || !S_ISREG ( st.st_mode ) || !sv_copy_file ( src, dst ) )
        return false;
    const struct timespec ts[ 2 ] = { st.st_atim, st.st_mtim };
    return utimensat ( AT_FDCWD, dst, ts, 0 ) == 0;
}

typedef enum
{
    COPY_GAMEPLAY,
    COPY_OTHER,
    COPY_SNAPSHOT
} SaveCopyMode;
static bool copy_tree_filtered (
    const char*  src_dir,
    const char*  dst_dir,
    size_t       root_len,
    int          depth,
    SaveCopyMode mode,
    const char*  id,
    const char*  logical_root
)
{
    if ( depth > 32 )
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
        struct stat st = { 0 };
        if ( strlen ( src_dir ) + strlen ( ent->d_name ) + 2 > sizeof ( s_child )
             || strlen ( dst_dir ) + strlen ( ent->d_name ) + 2 > sizeof ( d_child ) || strchr ( ent->d_name, '\\' )
             || lstat ( s_child, &st ) != 0 || ( !S_ISDIR ( st.st_mode ) && !S_ISREG ( st.st_mode ) ) )
        {
            if ( mode == COPY_GAMEPLAY && S_ISLNK ( st.st_mode ) )
                continue;
            ok = false;
            break;
        }
        const char* rel = s_child + root_len;
        while ( *rel == '/' )
            ++rel;
        if ( mode != COPY_SNAPSHOT )
        {
            bool regular = S_ISREG ( st.st_mode );
            bool other   = is_volatile_noise_rel ( rel ) || sv_is_non_save_child ( rel );
            if ( mode == COPY_GAMEPLAY )
            {
                if ( other )
                    continue;
                if ( id && regular )
                {
                    SvProgressRole role = file_role ( id, logical_root, rel );
                    if ( role == SV_PROGRESS_IGNORE || ( role == SV_PROGRESS_MAIN && !st.st_size ) )
                        continue;
                }
            }
            else if ( regular )
            {
                // Scoped saves can share a directory with local settings, other profiles
                // and support files absent from the incoming archive. Overlay only included files.
                if ( id )
                {
                    if ( sv_dir_exists ( d_child ) )
                    {
                        ok = false;
                        break;
                    }
                    if ( sv_path_exists ( d_child )
                         && !sv_progress_keep_local ( sv_progress_scope ( id, s_child ), s_child ) )
                        continue;
                    // Keep unrelated files in place on the same filesystem, including their mode and extended
                    // attributes.
                    if ( !sv_path_exists ( d_child ) && link ( s_child, d_child ) == 0 )
                        continue;
                }
                else if ( !other )
                    continue;
            }
        }
        if ( S_ISDIR ( st.st_mode ) )
        {
            if ( !copy_tree_filtered ( s_child, d_child, root_len, depth + 1, mode, id, logical_root ) )
            {
                ok = false;
                break;
            }
        }
        else if ( S_ISREG ( st.st_mode ) )
        {
            if ( !copy_save_file ( s_child, d_child ) )
            {
                ok = false;
                break;
            }
        }
    }
    closedir ( d );
    return ok;
}

bool sv_is_timestamp_version_id ( const char* ver_id )
{
    if ( !ver_id || strlen ( ver_id ) < 19 )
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
    for ( const char* p = suf + 1; *p; ++p )
    {
        if ( !isdigit ( (unsigned char) *p ) )
            return 0;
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

static bool write_backup_info_json ( const char* dir, const SvBackupVersion* ver )
{
    cJSON* root = cJSON_CreateObject ();
    cJSON_AddStringToObject ( root, "game_id", ver->game_id );
    cJSON_AddStringToObject ( root, "title", ver->game_title );
    cJSON_AddNumberToObject ( root, "backup_size", (double) ver->size_bytes );
    cJSON_AddNumberToObject ( root, "created_ms", (double) ver->created_ms );
    cJSON_AddNumberToObject ( root, "latest_save_mtime_ms", (double) ver->latest_save_mtime_ms );
    if ( ver->progress_schema )
        cJSON_AddNumberToObject ( root, "progress_schema", ver->progress_schema );
    if ( ver->mixed_progress || sv_progress_mixed ( ver->game_id ) )
        cJSON_AddBoolToObject ( root, "mixed_progress", true );
    cJSON_AddBoolToObject ( root, "is_permanent", ver->is_permanent );
    cJSON_AddStringToObject ( root, "note", ver->note );
    if ( ver->source_fingerprint[ 0 ] )
    {
        cJSON_AddStringToObject ( root, "source_fingerprint", ver->source_fingerprint );
        if ( ver->progress_schema )
            cJSON_AddStringToObject ( root, "fingerprint", ver->source_fingerprint );
        if ( ver->content_sha256[ 0 ] || !ver->progress_schema )
            cJSON_AddStringToObject (
                root,
                "content_sha256",
                ver->content_sha256[ 0 ] ? ver->content_sha256 : ver->source_fingerprint
            );
    }
    if ( ver->hash_algo != SV_HASH_NONE && ver->checksum[ 0 ] )
    {
        cJSON_AddStringToObject ( root, "hash_algo", sv_hash_algo_id ( ver->hash_algo ) );
        cJSON_AddStringToObject ( root, "checksum", ver->checksum );
    }

    cJSON* arr = cJSON_AddArrayToObject ( root, "backup_paths" );
    for ( size_t i = 0; i < ver->path_count; ++i )
    {
        cJSON* p = cJSON_CreateObject ();
        cJSON_AddStringToObject ( p, "folder_name", ver->paths[ i ].folder_name );
        cJSON_AddStringToObject ( p, "template", ver->paths[ i ].template_str );
        if ( ver->paths[ i ].prefix_key[ 0 ] )
            cJSON_AddStringToObject ( p, "prefix_key", ver->paths[ i ].prefix_key );
        cJSON_AddStringToObject ( p, "install_folder", ver->paths[ i ].install_folder );
        const char* tstr =
            ver->paths[ i ].type == SV_PATH_REG ? "reg" : ( ver->paths[ i ].type == SV_PATH_DIR ? "folder" : "file" );
        cJSON_AddStringToObject ( p, "type", tstr );
        cJSON_AddItemToArray ( arr, p );
    }

    char* printed = cJSON_Print ( root );
    cJSON_Delete ( root );
    if ( !printed )
        return false;
    char info_path[ SV_MAX_PATH ];
    sv_path_join ( info_path, sizeof ( info_path ), dir, "backup_info.json" );
    bool ok = sv_write_entire_file_atomic ( info_path, printed, strlen ( printed ) );
    free ( printed );
    return ok;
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
    cJSON* root = sv_json_parse ( text, 0 );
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
    const cJSON* sz = cJSON_GetObjectItemCaseSensitive ( root, "backup_size" );
    if ( cJSON_IsNumber ( sz ) )
        out->size_bytes = (uint64_t) sz->valuedouble;
    const cJSON* cm = cJSON_GetObjectItemCaseSensitive ( root, "created_ms" );
    if ( cJSON_IsNumber ( cm ) )
        out->created_ms = (uint64_t) cm->valuedouble;
    const cJSON* mt = cJSON_GetObjectItemCaseSensitive ( root, "latest_save_mtime_ms" );
    if ( cJSON_IsNumber ( mt ) && mt->valuedouble > 0 && mt->valuedouble < 9007199254740992.0 )
        out->latest_save_mtime_ms = (uint64_t) mt->valuedouble;
    // An archive can request manual restore. It cannot make an opaque local format safe for automatic replacement.
    out->mixed_progress = sv_progress_mixed ( out->game_id )
                       || cJSON_IsTrue ( cJSON_GetObjectItemCaseSensitive ( root, "mixed_progress" ) );
    const cJSON* schema = cJSON_GetObjectItemCaseSensitive ( root, "progress_schema" );
    if ( cJSON_IsNumber ( schema ) && schema->valuedouble == 1 )
        out->progress_schema = 1;
    const cJSON* content = cJSON_GetObjectItemCaseSensitive ( root, "content_sha256" );
    if ( cJSON_IsString ( content ) && strlen ( content->valuestring ) == 64 )
        sv_strlcpy ( out->content_sha256, content->valuestring, sizeof ( out->content_sha256 ) );
    const cJSON* pm   = cJSON_GetObjectItemCaseSensitive ( root, "is_permanent" );
    out->is_permanent = cJSON_IsBool ( pm ) && cJSON_IsTrue ( pm );
    const cJSON* nt   = cJSON_GetObjectItemCaseSensitive ( root, "note" );
    if ( cJSON_IsString ( nt ) && nt->valuestring )
        sv_strlcpy ( out->note, nt->valuestring, sizeof ( out->note ) );
    const cJSON* fpf = cJSON_GetObjectItemCaseSensitive ( root, "source_fingerprint" );
    if ( cJSON_IsString ( fpf ) && fpf->valuestring )
        sv_strlcpy ( out->source_fingerprint, fpf->valuestring, sizeof ( out->source_fingerprint ) );
    const cJSON* ha = cJSON_GetObjectItemCaseSensitive ( root, "hash_algo" );
    if ( cJSON_IsString ( ha ) && ha->valuestring )
        out->hash_algo = sv_hash_algo_from_id ( ha->valuestring );
    const cJSON* cs = cJSON_GetObjectItemCaseSensitive ( root, "checksum" );
    if ( cJSON_IsString ( cs ) && cs->valuestring )
        sv_strlcpy ( out->checksum, cs->valuestring, sizeof ( out->checksum ) );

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
                    const cJSON*      key = cJSON_GetObjectItemCaseSensitive ( el, "prefix_key" );
                    if ( cJSON_IsString ( key ) )
                        sv_strlcpy ( m->prefix_key, key->valuestring, sizeof ( m->prefix_key ) );
                    const cJSON* inf = cJSON_GetObjectItemCaseSensitive ( el, "install_folder" );
                    const cJSON* ty  = cJSON_GetObjectItemCaseSensitive ( el, "type" );
                    if ( cJSON_IsString ( fn ) && fn->valuestring )
                        sv_strlcpy ( m->folder_name, fn->valuestring, sizeof ( m->folder_name ) );
                    if ( cJSON_IsString ( tp ) && tp->valuestring )
                        sv_strlcpy ( m->template_str, tp->valuestring, sizeof ( m->template_str ) );
                    if ( sv_progress_scoped ( out->game_id ) && !sv_progress_scope ( out->game_id, m->template_str ) )
                        out->mixed_progress = true;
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

static bool backup_fingerprint ( const SvBackupVersion* ver, bool progress_only, char fp[ 65 ] );

static bool read_latest_source_fingerprint (
    const char* id,
    const char* game_dir,
    char*       out_fp,
    size_t      cap,
    char*       out_ver,
    size_t      ver_cap
)
{
    if ( !game_dir || !sv_dir_exists ( game_dir ) )
        return false;
    DIR* d = opendir ( game_dir );
    if ( !d )
        return false;
    char           best[ 64 ] = "";
    struct dirent* ent;
    while ( ( ent = readdir ( d ) ) != nullptr )
    {
        if ( ent->d_name[ 0 ] == '.' )
            continue;
        if ( !sv_is_timestamp_version_id ( ent->d_name ) )
            continue;
        char full[ SV_MAX_PATH ];
        sv_path_join ( full, sizeof ( full ), game_dir, ent->d_name );
        if ( !sv_dir_exists ( full ) )
            continue;
        if ( !best[ 0 ] || sv_compare_version_ids_asc ( ent->d_name, best ) > 0 )
        {
            sv_strlcpy ( best, ent->d_name, sizeof ( best ) );
        }
    }
    closedir ( d );
    if ( !best[ 0 ] )
        return false;

    char info_path[ SV_MAX_PATH * 2 ];
    snprintf ( info_path, sizeof ( info_path ), "%s/%s/backup_info.json", game_dir, best );
    if ( id )
    {
        char dir[ SV_MAX_PATH ];
        sv_path_join ( dir, sizeof ( dir ), game_dir, best );
        SvBackupVersion latest = { 0 };
        if ( !read_backup_info_json ( info_path, id, dir, best, &latest ) )
            return false;
        bool valid = !strcmp ( latest.game_id, id ) && sv_verify_backup_version ( &latest, nullptr, 0 );
        if ( valid && sv_has_progress_schema ( &latest ) )
            sv_strlcpy ( out_fp, latest.source_fingerprint, cap );
        else if ( valid )
            valid = backup_fingerprint ( &latest, true, out_fp );
        if ( valid )
            sv_strlcpy ( out_ver, best, ver_cap );
        free ( latest.paths );
        return valid;
    }
    char* text = nullptr;
    if ( !sv_read_entire_file ( info_path, &text, nullptr ) )
        return false;
    cJSON* root = sv_json_parse ( text, 0 );
    free ( text );
    if ( !cJSON_IsObject ( root ) )
    {
        cJSON_Delete ( root );
        return false;
    }
    const cJSON* fp = cJSON_GetObjectItemCaseSensitive ( root, "source_fingerprint" );
    bool         ok = false;
    if ( cJSON_IsString ( fp ) && fp->valuestring && strlen ( fp->valuestring ) == 64 )
    {
        if ( out_fp && cap >= 65 )
            sv_strlcpy ( out_fp, fp->valuestring, cap );
        if ( out_ver && ver_cap > 0 )
            sv_strlcpy ( out_ver, best, ver_cap );
        ok = true;
    }
    cJSON_Delete ( root );
    return ok;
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
    DIR* d = opendir ( game_backup_dir );
    if ( !d )
        return;

    SvStrList non_perm;
    sv_strlist_init ( &non_perm );
    struct dirent* ent;
    while ( ( ent = readdir ( d ) ) != nullptr )
    {
        if ( ent->d_name[ 0 ] == '.' )
            continue;
        char vdir[ SV_MAX_PATH ], info[ SV_MAX_PATH ];
        sv_path_join ( vdir, sizeof ( vdir ), game_backup_dir, ent->d_name );
        if ( !sv_dir_exists ( vdir ) )
            continue;
        sv_path_join ( info, sizeof ( info ), vdir, "backup_info.json" );
        if ( !sv_file_exists ( info ) )
            continue;
        bool            pinned = true;
        SvBackupVersion tmp;
        if ( read_backup_info_json ( info, sv_path_basename ( game_backup_dir ), vdir, ent->d_name, &tmp ) )
        {
            pinned = tmp.is_permanent || !sv_has_progress_schema ( &tmp );
            free ( tmp.paths );
        }
        if ( !pinned )
            sv_strlist_push ( &non_perm, ent->d_name );
    }
    closedir ( d );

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
    sv_strlist_free ( &non_perm );
}

void sv_prune_all_backups ( const SvConfig* cfg )
{
    if ( !cfg || cfg->max_backups <= 0 || !cfg->backup_dir[ 0 ] || !sv_dir_exists ( cfg->backup_dir ) )
        return;
    DIR* d = opendir ( cfg->backup_dir );
    if ( !d )
        return;
    struct dirent* ent;
    while ( ( ent = readdir ( d ) ) != nullptr )
    {
        if ( ent->d_name[ 0 ] == '.' || sv_names_is_excluded_game_id ( ent->d_name ) )
            continue;
        char gdir[ SV_MAX_PATH ];
        sv_path_join ( gdir, sizeof ( gdir ), cfg->backup_dir, ent->d_name );
        if ( sv_dir_exists ( gdir ) )
            prune_old_backups ( gdir, cfg->max_backups );
    }
    closedir ( d );
}

bool sv_dir_write_stable ( const char* path )
{
    if ( !path || !path[ 0 ] || !sv_path_exists ( path ) )
        return true;
    uint64_t sz1 = 0, mt1 = 0, fc1 = 0;
    uint64_t sz2 = 0, mt2 = 0, fc2 = 0;
    sv_walk_stats ( path, true, &sz1, &mt1, &fc1 );
    struct timespec ts = { .tv_sec = 0, .tv_nsec = 100000000L }; // 100ms
    nanosleep ( &ts, nullptr );
    sv_walk_stats ( path, true, &sz2, &mt2, &fc2 );
    return sz1 == sz2 && mt1 == mt2 && fc1 == fc2;
}

bool sv_game_is_running ( const SvDetectedGame* game )
{
    if ( !game || game->running_now )
        return true;
    if ( !game->entry.exe_names.count && !game->entry.install_path[ 0 ] )
        return false;
    DIR* processes = opendir ( "/proc" );
    if ( !processes )
        return true;
    bool           found = false;
    struct dirent* d;
    while ( !found && ( d = readdir ( processes ) ) != nullptr )
    {
        if ( !isdigit ( (unsigned char) d->d_name[ 0 ] ) || atoi ( d->d_name ) == getpid () )
            continue;
        char path[ 320 ];
        snprintf ( path, sizeof ( path ), "/proc/%s/cmdline", d->d_name );
        struct stat st;
        if ( stat ( path, &st ) != 0 || st.st_uid != getuid () )
            continue;
        FILE* fp = fopen ( path, "rb" );
        if ( !fp )
            continue;
        char   args[ 4096 ];
        size_t n = fread ( args, 1, sizeof ( args ) - 1, fp );
        fclose ( fp );
        args[ n ] = '\0';
        for ( size_t pos = 0; pos < n; pos += strlen ( args + pos ) + 1 )
        {
            const char* arg  = args + pos;
            const char* name = sv_path_basename ( arg );
            if ( pos != 0 && !sv_strcasestr ( name, ".exe" ) )
                continue;
            size_t len = strlen ( game->entry.install_path );
            if ( sv_strlist_contains_ci ( &game->entry.exe_names, name )
                 || ( len && strncmp ( arg, game->entry.install_path, len ) == 0 && arg[ len ] == '/' ) )
            {
                found = true;
                break;
            }
        }
    }
    closedir ( processes );
    return found;
}

static bool path_contains ( const char* parent, const char* child )
{
    size_t n = strlen ( parent );
    return n > 0 && !strncmp ( parent, child, n ) && ( child[ n ] == '\0' || child[ n ] == '/' );
}

static bool safe_leaf ( const char* leaf )
{
    return leaf && leaf[ 0 ] && leaf[ 0 ] != '.' && !strpbrk ( leaf, "/\\\r\n" );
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
    if ( out_version_id && version_cap )
        out_version_id[ 0 ] = 0;
    if ( !cfg || !game || game->path_count == 0 )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "No save paths found for game.", err_cap );
        return SV_ERR_INVALID;
    }

    if ( !safe_leaf ( game->entry.id ) || !cfg->backup_dir[ 0 ] )
        return SV_ERR_INVALID;
    if ( sv_game_is_running ( game ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Game is running. Close it before backing up.", err_cap );
        return SV_ERR_BUSY;
    }
    for ( size_t i = 0; i < game->path_count; i++ )
    {
        if ( path_contains ( game->paths[ i ].resolved, cfg->backup_dir ) )
        {
            if ( err_buf )
                sv_strlcpy ( err_buf, "Backup directory cannot be inside the save path.", err_cap );
            return SV_ERR_INVALID;
        }
    }
    char safe_id[ SV_MAX_ID ], game_dir[ SV_MAX_PATH ];
    sanitize_folder_id ( game->entry.id, safe_id, sizeof ( safe_id ) );
    sv_path_join ( game_dir, sizeof ( game_dir ), cfg->backup_dir, safe_id );

    const char* progress_id  = sv_game_progress_id ( &game->entry );
    char        cur_fp[ 65 ] = "";
    if ( sv_compute_source_fingerprint ( game, cur_fp, sizeof ( cur_fp ) ) )
    {
        char latest_fp[ 65 ] = "", latest_ver[ 64 ] = "";
        if ( read_latest_source_fingerprint (
                 progress_id,
                 game_dir,
                 latest_fp,
                 sizeof ( latest_fp ),
                 latest_ver,
                 sizeof ( latest_ver )
             )
             && same_progress ( game, cur_fp, latest_fp ) )
        {
            if ( out_version_id && version_cap > 0 )
                sv_strlcpy ( out_version_id, latest_ver, version_cap );
            if ( !quiet_unchanged )
            {
                SV_LOG_INFO ( "backup", "Skipped unchanged backup for %s (%s)", game->entry.title, latest_ver );
            }
            return SV_OK;
        }
    }

    if ( !cur_fp[ 0 ] )
    {
        if ( err_buf )
            sv_strlcpy (
                err_buf,
                progress_id ? "No readable main save was found. Existing backups are unchanged."
                            : "Could not read save data.",
                err_cap
            );
        return SV_ERR_IO;
    }
    sv_ensure_dir ( game_dir );

    char ver_base[ 32 ], ver_id[ 48 ], final_dir[ SV_MAX_PATH ];
    sv_format_version_now ( ver_base, sizeof ( ver_base ) );
    sv_strlcpy ( ver_id, ver_base, sizeof ( ver_id ) );
    for ( int suffix = 1; suffix < 100; ++suffix )
    {
        if ( suffix > 1 )
            snprintf ( ver_id, sizeof ( ver_id ), "%s_%d", ver_base, suffix );
        sv_path_join ( final_dir, sizeof ( final_dir ), game_dir, ver_id );
        if ( !sv_dir_exists ( final_dir ) )
            break;
    }

    char stage_dir[ SV_MAX_PATH ];
    if ( !make_stage ( game_dir, stage_dir, sizeof ( stage_dir ) ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Failed to create staging directory.", err_cap );
        return SV_ERR_IO;
    }

    SvBackupVersion meta = { 0 };
    sv_strlcpy ( meta.game_id, game->entry.id, sizeof ( meta.game_id ) );
    sv_strlcpy (
        meta.game_title,
        game->entry.zh_cn[ 0 ] ? game->entry.zh_cn : game->entry.title,
        sizeof ( meta.game_title )
    );
    sv_strlcpy ( meta.version_id, ver_id, sizeof ( meta.version_id ) );
    meta.created_ms = sv_now_unix_ms ();
    sv_strlcpy ( meta.source_fingerprint, cur_fp, sizeof ( meta.source_fingerprint ) );
    meta.paths = (SvBackupPathMeta*) calloc ( game->path_count, sizeof ( SvBackupPathMeta ) );

    bool     copy_ok       = meta.paths != nullptr;
    size_t   saved_paths   = 0;
    uint64_t primary_files = 0;
    meta.progress_schema   = progress_id ? 1 : 0;
    meta.mixed_progress    = sv_game_has_mixed_progress ( game );

    for ( size_t i = 0; copy_ok && i < game->path_count; ++i )
    {
        const SvResolvedPath* rp = &game->paths[ i ];
        if ( rp->type == SV_PATH_REG || sv_is_pure_config_template ( rp->final_template )
             || sv_is_non_save_child ( sv_path_basename ( rp->resolved ) )
             || ( rp->type == SV_PATH_FILE && file_role ( progress_id, nullptr, rp->resolved ) == SV_PROGRESS_IGNORE ) )
            continue;
        if ( prog_fn )
        {
            SvProgressInfo pi = {
                .phase               = SV_PROG_LOCAL_BACKUP,
                .cur_done            = (int) i,
                .cur_total           = (int) game->path_count,
                .overall_games_done  = games_done_so_far,
                .overall_games_total = games_total,
            };
            sv_strlcpy ( pi.cur_game_title, game->entry.title, sizeof ( pi.cur_game_title ) );
            prog_fn ( prog_ctx, &pi );
        }

        char folder_name[ 64 ], dst_sub[ SV_MAX_PATH ];
        snprintf ( folder_name, sizeof ( folder_name ), "path%zu", saved_paths + 1 );
        sv_path_join ( dst_sub, sizeof ( dst_sub ), stage_dir, folder_name );

        if ( rp->type == SV_PATH_DIR )
        {
            if ( !copy_tree_filtered (
                     rp->resolved,
                     dst_sub,
                     strlen ( rp->resolved ),
                     0,
                     COPY_GAMEPLAY,
                     progress_id,
                     rp->resolved
                 ) )
            {
                copy_ok = false;
                break;
            }
        }
        else
        {
            sv_ensure_dir ( dst_sub );
            char dst_file[ SV_MAX_PATH ];
            sv_path_join ( dst_file, sizeof ( dst_file ), dst_sub, sv_path_basename ( rp->resolved ) );
            if ( !copy_save_file ( rp->resolved, dst_file ) )
            {
                copy_ok = false;
                break;
            }
        }

        char        staged_file[ SV_MAX_PATH ];
        const char* staged = dst_sub;
        if ( rp->type == SV_PATH_FILE )
        {
            sv_path_join ( staged_file, sizeof ( staged_file ), dst_sub, sv_path_basename ( rp->resolved ) );
            staged = staged_file;
        }
        SvGameplayStats stats = sv_walk_progress_stats ( progress_id, staged, rp->resolved );
        if ( !stats.selected || ( !progress_id && !stats.size ) )
        {
            sv_remove_tree ( dst_sub );
            continue;
        }
        primary_files += stats.files;
        if ( stats.mtime > meta.latest_save_mtime_ms )
            meta.latest_save_mtime_ms = stats.mtime;
        if ( meta.paths )
        {
            sv_strlcpy (
                meta.paths[ saved_paths ].folder_name,
                folder_name,
                sizeof ( meta.paths[ saved_paths ].folder_name )
            );
            sv_strlcpy (
                meta.paths[ saved_paths ].template_str,
                rp->final_template[ 0 ] ? rp->final_template
                                        : ( rp->template_str[ 0 ] ? rp->template_str : rp->resolved ),
                sizeof ( meta.paths[ saved_paths ].template_str )
            );
            sv_strlcpy (
                meta.paths[ saved_paths ].install_folder,
                game->entry.install_folder,
                sizeof ( meta.paths[ saved_paths ].install_folder )
            );
            sv_strlcpy (
                meta.paths[ saved_paths ].prefix_key,
                rp->prefix_key,
                sizeof ( meta.paths[ saved_paths ].prefix_key )
            );
            meta.paths[ saved_paths ].type = rp->type;
        }
        ++saved_paths;
    }

    if ( !copy_ok || saved_paths == 0 || !primary_files )
    {
        free ( meta.paths );
        sv_remove_tree ( stage_dir );
        if ( err_buf )
            sv_strlcpy ( err_buf, "Failed to copy save files.", err_cap );
        return SV_ERR_IO;
    }

    meta.path_count = saved_paths;
    sv_strlcpy ( meta.full_path, stage_dir, sizeof ( meta.full_path ) );
    if ( progress_id && ( !backup_fingerprint ( &meta, false, meta.content_sha256 ) || !sv_verify_gameplay ( &meta ) ) )
    {
        free ( meta.paths );
        sv_remove_tree ( stage_dir );
        if ( err_buf )
            sv_strlcpy (
                err_buf,
                "Progress changed or could not be verified. Retry when the game is closed.",
                err_cap
            );
        return SV_ERR_IO;
    }
    sv_walk_stats ( stage_dir, true, &meta.size_bytes, nullptr, nullptr );
    meta.hash_algo = cfg->hash_algo;
    bool info_ok   = meta.hash_algo == SV_HASH_NONE
                  || compute_tree_checksum ( stage_dir, meta.hash_algo, meta.checksum, sizeof ( meta.checksum ) );
    info_ok        = info_ok && write_backup_info_json ( stage_dir, &meta );
    free ( meta.paths );
    if ( !info_ok || rename ( stage_dir, final_dir ) != 0 )
    {
        sv_remove_tree ( stage_dir );
        if ( err_buf )
            sv_strlcpy ( err_buf, "Failed to finalize backup directory.", err_cap );
        return SV_ERR_IO;
    }

    prune_old_backups ( game_dir, cfg->max_backups );
    if ( out_version_id && version_cap > 0 )
        sv_strlcpy ( out_version_id, ver_id, version_cap );
    if ( out_created )
        *out_created = true;
    SV_LOG_INFO (
        "backup",
        "Backed up %s -> %s (%llu bytes)",
        game->entry.title,
        ver_id,
        (unsigned long long) meta.size_bytes
    );
    return SV_OK;
}

typedef struct BackupBatch
{
    const SvConfig*       cfg;
    const SvDetectedGame* games;
    size_t                count;
    SvProgressFn          progress;
    void*                 ctx;
    atomic_int            ok;
    atomic_int            created;
} BackupBatch;

static void backup_batch_game ( void* ctx, size_t i )
{
    BackupBatch* batch         = ctx;
    char         version[ 48 ] = "", err[ 256 ] = "";
    bool         created = false;
    SvStatus     status  = sv_backup_game_ex2 (
        batch->cfg,
        &batch->games[ i ],
        version,
        sizeof ( version ),
        batch->progress,
        batch->ctx,
        (int) i,
        (int) batch->count,
        &created,
        true,
        err,
        sizeof ( err )
    );
    if ( status == SV_OK )
    {
        atomic_fetch_add ( &batch->ok, 1 );
        if ( created )
            atomic_fetch_add ( &batch->created, 1 );
    }
    else if ( status != SV_ERR_BUSY )
    {
        SV_LOG_WARN ( "backup", "Skipped %s: %s", batch->games[ i ].entry.id, err );
    }
}

void sv_backup_games (
    const SvConfig*       cfg,
    const SvDetectedGame* games,
    size_t                count,
    SvProgressFn          progress,
    void*                 ctx,
    int*                  out_ok,
    int*                  out_created
)
{
    BackupBatch batch = { .cfg = cfg, .games = games, .count = count, .progress = progress, .ctx = ctx };
    // UI progress callbacks have thread affinity. Keep them on their caller's thread.
    sv_parallel_for ( count, progress ? 1 : cfg->local_backup_concurrency, backup_batch_game, &batch );
    if ( out_ok )
        *out_ok = atomic_load ( &batch.ok );
    if ( out_created )
        *out_created = atomic_load ( &batch.created );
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
    return sv_backup_game_ex2 (
        cfg,
        game,
        out_version_id,
        version_cap,
        nullptr,
        nullptr,
        0,
        1,
        nullptr,
        false,
        err_buf,
        err_cap
    );
}

static int cmp_ver_newest_first ( const void* a, const void* b )
{
    const SvBackupVersion* va = (const SvBackupVersion*) a;
    const SvBackupVersion* vb = (const SvBackupVersion*) b;
    return sv_compare_version_ids_asc ( vb->version_id, va->version_id );
}

static int cmp_group_name ( const void* a, const void* b )
{
    const SvBackupGameGroup* ga = (const SvBackupGameGroup*) a;
    const SvBackupGameGroup* gb = (const SvBackupGameGroup*) b;
    return sv_strcasecmp ( ga->game_title, gb->game_title );
}

bool sv_list_backups ( const SvConfig* cfg, SvBackupGameGroup** out_groups, size_t* out_count )
{
    *out_groups = nullptr;
    *out_count  = 0;
    if ( !cfg || !cfg->backup_dir[ 0 ] || !sv_dir_exists ( cfg->backup_dir ) )
        return true;

    DIR* gd = opendir ( cfg->backup_dir );
    if ( !gd )
        return false;

    size_t             gcap = 16, gcnt = 0;
    SvBackupGameGroup* groups = (SvBackupGameGroup*) calloc ( gcap, sizeof ( SvBackupGameGroup ) );
    if ( !groups )
    {
        closedir ( gd );
        return false;
    }

    struct dirent* gent;
    while ( ( gent = readdir ( gd ) ) != nullptr )
    {
        if ( gent->d_name[ 0 ] == '.' )
            continue;
        char gdir[ SV_MAX_PATH ];
        sv_path_join ( gdir, sizeof ( gdir ), cfg->backup_dir, gent->d_name );
        if ( !sv_dir_exists ( gdir ) )
            continue;

        DIR* vd = opendir ( gdir );
        if ( !vd )
            continue;
        size_t           vcap = 8, vcnt = 0;
        SvBackupVersion* vers = (SvBackupVersion*) calloc ( vcap, sizeof ( SvBackupVersion ) );
        if ( !vers )
        {
            closedir ( vd );
            continue;
        }

        struct dirent* vent;
        while ( ( vent = readdir ( vd ) ) != nullptr )
        {
            if ( vent->d_name[ 0 ] == '.' )
                continue;
            char vdir[ SV_MAX_PATH ], info[ SV_MAX_PATH ];
            sv_path_join ( vdir, sizeof ( vdir ), gdir, vent->d_name );
            if ( !sv_dir_exists ( vdir ) )
                continue;
            sv_path_join ( info, sizeof ( info ), vdir, "backup_info.json" );
            if ( !sv_file_exists ( info ) )
                continue;
            if ( vcnt == vcap )
            {
                vcap *= 2;
                SvBackupVersion* nv = (SvBackupVersion*) realloc ( vers, vcap * sizeof ( SvBackupVersion ) );
                if ( !nv )
                    break;
                vers = nv;
            }
            if ( read_backup_info_json ( info, gent->d_name, vdir, vent->d_name, &vers[ vcnt ] ) )
            {
                ++vcnt;
            }
        }
        closedir ( vd );

        if ( vcnt == 0 )
        {
            free ( vers );
            continue;
        }
        qsort ( vers, vcnt, sizeof ( SvBackupVersion ), cmp_ver_newest_first );

        if ( gcnt == gcap )
        {
            gcap *= 2;
            SvBackupGameGroup* ng = (SvBackupGameGroup*) realloc ( groups, gcap * sizeof ( SvBackupGameGroup ) );
            if ( !ng )
            {
                for ( size_t i = 0; i < vcnt; ++i )
                    free ( vers[ i ].paths );
                free ( vers );
                break;
            }
            groups = ng;
        }
        SvBackupGameGroup* g = &groups[ gcnt++ ];
        memset ( g, 0, sizeof ( *g ) );
        sv_strlcpy ( g->game_id, vers[ 0 ].game_id, sizeof ( g->game_id ) );
        sv_strlcpy ( g->game_title, vers[ 0 ].game_title, sizeof ( g->game_title ) );
        g->versions      = vers;
        g->version_count = vcnt;
        for ( size_t i = 0; i < vcnt; ++i )
            g->total_size += vers[ i ].size_bytes;
    }
    closedir ( gd );

    if ( gcnt > 1 )
        qsort ( groups, gcnt, sizeof ( SvBackupGameGroup ), cmp_group_name );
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
    if ( !ver || !ver->full_path[ 0 ] )
        return false;
    ver->is_permanent = is_permanent;
    return write_backup_info_json ( ver->full_path, ver );
}

bool sv_set_backup_note ( SvBackupVersion* ver, const char* note )
{
    if ( !ver || !ver->full_path[ 0 ] )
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

bool sv_verify_backup_version ( SvBackupVersion* ver, char* err_buf, size_t err_cap )
{
    if ( !ver || !ver->full_path[ 0 ] )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Invalid backup version.", err_cap );
        return false;
    }
    if ( sv_progress_scoped ( ver->game_id ) && ver->progress_schema == 1 )
    {
        char fp[ 65 ];
        if ( !sv_verify_gameplay ( ver ) || !backup_fingerprint ( ver, false, fp )
             || sv_strcasecmp ( fp, ver->content_sha256 ) )
        {
            ver->verify_state = -1;
            if ( err_buf )
                sv_strlcpy ( err_buf, "Incomplete or changed save data, including companion files.", err_cap );
            return false;
        }
    }
    if ( ver->hash_algo == SV_HASH_NONE || !ver->checksum[ 0 ] )
    {
        ver->verify_state = 1;
        return true;
    }
    char actual[ 132 ] = "";
    if ( !compute_tree_checksum ( ver->full_path, ver->hash_algo, actual, sizeof ( actual ) ) )
    {
        ver->verify_state = -1;
        if ( err_buf )
            sv_strlcpy ( err_buf, "Failed to compute backup checksum.", err_cap );
        return false;
    }
    if ( sv_strcasecmp ( actual, ver->checksum ) != 0 )
    {
        ver->verify_state = -1;
        if ( err_buf )
            snprintf ( err_buf, err_cap, "Checksum mismatch: expected %s, got %s", ver->checksum, actual );
        return false;
    }
    ver->verify_state = 1;
    return true;
}

static void resolve_compat_for_version (
    const SvLauncherInfo*  launcher,
    const SvBackupVersion* ver,
    char*                  out_pfx,
    size_t                 cap
)
{
    out_pfx[ 0 ] = '\0';
    if ( !launcher || !ver )
        return;
    const char* game_id = ver->game_id;
    if ( strncmp ( game_id, "steam_", 6 ) == 0 || strncmp ( game_id, "steam:", 6 ) == 0 )
    {
        if ( sv_launcher_find_compat_pfx ( launcher, game_id + 6, out_pfx, cap ) )
            return;
    }
    // Heroic / Lutris / Bottles: match by title or install folder recorded in the backup.
    const char* folder = ( ver->path_count > 0 && ver->paths ) ? ver->paths[ 0 ].install_folder : nullptr;
    int         xi     = sv_launcher_match_external ( launcher, ver->game_title, folder, nullptr, nullptr );
    if ( xi >= 0 && launcher->ext_prefixes.items[ xi ][ 0 ] )
    {
        sv_strlcpy ( out_pfx, launcher->ext_prefixes.items[ xi ], cap );
    }
}

// Never redirect a missing Wine prefix to the user's native save folder.
static bool resolve_backup_target (
    const SvBackupPathMeta* m,
    const SvLauncherInfo*   launcher,
    const char*             fallback,
    const SvConfig*         cfg,
    const char*             game_id,
    char*                   target,
    size_t                  cap
)
{
    const char* prefix = fallback;
    if ( !strcmp ( m->prefix_key, "native" ) )
    {
        prefix = nullptr;
    }
    else if ( m->prefix_key[ 0 ] )
    {
        prefix = nullptr;
        for ( size_t i = 0; launcher && i < launcher->wine_prefixes.count; ++i )
        {
            char key[ 65 ] = "";
            sv_wine_prefix_key ( launcher->wine_prefixes.items[ i ], key );
            if ( !strcmp ( key, m->prefix_key ) )
            {
                prefix = launcher->wine_prefixes.items[ i ];
                break;
            }
        }
        if ( !prefix )
            return false;
    }
    if ( cfg && !sv_strncasecmp ( m->template_str, "{{p|game}}", 10 ) )
    {
        for ( size_t i = 0; i < cfg->install_override_ids.count && i < cfg->install_override_paths.count; ++i )
        {
            if ( strcmp ( cfg->install_override_ids.items[ i ], game_id ) )
                continue;
            const char* root = cfg->install_override_paths.items[ i ];
            if ( !sv_dir_exists ( root ) || !m->template_str[ 10 ]
                 || strlen ( root ) + strlen ( m->template_str + 10 ) + 2 > cap )
                return false;
            sv_path_join ( target, cap, root, m->template_str + 10 );
            return true;
        }
    }
    return sv_resolve_restore_path_ex ( m->template_str, m->install_folder, prefix, launcher, target, cap );
}

bool sv_restore_check_conflict ( const SvConfig* cfg, const SvLauncherInfo* launcher, const SvBackupVersion* ver )
{
    if ( !ver || ( !ver->created_ms && !ver->latest_save_mtime_ms ) )
        return false;
    char compat_pfx[ SV_MAX_PATH ] = "";
    resolve_compat_for_version ( launcher, ver, compat_pfx, sizeof ( compat_pfx ) );

    for ( size_t i = 0; i < ver->path_count; ++i )
    {
        if ( ver->paths[ i ].type == SV_PATH_REG )
            continue;
        char target[ SV_MAX_PATH ] = "";
        if ( !resolve_backup_target (
                 &ver->paths[ i ],
                 launcher,
                 compat_pfx,
                 cfg,
                 ver->game_id,
                 target,
                 sizeof ( target )
             ) )
            continue;
        if ( !sv_path_exists ( target ) )
            continue;
        const char* id = sv_progress_scoped ( ver->game_id ) ? ver->game_id : nullptr;
        uint64_t    mt = sv_walk_progress_stats ( id, target, nullptr ).mtime;
        if ( mt && id && !sv_has_progress_schema ( ver ) )
            return true;
        uint64_t saved = ver->latest_save_mtime_ms ? ver->latest_save_mtime_ms : ver->created_ms;
        if ( mt > saved && mt - saved > 2000ULL )
            return true;
    }
    return false;
}

// Auto-restore may only write to save locations independently detected on this computer.
bool sv_restore_matches_game (
    const SvConfig*        cfg,
    const SvLauncherInfo*  launcher,
    const SvBackupVersion* ver,
    const SvDetectedGame*  game
)
{
    if ( !cfg || !game || !sv_has_progress_schema ( ver ) || ver->mixed_progress || sv_game_has_mixed_progress ( game )
         || !game->path_count || game->path_count != ver->path_count || strcmp ( ver->game_id, game->entry.id ) != 0 )
        return false;
    char pfx[ SV_MAX_PATH ] = "";
    resolve_compat_for_version ( launcher, ver, pfx, sizeof ( pfx ) );
    for ( size_t i = 0; i < ver->path_count; ++i )
    {
        char dst[ SV_MAX_PATH ];
        if ( !resolve_backup_target ( &ver->paths[ i ], launcher, pfx, cfg, ver->game_id, dst, sizeof ( dst ) ) )
            return false;
        bool matched = false;
        for ( size_t j = 0; j < game->path_count; ++j )
        {
            if ( game->paths[ j ].type == ver->paths[ i ].type && !strcmp ( game->paths[ j ].resolved, dst ) )
            {
                matched = true;
                break;
            }
        }
        if ( !matched )
            return false;
    }
    return true;
}

typedef struct RestoreItem
{
    char dst[ SV_MAX_PATH ];
    char stage[ SV_MAX_PATH ];
    char next[ SV_MAX_PATH ];
    bool existed;
    bool swapped;
} RestoreItem;

static bool create_snapshot_folder ( const char* game_id, char* dir, size_t cap )
{
    char data[ SV_MAX_PATH ], parent[ SV_MAX_PATH ], game_dir[ SV_MAX_PATH ], time[ 32 ];
    if ( !safe_leaf ( game_id ) )
        return false;
    sv_get_data_dir ( data, sizeof ( data ) );
    if ( strlen ( data ) + strlen ( game_id ) + 64 >= cap )
        return false;
    sv_path_join ( parent, sizeof ( parent ), data, "PreRestore" );
    sv_path_join ( game_dir, sizeof ( game_dir ), parent, game_id );
    if ( !sv_ensure_dir ( game_dir ) )
        return false;
    sv_format_version_now ( time, sizeof ( time ) );
    int n = snprintf ( dir, cap, "%s/%s_XXXXXX", game_dir, time );
    return n > 0 && (size_t) n < cap && mkdtemp ( dir ) != nullptr;
}

bool sv_preserve_cloud_zip ( const char* game_id, const char* zip )
{
    char dir[ SV_MAX_PATH ], backup[ SV_MAX_PATH ];
    if ( !create_snapshot_folder ( game_id, dir, sizeof ( dir ) )
         || strlen ( dir ) + strlen ( sv_path_basename ( zip ) ) + 2 > sizeof ( backup ) )
        return false;
    sv_path_join ( backup, sizeof ( backup ), dir, sv_path_basename ( zip ) );
    return sv_copy_file_atomic_sync ( zip, backup, nullptr, 0 );
}

static bool backup_fingerprint ( const SvBackupVersion* ver, bool progress_only, char fp[ 65 ] )
{
    if ( !ver || !ver->paths || !ver->path_count )
        return false;
    SvDetectedGame game = { .path_count = ver->path_count };
    if ( progress_only )
        sv_strlcpy ( game.entry.id, ver->game_id, sizeof ( game.entry.id ) );
    game.paths = calloc ( game.path_count, sizeof ( SvResolvedPath ) );
    if ( !game.paths )
        return false;
    bool ok = true;
    for ( size_t i = 0; i < game.path_count && ok; ++i )
    {
        SvResolvedPath* rp = &game.paths[ i ];
        if ( !safe_leaf ( ver->paths[ i ].folder_name ) )
        {
            ok = false;
            break;
        }
        char src[ SV_MAX_PATH ];
        sv_path_join ( src, sizeof ( src ), ver->full_path, ver->paths[ i ].folder_name );
        rp->type = ver->paths[ i ].type;
        sv_strlcpy ( rp->final_template, ver->paths[ i ].template_str, sizeof ( rp->final_template ) );
        if ( rp->type == SV_PATH_DIR )
        {
            sv_strlcpy ( rp->resolved, src, sizeof ( rp->resolved ) );
            ok = sv_dir_exists ( src );
        }
        else if ( rp->type == SV_PATH_FILE )
        {
            DIR* d = opendir ( src );
            if ( !d )
            {
                ok = false;
                break;
            }
            struct dirent* e;
            while ( ( e = readdir ( d ) ) != nullptr )
            {
                if ( !strcmp ( e->d_name, "." ) || !strcmp ( e->d_name, ".." ) )
                    continue;
                if ( rp->resolved[ 0 ] )
                {
                    ok = false;
                    break;
                }
                sv_path_join ( rp->resolved, sizeof ( rp->resolved ), src, e->d_name );
            }
            closedir ( d );
            ok = ok && sv_file_exists ( rp->resolved );
        }
        else
            ok = false;
    }
    ok = ok && compute_source_fingerprint ( &game, fp, 65, false, !progress_only );
    if ( ok && progress_only && !sv_progress_scoped ( ver->game_id )
         && same_progress ( &game, fp, ver->source_fingerprint ) )
        sv_strlcpy ( fp, ver->source_fingerprint, 65 );
    free ( game.paths );
    return ok;
}

bool sv_has_progress_schema ( const SvBackupVersion* ver )
{
    return ver
        && ( !sv_progress_scoped ( ver->game_id )
             || ( ver->progress_schema == 1 && strlen ( ver->source_fingerprint ) == 64
                  && strlen ( ver->content_sha256 ) == 64 ) );
}

// Old metadata counts settings and cannot prove that a playable slot exists.
bool sv_legacy_has_main_save ( const SvBackupVersion* ver )
{
    char fp[ 65 ];
    return ver && !ver->progress_schema && backup_fingerprint ( ver, true, fp );
}

bool sv_verify_gameplay ( const SvBackupVersion* ver )
{
    char fp[ 65 ];
    return sv_has_progress_schema ( ver ) && ver->source_fingerprint[ 0 ] && backup_fingerprint ( ver, true, fp )
        && !sv_strcasecmp ( fp, ver->source_fingerprint );
}

static bool valid_target ( const SvConfig* cfg, const char* target )
{
    char home[ SV_MAX_PATH ], data[ SV_MAX_PATH ], config[ SV_MAX_PATH ];
    sv_get_home_dir ( home, sizeof ( home ) );
    sv_get_data_dir ( data, sizeof ( data ) );
    sv_get_config_dir ( config, sizeof ( config ) );
    if ( target[ 0 ] != '/' || !strchr ( target + 1, '/' ) || strstr ( target, "/../" ) || strstr ( target, "/./" )
         || !strcmp ( sv_path_basename ( target ), ".." ) || !strcmp ( sv_path_basename ( target ), "." )
         || path_contains ( target, home ) || path_contains ( target, data ) || path_contains ( target, config )
         || path_contains ( target, cfg->backup_dir ) || path_contains ( cfg->backup_dir, target )
         || sv_is_non_save_child ( sv_path_basename ( target ) ) )
        return false;
    struct stat st;
    return lstat ( target, &st ) == 0 ? !S_ISLNK ( st.st_mode ) : errno == ENOENT;
}

static bool prepare_restore (
    const SvBackupVersion*  ver,
    const SvBackupPathMeta* meta,
    RestoreItem*            item,
    const char*             snapshot
)
{
    char parent[ SV_MAX_PATH ], src[ SV_MAX_PATH ], saved[ SV_MAX_PATH ];
    sv_path_dirname ( parent, sizeof ( parent ), item->dst );
    if ( !safe_leaf ( meta->folder_name ) || strncmp ( meta->folder_name, "path", 4 )
         || strlen ( ver->full_path ) + strlen ( meta->folder_name ) + 2 > sizeof ( src )
         || !make_stage ( parent, item->stage, sizeof ( item->stage ) - 10 ) )
    {
        item->stage[ 0 ] = 0;
        return false;
    }
    sv_path_join ( item->next, sizeof ( item->next ), item->stage, "new" );
    sv_path_join ( src, sizeof ( src ), ver->full_path, meta->folder_name );
    if ( item->existed )
        sv_path_join ( saved, sizeof ( saved ), snapshot, meta->folder_name );
    struct stat st;
    if ( lstat ( src, &st ) || !S_ISDIR ( st.st_mode ) )
        return false;
    const char* id = sv_progress_scoped ( ver->game_id ) ? ver->game_id : nullptr;
    if ( meta->type == SV_PATH_DIR )
    {
        if ( !copy_tree_filtered ( src, item->next, strlen ( src ), 0, COPY_GAMEPLAY, id, item->dst ) )
            return false;
        SvGameplayStats staged = sv_walk_progress_stats ( id, item->next, item->dst );
        if ( !staged.selected || ( !id && !staged.size ) )
            return false;
        if ( item->existed
             && ( !copy_tree_filtered ( item->dst, saved, strlen ( item->dst ), 0, COPY_GAMEPLAY, id, item->dst )
                  || !copy_tree_filtered (
                      item->dst,
                      item->next,
                      strlen ( item->dst ),
                      0,
                      COPY_OTHER,
                      id,
                      item->dst
                  ) ) )
            return false;
    }
    else
    {
        const char* leaf = sv_path_basename ( item->dst );
        if ( strlen ( src ) + strlen ( leaf ) + 2 >= SV_MAX_PATH )
            return false;
        char from[ SV_MAX_PATH ];
        sv_path_join ( from, sizeof ( from ), src, leaf );
        if ( lstat ( from, &st ) || !S_ISREG ( st.st_mode ) || !st.st_size || !copy_save_file ( from, item->next ) )
            return false;
        if ( item->existed )
        {
            char before[ SV_MAX_PATH ];
            if ( strlen ( saved ) + strlen ( leaf ) + 2 >= sizeof ( before ) )
                return false;
            sv_path_join ( before, sizeof ( before ), saved, leaf );
            if ( !copy_save_file ( item->dst, before ) )
                return false;
        }
    }
    return true;
}

static SvStatus restore_paths (
    const SvConfig*        cfg,
    const SvLauncherInfo*  launcher,
    const SvBackupVersion* ver,
    char*                  err,
    size_t                 cap
)
{
    if ( !ver->path_count || !ver->paths || !safe_leaf ( ver->game_id ) )
        return SV_ERR_INVALID;
    RestoreItem* items = calloc ( ver->path_count, sizeof ( *items ) );
    if ( !items )
        return SV_ERR_IO;
    char pfx[ SV_MAX_PATH ] = "", snapshot[ SV_MAX_PATH ] = "";
    resolve_compat_for_version ( launcher, ver, pfx, sizeof ( pfx ) );
    SvStatus    result = SV_ERR_IO;
    bool        any = false, need_snapshot = false;
    const char* id         = sv_progress_scoped ( ver->game_id ) ? ver->game_id : nullptr;
    uint64_t    main_files = 0;
    const char* reason     = "Could not stage save files. Existing saves are unchanged.";
    for ( size_t i = 0; i < ver->path_count; ++i )
    {
        const SvBackupPathMeta* m = &ver->paths[ i ];
        if ( m->type == SV_PATH_REG )
            continue;
        if ( sv_is_pure_config_template ( m->template_str )
             || ( m->type == SV_PATH_FILE && file_role ( id, nullptr, m->template_str ) == SV_PROGRESS_IGNORE ) )
            continue;
        RestoreItem* item = &items[ i ];
        if ( !resolve_backup_target ( m, launcher, pfx, cfg, ver->game_id, item->dst, sizeof ( item->dst ) )
             || !valid_target ( cfg, item->dst ) )
        {
            result = SV_ERR_NOT_FOUND;
            reason = "No safe restore location for this save on this machine.";
            goto end;
        }
        if ( id )
        {
            if ( !safe_leaf ( m->folder_name ) || strncmp ( m->folder_name, "path", 4 ) )
                goto end;
            char source[ SV_MAX_PATH ], single[ SV_MAX_PATH ];
            sv_path_join ( source, sizeof ( source ), ver->full_path, m->folder_name );
            const char* src = source;
            if ( m->type == SV_PATH_FILE )
            {
                if ( sv_path_exists ( item->dst )
                     && sv_progress_keep_local ( sv_progress_scope ( id, item->dst ), item->dst ) )
                {
                    item->dst[ 0 ] = 0;
                    continue;
                }
                sv_path_join ( single, sizeof ( single ), source, sv_path_basename ( item->dst ) );
                src = single;
            }
            SvGameplayStats stats = sv_walk_progress_stats ( id, src, item->dst );
            if ( !stats.selected )
            {
                item->dst[ 0 ] = 0;
                continue;
            }
            main_files += stats.files;
        }
        for ( size_t j = 0; j < i; ++j )
            if ( items[ j ].dst[ 0 ]
                 && ( path_contains ( items[ j ].dst, item->dst ) || path_contains ( item->dst, items[ j ].dst )
                      || !strcmp ( m->folder_name, ver->paths[ j ].folder_name ) ) )
            {
                reason = "Overlapping restore locations in backup.";
                goto end;
            }
        any           = true;
        item->existed = sv_path_exists ( item->dst );
        need_snapshot |= item->existed;
    }
    if ( !any || ( id && !main_files ) )
    {
        result = SV_ERR_INVALID;
        reason = "No main save files in backup. Existing saves are unchanged.";
        goto end;
    }
    if ( need_snapshot && !create_snapshot_folder ( ver->game_id, snapshot, sizeof ( snapshot ) ) )
        goto end;
    for ( size_t i = 0; i < ver->path_count; ++i )
    {
        if ( !items[ i ].dst[ 0 ] )
            continue;
        if ( !prepare_restore ( ver, &ver->paths[ i ], &items[ i ], snapshot ) )
            goto end;
    }
    if ( need_snapshot )
    {
        SvBackupVersion before = *ver;
        before.path_count      = 0;
        before.paths           = calloc ( ver->path_count, sizeof ( *before.paths ) );
        if ( !before.paths )
            goto end;
        for ( size_t i = 0; i < ver->path_count; ++i )
            if ( items[ i ].existed )
                before.paths[ before.path_count++ ] = ver->paths[ i ];
        before.source_fingerprint[ 0 ] = 0;
        before.content_sha256[ 0 ]     = 0;
        before.progress_schema         = 0;
        before.is_permanent            = true;
        before.created_ms              = sv_now_unix_ms ();
        before.hash_algo               = SV_HASH_SHA256;
        sv_strlcpy ( before.note, "PreRestore", sizeof ( before.note ) );
        sv_walk_gameplay_stats ( snapshot, &before.size_bytes, &before.latest_save_mtime_ms, nullptr );
        bool ok = compute_tree_checksum ( snapshot, before.hash_algo, before.checksum, sizeof ( before.checksum ) )
               && write_backup_info_json ( snapshot, &before );
        free ( before.paths );
        if ( !ok )
            goto end;
        SV_LOG_INFO ( "restore", "Safety copy: %s", snapshot );
    }
    // Stage everything before touching any live path. Keep the old paths for rollback.
    for ( size_t i = 0; i < ver->path_count; ++i )
    {
        RestoreItem* item = &items[ i ];
        if ( !item->dst[ 0 ] )
            continue;
        if ( renameat2 (
                 AT_FDCWD,
                 item->next,
                 AT_FDCWD,
                 item->dst,
                 item->existed ? RENAME_EXCHANGE : RENAME_NOREPLACE
             ) )
        {
            reason = "Could not replace the live save. Check permissions and filesystem support.";
            goto end;
        }
        item->swapped = true;
    }
    result = SV_OK;
end:
    for ( size_t i = ver->path_count; i > 0; --i )
    {
        RestoreItem* item = &items[ i - 1 ];
        if ( result != SV_OK && item->swapped
             && renameat2 (
                 AT_FDCWD,
                 item->dst,
                 AT_FDCWD,
                 item->next,
                 item->existed ? RENAME_EXCHANGE : RENAME_NOREPLACE
             ) )
        {
            SV_LOG_ERR ( "restore", "Could not revert %s, backup retained at %s", item->dst, item->stage );
            reason = "Rollback incomplete. Recover the previous files from PreRestore.";
            continue;
        }
        if ( item->stage[ 0 ] )
            sv_remove_tree ( item->stage );
    }
    free ( items );
    if ( result != SV_OK && err && cap )
        sv_strlcpy ( err, reason, cap );
    return result;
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
    if ( out_local_newer_conflict )
        *out_local_newer_conflict = false;
    if ( !cfg || !ver || !ver->full_path[ 0 ] )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Invalid backup version.", err_cap );
        return SV_ERR_INVALID;
    }

    if ( !sv_has_progress_schema ( ver ) && !sv_legacy_has_main_save ( ver ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Missing or damaged main save. Existing progress was kept.", err_cap );
        return SV_ERR_INVALID;
    }
    if ( cfg->verify_on_restore || ver->progress_schema == 1 )
    {
        SvBackupVersion tmp = *ver;
        if ( !sv_verify_backup_version ( &tmp, err_buf, err_cap ) )
        {
            return SV_ERR_IO;
        }
    }

    if ( !force_overwrite && sv_restore_check_conflict ( cfg, launcher, ver ) )
    {
        if ( out_local_newer_conflict )
            *out_local_newer_conflict = true;
        if ( err_buf )
            sv_strlcpy ( err_buf, "Local save files are newer than backup.", err_cap );
        return SV_ERR_CONFLICT;
    }

    SvStatus result = restore_paths ( cfg, launcher, ver, err_buf, err_cap );
    if ( result != SV_OK )
        return result;
    SV_LOG_INFO ( "restore", "Restored %s (%s)", ver->game_title, ver->version_id );
    return SV_OK;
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
    mz_zip_zero_struct ( &out->zip );
    out->file = fopen ( out->path, "wb+" );
    if ( !out->file )
    {
        sv_remove_tree ( out->stage );
        return false;
    }
    if ( !mz_zip_writer_init_cfile ( &out->zip, out->file, 0 ) )
    {
        fclose ( out->file );
        sv_remove_tree ( out->stage );
        return false;
    }
    return true;
}

static bool finish_zip_output ( ZipOutput* out, bool complete, const char* dest )
{
    bool ok = complete && mz_zip_writer_finalize_archive ( &out->zip );
    if ( !mz_zip_writer_end ( &out->zip ) )
        ok = false;
    if ( fflush ( out->file ) != 0 )
        ok = false;
    if ( ok && fsync ( fileno ( out->file ) ) != 0 )
        ok = false;
    if ( fclose ( out->file ) != 0 )
        ok = false;
    if ( ok )
        ok = ( rename ( out->path, dest ) == 0 );
    sv_remove_tree ( out->stage );
    return ok;
}

static bool zip_reader_open ( mz_zip_archive* zip, const char* path, FILE** out_fp )
{
    *out_fp = nullptr;
    mz_zip_zero_struct ( zip );
    FILE* fp = fopen ( path, "rb" );
    if ( !fp )
        return false;
    if ( fseeko ( fp, 0, SEEK_END ) != 0 )
    {
        fclose ( fp );
        return false;
    }
    off_t sz = ftello ( fp );
    if ( sz <= 0 || fseeko ( fp, 0, SEEK_SET ) != 0 )
    {
        fclose ( fp );
        return false;
    }
    if ( !mz_zip_reader_init_cfile ( zip, fp, (mz_uint64) sz, 0 ) )
    {
        fclose ( fp );
        return false;
    }
    *out_fp = fp;
    return true;
}

static bool zip_add_dir_rec (
    mz_zip_archive* zip,
    const char*     fs_dir,
    const char*     arc_prefix,
    int             depth,
    bool            gameplay_only,
    const char*     progress_id
)
{
    if ( depth > 32 )
        return false;
    DIR* d = opendir ( fs_dir );
    if ( !d )
        return false;
    bool           ok = true;
    struct dirent* ent;
    while ( ( ent = readdir ( d ) ) != nullptr )
    {
        if ( strcmp ( ent->d_name, "." ) == 0 || strcmp ( ent->d_name, ".." ) == 0 )
            continue;
        if ( gameplay_only && ( sv_is_non_save_child ( ent->d_name ) || is_volatile_noise_rel ( ent->d_name ) ) )
            continue;
        if ( strlen ( fs_dir ) + strlen ( ent->d_name ) + 2 >= SV_MAX_PATH
             || ( arc_prefix && strlen ( arc_prefix ) + strlen ( ent->d_name ) + 2 >= SV_MAX_PATH ) )
        {
            ok = false;
            break;
        }
        char full[ SV_MAX_PATH ], arc[ SV_MAX_PATH ];
        sv_path_join ( full, sizeof ( full ), fs_dir, ent->d_name );
        if ( arc_prefix && arc_prefix[ 0 ] )
            snprintf ( arc, sizeof ( arc ), "%s/%s", arc_prefix, ent->d_name );
        else
            sv_strlcpy ( arc, ent->d_name, sizeof ( arc ) );
        struct stat st;
        if ( lstat ( full, &st ) != 0 || S_ISLNK ( st.st_mode ) )
            continue;
        if ( S_ISDIR ( st.st_mode ) )
        {
            if ( !zip_add_dir_rec ( zip, full, arc, depth + 1, gameplay_only, progress_id ) )
            {
                ok = false;
                break;
            }
        }
        else if ( S_ISREG ( st.st_mode ) )
        {
            if ( progress_id )
            {
                SvProgressRole role = sv_progress_role ( progress_id, full );
                if ( role == SV_PROGRESS_IGNORE || ( role == SV_PROGRESS_MAIN && !st.st_size ) )
                    continue;
            }
            if ( !mz_zip_writer_add_file ( zip, arc, full, nullptr, 0, MZ_DEFAULT_COMPRESSION ) )
            {
                ok = false;
                break;
            }
        }
    }
    closedir ( d );
    return ok;
}

// The folder stored in a backup is often just path1. Apply the original game
// template when determining which files belong to that save.
static SvGameplayStats archived_stats ( const SvBackupVersion* ver, const SvBackupPathMeta* m )
{
    if ( !safe_leaf ( m->folder_name ) || strncmp ( m->folder_name, "path", 4 ) || !m->template_str[ 0 ]
         || m->type == SV_PATH_REG || sv_is_pure_config_template ( m->template_str ) )
        return (SvGameplayStats) { 0 };
    char path[ SV_MAX_PATH ];
    sv_path_join ( path, sizeof ( path ), ver->full_path, m->folder_name );
    return sv_walk_progress_stats ( sv_progress_scope ( ver->game_id, m->template_str ), path, m->template_str );
}

bool sv_backup_has_progress ( const SvBackupVersion* ver )
{
    if ( ver && ver->paths )
        for ( size_t i = 0; i < ver->path_count; ++i )
            if ( archived_stats ( ver, &ver->paths[ i ] ).size )
                return true;
    return false;
}

static bool zip_add_saved_version ( ZipOutput* zo, const SvBackupVersion* ver, const char* prefix )
{
    if ( !ver->paths || !ver->path_count )
        return false;
    SvBackupVersion filtered = *ver;
    filtered.paths           = calloc ( ver->path_count, sizeof ( *filtered.paths ) );
    if ( !filtered.paths )
        return false;
    filtered.path_count           = 0;
    filtered.latest_save_mtime_ms = 0;
    uint64_t total = 0, selected = 0, bytes = 0;
    for ( size_t i = 0; i < ver->path_count; ++i )
    {
        SvGameplayStats stats = archived_stats ( ver, &ver->paths[ i ] );
        if ( !stats.selected )
            continue;
        bytes += stats.size;
        selected += stats.selected;
        if ( stats.mtime > filtered.latest_save_mtime_ms )
            filtered.latest_save_mtime_ms = stats.mtime;
        filtered.paths[ filtered.path_count++ ] = ver->paths[ i ];
    }
    sv_walk_stats ( ver->full_path, false, nullptr, nullptr, &total );
    bool ok = bytes > 0;
    // A clean archive already has just the selected payload and backup_info.json.
    if ( ok && total == selected + 1 && filtered.path_count == ver->path_count )
    {
        free ( filtered.paths );
        return zip_add_dir_rec ( &zo->zip, ver->full_path, prefix, 0, false, nullptr );
    }
    SvBackupVersion original             = *ver;
    char            stage[ SV_MAX_PATH ] = "";
    ok = ok && sv_verify_backup_version ( &original, nullptr, 0 ) && make_stage ( zo->stage, stage, sizeof ( stage ) );
    for ( size_t i = 0; ok && i < filtered.path_count; ++i )
    {
        const SvBackupPathMeta* m = &filtered.paths[ i ];
        char                    src[ SV_MAX_PATH ], dst[ SV_MAX_PATH ];
        sv_path_join ( src, sizeof ( src ), ver->full_path, m->folder_name );
        sv_path_join ( dst, sizeof ( dst ), stage, m->folder_name );
        ok = copy_tree_filtered (
            src,
            dst,
            strlen ( src ),
            0,
            COPY_GAMEPLAY,
            sv_progress_scope ( ver->game_id, m->template_str ),
            m->template_str
        );
    }
    if ( ok )
    {
        sv_strlcpy ( filtered.full_path, stage, sizeof ( filtered.full_path ) );
        sv_walk_stats ( stage, true, &filtered.size_bytes, nullptr, nullptr );
        ok = filtered.size_bytes && backup_fingerprint ( &filtered, true, filtered.source_fingerprint )
          && backup_fingerprint ( &filtered, false, filtered.content_sha256 )
          && compute_tree_checksum ( stage, filtered.hash_algo, filtered.checksum, sizeof ( filtered.checksum ) )
          && write_backup_info_json ( stage, &filtered )
          && zip_add_dir_rec ( &zo->zip, stage, prefix, 0, false, nullptr );
        sv_remove_tree ( stage );
    }
    free ( filtered.paths );
    return ok;
}

bool sv_pack_version_zip ( const SvBackupVersion* ver, const char* out_zip_path )
{
    if ( !ver || !ver->full_path[ 0 ] || !out_zip_path || !sv_dir_exists ( ver->full_path ) )
        return false;
    ZipOutput zo;
    if ( !open_zip_output ( &zo, out_zip_path ) )
        return false;
    bool ok = zip_add_saved_version ( &zo, ver, "" );
    return finish_zip_output ( &zo, ok, out_zip_path );
}

static bool is_safe_archive_rel ( const char* name )
{
    if ( !name || !name[ 0 ] || name[ 0 ] == '/' || name[ 0 ] == '\\' )
        return false;
    if ( strstr ( name, ".." ) != nullptr )
    {
        const char* p = name;
        while ( *p )
        {
            if ( ( p == name || p[ -1 ] == '/' || p[ -1 ] == '\\' ) && p[ 0 ] == '.' && p[ 1 ] == '.'
                 && ( p[ 2 ] == '\0' || p[ 2 ] == '/' || p[ 2 ] == '\\' ) )
            {
                return false;
            }
            ++p;
        }
    }
    return true;
}

bool sv_unpack_version_zip_ex (
    const char* zip_path,
    const char* backup_dir,
    const char* game_id,
    const char* version_id,
    bool        replace
)
{
    if ( !zip_path || !backup_dir || !safe_leaf ( game_id ) || !safe_leaf ( version_id )
         || !sv_is_timestamp_version_id ( version_id ) || strlen ( game_id ) >= SV_MAX_ID || strlen ( version_id ) >= 32
         || strlen ( backup_dir ) + strlen ( game_id ) + strlen ( version_id ) + 64 >= SV_MAX_PATH )
        return false;
    mz_zip_archive zip;
    FILE*          fp = nullptr;
    if ( !zip_reader_open ( &zip, zip_path, &fp ) )
        return false;

    char safe_id[ SV_MAX_ID ], gdir[ SV_MAX_PATH ], target_dir[ SV_MAX_PATH ], stage_dir[ SV_MAX_PATH ];
    sanitize_folder_id ( game_id, safe_id, sizeof ( safe_id ) );
    sv_path_join ( gdir, sizeof ( gdir ), backup_dir, safe_id );
    sv_path_join ( target_dir, sizeof ( target_dir ), gdir, version_id );
    struct stat gst;
    if ( ( lstat ( gdir, &gst ) == 0 && !S_ISDIR ( gst.st_mode ) )
         || !make_stage ( gdir, stage_dir, sizeof ( stage_dir ) ) )
    {
        mz_zip_reader_end ( &zip );
        fclose ( fp );
        return false;
    }

    bool    ok = true;
    mz_uint n  = mz_zip_reader_get_num_files ( &zip );
    for ( mz_uint i = 0; i < n; ++i )
    {
        mz_zip_archive_file_stat fst;
        if ( !mz_zip_reader_file_stat ( &zip, i, &fst ) )
        {
            ok = false;
            break;
        }
        sv_path_normalize ( fst.m_filename );
        const char* rel = fst.m_filename;
        if ( !strncmp ( rel, "version/", 8 ) )
            rel += 8;
        if ( !is_safe_archive_rel ( rel ) || strlen ( stage_dir ) + strlen ( rel ) + 2 > SV_MAX_PATH )
        {
            ok = false;
            break;
        }
        if ( mz_zip_reader_is_file_a_directory ( &zip, i ) )
            continue;
        char out_file[ SV_MAX_PATH ], parent[ SV_MAX_PATH ];
        sv_path_join ( out_file, sizeof ( out_file ), stage_dir, rel );
        sv_path_dirname ( parent, sizeof ( parent ), out_file );
        if ( !sv_ensure_dir ( parent ) || sv_path_exists ( out_file )
             || !mz_zip_reader_extract_to_file ( &zip, i, out_file, 0 ) )
        {
            ok = false;
            break;
        }
    }
    mz_zip_reader_end ( &zip );
    fclose ( fp );

    char info[ SV_MAX_PATH ];
    sv_path_join ( info, sizeof ( info ), stage_dir, "backup_info.json" );
    SvBackupVersion incoming = { 0 };
    ok                       = ok && read_backup_info_json ( info, "", stage_dir, version_id, &incoming )
                            && !strcmp ( incoming.game_id, game_id ) && incoming.path_count > 0
                            && sv_verify_backup_version ( &incoming, nullptr, 0 );
    for ( size_t i = 0; ok && i < incoming.path_count; ++i )
    {
        const SvBackupPathMeta* pm = &incoming.paths[ i ];
        char                    dir[ SV_MAX_PATH ];
        uint64_t                files = 0;
        sv_path_join ( dir, sizeof ( dir ), stage_dir, pm->folder_name );
        if ( !safe_leaf ( pm->folder_name ) || strncmp ( pm->folder_name, "path", 4 ) || !pm->template_str[ 0 ] )
            ok = false;
        else
        {
            sv_walk_stats ( dir, true, nullptr, nullptr, &files );
            if ( !files )
                ok = false;
        }
    }
    if ( ok && replace )
    {
        char            snap[ SV_MAX_PATH ] = "";
        SvBackupVersion prior               = { 0 };
        sv_path_join ( info, sizeof ( info ), target_dir, "backup_info.json" );
        ok = lstat ( target_dir, &gst ) == 0 && S_ISDIR ( gst.st_mode )
          && read_backup_info_json ( info, "", target_dir, version_id, &prior ) && !strcmp ( prior.game_id, game_id )
          && sv_has_progress_schema ( &prior ) && sv_has_progress_schema ( &incoming ) && !prior.is_permanent
          && prior.latest_save_mtime_ms && incoming.latest_save_mtime_ms > prior.latest_save_mtime_ms + 2000
          && create_snapshot_folder ( game_id, snap, sizeof ( snap ) )
          && copy_tree_filtered ( target_dir, snap, strlen ( target_dir ), 0, COPY_SNAPSHOT, nullptr, nullptr )
          && renameat2 ( AT_FDCWD, stage_dir, AT_FDCWD, target_dir, RENAME_EXCHANGE ) == 0;
        free ( prior.paths );
    }
    else if ( ok )
        ok = renameat2 ( AT_FDCWD, stage_dir, AT_FDCWD, target_dir, RENAME_NOREPLACE ) == 0;
    free ( incoming.paths );
    if ( !ok || replace )
        sv_remove_tree ( stage_dir );
    return ok;
}

bool sv_unpack_version_zip ( const char* zip_path, const char* backup_dir, const char* game_id, const char* version_id )
{
    return sv_unpack_version_zip_ex ( zip_path, backup_dir, game_id, version_id, false );
}

bool sv_zip_progress ( const char* zip_path, const char* game_id, uint64_t* time, char fingerprint[ 65 ] )
{
    *time            = 0;
    fingerprint[ 0 ] = 0;
    mz_zip_archive zip;
    FILE*          fp;
    if ( !zip_reader_open ( &zip, zip_path, &fp ) )
        return false;
    int idx = mz_zip_reader_locate_file ( &zip, "backup_info.json", nullptr, 0 );
    if ( idx < 0 )
        idx = mz_zip_reader_locate_file ( &zip, "version/backup_info.json", nullptr, 0 );
    bool                     ok = false;
    mz_zip_archive_file_stat st;
    if ( idx >= 0 && mz_zip_reader_file_stat ( &zip, (mz_uint) idx, &st ) && st.m_uncomp_size <= 4u * 1024u * 1024u )
    {
        size_t       n     = 0;
        char*        bytes = mz_zip_reader_extract_to_heap ( &zip, (mz_uint) idx, &n, 0 );
        cJSON*       root  = bytes && n ? sv_json_parse ( bytes, n ) : nullptr;
        const cJSON* gid   = cJSON_GetObjectItemCaseSensitive ( root, "game_id" );
        const cJSON* mt    = cJSON_GetObjectItemCaseSensitive ( root, "latest_save_mtime_ms" );
        const cJSON* sf    = cJSON_GetObjectItemCaseSensitive ( root, "source_fingerprint" );
        if ( cJSON_IsString ( gid ) && !strcmp ( gid->valuestring, game_id ) )
        {
            ok                   = true;
            const cJSON* schema  = cJSON_GetObjectItemCaseSensitive ( root, "progress_schema" );
            const cJSON* content = cJSON_GetObjectItemCaseSensitive ( root, "content_sha256" );
            bool         current = !sv_progress_scoped ( game_id )
                                || ( cJSON_IsNumber ( schema ) && schema->valuedouble == 1 && cJSON_IsString ( content )
                                     && strlen ( content->valuestring ) == 64 );
            if ( current && cJSON_IsNumber ( mt ) && mt->valuedouble > 0 && mt->valuedouble < 9007199254740992.0 )
                *time = (uint64_t) mt->valuedouble;
            if ( current && cJSON_IsString ( sf ) && strlen ( sf->valuestring ) == 64 )
                sv_strlcpy ( fingerprint, sf->valuestring, 65 );
        }
        cJSON_Delete ( root );
        mz_free ( bytes );
    }
    mz_zip_reader_end ( &zip );
    fclose ( fp );
    return ok;
}

static bool compute_version_cache_key ( const SvBackupVersion* ver, char* out_key, size_t cap )
{
    char raw[ 512 ];
    snprintf (
        raw,
        sizeof ( raw ),
        "data2|%s|%s|%llu|%s|%llu|%s|%d|%s",
        ver->game_id,
        ver->version_id,
        (unsigned long long) ver->size_bytes,
        ver->source_fingerprint,
        (unsigned long long) ver->latest_save_mtime_ms,
        ver->checksum,
        ver->progress_schema,
        ver->content_sha256
    );
    uint8_t h[ 32 ];
    if ( !sv_sha256_bytes ( raw, strlen ( raw ), h ) )
        return false;
    char hex[ 65 ];
    sv_bytes_to_hex ( h, 32, hex );
    sv_strlcpy ( out_key, hex, cap );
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
    if ( !ver || !cache_dir || !out_zip || out_cap == 0 )
        return false;
    sv_ensure_dir ( cache_dir );
    char key[ 65 ];
    if ( !compute_version_cache_key ( ver, key, sizeof ( key ) ) )
        return false;
    snprintf ( out_zip, out_cap, "%s/%s.zip", cache_dir, key );

    struct stat st;
    if ( stat ( out_zip, &st ) == 0 && S_ISREG ( st.st_mode ) && st.st_size > 0 )
    {
        if ( out_zip_bytes )
            *out_zip_bytes = (uint64_t) st.st_size;
        if ( out_reused )
            *out_reused = true;
        return true;
    }
    if ( !sv_pack_version_zip ( ver, out_zip ) )
        return false;
    if ( stat ( out_zip, &st ) == 0 && out_zip_bytes )
        *out_zip_bytes = (uint64_t) st.st_size;
    return true;
}

bool sv_pack_cache_expected_zip_size ( const SvBackupVersion* ver, const char* cache_dir, uint64_t* out_zip_bytes )
{
    if ( out_zip_bytes )
        *out_zip_bytes = 0;
    if ( !ver || !cache_dir )
        return false;
    char key[ 65 ], zip_path[ SV_MAX_PATH ];
    if ( !compute_version_cache_key ( ver, key, sizeof ( key ) ) )
        return false;
    snprintf ( zip_path, sizeof ( zip_path ), "%s/%s.zip", cache_dir, key );
    struct stat st;
    if ( stat ( zip_path, &st ) == 0 && S_ISREG ( st.st_mode ) )
    {
        if ( out_zip_bytes )
            *out_zip_bytes = (uint64_t) st.st_size;
        return true;
    }
    return false;
}

uint64_t sv_pack_cache_trim ( const char* cache_dir, uint64_t max_bytes )
{
    if ( !cache_dir || !sv_dir_exists ( cache_dir ) )
        return 0;
    DIR* d = opendir ( cache_dir );
    if ( !d )
        return 0;
    typedef struct CacheEnt
    {
        char     path[ SV_MAX_PATH ];
        uint64_t sz;
        time_t   mt;
    } CacheEnt;
    CacheEnt*      ents = nullptr;
    size_t         cnt = 0, cap = 0;
    uint64_t       total = 0;
    struct dirent* de;
    while ( ( de = readdir ( d ) ) != nullptr )
    {
        if ( de->d_name[ 0 ] == '.' )
            continue;
        char full[ SV_MAX_PATH ];
        sv_path_join ( full, sizeof ( full ), cache_dir, de->d_name );
        struct stat st;
        if ( stat ( full, &st ) != 0 || !S_ISREG ( st.st_mode ) )
            continue;
        if ( cnt == cap )
        {
            cap          = cap ? cap * 2 : 16;
            CacheEnt* ne = (CacheEnt*) realloc ( ents, cap * sizeof ( CacheEnt ) );
            if ( !ne )
                break;
            ents = ne;
        }
        sv_strlcpy ( ents[ cnt ].path, full, sizeof ( ents[ cnt ].path ) );
        ents[ cnt ].sz = (uint64_t) st.st_size;
        ents[ cnt ].mt = st.st_mtime;
        total += ents[ cnt ].sz;
        ++cnt;
    }
    closedir ( d );

    uint64_t freed = 0;
    while ( total > max_bytes && cnt > 0 )
    {
        size_t oldest = 0;
        for ( size_t i = 1; i < cnt; ++i )
        {
            if ( ents[ i ].mt < ents[ oldest ].mt )
                oldest = i;
        }
        if ( unlink ( ents[ oldest ].path ) == 0 )
        {
            total -= ents[ oldest ].sz;
            freed += ents[ oldest ].sz;
        }
        ents[ oldest ] = ents[ --cnt ];
    }
    free ( ents );
    return freed;
}

SvStatus sv_export_version_zip ( const SvBackupVersion* ver, const char* out_zip_path, char* err_buf, size_t err_cap )
{
    if ( !ver || !out_zip_path )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Invalid arguments.", err_cap );
        return SV_ERR_INVALID;
    }
    if ( !sv_pack_version_zip ( ver, out_zip_path ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Failed to write version archive.", err_cap );
        return SV_ERR_IO;
    }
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
    if ( !cfg || !game || !out_zip_path || game->path_count == 0 )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Invalid game or path.", err_cap );
        return SV_ERR_INVALID;
    }
    for ( size_t i = 0; i < game->path_count; ++i )
    {
        if ( path_contains ( game->paths[ i ].resolved, out_zip_path ) )
        {
            if ( err_buf )
                sv_strlcpy ( err_buf, "Export outside the save directory.", err_cap );
            return SV_ERR_INVALID;
        }
    }
    const char* progress_id = sv_game_progress_id ( &game->entry );
    char        fp[ 65 ];
    if ( progress_id && !sv_compute_source_fingerprint ( game, fp, sizeof ( fp ) ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "No readable main save to export.", err_cap );
        return SV_ERR_INVALID;
    }
    ZipOutput zo;
    if ( !open_zip_output ( &zo, out_zip_path ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Cannot create archive.", err_cap );
        return SV_ERR_IO;
    }
    bool ok = true;
    for ( size_t i = 0; i < game->path_count && ok; ++i )
    {
        if ( game->paths[ i ].type == SV_PATH_REG
             || sv_is_non_save_child ( sv_path_basename ( game->paths[ i ].resolved ) ) )
            continue;
        char prefix[ 64 ];
        snprintf ( prefix, sizeof ( prefix ), "path%zu", i + 1 );
        if ( game->paths[ i ].type == SV_PATH_DIR )
        {
            ok = zip_add_dir_rec ( &zo.zip, game->paths[ i ].resolved, prefix, 0, true, progress_id );
        }
        else
        {
            if ( progress_id && !sv_walk_progress_stats ( progress_id, game->paths[ i ].resolved, nullptr ).selected )
                continue;
            char arc[ SV_MAX_PATH ];
            snprintf ( arc, sizeof ( arc ), "%s/%s", prefix, sv_path_basename ( game->paths[ i ].resolved ) );
            ok = mz_zip_writer_add_file ( &zo.zip, arc, game->paths[ i ].resolved, nullptr, 0, MZ_DEFAULT_COMPRESSION );
        }
    }
    if ( !finish_zip_output ( &zo, ok && mz_zip_reader_get_num_files ( &zo.zip ) > 0, out_zip_path ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Failed to finalize archive.", err_cap );
        return SV_ERR_IO;
    }
    return SV_OK;
}

static bool game_id_selected ( const char** game_ids, size_t count, const char* gid )
{
    if ( !game_ids || count == 0 )
        return true;
    for ( size_t i = 0; i < count; ++i )
    {
        if ( game_ids[ i ] && strcmp ( game_ids[ i ], gid ) == 0 )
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
    if ( !cfg || !out_zip_path )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Invalid arguments.", err_cap );
        return SV_ERR_INVALID;
    }
    ZipOutput zo;
    if ( !open_zip_output ( &zo, out_zip_path ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Failed to open output archive.", err_cap );
        return SV_ERR_IO;
    }

    bool               ok     = true;
    SvBackupGameGroup* groups = nullptr;
    size_t             gcnt   = 0;
    if ( sv_list_backups ( cfg, &groups, &gcnt ) )
    {
        for ( size_t i = 0; i < gcnt && ok; ++i )
        {
            if ( !game_id_selected ( game_ids, game_id_count, groups[ i ].game_id ) )
                continue;
            char safe_id[ SV_MAX_ID ];
            sanitize_folder_id ( groups[ i ].game_id, safe_id, sizeof ( safe_id ) );
            int added = 0;
            for ( size_t j = 0; j < groups[ i ].version_count && ok; ++j )
            {
                if ( max_per_game > 0 && added >= max_per_game )
                    break;
                if ( !sv_backup_has_progress ( &groups[ i ].versions[ j ] ) )
                    continue;
                ++added;
                char prefix[ SV_MAX_PATH ];
                snprintf ( prefix, sizeof ( prefix ), "backups/%s/%s", safe_id, groups[ i ].versions[ j ].version_id );
                ok = zip_add_saved_version ( &zo, &groups[ i ].versions[ j ], prefix );
            }
        }
        sv_backup_groups_free ( groups, gcnt );
    }

    char cfgdir[ SV_MAX_PATH ], cust_path[ SV_MAX_PATH ];
    sv_get_config_dir ( cfgdir, sizeof ( cfgdir ) );
    sv_path_join ( cust_path, sizeof ( cust_path ), cfgdir, "custom_games.json" );
    if ( ok && include_config && sv_file_exists ( cust_path ) )
    {
        ok = mz_zip_writer_add_file ( &zo.zip, "custom_games.json", cust_path, nullptr, 0, MZ_DEFAULT_COMPRESSION );
    }

    if ( ok && include_config )
    {
        char tmp_cfg[ SV_MAX_PATH * 2 ];
        snprintf ( tmp_cfg, sizeof ( tmp_cfg ), "%s/config.json", zo.stage );
        if ( sv_config_export ( cfg, tmp_cfg, include_secrets ) )
        {
            ok = mz_zip_writer_add_file ( &zo.zip, "config.json", tmp_cfg, nullptr, 0, MZ_DEFAULT_COMPRESSION );
        }
    }

    if ( !finish_zip_output ( &zo, ok, out_zip_path ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Failed to write export archive.", err_cap );
        return SV_ERR_IO;
    }
    SV_LOG_INFO ( "export", "Exported archive -> %s", out_zip_path );
    return SV_OK;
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
            sv_strlcpy ( err_buf, "Archive not found.", err_cap );
        return SV_ERR_NOT_FOUND;
    }
    mz_zip_archive zip;
    FILE*          fp = nullptr;
    if ( !zip_reader_open ( &zip, zip_path, &fp ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Invalid or corrupt archive.", err_cap );
        return SV_ERR_PARSE;
    }

    char cfgdir[ SV_MAX_PATH ];
    sv_get_config_dir ( cfgdir, sizeof ( cfgdir ) );

    SvStrList imported_vers;
    sv_strlist_init ( &imported_vers );

    bool    ok = true;
    mz_uint n  = mz_zip_reader_get_num_files ( &zip );
    for ( mz_uint i = 0; i < n; ++i )
    {
        mz_zip_archive_file_stat fst;
        if ( !mz_zip_reader_file_stat ( &zip, i, &fst ) )
        {
            ok = false;
            break;
        }
        if ( !is_safe_archive_rel ( fst.m_filename ) )
        {
            ok = false;
            break;
        }
        if ( mz_zip_reader_is_file_a_directory ( &zip, i ) )
            continue;

        if ( strncmp ( fst.m_filename, "backups/", 8 ) == 0 )
        {
            const char* rest = fst.m_filename + 8;
            char        out_file[ SV_MAX_PATH ], parent[ SV_MAX_PATH ];
            sv_path_join ( out_file, sizeof ( out_file ), cfg->backup_dir, rest );
            sv_path_dirname ( parent, sizeof ( parent ), out_file );
            sv_ensure_dir ( parent );
            if ( !mz_zip_reader_extract_to_file ( &zip, i, out_file, 0 ) )
            {
                ok = false;
                break;
            }

            const char* s1 = strchr ( rest, '/' );
            if ( s1 )
            {
                const char* s2 = strchr ( s1 + 1, '/' );
                if ( s2 )
                {
                    size_t gv_len = (size_t) ( s2 - rest );
                    if ( gv_len < 128 )
                    {
                        char gv[ 128 ];
                        memcpy ( gv, rest, gv_len );
                        gv[ gv_len ] = '\0';
                        sv_strlist_push_unique_ci ( &imported_vers, gv );
                    }
                }
            }
        }
        else if ( strcmp ( fst.m_filename, "custom_games.json" ) == 0 )
        {
            char cust_dst[ SV_MAX_PATH ];
            sv_path_join ( cust_dst, sizeof ( cust_dst ), cfgdir, "custom_games.json" );
            mz_zip_reader_extract_to_file ( &zip, i, cust_dst, 0 );
        }
        else if ( import_config && strcmp ( fst.m_filename, "config.json" ) == 0 )
        {
            char tmp_cfg[ SV_MAX_PATH ];
            sv_path_join ( tmp_cfg, sizeof ( tmp_cfg ), cfgdir, ".import_config_tmp.json" );
            if ( mz_zip_reader_extract_to_file ( &zip, i, tmp_cfg, 0 ) )
            {
                sv_config_import ( cfg, tmp_cfg );
                unlink ( tmp_cfg );
                sv_config_save ( cfg, nullptr );
            }
        }
    }
    mz_zip_reader_end ( &zip );
    fclose ( fp );

    if ( out_imported_versions )
        *out_imported_versions = (int) imported_vers.count;
    sv_strlist_free ( &imported_vers );
    if ( !ok )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Failed while extracting archive.", err_cap );
        return SV_ERR_IO;
    }
    SV_LOG_INFO ( "import", "Imported archive %s", zip_path );
    return SV_OK;
}
