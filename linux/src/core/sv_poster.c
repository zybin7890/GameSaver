#include "sv_poster.h"

#include "sv_log.h"

#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static bool is_valid_steam_id ( const char* steam_id )
{
    if ( !steam_id || !steam_id[ 0 ] || strlen ( steam_id ) > 16 )
        return false;
    for ( const char* p = steam_id; *p; ++p )
    {
        if ( *p < '0' || *p > '9' )
            return false;
    }
    return true;
}

static void sanitize_id_local ( const char* id, char* out, size_t cap )
{
    size_t w = 0;
    for ( size_t i = 0; id && id[ i ] && w + 1 < cap; ++i )
    {
        char c = id[ i ];
        if ( ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' ) || c == '_' || c == '-' )
        {
            out[ w++ ] = c;
        }
        else
        {
            out[ w++ ] = '_';
        }
    }
    out[ w ] = '\0';
}

static bool is_valid_downloaded_image ( const char* path )
{
    FILE* fp = fopen ( path, "rb" );
    if ( !fp )
        return false;
    uint8_t hdr[ 12 ] = { 0 };
    size_t  n         = fread ( hdr, 1, sizeof ( hdr ), fp );
    if ( fseek ( fp, 0, SEEK_END ) != 0 )
    {
        fclose ( fp );
        return false;
    }
    long sz = ftell ( fp );
    fclose ( fp );
    // Reject Steam's small placeholder responses or HTML error pages.
    if ( sz < 5120 || n < 4 )
        return false;
    if ( hdr[ 0 ] == 0xFF && hdr[ 1 ] == 0xD8 && hdr[ 2 ] == 0xFF )
        return true; // JPEG
    if ( hdr[ 0 ] == 0x89 && hdr[ 1 ] == 0x50 && hdr[ 2 ] == 0x4E && hdr[ 3 ] == 0x47 )
        return true; // PNG
    if ( hdr[ 0 ] == 'B' && hdr[ 1 ] == 'M' )
        return true; // BMP
    if ( n >= 12 && memcmp ( hdr, "RIFF", 4 ) == 0 && memcmp ( hdr + 8, "WEBP", 4 ) == 0 )
        return true; // WebP
    return false;
}

static bool non_empty_file_exists ( const char* path )
{
    if ( !path || !path[ 0 ] )
        return false;
    struct stat st;
    return stat ( path, &st ) == 0 && S_ISREG ( st.st_mode ) && st.st_size > 0;
}

void sv_poster_cache_dir ( char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    char cache_root[ SV_MAX_PATH ];
    sv_get_cache_dir ( cache_root, sizeof ( cache_root ) );
    sv_path_join ( out, cap, cache_root, "posters" );
    sv_ensure_dir ( out );
}

static bool try_image_exts ( const char* base_no_ext, char* out_path, size_t cap )
{
    static const char* const exts[] = { ".jpg", ".png", ".jpeg", ".webp", ".bmp" };
    for ( size_t i = 0; i < sizeof ( exts ) / sizeof ( exts[ 0 ] ); ++i )
    {
        char cand[ SV_MAX_PATH ];
        snprintf ( cand, sizeof ( cand ), "%s%s", base_no_ext, exts[ i ] );
        if ( non_empty_file_exists ( cand ) )
        {
            sv_strlcpy ( out_path, cand, cap );
            return true;
        }
    }
    return false;
}

static bool find_image_in_dir (
    const char*        dir,
    const char* const* preferred,
    size_t             pref_cnt,
    char*              out_path,
    size_t             cap
)
{
    if ( !dir || !dir[ 0 ] || !sv_dir_exists ( dir ) )
        return false;
    for ( size_t k = 0; k < pref_cnt; ++k )
    {
        char cand[ SV_MAX_PATH ];
        sv_path_join ( cand, sizeof ( cand ), dir, preferred[ k ] );
        if ( non_empty_file_exists ( cand ) )
        {
            sv_strlcpy ( out_path, cand, cap );
            return true;
        }
    }
    return false;
}

static bool find_image_in_subdirs (
    const char*        parent_dir,
    const char* const* preferred,
    size_t             pref_cnt,
    char*              out_path,
    size_t             cap
)
{
    DIR* d = opendir ( parent_dir );
    if ( !d )
        return false;
    bool           found = false;
    struct dirent* ent;
    while ( !found && ( ent = readdir ( d ) ) != nullptr )
    {
        if ( ent->d_name[ 0 ] == '.' )
            continue;
        char sub[ SV_MAX_PATH ];
        sv_path_join ( sub, sizeof ( sub ), parent_dir, ent->d_name );
        if ( sv_dir_exists ( sub ) && find_image_in_dir ( sub, preferred, pref_cnt, out_path, cap ) )
        {
            found = true;
        }
    }
    closedir ( d );
    return found;
}

static bool find_steam_root_poster ( const char* steam_root, const char* steam_id, char* out_path, size_t cap )
{
    if ( !steam_root || !steam_root[ 0 ] || !is_valid_steam_id ( steam_id ) )
        return false;

    char lib_dir[ SV_MAX_PATH ];
    sv_path_join ( lib_dir, sizeof ( lib_dir ), steam_root, "appcache/librarycache" );
    if ( !sv_dir_exists ( lib_dir ) )
        return false;

    // 1. Direct flat files: <appid>_library_600x900.{jpg,png}
    static const char* const direct_exts[] = { "jpg", "png" };
    for ( size_t i = 0; i < sizeof ( direct_exts ) / sizeof ( direct_exts[ 0 ] ); ++i )
    {
        char fname[ 96 ], cand[ SV_MAX_PATH ];
        snprintf ( fname, sizeof ( fname ), "%s_library_600x900.%s", steam_id, direct_exts[ i ] );
        sv_path_join ( cand, sizeof ( cand ), lib_dir, fname );
        if ( non_empty_file_exists ( cand ) )
        {
            sv_strlcpy ( out_path, cand, cap );
            return true;
        }
    }

    // 2. Per-app directory: <appid>/library_600x900.* or <appid>/<hash>/library_600x900.*
    static const char* const portraits[] = {
        "library_600x900.jpg",
        "library_600x900.png",
        "library_600x900_2x.jpg",
        "library_600x900_schinese.jpg",
        "library_600x900_tchinese.jpg",
        "library_capsule.jpg",
        "library_capsule_2x.jpg",
        "library_capsule_schinese.jpg",
        "library_capsule_tchinese.jpg",
    };
    static const char* const headers[] = {
        "header.jpg",
        "header_schinese.jpg",
        "library_header.jpg",
        "capsule_616x353.jpg",
    };

    char app_dir[ SV_MAX_PATH ];
    sv_path_join ( app_dir, sizeof ( app_dir ), lib_dir, steam_id );
    if ( sv_dir_exists ( app_dir ) )
    {
        size_t p_cnt = sizeof ( portraits ) / sizeof ( portraits[ 0 ] );
        size_t h_cnt = sizeof ( headers ) / sizeof ( headers[ 0 ] );
        if ( find_image_in_dir ( app_dir, portraits, p_cnt, out_path, cap ) )
            return true;
        if ( find_image_in_subdirs ( app_dir, portraits, p_cnt, out_path, cap ) )
            return true;
        if ( find_image_in_dir ( app_dir, headers, h_cnt, out_path, cap ) )
            return true;
        if ( find_image_in_subdirs ( app_dir, headers, h_cnt, out_path, cap ) )
            return true;
    }

    // 3. Flat header fallback
    char hdr_name[ 96 ], hdr_cand[ SV_MAX_PATH ];
    snprintf ( hdr_name, sizeof ( hdr_name ), "%s_header.jpg", steam_id );
    sv_path_join ( hdr_cand, sizeof ( hdr_cand ), lib_dir, hdr_name );
    if ( non_empty_file_exists ( hdr_cand ) )
    {
        sv_strlcpy ( out_path, hdr_cand, cap );
        return true;
    }
    return false;
}

bool sv_poster_find_local (
    const SvGameEntry*    entry,
    const SvLauncherInfo* launcher,
    const SvConfig*       cfg,
    char*                 out_path,
    size_t                cap
)
{
    if ( !entry || !out_path || cap == 0 )
        return false;
    out_path[ 0 ] = '\0';

    // 1. Explicit poster path on entry
    if ( entry->poster_path[ 0 ] && non_empty_file_exists ( entry->poster_path ) )
    {
        sv_strlcpy ( out_path, entry->poster_path, cap );
        return true;
    }

    // 2. XDG cache: ~/.cache/GameSaver/posters/<appid>.jpg (preferred), <game_id>.*, steam_<appid>.*
    char cache_dir[ SV_MAX_PATH ], base[ SV_MAX_PATH ], sid_clean[ SV_MAX_ID ];
    sv_poster_cache_dir ( cache_dir, sizeof ( cache_dir ) );

    if ( is_valid_steam_id ( entry->steam_id ) )
    {
        sv_path_join ( base, sizeof ( base ), cache_dir, entry->steam_id );
        if ( try_image_exts ( base, out_path, cap ) )
            return true;

        char steam_key[ 64 ];
        snprintf ( steam_key, sizeof ( steam_key ), "steam_%s", entry->steam_id );
        sv_path_join ( base, sizeof ( base ), cache_dir, steam_key );
        if ( try_image_exts ( base, out_path, cap ) )
            return true;
    }

    sanitize_id_local ( entry->id, sid_clean, sizeof ( sid_clean ) );
    if ( sid_clean[ 0 ] )
    {
        sv_path_join ( base, sizeof ( base ), cache_dir, sid_clean );
        if ( try_image_exts ( base, out_path, cap ) )
            return true;
    }

    // 3. Per-game backup directory poster
    if ( cfg && cfg->backup_dir[ 0 ] && sid_clean[ 0 ] )
    {
        char bdir[ SV_MAX_PATH ];
        sv_path_join ( bdir, sizeof ( bdir ), cfg->backup_dir, sid_clean );
        sv_path_join ( base, sizeof ( base ), bdir, "poster" );
        if ( try_image_exts ( base, out_path, cap ) )
            return true;
    }

    // 4. Local Steam librarycache 600x900 across all detected Steam roots
    if ( launcher && is_valid_steam_id ( entry->steam_id ) )
    {
        for ( size_t i = 0; i < launcher->steam_roots.count; ++i )
        {
            if ( find_steam_root_poster ( launcher->steam_roots.items[ i ], entry->steam_id, out_path, cap ) )
            {
                return true;
            }
        }
        if ( launcher->steam_path[ 0 ]
             && find_steam_root_poster ( launcher->steam_path, entry->steam_id, out_path, cap ) )
        {
            return true;
        }
    }

    // 5. Game install folder local poster/cover image
    if ( entry->install_path[ 0 ] && sv_dir_exists ( entry->install_path ) )
    {
        static const char* const names[] = { "poster", "cover", "boxart", "banner" };
        for ( size_t i = 0; i < sizeof ( names ) / sizeof ( names[ 0 ] ); ++i )
        {
            sv_path_join ( base, sizeof ( base ), entry->install_path, names[ i ] );
            if ( try_image_exts ( base, out_path, cap ) )
                return true;
        }
    }
    return false;
}

bool sv_poster_fetch_steam ( const char* steam_id, char* out_path, size_t cap )
{
    if ( !is_valid_steam_id ( steam_id ) || !out_path || cap == 0 )
        return false;
    out_path[ 0 ] = '\0';

    char cache_dir[ SV_MAX_PATH ], base[ SV_MAX_PATH ], dest[ SV_MAX_PATH ];
    sv_poster_cache_dir ( cache_dir, sizeof ( cache_dir ) );
    sv_path_join ( base, sizeof ( base ), cache_dir, steam_id );
    if ( try_image_exts ( base, out_path, cap ) )
    {
        if ( is_valid_downloaded_image ( out_path ) )
            return true;
        unlink ( out_path );
        out_path[ 0 ] = '\0';
    }

    char curl_exe[ SV_MAX_PATH ];
    if ( !sv_which_exe ( "curl", curl_exe, sizeof ( curl_exe ) ) )
        return false;

    char fname[ 32 ];
    snprintf ( fname, sizeof ( fname ), "%s.jpg", steam_id );
    sv_path_join ( dest, sizeof ( dest ), cache_dir, fname );
    char tmp[ SV_MAX_PATH + 32 ];
    snprintf ( tmp, sizeof ( tmp ), "%s.tmp.%d", dest, (int) getpid () );

    static const char* const url_fmts[] = {
        "https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/%s/library_600x900_2x.jpg",
        "https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/%s/library_600x900.jpg",
        "https://cdn.cloudflare.steamstatic.com/steam/apps/%s/library_600x900.jpg",
        "https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/%s/header.jpg",
    };

    for ( size_t i = 0; i < sizeof ( url_fmts ) / sizeof ( url_fmts[ 0 ] ); ++i )
    {
        char url[ 512 ], out_buf[ 256 ];
        snprintf ( url, sizeof ( url ), url_fmts[ i ], steam_id );
        const char* const argv[] =
            { curl_exe, "-fsSL", "--connect-timeout", "3", "--max-time", "10", "-o", tmp, url, nullptr };
        int rc = sv_exec_capture ( argv, out_buf, sizeof ( out_buf ), 12000 );
        if ( rc == 0 && is_valid_downloaded_image ( tmp ) )
        {
            if ( rename ( tmp, dest ) == 0 )
            {
                sv_strlcpy ( out_path, dest, cap );
                SV_LOG_INFO ( "poster", "Cached Steam poster for %s -> %s", steam_id, dest );
                return true;
            }
        }
        unlink ( tmp );
    }
    return false;
}

typedef struct PosterAsyncCtx
{
    char            steam_id[ 32 ];
    SvPosterFetchCb cb;
    void*           user_ctx;
} PosterAsyncCtx;

static void* poster_fetch_worker ( void* param )
{
    PosterAsyncCtx* ctx                 = (PosterAsyncCtx*) param;
    char            path[ SV_MAX_PATH ] = "";
    bool            ok                  = sv_poster_fetch_steam ( ctx->steam_id, path, sizeof ( path ) );
    if ( ctx->cb )
        ctx->cb ( ctx->user_ctx, ctx->steam_id, ok ? path : "", ok );
    free ( ctx );
    return nullptr;
}

bool sv_poster_fetch_steam_async ( const char* steam_id, SvPosterFetchCb cb, void* ctx )
{
    if ( !is_valid_steam_id ( steam_id ) )
        return false;
    PosterAsyncCtx* job = (PosterAsyncCtx*) calloc ( 1, sizeof ( PosterAsyncCtx ) );
    if ( !job )
        return false;
    sv_strlcpy ( job->steam_id, steam_id, sizeof ( job->steam_id ) );
    job->cb       = cb;
    job->user_ctx = ctx;

    pthread_t      th;
    pthread_attr_t attr;
    pthread_attr_init ( &attr );
    pthread_attr_setdetachstate ( &attr, PTHREAD_CREATE_DETACHED );
    int rc = pthread_create ( &th, &attr, poster_fetch_worker, job );
    pthread_attr_destroy ( &attr );
    if ( rc != 0 )
    {
        free ( job );
        return false;
    }
    return true;
}
