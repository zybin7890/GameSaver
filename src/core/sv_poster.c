#include "sv_poster.h"

#include "cJSON.h"
#include "sv_http.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static bool is_valid_image_file ( const char* path )
{
    FILE*    fp = nullptr;
    wchar_t* wp = sv_utf8_to_wide ( path );
    if ( !wp )
        return false;
    fp = _wfopen ( wp, L"rb" );
    free ( wp );
    if ( !fp )
        return false;
    uint8_t hdr[ 12 ] = { 0 };
    size_t  n         = fread ( hdr, 1, sizeof ( hdr ), fp );
    fseek ( fp, 0, SEEK_END );
    long sz = ftell ( fp );
    fclose ( fp );
    // Steam returns 1.4-4.6 KB solid-gray placeholder JPEGs for missing capsules; real posters are > 5 KB.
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

// Lightweight JPEG/PNG header dimension parser so stale landscape (e.g. 460x215) cached
// posters can be upgraded automatically to official 600x900 portraits without losing fallback.
static bool read_image_dimensions ( const char* path, int* out_w, int* out_h )
{
    if ( !path || !out_w || !out_h )
        return false;
    *out_w      = 0;
    *out_h      = 0;
    wchar_t* wp = sv_utf8_to_wide ( path );
    if ( !wp )
        return false;
    FILE* fp = _wfopen ( wp, L"rb" );
    free ( wp );
    if ( !fp )
        return false;

    uint8_t buf[ 32 ] = { 0 };
    size_t  n         = fread ( buf, 1, sizeof ( buf ), fp );
    if ( n >= 24 && buf[ 0 ] == 0x89 && buf[ 1 ] == 0x50 && buf[ 2 ] == 0x4E && buf[ 3 ] == 0x47 )
    {
        // PNG IHDR width/height at offsets 16..23 (big-endian)
        *out_w = (int) ( ( (uint32_t) buf[ 16 ] << 24 ) | ( (uint32_t) buf[ 17 ] << 16 ) | ( (uint32_t) buf[ 18 ] << 8 )
                         | buf[ 19 ] );
        *out_h = (int) ( ( (uint32_t) buf[ 20 ] << 24 ) | ( (uint32_t) buf[ 21 ] << 16 ) | ( (uint32_t) buf[ 22 ] << 8 )
                         | buf[ 23 ] );
        fclose ( fp );
        return ( *out_w > 0 && *out_h > 0 );
    }
    if ( n >= 4 && buf[ 0 ] == 0xFF && buf[ 1 ] == 0xD8 )
    {
        // JPEG: scan markers for SOF0..SOF3/SOF5..SOF7/SOF9..SOF11/SOF13..SOF15
        fseek ( fp, 2, SEEK_SET );
        for ( int iter = 0; iter < 128; ++iter )
        {
            int b = fgetc ( fp );
            while ( b == 0xFF )
                b = fgetc ( fp );
            if ( b == EOF || b == 0xD9 || b == 0xDA )
                break;
            if ( b == 0x01 || ( b >= 0xD0 && b <= 0xD8 ) )
                continue;
            uint8_t lb[ 2 ];
            if ( fread ( lb, 1, 2, fp ) != 2 )
                break;
            int seg_len = ( (int) lb[ 0 ] << 8 ) | lb[ 1 ];
            if ( seg_len < 2 )
                break;
            bool is_sof = ( b >= 0xC0 && b <= 0xCF && b != 0xC4 && b != 0xC8 && b != 0xCC );
            if ( is_sof && seg_len >= 7 )
            {
                uint8_t sof[ 5 ];
                if ( fread ( sof, 1, 5, fp ) == 5 )
                {
                    *out_h = ( (int) sof[ 1 ] << 8 ) | sof[ 2 ];
                    *out_w = ( (int) sof[ 3 ] << 8 ) | sof[ 4 ];
                    fclose ( fp );
                    return ( *out_w > 0 && *out_h > 0 );
                }
                break;
            }
            if ( fseek ( fp, seg_len - 2, SEEK_CUR ) != 0 )
                break;
        }
    }
    fclose ( fp );
    return false;
}

static bool is_landscape_image_file ( const char* path )
{
    int w = 0, h = 0;
    if ( !read_image_dimensions ( path, &w, &h ) )
        return false;
    return w > 0 && h > 0 && ( w * 100 > h * 115 );
}

void sv_poster_cache_dir ( char* out, size_t cap )
{
    char appdata[ SV_MAX_PATH ];
    sv_get_appdata_dir ( appdata, sizeof ( appdata ) );
    sv_path_join ( out, cap, appdata, "posters" );
    sv_ensure_dir ( out );
}

static bool try_image_exts ( const char* base_no_ext, char* out_path, size_t cap )
{
    static const char* const exts[] = { ".jpg", ".png", ".jpeg", ".webp", ".bmp" };
    for ( size_t i = 0; i < sizeof ( exts ) / sizeof ( exts[ 0 ] ); ++i )
    {
        char cand[ SV_MAX_PATH ];
        snprintf ( cand, sizeof ( cand ), "%s%s", base_no_ext, exts[ i ] );
        if ( sv_file_exists ( cand ) )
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
    bool               allow_any_img,
    char*              out_path,
    size_t             cap
)
{
    for ( size_t k = 0; k < pref_cnt; ++k )
    {
        char cand[ SV_MAX_PATH ];
        sv_path_join ( cand, sizeof ( cand ), dir, preferred[ k ] );
        if ( sv_file_exists ( cand ) )
        {
            sv_strlcpy ( out_path, cand, cap );
            return true;
        }
    }
    if ( !allow_any_img )
        return false;

    char pat[ SV_MAX_PATH ];
    sv_path_join ( pat, sizeof ( pat ), dir, "*" );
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
        char name[ SV_MAX_NAME ];
        sv_wide_to_utf8_buf ( fd.cFileName, name, sizeof ( name ) );
        size_t nl = strlen ( name );
        if ( nl > 4
             && ( sv_strcasecmp ( name + nl - 4, ".jpg" ) == 0 || sv_strcasecmp ( name + nl - 4, ".png" ) == 0 ) )
        {
            if ( sv_strcasestr ( name, "_blur" ) != nullptr || sv_strcasestr ( name, "logo" ) != nullptr )
            {
                continue;
            }
            uint64_t fsz = ( (uint64_t) fd.nFileSizeHigh << 32 ) | fd.nFileSizeLow;
            if ( fsz > 4096 )
            {
                sv_path_join ( out_path, cap, dir, name );
                found = true;
                break;
            }
        }
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );
    return found;
}

static bool find_image_in_subdirs (
    const char*        parent_dir,
    const char* const* preferred,
    size_t             pref_cnt,
    bool               allow_any_img,
    char*              out_path,
    size_t             cap
)
{
    char search_pat[ SV_MAX_PATH + 8 ];
    snprintf ( search_pat, sizeof ( search_pat ), "%s\\*", parent_dir );
    wchar_t* wp = sv_utf8_to_wide ( search_pat );
    if ( !wp )
        return false;
    WIN32_FIND_DATAW fd;
    HANDLE           hf = FindFirstFileW ( wp, &fd );
    free ( wp );
    if ( hf == INVALID_HANDLE_VALUE )
        return false;
    bool found = false;
    do
    {
        if ( !( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) )
            continue;
        if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
            continue;
        char sub_name[ SV_MAX_NAME ], sub_dir[ SV_MAX_PATH ];
        sv_wide_to_utf8_buf ( fd.cFileName, sub_name, sizeof ( sub_name ) );
        sv_path_join ( sub_dir, sizeof ( sub_dir ), parent_dir, sub_name );
        if ( find_image_in_dir ( sub_dir, preferred, pref_cnt, allow_any_img, out_path, cap ) )
        {
            found = true;
            break;
        }
    }
    while ( FindNextFileW ( hf, &fd ) );
    FindClose ( hf );
    return found;
}

static bool find_steam_library_cache_poster ( const char* steam_path, const char* steam_id, char* out_path, size_t cap )
{
    if ( !steam_path || !steam_path[ 0 ] || !steam_id || !steam_id[ 0 ] )
        return false;

    char lib_dir[ SV_MAX_PATH ];
    sv_path_join ( lib_dir, sizeof ( lib_dir ), steam_path, "appcache\\librarycache" );
    if ( !sv_dir_exists ( lib_dir ) )
        return false;

    static const char* const direct_patterns[] = {
        "%s\\%s_library_600x900.jpg",
        "%s\\%s_library_600x900.png",
        "%s\\%s\\library_600x900_schinese.jpg",
        "%s\\%s\\library_600x900_tchinese.jpg",
        "%s\\%s\\library_600x900.jpg",
        "%s\\%s\\library_600x900_2x.jpg",
        "%s\\%s\\library_600x900.png",
        "%s\\%s\\library_capsule_schinese.jpg",
        "%s\\%s\\library_capsule_tchinese.jpg",
        "%s\\%s\\library_capsule_schinese_2x.jpg",
        "%s\\%s\\library_capsule_tchinese_2x.jpg",
        "%s\\%s\\library_capsule.jpg",
        "%s\\%s\\library_capsule_2x.jpg",
    };
    for ( size_t i = 0; i < sizeof ( direct_patterns ) / sizeof ( direct_patterns[ 0 ] ); ++i )
    {
        char cand[ SV_MAX_PATH ];
        snprintf ( cand, sizeof ( cand ), direct_patterns[ i ], lib_dir, steam_id );
        if ( sv_file_exists ( cand ) )
        {
            sv_strlcpy ( out_path, cand, cap );
            return true;
        }
    }

    static const char* const sub_covers[] = {
        "library_600x900_schinese.jpg",
        "library_600x900_tchinese.jpg",
        "library_600x900.jpg",
        "library_600x900_2x.jpg",
        "library_600x900.png",
        "library_capsule_schinese.jpg",
        "library_capsule_tchinese.jpg",
        "library_capsule_schinese_2x.jpg",
        "library_capsule_tchinese_2x.jpg",
        "library_capsule.jpg",
        "library_capsule_2x.jpg",
    };
    static const char* const sub_headers[] = {
        "header_schinese.jpg",
        "header.jpg",
        "library_header_schinese.jpg",
        "library_header_tchinese.jpg",
        "library_header.jpg",
        "capsule_616x353.jpg",
    };

    char app_sub[ SV_MAX_PATH ];
    sv_path_join ( app_sub, sizeof ( app_sub ), lib_dir, steam_id );
    if ( sv_dir_exists ( app_sub ) )
    {
        size_t cover_cnt = sizeof ( sub_covers ) / sizeof ( sub_covers[ 0 ] );
        size_t hdr_cnt   = sizeof ( sub_headers ) / sizeof ( sub_headers[ 0 ] );
        if ( find_image_in_subdirs ( app_sub, sub_covers, cover_cnt, false, out_path, cap ) )
            return true;
        if ( find_image_in_dir ( app_sub, sub_headers, hdr_cnt, false, out_path, cap ) )
            return true;
        if ( find_image_in_subdirs ( app_sub, sub_headers, hdr_cnt, false, out_path, cap ) )
            return true;
        if ( find_image_in_dir ( app_sub, nullptr, 0, true, out_path, cap ) )
            return true;
        if ( find_image_in_subdirs ( app_sub, nullptr, 0, true, out_path, cap ) )
            return true;
    }

    static const char* const header_patterns[] = {
        "%s\\%s_header.jpg",
    };
    for ( size_t i = 0; i < sizeof ( header_patterns ) / sizeof ( header_patterns[ 0 ] ); ++i )
    {
        char cand[ SV_MAX_PATH + 64 ];
        snprintf ( cand, sizeof ( cand ), header_patterns[ i ], lib_dir, steam_id );
        if ( sv_file_exists ( cand ) )
        {
            sv_strlcpy ( out_path, cand, cap );
            return true;
        }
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

    if ( entry->poster_path[ 0 ] && sv_file_exists ( entry->poster_path ) )
    {
        sv_strlcpy ( out_path, entry->poster_path, cap );
        return true;
    }

    char cache_dir[ SV_MAX_PATH ], sid_clean[ SV_MAX_ID ], base[ SV_MAX_PATH ];
    sv_poster_cache_dir ( cache_dir, sizeof ( cache_dir ) );
    sanitize_id_local ( entry->id, sid_clean, sizeof ( sid_clean ) );
    if ( sid_clean[ 0 ] )
    {
        sv_path_join ( base, sizeof ( base ), cache_dir, sid_clean );
        if ( try_image_exts ( base, out_path, cap ) )
        {
            if ( is_valid_image_file ( out_path ) )
                return true;
            DeleteFileA ( out_path );
            out_path[ 0 ] = '\0';
        }
    }
    if ( entry->steam_id[ 0 ] )
    {
        char steam_key[ 64 ];
        snprintf ( steam_key, sizeof ( steam_key ), "steam_%s", entry->steam_id );
        sv_path_join ( base, sizeof ( base ), cache_dir, steam_key );
        if ( try_image_exts ( base, out_path, cap ) )
        {
            if ( is_valid_image_file ( out_path ) )
                return true;
            DeleteFileA ( out_path );
            out_path[ 0 ] = '\0';
        }
    }

    if ( cfg && cfg->backup_dir[ 0 ] && sid_clean[ 0 ] )
    {
        char bdir[ SV_MAX_PATH ];
        sv_path_join ( bdir, sizeof ( bdir ), cfg->backup_dir, sid_clean );
        sv_path_join ( base, sizeof ( base ), bdir, "poster" );
        if ( try_image_exts ( base, out_path, cap ) )
            return true;
    }

    if ( launcher && launcher->steam_path[ 0 ] && entry->steam_id[ 0 ] )
    {
        if ( find_steam_library_cache_poster ( launcher->steam_path, entry->steam_id, out_path, cap ) )
        {
            return true;
        }
    }

    if ( entry->install_path[ 0 ] && sv_dir_exists ( entry->install_path ) )
    {
        static const char* const names[] = { "poster", "cover", "boxart", "banner", "logo", "icon" };
        for ( size_t i = 0; i < sizeof ( names ) / sizeof ( names[ 0 ] ); ++i )
        {
            sv_path_join ( base, sizeof ( base ), entry->install_path, names[ i ] );
            if ( try_image_exts ( base, out_path, cap ) )
                return true;
        }
    }
    return false;
}

static bool try_download_url_checked ( const char* url, const char* dest_path )
{
    if ( !url || !url[ 0 ] || !dest_path )
        return false;
    int  status     = 0;
    char err[ 128 ] = "";
    if ( sv_http_download_to_file ( url, nullptr, 0, dest_path, &status, err, sizeof ( err ) ) && status == 200 )
    {
        if ( is_valid_image_file ( dest_path ) )
        {
            return true;
        }
    }
    DeleteFileA ( dest_path );
    return false;
}

static void build_steam_asset_url ( const char* steam_id, const char* fmt, const char* filename, char* out, size_t cap )
{
    out[ 0 ] = '\0';
    if ( !filename || !filename[ 0 ] )
        return;
    const char* ph = fmt ? strstr ( fmt, "${FILENAME}" ) : nullptr;
    if ( ph )
    {
        size_t pre_len = (size_t) ( ph - fmt );
        snprintf (
            out,
            cap,
            "https://shared.akamai.steamstatic.com/store_item_assets/%.*s%s%s",
            (int) pre_len,
            fmt,
            filename,
            ph + 11
        );
    }
    else
    {
        snprintf (
            out,
            cap,
            "https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/%s/%s",
            steam_id,
            filename
        );
    }
}

static bool download_steam_store_browse_portrait ( const char* steam_id, const char* dest_path )
{
    char url[ 512 ];
    snprintf (
        url,
        sizeof ( url ),
        "https://api.steampowered.com/IStoreBrowseService/GetItems/v1/?input_json="
        "%%7B%%22ids%%22%%3A%%5B%%7B%%22appid%%22%%3A%s%%7D%%5D%%2C"
        "%%22context%%22%%3A%%7B%%22language%%22%%3A%%22schinese%%22%%2C%%22country_code%%22%%3A%%22CN%%22%%7D%%2C"
        "%%22data_request%%22%%3A%%7B%%22include_assets%%22%%3Atrue%%7D%%7D",
        steam_id
    );
    SvHttpResponse resp;
    if ( !sv_http_request ( "GET", url, nullptr, 0, nullptr, 0, &resp ) )
    {
        sv_http_response_free ( &resp );
        return false;
    }
    char fmt[ 256 ] = "", cap2x[ 256 ] = "", cap1x[ 256 ] = "";
    if ( resp.status_code == 200 && resp.body )
    {
        cJSON* j = cJSON_Parse ( resp.body );
        if ( j )
        {
            const cJSON* r      = cJSON_GetObjectItemCaseSensitive ( j, "response" );
            const cJSON* items  = r ? cJSON_GetObjectItemCaseSensitive ( r, "store_items" ) : nullptr;
            const cJSON* item   = cJSON_GetArrayItem ( items, 0 );
            const cJSON* assets = item ? cJSON_GetObjectItemCaseSensitive ( item, "assets" ) : nullptr;
            if ( assets )
            {
                const cJSON* af = cJSON_GetObjectItemCaseSensitive ( assets, "asset_url_format" );
                const cJSON* c2 = cJSON_GetObjectItemCaseSensitive ( assets, "library_capsule_2x" );
                const cJSON* c1 = cJSON_GetObjectItemCaseSensitive ( assets, "library_capsule" );
                if ( cJSON_IsString ( af ) && af->valuestring )
                    sv_strlcpy ( fmt, af->valuestring, sizeof ( fmt ) );
                if ( cJSON_IsString ( c2 ) && c2->valuestring )
                    sv_strlcpy ( cap2x, c2->valuestring, sizeof ( cap2x ) );
                if ( cJSON_IsString ( c1 ) && c1->valuestring )
                    sv_strlcpy ( cap1x, c1->valuestring, sizeof ( cap1x ) );
            }
            cJSON_Delete ( j );
        }
    }
    sv_http_response_free ( &resp );

    char asset_url[ 768 ];
    if ( cap2x[ 0 ] )
    {
        build_steam_asset_url ( steam_id, fmt, cap2x, asset_url, sizeof ( asset_url ) );
        if ( try_download_url_checked ( asset_url, dest_path ) )
            return true;
    }
    if ( cap1x[ 0 ] )
    {
        build_steam_asset_url ( steam_id, fmt, cap1x, asset_url, sizeof ( asset_url ) );
        if ( try_download_url_checked ( asset_url, dest_path ) )
            return true;
    }
    return false;
}

static bool download_steam_appdetails_image ( const char* steam_id, const char* dest_path )
{
    char url[ 256 ];
    snprintf ( url, sizeof ( url ), "https://store.steampowered.com/api/appdetails?appids=%s&l=schinese", steam_id );
    SvHttpResponse resp;
    if ( !sv_http_request ( "GET", url, nullptr, 0, nullptr, 0, &resp ) )
    {
        sv_http_response_free ( &resp );
        return false;
    }
    char hdr_img[ 512 ] = "", cap_img[ 512 ] = "";
    if ( resp.status_code == 200 && resp.body )
    {
        cJSON* j = cJSON_Parse ( resp.body );
        if ( j )
        {
            const cJSON* app  = cJSON_GetObjectItemCaseSensitive ( j, steam_id );
            const cJSON* succ = cJSON_GetObjectItemCaseSensitive ( app, "success" );
            const cJSON* data = cJSON_GetObjectItemCaseSensitive ( app, "data" );
            if ( cJSON_IsTrue ( succ ) && data )
            {
                const cJSON* hi = cJSON_GetObjectItemCaseSensitive ( data, "header_image" );
                const cJSON* ci = cJSON_GetObjectItemCaseSensitive ( data, "capsule_image" );
                if ( cJSON_IsString ( hi ) && hi->valuestring )
                    sv_strlcpy ( hdr_img, hi->valuestring, sizeof ( hdr_img ) );
                if ( cJSON_IsString ( ci ) && ci->valuestring )
                    sv_strlcpy ( cap_img, ci->valuestring, sizeof ( cap_img ) );
            }
            cJSON_Delete ( j );
        }
    }
    sv_http_response_free ( &resp );

    if ( hdr_img[ 0 ] && try_download_url_checked ( hdr_img, dest_path ) )
        return true;
    if ( cap_img[ 0 ] && try_download_url_checked ( cap_img, dest_path ) )
        return true;
    return false;
}

static bool download_steam_portrait_only ( const char* steam_id, const char* dest_path )
{
    if ( !steam_id || !steam_id[ 0 ] || !dest_path )
        return false;
    for ( size_t i = 0; steam_id[ i ]; ++i )
    {
        if ( steam_id[ i ] < '0' || steam_id[ i ] > '9' )
            return false;
    }
    // Prefer IStoreBrowseService first: returns localized schinese 600x900 portraits and modern content-hashed URLs.
    if ( download_steam_store_browse_portrait ( steam_id, dest_path ) )
    {
        return true;
    }

    static const char* const portrait_urls[] = {
        "https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/%s/library_600x900_2x.jpg",
        "https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/%s/library_600x900.jpg",
    };
    for ( size_t i = 0; i < sizeof ( portrait_urls ) / sizeof ( portrait_urls[ 0 ] ); ++i )
    {
        char url[ 512 ];
        snprintf ( url, sizeof ( url ), portrait_urls[ i ], steam_id );
        if ( try_download_url_checked ( url, dest_path ) )
            return true;
    }

    char legacy_url[ 512 ];
    snprintf (
        legacy_url,
        sizeof ( legacy_url ),
        "https://cdn.cloudflare.steamstatic.com/steam/apps/%s/library_600x900.jpg",
        steam_id
    );
    if ( try_download_url_checked ( legacy_url, dest_path ) )
        return true;
    return false;
}

static bool download_steam_to_path ( const char* steam_id, const char* dest_path )
{
    if ( download_steam_portrait_only ( steam_id, dest_path ) )
    {
        return true;
    }

    // Fallback: appdetails API (header_image / capsule_image)
    if ( download_steam_appdetails_image ( steam_id, dest_path ) )
    {
        return true;
    }

    static const char* const fallback_urls[] = {
        "https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/%s/capsule_616x353.jpg",
        "https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/%s/header.jpg",
        "https://cdn.cloudflare.steamstatic.com/steam/apps/%s/header.jpg",
    };
    for ( size_t i = 0; i < sizeof ( fallback_urls ) / sizeof ( fallback_urls[ 0 ] ); ++i )
    {
        char url[ 512 ];
        snprintf ( url, sizeof ( url ), fallback_urls[ i ], steam_id );
        if ( try_download_url_checked ( url, dest_path ) )
            return true;
    }
    return false;
}

bool sv_poster_download_steam ( const char* steam_id, char* out_path, size_t cap )
{
    if ( !steam_id || !steam_id[ 0 ] || !out_path || cap == 0 )
        return false;
    char cache_dir[ SV_MAX_PATH ], fname[ 64 ], dest[ SV_MAX_PATH ];
    sv_poster_cache_dir ( cache_dir, sizeof ( cache_dir ) );
    snprintf ( fname, sizeof ( fname ), "steam_%s.jpg", steam_id );
    sv_path_join ( dest, sizeof ( dest ), cache_dir, fname );
    if ( sv_file_exists ( dest ) )
    {
        if ( is_valid_image_file ( dest ) )
        {
            if ( is_landscape_image_file ( dest ) )
            {
                char tmp_dest[ SV_MAX_PATH + 32 ];
                snprintf ( tmp_dest, sizeof ( tmp_dest ), "%s.portrait.tmp", dest );
                if ( download_steam_portrait_only ( steam_id, tmp_dest ) && !is_landscape_image_file ( tmp_dest ) )
                {
                    wchar_t* wsrc = sv_utf8_to_wide ( tmp_dest );
                    wchar_t* wdst = sv_utf8_to_wide ( dest );
                    if ( wsrc && wdst )
                    {
                        MoveFileExW ( wsrc, wdst, MOVEFILE_REPLACE_EXISTING );
                    }
                    free ( wsrc );
                    free ( wdst );
                }
                DeleteFileA ( tmp_dest );
            }
            sv_strlcpy ( out_path, dest, cap );
            return true;
        }
        DeleteFileA ( dest );
    }
    if ( download_steam_to_path ( steam_id, dest ) )
    {
        sv_strlcpy ( out_path, dest, cap );
        return true;
    }
    return false;
}

static bool search_steam_store_term ( const char* term, const char* dest )
{
    if ( !term || !term[ 0 ] )
        return false;
    char enc_title[ 512 ], url[ 768 ];
    sv_url_encode ( term, enc_title, sizeof ( enc_title ) );
    snprintf (
        url,
        sizeof ( url ),
        "https://store.steampowered.com/api/storesearch/?term=%s&l=schinese&cc=CN",
        enc_title
    );

    SvHttpResponse resp;
    if ( !sv_http_request ( "GET", url, nullptr, 0, nullptr, 0, &resp ) )
    {
        sv_http_response_free ( &resp );
        return false;
    }
    char found_appid[ 32 ] = "";
    char tiny_img[ 512 ]   = "";
    if ( resp.status_code == 200 && resp.body )
    {
        cJSON* j = cJSON_Parse ( resp.body );
        if ( j )
        {
            const cJSON* items = cJSON_GetObjectItemCaseSensitive ( j, "items" );
            const cJSON* first = cJSON_GetArrayItem ( items, 0 );
            if ( first )
            {
                const cJSON* id_obj = cJSON_GetObjectItemCaseSensitive ( first, "id" );
                const cJSON* ti_obj = cJSON_GetObjectItemCaseSensitive ( first, "tiny_image" );
                if ( cJSON_IsNumber ( id_obj ) )
                {
                    snprintf ( found_appid, sizeof ( found_appid ), "%llu", (unsigned long long) id_obj->valuedouble );
                }
                if ( cJSON_IsString ( ti_obj ) && ti_obj->valuestring )
                {
                    sv_strlcpy ( tiny_img, ti_obj->valuestring, sizeof ( tiny_img ) );
                }
            }
            cJSON_Delete ( j );
        }
    }
    sv_http_response_free ( &resp );

    if ( found_appid[ 0 ] && download_steam_to_path ( found_appid, dest ) )
        return true;
    if ( tiny_img[ 0 ] && try_download_url_checked ( tiny_img, dest ) )
        return true;
    return false;
}

static void clean_search_title ( const char* src, char* out, size_t cap )
{
    size_t w = 0;
    for ( size_t i = 0; src[ i ] && w + 1 < cap; ++i )
    {
        unsigned char c = (unsigned char) src[ i ];
        // Skip UTF-8 ™ (E2 84 A2) / ® (C2 AE) / © (C2 A9)
        if ( c == 0xE2 && (unsigned char) src[ i + 1 ] == 0x84 && (unsigned char) src[ i + 2 ] == 0xA2 )
        {
            i += 2;
            continue;
        }
        if ( c == 0xC2 && ( (unsigned char) src[ i + 1 ] == 0xAE || (unsigned char) src[ i + 1 ] == 0xA9 ) )
        {
            i += 1;
            continue;
        }
        out[ w++ ] = src[ i ];
    }
    while ( w > 0 && out[ w - 1 ] == ' ' )
        --w;
    out[ w ] = '\0';
}

bool sv_poster_download_by_title ( const char* game_id, const char* title, char* out_path, size_t cap )
{
    if ( !game_id || !game_id[ 0 ] || !title || !title[ 0 ] || !out_path || cap == 0 )
        return false;
    char cache_dir[ SV_MAX_PATH ], sid_clean[ SV_MAX_ID ], fname[ SV_MAX_ID + 8 ], dest[ SV_MAX_PATH ];
    sv_poster_cache_dir ( cache_dir, sizeof ( cache_dir ) );
    sanitize_id_local ( game_id, sid_clean, sizeof ( sid_clean ) );
    if ( !sid_clean[ 0 ] )
        return false;
    snprintf ( fname, sizeof ( fname ), "%s.jpg", sid_clean );
    sv_path_join ( dest, sizeof ( dest ), cache_dir, fname );
    if ( sv_file_exists ( dest ) )
    {
        if ( is_valid_image_file ( dest ) )
        {
            if ( is_landscape_image_file ( dest ) )
            {
                char tmp_dest[ SV_MAX_PATH + 32 ];
                snprintf ( tmp_dest, sizeof ( tmp_dest ), "%s.portrait.tmp", dest );
                if ( search_steam_store_term ( title, tmp_dest ) && !is_landscape_image_file ( tmp_dest ) )
                {
                    wchar_t* wsrc = sv_utf8_to_wide ( tmp_dest );
                    wchar_t* wdst = sv_utf8_to_wide ( dest );
                    if ( wsrc && wdst )
                    {
                        MoveFileExW ( wsrc, wdst, MOVEFILE_REPLACE_EXISTING );
                    }
                    free ( wsrc );
                    free ( wdst );
                }
                DeleteFileA ( tmp_dest );
            }
            sv_strlcpy ( out_path, dest, cap );
            return true;
        }
        DeleteFileA ( dest );
    }

    if ( search_steam_store_term ( title, dest ) )
    {
        sv_strlcpy ( out_path, dest, cap );
        return true;
    }
    char cleaned[ SV_MAX_NAME ];
    clean_search_title ( title, cleaned, sizeof ( cleaned ) );
    if ( cleaned[ 0 ] && strcmp ( cleaned, title ) != 0 && search_steam_store_term ( cleaned, dest ) )
    {
        sv_strlcpy ( out_path, dest, cap );
        return true;
    }
    char* colon = strchr ( cleaned, ':' );
    if ( colon && ( colon - cleaned ) >= 3 )
    {
        *colon = '\0';
        if ( search_steam_store_term ( cleaned, dest ) )
        {
            sv_strlcpy ( out_path, dest, cap );
            return true;
        }
    }
    return false;
}
