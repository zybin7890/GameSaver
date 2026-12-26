#include "sv_backup.h"

#include "cJSON.h"
#include "miniz.h"
#include "sv_config.h"
#include "sv_gamedb.h"
#include "sv_launcher.h"
#include "sv_log.h"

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
    }
}

static int cmp_fp_item ( const void* a, const void* b )
{
    const FpFileItem* ia = (const FpFileItem*) a;
    const FpFileItem* ib = (const FpFileItem*) b;
    return strcmp ( ia->rel, ib->rel );
}

static void fp_collect_dir ( FpFileList* list, const char* cur_dir, size_t root_len, int depth )
{
    if ( depth > 32 )
        return;
    DIR* d = opendir ( cur_dir );
    if ( !d )
        return;
    struct dirent* ent;
    while ( ( ent = readdir ( d ) ) != nullptr )
    {
        if ( strcmp ( ent->d_name, "." ) == 0 || strcmp ( ent->d_name, ".." ) == 0 )
            continue;
        char full[ SV_MAX_PATH ];
        sv_path_join ( full, sizeof ( full ), cur_dir, ent->d_name );
        struct stat st;
        if ( lstat ( full, &st ) != 0 || S_ISLNK ( st.st_mode ) )
            continue;
        if ( S_ISDIR ( st.st_mode ) )
        {
            fp_collect_dir ( list, full, root_len, depth + 1 );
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
            if ( is_volatile_noise_rel ( rel_low ) )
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

bool sv_compute_source_fingerprint ( const SvDetectedGame* game, char* out_hex, size_t cap )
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

    for ( size_t i = 0; i < game->path_count; ++i )
    {
        const SvResolvedPath* rp  = &game->paths[ i ];
        uint8_t               tag = (uint8_t) rp->type;
        EVP_DigestUpdate ( ctx, &tag, 1 );
        if ( rp->type == SV_PATH_REG )
            continue;
        if ( rp->type == SV_PATH_DIR )
        {
            FpFileList fl = { 0 };
            fp_collect_dir ( &fl, rp->resolved, strlen ( rp->resolved ), 0 );
            if ( fl.count > 1 )
                qsort ( fl.items, fl.count, sizeof ( FpFileItem ), cmp_fp_item );
            sha256_update_u64 ( ctx, fl.count );
            for ( size_t k = 0; k < fl.count; ++k )
            {
                size_t rl = strlen ( fl.items[ k ].rel );
                sha256_update_u64 ( ctx, rl );
                EVP_DigestUpdate ( ctx, fl.items[ k ].rel, rl );
                sha256_update_u64 ( ctx, fl.items[ k ].size );
                sha256_mix_file ( ctx, fl.items[ k ].full, io_buf, 65536 );
            }
            fp_list_free ( &fl );
        }
        else if ( sv_file_exists ( rp->resolved ) )
        {
            struct stat st;
            uint64_t    sz = ( stat ( rp->resolved, &st ) == 0 ) ? (uint64_t) st.st_size : 0;
            sha256_update_u64 ( ctx, sz );
            sha256_mix_file ( ctx, rp->resolved, io_buf, 65536 );
        }
    }
    free ( io_buf );

    uint8_t      digest[ 32 ] = { 0 };
    unsigned int dlen         = 0;
    bool         ok           = EVP_DigestFinal_ex ( ctx, digest, &dlen ) == 1 && dlen == 32;
    EVP_MD_CTX_free ( ctx );
    if ( ok )
        sv_bytes_to_hex ( digest, 32, out_hex );
    return ok;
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
            fp_collect_dir ( &fl, pdir, strlen ( ver_dir ), 0 );
        }
    }
    closedir ( d );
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

static bool copy_tree_filtered ( const char* src_dir, const char* dst_dir, size_t root_len, int depth )
{
    if ( depth > 32 )
        return true;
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
        const char* rel = s_child + root_len;
        while ( *rel == '/' )
            ++rel;
        if ( is_volatile_noise_rel ( rel ) )
            continue;
        if ( S_ISDIR ( st.st_mode ) )
        {
            if ( !copy_tree_filtered ( s_child, d_child, root_len, depth + 1 ) )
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
    cJSON_AddBoolToObject ( root, "is_permanent", ver->is_permanent );
    cJSON_AddStringToObject ( root, "note", ver->note );
    if ( ver->source_fingerprint[ 0 ] )
    {
        cJSON_AddStringToObject ( root, "source_fingerprint", ver->source_fingerprint );
        cJSON_AddStringToObject ( root, "content_sha256", ver->source_fingerprint );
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
    const cJSON* sz = cJSON_GetObjectItemCaseSensitive ( root, "backup_size" );
    if ( cJSON_IsNumber ( sz ) )
        out->size_bytes = (uint64_t) sz->valuedouble;
    const cJSON* cm = cJSON_GetObjectItemCaseSensitive ( root, "created_ms" );
    if ( cJSON_IsNumber ( cm ) )
        out->created_ms = (uint64_t) cm->valuedouble;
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

static bool read_latest_source_fingerprint (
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
    size_t         pinned_count = 0;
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
        bool            pinned = false;
        SvBackupVersion tmp;
        if ( read_backup_info_json ( info, "", vdir, ent->d_name, &tmp ) )
        {
            pinned = tmp.is_permanent;
            free ( tmp.paths );
        }
        if ( pinned )
            ++pinned_count;
        else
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
    if ( pinned_count == 0 && non_perm.count == 0 )
    {
        sv_remove_tree ( game_backup_dir );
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
        if ( ent->d_name[ 0 ] == '.' )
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

    char safe_id[ SV_MAX_ID ], game_dir[ SV_MAX_PATH ];
    sanitize_folder_id ( game->entry.id, safe_id, sizeof ( safe_id ) );
    sv_path_join ( game_dir, sizeof ( game_dir ), cfg->backup_dir, safe_id );

    char cur_fp[ 65 ] = "";
    if ( sv_compute_source_fingerprint ( game, cur_fp, sizeof ( cur_fp ) ) )
    {
        char latest_fp[ 65 ] = "", latest_ver[ 64 ] = "";
        if ( read_latest_source_fingerprint (
                 game_dir,
                 latest_fp,
                 sizeof ( latest_fp ),
                 latest_ver,
                 sizeof ( latest_ver )
             )
             && strcmp ( cur_fp, latest_fp ) == 0 )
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

    bool   copy_ok     = true;
    size_t saved_paths = 0;

    for ( size_t i = 0; i < game->path_count; ++i )
    {
        const SvResolvedPath* rp = &game->paths[ i ];
        if ( rp->type == SV_PATH_REG )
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
            if ( !copy_tree_filtered ( rp->resolved, dst_sub, strlen ( rp->resolved ), 0 ) )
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
            if ( !sv_copy_file ( rp->resolved, dst_file ) )
            {
                copy_ok = false;
                break;
            }
        }

        if ( meta.paths )
        {
            sv_strlcpy (
                meta.paths[ saved_paths ].folder_name,
                folder_name,
                sizeof ( meta.paths[ saved_paths ].folder_name )
            );
            sv_strlcpy (
                meta.paths[ saved_paths ].template_str,
                rp->final_template[ 0 ] ? rp->final_template : rp->template_str,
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

    if ( !copy_ok || saved_paths == 0 )
    {
        free ( meta.paths );
        sv_remove_tree ( stage_dir );
        if ( err_buf )
            sv_strlcpy ( err_buf, "Failed to copy save files.", err_cap );
        return SV_ERR_IO;
    }

    meta.path_count = saved_paths;
    sv_walk_stats ( stage_dir, true, &meta.size_bytes, nullptr, nullptr );
    meta.hash_algo = cfg->hash_algo;
    if ( meta.hash_algo != SV_HASH_NONE )
    {
        compute_tree_checksum ( stage_dir, meta.hash_algo, meta.checksum, sizeof ( meta.checksum ) );
    }

    bool info_ok = write_backup_info_json ( stage_dir, &meta );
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
    return sv_resolve_restore_path_ex ( m->template_str, m->install_folder, prefix, launcher, target, cap );
}

bool sv_restore_check_conflict ( const SvConfig* cfg, const SvLauncherInfo* launcher, const SvBackupVersion* ver )
{
    (void) cfg;
    if ( !ver || ver->created_ms == 0 )
        return false;
    char compat_pfx[ SV_MAX_PATH ] = "";
    resolve_compat_for_version ( launcher, ver, compat_pfx, sizeof ( compat_pfx ) );

    for ( size_t i = 0; i < ver->path_count; ++i )
    {
        if ( ver->paths[ i ].type == SV_PATH_REG )
            continue;
        char target[ SV_MAX_PATH ] = "";
        if ( !resolve_backup_target ( &ver->paths[ i ], launcher, compat_pfx, target, sizeof ( target ) ) )
            continue;
        if ( !sv_path_exists ( target ) )
            continue;
        uint64_t mt = 0;
        sv_walk_stats ( target, true, nullptr, &mt, nullptr );
        if ( mt > ver->created_ms + 2000ULL )
            return true;
    }
    return false;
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

    if ( cfg->verify_on_restore )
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

    char compat_pfx[ SV_MAX_PATH ] = "";
    resolve_compat_for_version ( launcher, ver, compat_pfx, sizeof ( compat_pfx ) );

    bool any_restored = false;
    for ( size_t i = 0; i < ver->path_count; ++i )
    {
        const SvBackupPathMeta* m = &ver->paths[ i ];
        if ( m->type == SV_PATH_REG )
            continue;

        char src_sub[ SV_MAX_PATH ], target[ SV_MAX_PATH ];
        sv_path_join ( src_sub, sizeof ( src_sub ), ver->full_path, m->folder_name );
        if ( !sv_dir_exists ( src_sub ) )
            continue;

        if ( !resolve_backup_target ( m, launcher, compat_pfx, target, sizeof ( target ) ) )
        {
            if ( err_buf )
                snprintf ( err_buf, err_cap, "Cannot resolve restore target: %s", m->template_str );
            return SV_ERR_NOT_FOUND;
        }

        if ( m->type == SV_PATH_DIR )
        {
            sv_ensure_writable_tree ( target );
            if ( !sv_copy_tree ( src_sub, target ) )
            {
                if ( err_buf )
                    snprintf ( err_buf, err_cap, "Failed to restore directory: %s", target );
                return SV_ERR_IO;
            }
            any_restored = true;
        }
        else
        {
            DIR* d = opendir ( src_sub );
            if ( d )
            {
                struct dirent* ent;
                while ( ( ent = readdir ( d ) ) != nullptr )
                {
                    if ( ent->d_name[ 0 ] == '.' )
                        continue;
                    char sf[ SV_MAX_PATH ];
                    sv_path_join ( sf, sizeof ( sf ), src_sub, ent->d_name );
                    if ( !sv_file_exists ( sf ) )
                        continue;
                    sv_ensure_writable_tree ( target );
                    if ( !sv_copy_file ( sf, target ) )
                    {
                        closedir ( d );
                        if ( err_buf )
                            snprintf ( err_buf, err_cap, "Failed to restore file: %s", target );
                        return SV_ERR_IO;
                    }
                    any_restored = true;
                    break;
                }
                closedir ( d );
            }
        }
    }

    if ( !any_restored )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "No files restored from backup.", err_cap );
        return SV_ERR_NOT_FOUND;
    }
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

static bool zip_add_dir_rec ( mz_zip_archive* zip, const char* fs_dir, const char* arc_prefix, int depth )
{
    if ( depth > 32 )
        return true;
    DIR* d = opendir ( fs_dir );
    if ( !d )
        return false;
    bool           ok = true;
    struct dirent* ent;
    while ( ( ent = readdir ( d ) ) != nullptr )
    {
        if ( strcmp ( ent->d_name, "." ) == 0 || strcmp ( ent->d_name, ".." ) == 0 )
            continue;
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
            if ( !zip_add_dir_rec ( zip, full, arc, depth + 1 ) )
            {
                ok = false;
                break;
            }
        }
        else if ( S_ISREG ( st.st_mode ) )
        {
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

bool sv_pack_version_zip ( const SvBackupVersion* ver, const char* out_zip_path )
{
    if ( !ver || !ver->full_path[ 0 ] || !out_zip_path || !sv_dir_exists ( ver->full_path ) )
        return false;
    ZipOutput zo;
    if ( !open_zip_output ( &zo, out_zip_path ) )
        return false;
    bool ok = zip_add_dir_rec ( &zo.zip, ver->full_path, "", 0 );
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

bool sv_unpack_version_zip ( const char* zip_path, const char* backup_dir, const char* game_id, const char* version_id )
{
    if ( !zip_path || !backup_dir || !game_id || !version_id )
        return false;
    mz_zip_archive zip;
    FILE*          fp = nullptr;
    if ( !zip_reader_open ( &zip, zip_path, &fp ) )
        return false;

    char safe_id[ SV_MAX_ID ], gdir[ SV_MAX_PATH ], target_dir[ SV_MAX_PATH ], stage_dir[ SV_MAX_PATH ];
    sanitize_folder_id ( game_id, safe_id, sizeof ( safe_id ) );
    sv_path_join ( gdir, sizeof ( gdir ), backup_dir, safe_id );
    sv_path_join ( target_dir, sizeof ( target_dir ), gdir, version_id );
    if ( !make_stage ( gdir, stage_dir, sizeof ( stage_dir ) ) )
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
        if ( !is_safe_archive_rel ( fst.m_filename ) )
        {
            ok = false;
            break;
        }
        if ( mz_zip_reader_is_file_a_directory ( &zip, i ) )
            continue;
        char out_file[ SV_MAX_PATH ], parent[ SV_MAX_PATH ];
        sv_path_join ( out_file, sizeof ( out_file ), stage_dir, fst.m_filename );
        sv_path_dirname ( parent, sizeof ( parent ), out_file );
        sv_ensure_dir ( parent );
        if ( !mz_zip_reader_extract_to_file ( &zip, i, out_file, 0 ) )
        {
            ok = false;
            break;
        }
    }
    mz_zip_reader_end ( &zip );
    fclose ( fp );

    if ( ok )
    {
        if ( sv_dir_exists ( target_dir ) )
            sv_remove_tree ( target_dir );
        ok = ( rename ( stage_dir, target_dir ) == 0 );
    }
    if ( !ok )
        sv_remove_tree ( stage_dir );
    return ok;
}

static bool compute_version_cache_key ( const SvBackupVersion* ver, char* out_key, size_t cap )
{
    char raw[ 512 ];
    snprintf (
        raw,
        sizeof ( raw ),
        "%s|%s|%llu|%s",
        ver->game_id,
        ver->version_id,
        (unsigned long long) ver->size_bytes,
        ver->source_fingerprint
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
        if ( game->paths[ i ].type == SV_PATH_REG )
            continue;
        char prefix[ 64 ];
        snprintf ( prefix, sizeof ( prefix ), "path%zu", i + 1 );
        if ( game->paths[ i ].type == SV_PATH_DIR )
        {
            ok = zip_add_dir_rec ( &zo.zip, game->paths[ i ].resolved, prefix, 0 );
        }
        else
        {
            char arc[ SV_MAX_PATH ];
            snprintf ( arc, sizeof ( arc ), "%s/%s", prefix, sv_path_basename ( game->paths[ i ].resolved ) );
            ok = mz_zip_writer_add_file ( &zo.zip, arc, game->paths[ i ].resolved, nullptr, 0, MZ_DEFAULT_COMPRESSION );
        }
    }
    if ( !finish_zip_output ( &zo, ok, out_zip_path ) )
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
            size_t lim = groups[ i ].version_count;
            if ( max_per_game > 0 && (size_t) max_per_game < lim )
                lim = (size_t) max_per_game;
            for ( size_t j = 0; j < lim && ok; ++j )
            {
                char prefix[ SV_MAX_PATH ];
                snprintf ( prefix, sizeof ( prefix ), "backups/%s/%s", safe_id, groups[ i ].versions[ j ].version_id );
                ok = zip_add_dir_rec ( &zo.zip, groups[ i ].versions[ j ].full_path, prefix, 0 );
            }
        }
        sv_backup_groups_free ( groups, gcnt );
    }

    char cfgdir[ SV_MAX_PATH ], cust_path[ SV_MAX_PATH ];
    sv_get_config_dir ( cfgdir, sizeof ( cfgdir ) );
    sv_path_join ( cust_path, sizeof ( cust_path ), cfgdir, "custom_games.json" );
    if ( ok && sv_file_exists ( cust_path ) )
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
