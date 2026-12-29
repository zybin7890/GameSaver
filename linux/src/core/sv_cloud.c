#include "sv_cloud.h"

#include "sv_backup.h"
#include "sv_config.h"
#include "sv_gamedb.h"
#include "sv_log.h"
#include "sv_names.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <expat.h>
#include <fcntl.h>
#include <openssl/evp.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static const uint8_t RCLONE_CRYPT_KEY[ 32 ] = {
    0x9c,
    0x93,
    0x5b,
    0x48,
    0x73,
    0x0a,
    0x55,
    0x4d,
    0x6b,
    0xfd,
    0x7c,
    0x63,
    0xc8,
    0x86,
    0xa9,
    0x2b,
    0xd3,
    0x90,
    0x19,
    0x8e,
    0xb8,
    0x12,
    0x8a,
    0xfb,
    0xf4,
    0xde,
    0x16,
    0x2b,
    0x8b,
    0x95,
    0xf6,
    0x38
};

bool sv_obscure_reveal ( const char* obscured, char* out, size_t out_cap )
{
    if ( !obscured || !obscured[ 0 ] || !out || out_cap == 0 )
        return false;
    out[ 0 ] = '\0';

    size_t len = strlen ( obscured );
    size_t pad = ( 4 - ( len % 4 ) ) % 4;
    char*  b64 = (char*) malloc ( len + pad + 1 );
    if ( !b64 )
        return false;
    for ( size_t i = 0; i < len; ++i )
    {
        char c = obscured[ i ];
        if ( c == '-' )
            c = '+';
        else if ( c == '_' )
            c = '/';
        b64[ i ] = c;
    }
    for ( size_t i = 0; i < pad; ++i )
        b64[ len + i ] = '=';
    b64[ len + pad ] = '\0';

    uint8_t* raw     = nullptr;
    size_t   raw_len = 0;
    bool     dec_ok  = sv_base64_decode ( b64, &raw, &raw_len );
    free ( b64 );
    if ( !dec_ok || !raw || raw_len <= 16 )
    {
        free ( raw );
        return false;
    }
    size_t ct_len = raw_len - 16;
    if ( ct_len >= out_cap )
    {
        sv_secure_zero ( raw, raw_len );
        free ( raw );
        return false;
    }

    EVP_CIPHER_CTX* ctx  = EVP_CIPHER_CTX_new ();
    int             outl = 0, finl = 0;
    bool            ok = ctx && EVP_DecryptInit_ex ( ctx, EVP_aes_256_ctr (), nullptr, RCLONE_CRYPT_KEY, raw ) == 1
                      && EVP_DecryptUpdate ( ctx, (uint8_t*) out, &outl, raw + 16, (int) ct_len ) == 1
                      && EVP_DecryptFinal_ex ( ctx, (uint8_t*) out + outl, &finl ) == 1;
    if ( ctx )
        EVP_CIPHER_CTX_free ( ctx );
    sv_secure_zero ( raw, raw_len );
    free ( raw );
    if ( ok )
        out[ outl + finl ] = '\0';
    else
        out[ 0 ] = '\0';
    return ok;
}

bool sv_obscure_encode ( const char* plain, char* out, size_t out_cap )
{
    if ( !plain || !out || out_cap == 0 )
        return false;
    out[ 0 ]      = '\0';
    size_t   plen = strlen ( plain );
    uint8_t* buf  = (uint8_t*) malloc ( 16 + plen + 16 );
    if ( !buf )
        return false;
    if ( !sv_random_bytes ( buf, 16 ) )
    {
        free ( buf );
        return false;
    }

    EVP_CIPHER_CTX* ctx  = EVP_CIPHER_CTX_new ();
    int             outl = 0, finl = 0;
    bool            ok = ctx && EVP_EncryptInit_ex ( ctx, EVP_aes_256_ctr (), nullptr, RCLONE_CRYPT_KEY, buf ) == 1
                      && EVP_EncryptUpdate ( ctx, buf + 16, &outl, (const uint8_t*) plain, (int) plen ) == 1
                      && EVP_EncryptFinal_ex ( ctx, buf + 16 + outl, &finl ) == 1;
    if ( ctx )
        EVP_CIPHER_CTX_free ( ctx );
    if ( ok )
    {
        char* b64 = sv_base64_encode ( buf, 16 + (size_t) ( outl + finl ), true );
        if ( b64 )
        {
            size_t bl = strlen ( b64 );
            while ( bl > 0 && b64[ bl - 1 ] == '=' )
                b64[ --bl ] = '\0';
            if ( bl < out_cap )
                memcpy ( out, b64, bl + 1 );
            else
                ok = false;
            sv_secure_zero ( b64, bl );
            free ( b64 );
        }
        else
        {
            ok = false;
        }
    }
    sv_secure_zero ( buf, 16 + plen + 16 );
    free ( buf );
    return ok;
}

bool sv_find_rclone_exe ( char* out, size_t cap )
{
    const char* env = getenv ( "GAMESAVER_RCLONE_EXE" );
    if ( env && env[ 0 ] && access ( env, X_OK ) == 0 )
    {
        if ( out )
            sv_strlcpy ( out, env, cap );
        return true;
    }
    return sv_which_exe ( "rclone", out, cap );
}

static bool scan_gvfs_for_prefix ( const char* prefix_sub, char* out_dir, size_t cap )
{
    char rt[ SV_MAX_PATH ];
    sv_get_runtime_dir ( rt, sizeof ( rt ) );
    char gvfs[ SV_MAX_PATH ];
    sv_path_join ( gvfs, sizeof ( gvfs ), rt, "gvfs" );
    DIR* d = opendir ( gvfs );
    if ( !d )
        return false;
    struct dirent* ent;
    bool           found = false;
    while ( ( ent = readdir ( d ) ) != nullptr )
    {
        if ( ent->d_name[ 0 ] == '.' )
            continue;
        if ( sv_strcasestr ( ent->d_name, prefix_sub ) != nullptr )
        {
            char cand[ SV_MAX_PATH ];
            sv_path_join ( cand, sizeof ( cand ), gvfs, ent->d_name );
            if ( sv_dir_exists ( cand ) )
            {
                sv_strlcpy ( out_dir, cand, cap );
                found = true;
                break;
            }
        }
    }
    closedir ( d );
    return found;
}

bool sv_detect_local_gdrive ( char* out_dir, size_t dir_cap, bool* out_app_installed )
{
    if ( out_dir && dir_cap > 0 )
        out_dir[ 0 ] = '\0';
    if ( out_app_installed )
        *out_app_installed = false;

    const char* env = getenv ( "GAMESAVER_GDRIVE_DIR" );
    if ( env && env[ 0 ] && sv_dir_exists ( env ) )
    {
        if ( out_dir )
            sv_strlcpy ( out_dir, env, dir_cap );
        if ( out_app_installed )
            *out_app_installed = true;
        return true;
    }

    char home[ SV_MAX_PATH ];
    sv_get_home_dir ( home, sizeof ( home ) );
    static const char* const rels[] = {
        "GoogleDrive/GameSaver",
        "GoogleDrive",
        "Google Drive/GameSaver",
        "Google Drive",
        "mnt/gdrive",
        "gdrive",
    };
    for ( size_t i = 0; i < sizeof ( rels ) / sizeof ( rels[ 0 ] ); ++i )
    {
        char cand[ SV_MAX_PATH ];
        sv_path_join ( cand, sizeof ( cand ), home, rels[ i ] );
        if ( sv_dir_exists ( cand ) )
        {
            if ( out_dir )
                sv_strlcpy ( out_dir, cand, dir_cap );
            if ( out_app_installed )
                *out_app_installed = true;
            return true;
        }
    }

    char gvfs_cand[ SV_MAX_PATH ] = "";
    if ( scan_gvfs_for_prefix ( "google-drive", gvfs_cand, sizeof ( gvfs_cand ) ) )
    {
        if ( out_dir )
            sv_strlcpy ( out_dir, gvfs_cand, dir_cap );
        if ( out_app_installed )
            *out_app_installed = true;
        return true;
    }
    return false;
}

bool sv_detect_local_onedrive (
    char*  out_dir,
    size_t dir_cap,
    char*  out_email,
    size_t email_cap,
    bool*  out_app_installed
)
{
    if ( out_dir && dir_cap > 0 )
        out_dir[ 0 ] = '\0';
    if ( out_email && email_cap > 0 )
        out_email[ 0 ] = '\0';
    if ( out_app_installed )
        *out_app_installed = false;

    const char* env = getenv ( "GAMESAVER_ONEDRIVE_DIR" );
    if ( env && env[ 0 ] && sv_dir_exists ( env ) )
    {
        if ( out_dir )
            sv_strlcpy ( out_dir, env, dir_cap );
        if ( out_app_installed )
            *out_app_installed = true;
        return true;
    }

    char home[ SV_MAX_PATH ];
    sv_get_home_dir ( home, sizeof ( home ) );
    static const char* const rels[] = {
        "OneDrive/GameSaver",
        "OneDrive",
        "onedrive/GameSaver",
        "onedrive",
        "mnt/onedrive",
    };
    for ( size_t i = 0; i < sizeof ( rels ) / sizeof ( rels[ 0 ] ); ++i )
    {
        char cand[ SV_MAX_PATH ];
        sv_path_join ( cand, sizeof ( cand ), home, rels[ i ] );
        if ( sv_dir_exists ( cand ) )
        {
            if ( out_dir )
                sv_strlcpy ( out_dir, cand, dir_cap );
            if ( out_app_installed )
                *out_app_installed = true;
            return true;
        }
    }

    char gvfs_cand[ SV_MAX_PATH ] = "";
    if ( scan_gvfs_for_prefix ( "onedrive", gvfs_cand, sizeof ( gvfs_cand ) ) )
    {
        if ( out_dir )
            sv_strlcpy ( out_dir, gvfs_cand, dir_cap );
        if ( out_app_installed )
            *out_app_installed = true;
        return true;
    }
    return false;
}

void sv_cloud_auto_resolve_modes ( SvConfig* cfg )
{
    if ( !cfg )
        return;
    if ( !cfg->gdrive.force_api_mode )
    {
        char gd[ SV_MAX_PATH ] = "";
        bool app               = false;
        if ( cfg->gdrive.local_sync_dir[ 0 ] && sv_dir_exists ( cfg->gdrive.local_sync_dir ) )
        {
            cfg->gdrive.use_local_sync = true;
        }
        else if ( !cfg->gdrive.local_sync_dir[ 0 ] && sv_detect_local_gdrive ( gd, sizeof ( gd ), &app ) )
        {
            cfg->gdrive.use_local_sync = true;
            sv_strlcpy ( cfg->gdrive.local_sync_dir, gd, sizeof ( cfg->gdrive.local_sync_dir ) );
        }
    }
    if ( !cfg->onedrive.force_api_mode )
    {
        char od[ SV_MAX_PATH ] = "", em[ 128 ] = "";
        bool app = false;
        if ( cfg->onedrive.local_sync_dir[ 0 ] && sv_dir_exists ( cfg->onedrive.local_sync_dir ) )
        {
            cfg->onedrive.use_local_sync = true;
        }
        else if (
            !cfg->onedrive.local_sync_dir[ 0 ]
            && sv_detect_local_onedrive ( od, sizeof ( od ), em, sizeof ( em ), &app )
        )
        {
            cfg->onedrive.use_local_sync = true;
            sv_strlcpy ( cfg->onedrive.local_sync_dir, od, sizeof ( cfg->onedrive.local_sync_dir ) );
            if ( em[ 0 ] && !cfg->onedrive.account_email[ 0 ] )
                sv_strlcpy ( cfg->onedrive.account_email, em, sizeof ( cfg->onedrive.account_email ) );
        }
    }
}

SvStatus sv_onedrive_bind_local_dir ( SvOAuthCloudConfig* od, const char* dir, char* msg_buf, size_t msg_cap )
{
    if ( !od || !dir || !sv_dir_exists ( dir ) )
    {
        if ( msg_buf )
            sv_strlcpy ( msg_buf, "Directory does not exist.", msg_cap );
        return SV_ERR_NOT_FOUND;
    }
    od->enabled        = true;
    od->use_local_sync = true;
    od->force_api_mode = false;
    sv_strlcpy ( od->local_sync_dir, dir, sizeof ( od->local_sync_dir ) );
    sv_path_normalize ( od->local_sync_dir );
    if ( msg_buf )
        snprintf ( msg_buf, msg_cap, "Bound OneDrive local folder: %s", od->local_sync_dir );
    return SV_OK;
}

SvStatus sv_gdrive_bind_local_dir ( SvOAuthCloudConfig* gd, const char* dir, char* msg_buf, size_t msg_cap )
{
    if ( !gd || !dir || !sv_dir_exists ( dir ) )
    {
        if ( msg_buf )
            sv_strlcpy ( msg_buf, "Directory does not exist.", msg_cap );
        return SV_ERR_NOT_FOUND;
    }
    gd->enabled        = true;
    gd->use_local_sync = true;
    gd->force_api_mode = false;
    sv_strlcpy ( gd->local_sync_dir, dir, sizeof ( gd->local_sync_dir ) );
    sv_path_normalize ( gd->local_sync_dir );
    if ( msg_buf )
        snprintf ( msg_buf, msg_cap, "Bound Google Drive local folder: %s", gd->local_sync_dir );
    return SV_OK;
}

// WebDAV via curl CLI (fork + execvp, no shell)
static void build_webdav_url ( const SvWebDavConfig* wd, const char* rel_path, char* out, size_t cap )
{
    sv_strlcpy ( out, wd->url, cap );
    size_t len = strlen ( out );
    while ( len > 0 && out[ len - 1 ] == '/' )
        out[ --len ] = '\0';
    if ( !rel_path || !rel_path[ 0 ] )
        return;
    while ( *rel_path == '/' )
        ++rel_path;
    if ( *rel_path )
    {
        snprintf ( out + len, cap - len, "/%s", rel_path );
    }
}

static bool has_curl ( char* out, size_t cap )
{
    return sv_which_exe ( "curl", out, cap );
}

static SvStatus webdav_mkcol_parents ( const char* curl_exe, const SvWebDavConfig* wd, const char* rel_path )
{
    char copy[ SV_MAX_PATH ];
    sv_strlcpy ( copy, rel_path, sizeof ( copy ) );
    char* last = strrchr ( copy, '/' );
    if ( !last )
        return SV_OK;
    *last = '\0';

    char userpass[ 512 ];
    snprintf ( userpass, sizeof ( userpass ), "%s:%s", wd->username, wd->password );

    char  acc[ SV_MAX_PATH ] = "";
    char* saveptr            = nullptr;
    for ( char* tok = strtok_r ( copy, "/", &saveptr ); tok; tok = strtok_r ( nullptr, "/", &saveptr ) )
    {
        if ( acc[ 0 ] )
            sv_strlcpy ( acc + strlen ( acc ), "/", sizeof ( acc ) - strlen ( acc ) );
        sv_strlcpy ( acc + strlen ( acc ), tok, sizeof ( acc ) - strlen ( acc ) );
        char url[ 1024 ];
        build_webdav_url ( wd, acc, url, sizeof ( url ) );
        const char* argv[] = {
            curl_exe,
            "-q",
            "--globoff",
            "--proto",
            "=http,https",
            "-s",
            "-o",
            "/dev/null",
            "-X",
            "MKCOL",
            "-u",
            userpass,
            "--connect-timeout",
            "10",
            "--max-time",
            "20",
            url,
            nullptr
        };
        sv_exec_capture ( argv, nullptr, 0, 25000 );
    }
    sv_secure_zero ( userpass, sizeof ( userpass ) );
    return SV_OK;
}

SvStatus sv_webdav_test ( const SvWebDavConfig* wd, char* msg_buf, size_t msg_cap )
{
    if ( !wd || !wd->url[ 0 ] )
    {
        if ( msg_buf )
            sv_strlcpy ( msg_buf, "WebDAV URL is empty.", msg_cap );
        return SV_ERR_INVALID;
    }
    char curl_exe[ SV_MAX_PATH ];
    if ( !has_curl ( curl_exe, sizeof ( curl_exe ) ) )
    {
        if ( msg_buf )
            sv_strlcpy ( msg_buf, "curl binary not found.", msg_cap );
        return SV_ERR_NOT_FOUND;
    }
    char userpass[ 512 ];
    snprintf ( userpass, sizeof ( userpass ), "%s:%s", wd->username, wd->password );
    char        out[ 512 ] = "";
    const char* argv[]     = {
        curl_exe,
        "-q",
        "--globoff",
        "--proto",
        "=http,https",
        "-sS",
        "-o",
        "/dev/null",
        "-w",
        "%{http_code}",
        "-X",
        "PROPFIND",
        "-H",
        "Depth: 0",
        "-u",
        userpass,
        "--connect-timeout",
        "10",
        "--max-time",
        "20",
        wd->url,
        nullptr
    };
    int rc = sv_exec_capture ( argv, out, sizeof ( out ), 25000 );
    sv_secure_zero ( userpass, sizeof ( userpass ) );
    int http = atoi ( out );
    if ( rc == 0 && http >= 200 && http < 400 )
    {
        if ( msg_buf )
            snprintf ( msg_buf, msg_cap, "WebDAV OK (HTTP %d)", http );
        return SV_OK;
    }
    if ( http == 401 || http == 403 )
    {
        if ( msg_buf )
            snprintf ( msg_buf, msg_cap, "WebDAV auth failed (HTTP %d)", http );
        return SV_ERR_AUTH;
    }
    if ( msg_buf )
        snprintf ( msg_buf, msg_cap, "WebDAV test failed (rc=%d, http=%d)", rc, http );
    return SV_ERR_NET;
}

SvStatus sv_webdav_upload_file (
    const SvWebDavConfig* wd,
    const char*           rel_path,
    const char*           local_file,
    char*                 err_buf,
    size_t                err_cap
)
{
    if ( !wd || !wd->url[ 0 ] || !rel_path || !local_file || !sv_file_exists ( local_file ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Invalid WebDAV upload args.", err_cap );
        return SV_ERR_INVALID;
    }
    char curl_exe[ SV_MAX_PATH ];
    if ( !has_curl ( curl_exe, sizeof ( curl_exe ) ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "curl binary not found.", err_cap );
        return SV_ERR_NOT_FOUND;
    }
    webdav_mkcol_parents ( curl_exe, wd, rel_path );

    char url[ 1024 ], userpass[ 512 ], out[ 256 ] = "";
    build_webdav_url ( wd, rel_path, url, sizeof ( url ) );
    snprintf ( userpass, sizeof ( userpass ), "%s:%s", wd->username, wd->password );
    const char* argv[] = {
        curl_exe,
        "-q",
        "--globoff",
        "--proto",
        "=http,https",
        "-sS",
        "-o",
        "/dev/null",
        "-w",
        "%{http_code}",
        "-H",
        "If-None-Match: *",
        "-T",
        local_file,
        "-u",
        userpass,
        "--connect-timeout",
        "15",
        "--max-time",
        "120",
        url,
        nullptr
    };
    int rc = sv_exec_capture ( argv, out, sizeof ( out ), 130000 );
    sv_secure_zero ( userpass, sizeof ( userpass ) );
    int http = atoi ( out );
    if ( rc == 0 && http >= 200 && http < 300 )
        return SV_OK;
    if ( err_buf )
        snprintf ( err_buf, err_cap, "WebDAV upload failed (rc=%d, http=%d)", rc, http );
    return ( http == 401 || http == 403 ) ? SV_ERR_AUTH : SV_ERR_NET;
}

SvStatus sv_webdav_download_file (
    const SvWebDavConfig* wd,
    const char*           rel_path,
    const char*           local_file,
    char*                 err_buf,
    size_t                err_cap
)
{
    if ( !wd || !wd->url[ 0 ] || !rel_path || !local_file )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Invalid WebDAV download args.", err_cap );
        return SV_ERR_INVALID;
    }
    char curl_exe[ SV_MAX_PATH ];
    if ( !has_curl ( curl_exe, sizeof ( curl_exe ) ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "curl binary not found.", err_cap );
        return SV_ERR_NOT_FOUND;
    }
    char parent[ SV_MAX_PATH ];
    sv_path_dirname ( parent, sizeof ( parent ), local_file );
    if ( parent[ 0 ] )
        sv_ensure_dir ( parent );

    char tmp[ SV_MAX_PATH + 8 ];
    if ( strlen ( local_file ) >= SV_MAX_PATH )
        return SV_ERR_INVALID;
    snprintf ( tmp, sizeof ( tmp ), "%s.tmp", local_file );

    char url[ 1024 ], userpass[ 512 ], out[ 256 ] = "";
    build_webdav_url ( wd, rel_path, url, sizeof ( url ) );
    snprintf ( userpass, sizeof ( userpass ), "%s:%s", wd->username, wd->password );
    const char* argv[] = {
        curl_exe,
        "-q",
        "--globoff",
        "--proto",
        "=http,https",
        "-sS",
        "-o",
        tmp,
        "-w",
        "%{http_code}",
        "-u",
        userpass,
        "--connect-timeout",
        "15",
        "--max-time",
        "120",
        url,
        nullptr
    };
    int rc = sv_exec_capture ( argv, out, sizeof ( out ), 130000 );
    sv_secure_zero ( userpass, sizeof ( userpass ) );
    int http = atoi ( out );
    if ( rc == 0 && http >= 200 && http < 300 && rename ( tmp, local_file ) == 0 )
        return SV_OK;
    unlink ( tmp );
    if ( err_buf )
        snprintf ( err_buf, err_cap, "WebDAV download failed (rc=%d, http=%d)", rc, http );
    return ( http == 404 ) ? SV_ERR_NOT_FOUND : SV_ERR_NET;
}

static bool valid_game_id ( const char* id )
{
    if ( !id || !id[ 0 ] || id[ 0 ] == '.' || strlen ( id ) >= SV_MAX_ID )
        return false;
    for ( const unsigned char* p = (const unsigned char*) id; *p; ++p )
        if ( !isalnum ( *p ) && *p != '_' && *p != '-' && *p != '.' )
            return false;
    return true;
}

static bool version_name ( const char* file, char out[ 32 ] )
{
    size_t n = strlen ( file );
    if ( n < 23 || n - 4 >= 32 || strcmp ( file + n - 4, ".zip" ) )
        return false;
    memcpy ( out, file, n - 4 );
    out[ n - 4 ] = 0;
    if ( !sv_is_timestamp_version_id ( out ) )
        return false;
    for ( size_t i = 19; out[ i ]; ++i )
        if ( !isdigit ( (unsigned char) out[ i ] ) && out[ i ] != '_' )
            return false;
    return true;
}

typedef struct DavListing
{
    const char* path;
    SvStrList*  results;
    char        href[ 2048 ];
    size_t      len;
    bool        games;
    bool        reading;
    bool        invalid;
} DavListing;

static const char* xml_local_name ( const char* tag )
{
    const char* colon = strrchr ( tag, ':' );
    return colon ? colon + 1 : tag;
}

static void XMLCALL dav_start ( void* data, const char* tag, const char** attributes )
{
    (void) attributes;
    DavListing* list = data;
    if ( !sv_strcasecmp ( xml_local_name ( tag ), "href" ) )
    {
        list->reading = true;
        list->len     = 0;
    }
}

static void XMLCALL dav_text ( void* data, const char* s, int n )
{
    DavListing* list = data;
    if ( !list->reading )
        return;
    if ( n < 0 || (size_t) n >= sizeof ( list->href ) - list->len )
    {
        list->invalid = true;
        return;
    }
    memcpy ( list->href + list->len, s, (size_t) n );
    list->len += (size_t) n;
}

static const char* dav_url_path ( const char* url )
{
    const char* host = strstr ( url, "://" );
    if ( !host )
        return url;
    const char* path = strchr ( host + 3, '/' );
    return path ? path : "/";
}

static void XMLCALL dav_end ( void* data, const char* tag )
{
    DavListing* list = data;
    if ( sv_strcasecmp ( xml_local_name ( tag ), "href" ) )
        return;
    list->reading           = false;
    list->href[ list->len ] = 0;
    if ( list->invalid )
        return;
    const char* path     = dav_url_path ( list->href );
    size_t      root_len = strlen ( list->path );
    while ( root_len && list->path[ root_len - 1 ] == '/' )
        --root_len;
    if ( *path == '/' )
    {
        if ( strncmp ( path, list->path, root_len ) || path[ root_len ] != '/' )
            return;
        path += root_len + 1;
    }
    size_t n = strlen ( path );
    while ( n && path[ n - 1 ] == '/' )
        --n;
    if ( n == 0 || n >= SV_MAX_ID || memchr ( path, '/', n ) )
        return;
    char name[ SV_MAX_ID ], vid[ 32 ];
    memcpy ( name, path, n );
    name[ n ] = 0;
    if ( list->games ? valid_game_id ( name ) : version_name ( name, vid ) )
        if ( !sv_strlist_contains_ci ( list->results, name ) && !sv_strlist_push ( list->results, name ) )
            list->invalid = true;
}

SvStatus sv_webdav_list_files (
    const SvWebDavConfig* wd,
    const char*           rel_dir,
    SvStrList*            out_names,
    char*                 err_buf,
    size_t                err_cap
)
{
    if ( !wd || !wd->url[ 0 ] || !out_names || ( rel_dir && rel_dir[ 0 ] && !valid_game_id ( rel_dir ) ) )
        return SV_ERR_INVALID;
    char curl[ SV_MAX_PATH ], url[ 1024 ], cred[ 512 ];
    if ( !has_curl ( curl, sizeof ( curl ) ) )
        return SV_ERR_NOT_FOUND;
    build_webdav_url ( wd, rel_dir, url, sizeof ( url ) );
    size_t n = strlen ( url );
    if ( n + 2 > sizeof ( url ) )
        return SV_ERR_INVALID;
    url[ n++ ] = '/';
    url[ n ]   = 0;
    snprintf ( cred, sizeof ( cred ), "%s:%s", wd->username, wd->password );
    const char* argv[] = {
        curl,
        "-q",
        "--globoff",
        "--proto",
        "=http,https",
        "-sS",
        "-X",
        "PROPFIND",
        "-H",
        "Depth: 1",
        "-H",
        "Content-Type: application/xml; charset=utf-8",
        "--data-binary",
        "<D:propfind xmlns:D=\"DAV:\"><D:prop><D:resourcetype/></D:prop></D:propfind>",
        "-u",
        cred,
        "--connect-timeout",
        "10",
        "--max-time",
        "45",
        "-w",
        "\n%{http_code}",
        url,
        nullptr
    };
    const size_t limit = 8u * 1024u * 1024u;
    char*        xml   = malloc ( limit );
    int          rc    = xml ? sv_exec_capture ( argv, xml, limit, 50000 ) : -1;
    sv_secure_zero ( cred, sizeof ( cred ) );
    SvStatus result = SV_ERR_NET;
    char*    line   = rc == 0 ? strrchr ( xml, '\n' ) : nullptr;
    int      status = line ? atoi ( line + 1 ) : 0;
    if ( status == 404 && rel_dir && rel_dir[ 0 ] )
        result = SV_OK;
    else if ( status == 401 || status == 403 )
        result = SV_ERR_AUTH;
    else if ( line && status >= 200 && status < 300 && line != xml )
    {
        *line = 0;
        DavListing list =
            { .path = dav_url_path ( url ), .results = out_names, .games = ( !rel_dir || !rel_dir[ 0 ] ) };
        XML_Parser parser = XML_ParserCreate ( nullptr );
        result            = SV_ERR_PARSE;
        if ( parser )
        {
            XML_SetUserData ( parser, &list );
            XML_SetElementHandler ( parser, dav_start, dav_end );
            XML_SetCharacterDataHandler ( parser, dav_text );
            if ( !strstr ( xml, "<!DOCTYPE" )
                 && XML_Parse ( parser, xml, (int) ( line - xml ), XML_TRUE ) == XML_STATUS_OK && !list.invalid )
                result = SV_OK;
            XML_ParserFree ( parser );
        }
    }
    free ( xml );
    if ( result != SV_OK && err_buf )
        snprintf ( err_buf, err_cap, "WebDAV listing failed (rc=%d, HTTP %d)", rc, status );
    return result;
}

static void get_cloud_cache_dir ( const SvConfig* cfg, char* out, size_t cap )
{
    char datadir[ SV_MAX_PATH ];
    sv_get_data_dir ( datadir, sizeof ( datadir ) );
    sv_path_join ( out, cap, datadir, "cloud_cache" );
    (void) cfg;
    sv_ensure_dir ( out );
}

static bool linux_rclone_join ( const SvRcloneConfig* rc, const char* rel_path, char* out, size_t cap )
{
    if ( !rc || !rc->remote[ 0 ] || !out || cap == 0 )
        return false;
    const char* colon = strchr ( rc->remote, ':' );
    if ( !colon || colon == rc->remote )
        return false;
    char base[ 512 ];
    sv_strlcpy ( base, rc->remote, sizeof ( base ) );
    size_t bl = strlen ( base );
    while ( bl > 0 && base[ bl - 1 ] == '/' )
        base[ --bl ] = '\0';
    if ( !rel_path || !rel_path[ 0 ] )
    {
        sv_strlcpy ( out, base, cap );
        return true;
    }
    while ( *rel_path == '/' )
        ++rel_path;
    if ( base[ bl - 1 ] == ':' )
        snprintf ( out, cap, "%s%s", base, rel_path );
    else
        snprintf ( out, cap, "%s/%s", base, rel_path );
    return true;
}

SvStatus sv_rclone_list_remotes ( const char* config_path, SvStrList* out_remotes )
{
    if ( !out_remotes )
        return SV_ERR_INVALID;
    sv_strlist_init ( out_remotes );
    char        cfg_file[ SV_MAX_PATH ] = "";
    const char* env_cfg                 = getenv ( "RCLONE_CONFIG" );
    if ( config_path && config_path[ 0 ] && sv_file_exists ( config_path ) )
        sv_strlcpy ( cfg_file, config_path, sizeof ( cfg_file ) );
    else if ( env_cfg && env_cfg[ 0 ] && sv_file_exists ( env_cfg ) )
        sv_strlcpy ( cfg_file, env_cfg, sizeof ( cfg_file ) );
    else
    {
        const char* xdg  = getenv ( "XDG_CONFIG_HOME" );
        const char* home = getenv ( "HOME" );
        char        cand[ SV_MAX_PATH ];
        if ( xdg && xdg[ 0 ] )
        {
            sv_path_join ( cand, sizeof ( cand ), xdg, "rclone/rclone.conf" );
            if ( sv_file_exists ( cand ) )
                sv_strlcpy ( cfg_file, cand, sizeof ( cfg_file ) );
        }
        if ( !cfg_file[ 0 ] && home && home[ 0 ] )
        {
            sv_path_join ( cand, sizeof ( cand ), home, ".config/rclone/rclone.conf" );
            if ( sv_file_exists ( cand ) )
                sv_strlcpy ( cfg_file, cand, sizeof ( cfg_file ) );
        }
    }
    if ( !cfg_file[ 0 ] )
        return SV_ERR_NOT_FOUND;
    char*  buf = nullptr;
    size_t len = 0;
    if ( !sv_read_entire_file ( cfg_file, &buf, &len ) || !buf )
    {
        free ( buf );
        return SV_ERR_IO;
    }
    char* p = buf;
    while ( *p )
    {
        char* nl = strchr ( p, '\n' );
        if ( nl )
            *nl = '\0';
        while ( *p == ' ' || *p == '\t' || *p == '\r' )
            ++p;
        size_t l = strlen ( p );
        while ( l > 0 && ( p[ l - 1 ] == ' ' || p[ l - 1 ] == '\t' || p[ l - 1 ] == '\r' ) )
            p[ --l ] = '\0';
        if ( l >= 3 && p[ 0 ] == '[' && p[ l - 1 ] == ']' )
        {
            p[ l - 1 ] = '\0';
            char* name = p + 1;
            if ( name[ 0 ] )
                sv_strlist_push_unique_ci ( out_remotes, name );
        }
        if ( !nl )
            break;
        p = nl + 1;
    }
    free ( buf );
    return SV_OK;
}

SvStatus sv_rclone_test ( const SvRcloneConfig* rc, char* msg_buf, size_t msg_cap )
{
    char target[ 640 ], rclone_exe[ SV_MAX_PATH ];
    if ( !linux_rclone_join ( rc, "", target, sizeof ( target ) ) )
    {
        if ( msg_buf )
            sv_strlcpy ( msg_buf, "Invalid rclone remote (e.g. myremote:GameSaver).", msg_cap );
        return SV_ERR_INVALID;
    }
    if ( !sv_find_rclone_exe ( rclone_exe, sizeof ( rclone_exe ) ) )
    {
        if ( msg_buf )
            sv_strlcpy ( msg_buf, "rclone binary not found.", msg_cap );
        return SV_ERR_NOT_FOUND;
    }
    char        out[ 1024 ] = "";
    const char* argv[ 10 ];
    int         k = 0;
    argv[ k++ ]   = rclone_exe;
    if ( rc->config_path[ 0 ] )
    {
        argv[ k++ ] = "--config";
        argv[ k++ ] = rc->config_path;
    }
    argv[ k++ ] = "lsd";
    argv[ k++ ] = target;
    argv[ k++ ] = nullptr;
    int status  = sv_exec_capture ( argv, out, sizeof ( out ), 30000 );
    if ( status == 0 )
    {
        if ( msg_buf )
            sv_strlcpy ( msg_buf, "rclone OK", msg_cap );
        return SV_OK;
    }
    if ( msg_buf )
        snprintf ( msg_buf, msg_cap, "rclone test failed (rc=%d)", status );
    return SV_ERR_NET;
}

SvStatus sv_rclone_list_files (
    const SvRcloneConfig* rc,
    const char*           rel_dir,
    SvStrList*            out_names,
    char*                 err_buf,
    size_t                err_cap
)
{
    sv_strlist_init ( out_names );
    char target[ 640 ], rclone_exe[ SV_MAX_PATH ];
    if ( !linux_rclone_join ( rc, rel_dir, target, sizeof ( target ) ) )
        return SV_ERR_INVALID;
    if ( !sv_find_rclone_exe ( rclone_exe, sizeof ( rclone_exe ) ) )
        return SV_ERR_NOT_FOUND;
    bool        dirs_only = ( !rel_dir || !rel_dir[ 0 ] );
    const char* argv[ 12 ];
    int         k = 0;
    argv[ k++ ]   = rclone_exe;
    if ( rc->config_path[ 0 ] )
    {
        argv[ k++ ] = "--config";
        argv[ k++ ] = rc->config_path;
    }
    argv[ k++ ]  = "lsf";
    argv[ k++ ]  = dirs_only ? "--dirs-only" : "--files-only";
    argv[ k++ ]  = "--max-depth";
    argv[ k++ ]  = "1";
    argv[ k++ ]  = target;
    argv[ k++ ]  = nullptr;
    size_t limit = 1024u * 1024u;
    char*  out   = malloc ( limit );
    int    st    = out ? sv_exec_capture ( argv, out, limit, 45000 ) : -1;
    if ( st == 0 && out )
    {
        char* p = out;
        while ( *p )
        {
            char* nl = strchr ( p, '\n' );
            if ( nl )
                *nl = '\0';
            size_t l = strlen ( p );
            while ( l > 0 && ( p[ l - 1 ] == '\r' || p[ l - 1 ] == '/' ) )
                p[ --l ] = '\0';
            if ( l > 0 && p[ 0 ] != '.' )
                sv_strlist_push_unique_ci ( out_names, p );
            if ( !nl )
                break;
            p = nl + 1;
        }
        free ( out );
        return SV_OK;
    }
    free ( out );
    if ( st == 3 )
        return SV_OK;
    if ( err_buf )
        snprintf ( err_buf, err_cap, "rclone lsf failed (rc=%d)", st );
    return SV_ERR_NET;
}

SvStatus sv_rclone_upload_file (
    const SvRcloneConfig* rc,
    const char*           rel_path,
    const char*           local_file,
    char*                 err_buf,
    size_t                err_cap
)
{
    char target[ 640 ], rclone_exe[ SV_MAX_PATH ];
    if ( !linux_rclone_join ( rc, rel_path, target, sizeof ( target ) ) || !local_file
         || !sv_file_exists ( local_file ) )
        return SV_ERR_INVALID;
    if ( !sv_find_rclone_exe ( rclone_exe, sizeof ( rclone_exe ) ) )
        return SV_ERR_NOT_FOUND;
    char        out[ 512 ] = "";
    const char* argv[ 12 ];
    int         k = 0;
    argv[ k++ ]   = rclone_exe;
    if ( rc->config_path[ 0 ] )
    {
        argv[ k++ ] = "--config";
        argv[ k++ ] = rc->config_path;
    }
    argv[ k++ ] = "copyto";
    argv[ k++ ] = "--ignore-existing";
    argv[ k++ ] = local_file;
    argv[ k++ ] = target;
    argv[ k++ ] = nullptr;
    int st      = sv_exec_capture ( argv, out, sizeof ( out ), 180000 );
    if ( st == 0 )
        return SV_OK;
    if ( err_buf )
        snprintf ( err_buf, err_cap, "rclone upload failed (rc=%d)", st );
    return SV_ERR_NET;
}

SvStatus sv_rclone_download_file (
    const SvRcloneConfig* rc,
    const char*           rel_path,
    const char*           local_file,
    char*                 err_buf,
    size_t                err_cap
)
{
    char target[ 640 ], rclone_exe[ SV_MAX_PATH ];
    if ( !linux_rclone_join ( rc, rel_path, target, sizeof ( target ) ) || !local_file )
        return SV_ERR_INVALID;
    if ( !sv_find_rclone_exe ( rclone_exe, sizeof ( rclone_exe ) ) )
        return SV_ERR_NOT_FOUND;
    char        out[ 512 ] = "";
    const char* argv[ 12 ];
    int         k = 0;
    argv[ k++ ]   = rclone_exe;
    if ( rc->config_path[ 0 ] )
    {
        argv[ k++ ] = "--config";
        argv[ k++ ] = rc->config_path;
    }
    argv[ k++ ] = "copyto";
    argv[ k++ ] = target;
    argv[ k++ ] = local_file;
    argv[ k++ ] = nullptr;
    int st      = sv_exec_capture ( argv, out, sizeof ( out ), 180000 );
    if ( st == 0 )
        return SV_OK;
    if ( err_buf )
        snprintf ( err_buf, err_cap, "rclone download failed (rc=%d)", st );
    return SV_ERR_NET;
}

typedef struct CloudStore
{
    const char*           name;
    const SvWebDavConfig* dav;
    const SvRcloneConfig* rclone;
    char                  root[ SV_MAX_PATH ];
} CloudStore;

typedef struct SyncJob
{
    SvConfig*    cfg;
    SvSyncMode   mode;
    const char*  game;
    SvProgressFn progress;
    void*        ctx;
    int          uploaded;
    int          downloaded;
    char*        error;
    size_t       cap;
    char         cache[ SV_MAX_PATH ];
    // This inventory comes only from this sync. A local backup alone cannot authorize auto-restore.
    SvStrList remote;
} SyncJob;

static SvStatus sync_error ( SyncJob* job, SvStatus status, const char* message )
{
    if ( job->error && job->cap && !job->error[ 0 ] )
        sv_strlcpy ( job->error, message, job->cap );
    return status;
}

static SvStatus list_remote ( SyncJob* job, const CloudStore* store, const char* game, SvStrList* names )
{
    if ( store->dav )
        return sv_webdav_list_files ( store->dav, game, names, job->error, job->cap );
    if ( store->rclone )
        return sv_rclone_list_files ( store->rclone, game, names, job->error, job->cap );
    char dir[ SV_MAX_PATH ];
    sv_path_join ( dir, sizeof ( dir ), store->root, game ? game : "" );
    DIR* d = opendir ( dir );
    if ( !d )
        return errno == ENOENT ? SV_OK : sync_error ( job, SV_ERR_IO, "Could not open the cloud folder." );
    SvStatus       result = SV_OK;
    struct dirent* e;
    while ( ( e = readdir ( d ) ) != nullptr )
    {
        char vid[ 32 ];
        if ( game ? !version_name ( e->d_name, vid ) : !valid_game_id ( e->d_name ) )
            continue;
        struct stat st;
        if ( fstatat ( dirfd ( d ), e->d_name, &st, AT_SYMLINK_NOFOLLOW ) != 0 )
        {
            result = SV_ERR_IO;
            break;
        }
        if ( game ? !S_ISREG ( st.st_mode ) : !S_ISDIR ( st.st_mode ) )
            continue;
        if ( !sv_strlist_push ( names, e->d_name ) )
        {
            result = SV_ERR_IO;
            break;
        }
    }
    closedir ( d );
    return result;
}

static void transfer_progress (
    SyncJob*          job,
    const CloudStore* store,
    const char*       title,
    SvProgressPhase   phase,
    size_t            index,
    size_t            total
)
{
    if ( !job->progress )
        return;
    SvProgressInfo pi = { .phase = phase, .cur_done = (int) index, .cur_total = (int) total };
    sv_strlcpy ( pi.cur_game_title, title, sizeof ( pi.cur_game_title ) );
    sv_strlcpy ( pi.cur_provider, store->name, sizeof ( pi.cur_provider ) );
    job->progress ( job->ctx, &pi );
}

static SvStatus download_one (
    SyncJob*               job,
    const CloudStore*      store,
    const char*            gid,
    const char*            name,
    const SvBackupVersion* existing
)
{
    char vid[ 32 ], rel[ 160 ], zip[ SV_MAX_PATH ];
    if ( !version_name ( name, vid ) )
        return SV_ERR_INVALID;
    snprintf ( rel, sizeof ( rel ), "%s/%s", gid, name );
    if ( existing && ( !sv_has_progress_schema ( existing ) || job->mode == SV_SYNC_DOWNLOAD_ONLY ) )
        return SV_OK;
    if ( ( store->dav || store->rclone ) && existing )
    {
        // Remote confirms an immutable (game,version) pair. Do not download all old ZIPs on every sync.
        if ( !sv_strlist_contains_ci ( &job->remote, rel ) && !sv_strlist_push ( &job->remote, rel ) )
            return SV_ERR_IO;
        return SV_OK;
    }
    if ( store->dav || store->rclone )
    {
        sv_path_join ( zip, sizeof ( zip ), job->cache, "download-XXXXXX" );
        int fd = mkstemp ( zip );
        if ( fd < 0 )
            return SV_ERR_IO;
        close ( fd );
        SvStatus st = store->dav ? sv_webdav_download_file ( store->dav, rel, zip, job->error, job->cap )
                                 : sv_rclone_download_file ( store->rclone, rel, zip, job->error, job->cap );
        if ( st != SV_OK )
        {
            unlink ( zip );
            return st;
        }
    }
    else
        sv_path_join ( zip, sizeof ( zip ), store->root, rel );
    SvStatus st      = SV_OK;
    bool     replace = false;
    if ( existing )
    {
        char     fp[ 65 ];
        uint64_t cloud_ms;
        if ( !sv_zip_progress ( zip, gid, &cloud_ms, fp ) )
            st = sync_error ( job, SV_ERR_PARSE, "Cannot read cloud backup metadata." );
        else if ( !fp[ 0 ] || !existing->source_fingerprint[ 0 ] || !cloud_ms || !existing->latest_save_mtime_ms )
            return SV_OK;
        else if ( strcmp ( fp, existing->source_fingerprint ) )
        {
            if ( !existing->is_permanent && existing->latest_save_mtime_ms
                 && cloud_ms > existing->latest_save_mtime_ms + 2000 )
                replace = true;
            else if ( cloud_ms && existing->latest_save_mtime_ms > cloud_ms + 2000 )
                return SV_OK; // The upload pass will retain a safety copy of the displaced archive.
            else
                st = sync_error (
                    job,
                    SV_ERR_CONFLICT,
                    "Different saves share the same version. Neither was overwritten."
                );
        }
    }
    if ( st == SV_OK && ( !existing || replace ) )
    {
        if ( !sv_unpack_version_zip_ex ( zip, job->cfg->backup_dir, gid, vid, replace ) )
            st = sync_error ( job, SV_ERR_IO, "Cannot unpack or verify cloud save. Original files kept." );
        else
        {
            ++job->downloaded;
            SV_LOG_INFO ( "cloud", "[%s] Downloaded %s", store->name, rel );
        }
    }
    if ( store->dav || store->rclone )
        unlink ( zip );
    if ( st == SV_OK && !sv_strlist_contains_ci ( &job->remote, rel ) && !sv_strlist_push ( &job->remote, rel ) )
        st = SV_ERR_IO;
    return st;
}

static const SvBackupGameGroup* find_group ( const SvBackupGameGroup* groups, size_t n, const char* id )
{
    for ( size_t i = 0; i < n; ++i )
        if ( !strcmp ( groups[ i ].game_id, id ) )
            return &groups[ i ];
    return nullptr;
}

static SvStatus download_game ( SyncJob* job, const CloudStore* store, const char* id, const SvBackupGameGroup* g )
{
    SvStatus  st    = SV_OK;
    SvStrList files = { 0 };
    st              = list_remote ( job, store, id, &files );
    for ( size_t j = 0; st == SV_OK && j < files.count; ++j )
    {
        const SvBackupVersion* old = nullptr;
        char                   vid[ 32 ];
        if ( !version_name ( files.items[ j ], vid ) )
            continue;
        for ( size_t k = 0; g && k < g->version_count; ++k )
            if ( !strcmp ( vid, g->versions[ k ].version_id ) )
            {
                old = &g->versions[ k ];
                break;
            }
        transfer_progress ( job, store, id, SV_PROG_CLOUD_DOWNLOAD, j, files.count );
        st = download_one ( job, store, id, files.items[ j ], old );
    }

    sv_strlist_free ( &files );
    return st;
}

static SvStatus upload_game ( SyncJob* job, const CloudStore* store, const SvBackupGameGroup* g )
{
    SvStatus  st    = SV_OK;
    SvStrList names = { 0 };
    st              = list_remote ( job, store, g->game_id, &names );
    for ( size_t j = 0; st == SV_OK && j < g->version_count; ++j )
    {
        SvBackupVersion* v = &g->versions[ j ];
        if ( !v->path_count || !v->size_bytes )
            continue;
        char name[ 64 ], vid[ 32 ], rel[ 160 ], dst[ SV_MAX_PATH ];
        snprintf ( name, sizeof ( name ), "%s.zip", v->version_id );
        if ( !version_name ( name, vid ) )
            continue;
        snprintf ( rel, sizeof ( rel ), "%s/%s", g->game_id, name );
        sv_path_join ( dst, sizeof ( dst ), store->root, rel );
        bool replace = false;
        if ( sv_strlist_contains_ci ( &names, name ) )
        {
            if ( !sv_has_progress_schema ( v ) || job->mode != SV_SYNC_BIDIRECTIONAL || store->dav || store->rclone )
                continue;
            char     fp[ 65 ];
            uint64_t remote_ms;
            if ( !sv_zip_progress ( dst, g->game_id, &remote_ms, fp ) )
            {
                st = sync_error ( job, SV_ERR_PARSE, "Cannot read existing cloud archive." );
                break;
            }
            if ( !fp[ 0 ] || !v->source_fingerprint[ 0 ] || !strcmp ( fp, v->source_fingerprint ) || !remote_ms
                 || v->latest_save_mtime_ms <= remote_ms + 2000 )
                continue;
            replace = true;
        }
        if ( !sv_backup_has_progress ( v ) || ( !sv_has_progress_schema ( v ) && !sv_legacy_has_main_save ( v ) ) )
            continue;
        transfer_progress ( job, store, g->game_title, SV_PROG_CLOUD_UPLOAD, j, g->version_count );
        char packed[ SV_MAX_PATH ];
        if ( !sv_verify_backup_version ( v, job->error, job->cap )
             || !sv_pack_version_zip_cached ( v, job->cache, packed, sizeof ( packed ), nullptr, nullptr ) )
        {
            st = sync_error ( job, SV_ERR_IO, "Could not verify or pack local save." );
            break;
        }
        if ( store->dav )
            st = sv_webdav_upload_file ( store->dav, rel, packed, job->error, job->cap );
        else if ( store->rclone )
            st = sv_rclone_upload_file ( store->rclone, rel, packed, job->error, job->cap );
        else if (
            ( replace && !sv_preserve_cloud_zip ( g->game_id, dst ) ) || ( !replace && sv_path_exists ( dst ) )
            || !sv_copy_file_atomic_sync ( packed, dst, nullptr, 0 )
        )
            st = sync_error ( job, SV_ERR_IO, "Could not safely copy backup to the cloud folder." );
        if ( st == SV_OK )
        {
            ++job->uploaded;
            SV_LOG_INFO ( "cloud", "[%s] Uploaded %s", store->name, rel );
        }
    }

    sv_strlist_free ( &names );
    return st;
}

typedef struct TransferBatch
{
    SyncJob*                 job;
    const CloudStore*        store;
    const SvStrList*         games;
    const SvBackupGameGroup* groups;
    size_t                   group_count;
    SvStatus                 status;
    pthread_mutex_t          lock;
} TransferBatch;

// Providers and versions of the same game stay ordered. Only distinct games run in parallel.
static void transfer_game ( void* data, size_t i )
{
    TransferBatch* batch    = data;
    SyncJob*       parent   = batch->job;
    bool           download = batch->games != nullptr;
    const char*    id       = download ? batch->games->items[ i ] : batch->groups[ i ].game_id;
    if ( !valid_game_id ( id ) || ( parent->game && strcmp ( parent->game, id ) )
         || ( !parent->game && sv_names_is_excluded_game_id ( id ) ) )
        return;
    pthread_mutex_lock ( &batch->lock );
    if ( batch->status != SV_OK )
    {
        pthread_mutex_unlock ( &batch->lock );
        return;
    }
    SyncJob child = *parent;
    pthread_mutex_unlock ( &batch->lock );
    char err[ 256 ] = "";
    child.error     = err;
    child.cap       = sizeof ( err );
    child.uploaded = child.downloaded = 0;
    sv_strlist_init ( &child.remote );
    SvStatus status =
        download ? download_game ( &child, batch->store, id, find_group ( batch->groups, batch->group_count, id ) )
                 : upload_game ( &child, batch->store, &batch->groups[ i ] );
    pthread_mutex_lock ( &batch->lock );
    parent->uploaded += child.uploaded;
    parent->downloaded += child.downloaded;
    if ( batch->status == SV_OK && status != SV_OK )
        batch->status = sync_error ( parent, status, err[ 0 ] ? err : "Could not transfer game saves." );
    for ( size_t j = 0; batch->status == SV_OK && j < child.remote.count; ++j )
        if ( !sv_strlist_push ( &parent->remote, child.remote.items[ j ] ) )
            batch->status = sync_error ( parent, SV_ERR_IO, "Not enough memory for the cloud listing." );
    pthread_mutex_unlock ( &batch->lock );
    sv_strlist_free ( &child.remote );
}

static SvStatus transfer_store ( SyncJob* job, const CloudStore* store, bool download )
{
    SvStrList          games  = { 0 };
    SvBackupGameGroup* groups = nullptr;
    size_t             n      = 0;
    SvStatus           st     = SV_OK;
    if ( download )
    {
        if ( job->game )
        {
            if ( !sv_strlist_push ( &games, job->game ) )
                st = SV_ERR_IO;
        }
        else
            st = list_remote ( job, store, nullptr, &games );
    }
    if ( st == SV_OK && !sv_list_backups ( job->cfg, &groups, &n ) )
        st = SV_ERR_IO;
    if ( st == SV_OK )
    {
        TransferBatch batch = {
            .job         = job,
            .store       = store,
            .groups      = groups,
            .games       = download ? &games : nullptr,
            .group_count = n,
            .status      = SV_OK,
            .lock        = PTHREAD_MUTEX_INITIALIZER
        };
        int limit = download ? job->cfg->cloud_download_concurrency : job->cfg->cloud_upload_concurrency;
        sv_parallel_for (
            download ? games.count : n,
            ( job->progress || job->game ) ? 1 : limit,
            transfer_game,
            &batch
        );
        pthread_mutex_destroy ( &batch.lock );
        st = batch.status;
    }
    sv_strlist_free ( &games );
    sv_backup_groups_free ( groups, n );
    return st;
}

static SvStatus reconcile_live (
    SyncJob*              job,
    const SvGameDb*       db,
    const SvLauncherInfo* launcher,
    const SvGameEntry*    custom,
    size_t                count
)
{
    if ( !launcher )
        return SV_OK;
    SvBackupGameGroup* groups = nullptr;
    size_t             n      = 0;
    if ( !sv_list_backups ( job->cfg, &groups, &n ) )
        return SV_ERR_IO;
    SvDetectedGame* games = nullptr;
    size_t          total = 0;
    sv_scan_games ( db, launcher, job->cfg, custom, count, false, &games, &total );
    SvStatus status = SV_OK;
    for ( size_t i = 0; i < total && status == SV_OK; ++i )
    {
        const SvDetectedGame* game = &games[ i ];
        const char*           id   = game->entry.id;
        if ( job->game && strcmp ( job->game, id ) )
            continue;
        if ( !game->path_count || !game->save_size || !game->latest_mtime_ms || sv_game_is_running ( game ) )
            continue;
        const SvBackupGameGroup* group  = find_group ( groups, n, id );
        const SvBackupVersion*   newest = nullptr;
        for ( size_t j = 0; group && j < group->version_count; ++j )
        {
            const SvBackupVersion* v = &group->versions[ j ];
            if ( !sv_has_progress_schema ( v ) || !v->path_count || !v->size_bytes || !v->latest_save_mtime_ms )
                continue;
            if ( !newest || v->latest_save_mtime_ms > newest->latest_save_mtime_ms )
                newest = v;
        }
        char live_fp[ 65 ];
        if ( !sv_compute_source_fingerprint ( game, live_fp, sizeof ( live_fp ) ) )
        {
            status = sync_error ( job, SV_ERR_IO, "Could not read live saves." );
            break;
        }
        if ( newest && !strcmp ( newest->source_fingerprint, live_fp ) )
            continue;
        if ( !newest || game->latest_mtime_ms > newest->latest_save_mtime_ms + 2000 )
        {
            char vid[ 32 ];
            status = sv_backup_game ( job->cfg, game, vid, sizeof ( vid ), job->error, job->cap );
        }
        else if ( newest->latest_save_mtime_ms > game->latest_mtime_ms + 2000 )
        {
            char rel[ 160 ];
            snprintf ( rel, sizeof ( rel ), "%s/%s.zip", id, newest->version_id );
            if ( !sv_strlist_contains_ci ( &job->remote, rel ) || !newest->source_fingerprint[ 0 ]
                 || !sv_restore_matches_game ( job->cfg, launcher, newest, game ) )
                continue;
            if ( !sv_verify_gameplay ( newest ) )
            {
                status = sync_error (
                    job,
                    SV_ERR_CONFLICT,
                    "Backup contents differ from the recorded progress. Live save kept."
                );
                break;
            }
            if ( sv_game_is_running ( game ) )
                continue;
            status = sv_restore_game ( job->cfg, launcher, newest, false, nullptr, job->error, job->cap );
        }
    }
    sv_detected_games_free ( games, total );
    sv_backup_groups_free ( groups, n );
    return status;
}

static SvStatus run_sync (
    SvConfig*             cfg,
    const SvGameDb*       db,
    const SvLauncherInfo* launcher,
    const SvGameEntry*    custom,
    size_t                count,
    SvCloudProvider       provider,
    SvSyncMode            mode,
    const char*           gid,
    SvProgressFn          fn,
    void*                 ctx,
    int*                  up,
    int*                  down,
    char*                 err,
    size_t                cap
)
{
    if ( up )
        *up = 0;
    if ( down )
        *down = 0;
    if ( err && cap )
        *err = 0;
    if ( !cfg || ( gid && !valid_game_id ( gid ) )
         || ( mode != SV_SYNC_INCREMENTAL && mode != SV_SYNC_BIDIRECTIONAL && mode != SV_SYNC_DOWNLOAD_ONLY ) )
        return SV_ERR_INVALID;
    SyncJob    job = { .cfg = cfg, .mode = mode, .game = gid, .progress = fn, .ctx = ctx, .error = err, .cap = cap };
    CloudStore stores[ 4 ]               = { 0 };
    static const SvCloudProvider order[] = { SV_CLOUD_GDRIVE, SV_CLOUD_ONEDRIVE, SV_CLOUD_WEBDAV, SV_CLOUD_RCLONE };
    size_t                       n       = 0;
    for ( size_t i = 0; i < 4; ++i )
    {
        SvCloudProvider p = order[ i ];
        if ( provider != SV_CLOUD_NONE && provider != p )
            continue;
        if ( provider == SV_CLOUD_NONE && !cfg->redundant_cloud_backup && cfg->active_cloud != SV_CLOUD_NONE
             && cfg->active_cloud != p )
            continue;
        if ( p == SV_CLOUD_WEBDAV )
        {
            if ( !cfg->webdav.enabled )
                continue;
            if ( !cfg->webdav.url[ 0 ] )
                return sync_error ( &job, SV_ERR_INVALID, "WebDAV URL is empty." );
            stores[ n ].dav    = &cfg->webdav;
            stores[ n++ ].name = "WebDAV";
        }
        else if ( p == SV_CLOUD_RCLONE )
        {
            if ( !cfg->rclone.enabled )
                continue;
            if ( !cfg->rclone.remote[ 0 ] )
                return sync_error ( &job, SV_ERR_INVALID, "rclone remote is empty." );
            stores[ n ].rclone = &cfg->rclone;
            stores[ n++ ].name = "rclone";
        }
        else
        {
            const SvOAuthCloudConfig* oc = p == SV_CLOUD_GDRIVE ? &cfg->gdrive : &cfg->onedrive;
            if ( !oc->enabled )
                continue;
            const char* folder = oc->remote_folder[ 0 ] ? oc->remote_folder : "game_saver";
            if ( !sv_dir_exists ( oc->local_sync_dir ) || strstr ( folder, ".." )
                 || strlen ( oc->local_sync_dir ) + strlen ( folder ) + 160 >= SV_MAX_PATH )
                return sync_error ( &job, SV_ERR_NOT_FOUND, "Cloud sync folder is not mounted or is invalid." );
            sv_path_join ( stores[ n ].root, sizeof ( stores[ n ].root ), oc->local_sync_dir, folder );
            stores[ n++ ].name = p == SV_CLOUD_GDRIVE ? "Google Drive" : "OneDrive";
        }
    }
    if ( !n )
        return provider == SV_CLOUD_NONE ? SV_OK
                                         : sync_error ( &job, SV_ERR_NOT_FOUND, "Selected provider is not enabled." );
    get_cloud_cache_dir ( cfg, job.cache, sizeof ( job.cache ) );
    if ( strlen ( job.cache ) + 96 >= SV_MAX_PATH || !sv_dir_exists ( job.cache ) )
        return sync_error ( &job, SV_ERR_IO, "Cloud cache is not available." );
    SvStatus st = SV_OK;
    if ( mode != SV_SYNC_INCREMENTAL )
        for ( size_t i = 0; i < n && st == SV_OK; ++i )
            st = transfer_store ( &job, &stores[ i ], true );
    if ( st == SV_OK && mode == SV_SYNC_BIDIRECTIONAL )
        st = reconcile_live ( &job, db, launcher, custom, count );
    if ( mode != SV_SYNC_DOWNLOAD_ONLY )
        for ( size_t i = 0; i < n && st == SV_OK; ++i )
            st = transfer_store ( &job, &stores[ i ], false );
    if ( up )
        *up = job.uploaded;
    if ( down )
        *down = job.downloaded;
    sv_strlist_free ( &job.remote );
    return st;
}

SvStatus sv_cloud_sync_game_with_db (
    SvConfig*              cfg,
    const struct SvGameDb* db,
    const SvLauncherInfo*  launcher,
    const SvGameEntry*     custom,
    size_t                 count,
    SvCloudProvider        provider,
    SvSyncMode             mode,
    const char*            gid,
    SvProgressFn           fn,
    void*                  ctx,
    int*                   up,
    int*                   down,
    char*                  err,
    size_t                 cap
)
{
    if ( !gid || !gid[ 0 ] )
        return SV_ERR_INVALID;
    return run_sync ( cfg, db, launcher, custom, count, provider, mode, gid, fn, ctx, up, down, err, cap );
}

SvStatus sv_cloud_sync_all_with_db (
    SvConfig*              cfg,
    const struct SvGameDb* db,
    const SvLauncherInfo*  launcher,
    const SvGameEntry*     custom,
    size_t                 count,
    SvCloudProvider        provider,
    SvSyncMode             mode,
    SvProgressFn           fn,
    void*                  ctx,
    int*                   up,
    int*                   down,
    char*                  err,
    size_t                 cap
)
{
    return run_sync ( cfg, db, launcher, custom, count, provider, mode, nullptr, fn, ctx, up, down, err, cap );
}

SvStatus sv_cloud_sync_game_ex (
    SvConfig*       cfg,
    SvCloudProvider provider,
    SvSyncMode      mode,
    const char*     gid,
    SvProgressFn    fn,
    void*           ctx,
    int*            up,
    int*            down,
    char*           err,
    size_t          cap
)
{
    return run_sync ( cfg, nullptr, nullptr, nullptr, 0, provider, mode, gid, fn, ctx, up, down, err, cap );
}

SvStatus sv_cloud_sync_game (
    SvConfig*       cfg,
    SvCloudProvider provider_filter,
    SvSyncMode      mode,
    const char*     game_id,
    int*            out_uploaded,
    int*            out_downloaded,
    char*           err_buf,
    size_t          err_cap
)
{
    return sv_cloud_sync_game_ex (
        cfg,
        provider_filter,
        mode,
        game_id,
        nullptr,
        nullptr,
        out_uploaded,
        out_downloaded,
        err_buf,
        err_cap
    );
}

SvStatus sv_cloud_sync_all_ex (
    SvConfig*       cfg,
    SvCloudProvider provider_filter,
    SvSyncMode      mode,
    SvProgressFn    prog_fn,
    void*           prog_ctx,
    int*            out_uploaded,
    int*            out_downloaded,
    char*           err_buf,
    size_t          err_cap
)
{
    return sv_cloud_sync_game_ex (
        cfg,
        provider_filter,
        mode,
        nullptr,
        prog_fn,
        prog_ctx,
        out_uploaded,
        out_downloaded,
        err_buf,
        err_cap
    );
}

SvStatus sv_cloud_sync_all (
    SvConfig*       cfg,
    SvCloudProvider provider_filter,
    SvSyncMode      mode,
    int*            out_uploaded,
    int*            out_downloaded,
    char*           err_buf,
    size_t          err_cap
)
{
    return sv_cloud_sync_all_ex (
        cfg,
        provider_filter,
        mode,
        nullptr,
        nullptr,
        out_uploaded,
        out_downloaded,
        err_buf,
        err_cap
    );
}

uint64_t sv_schedule_next_run_unix ( const SvConfig* cfg, uint64_t now_unix_sec )
{
    if ( !cfg || !cfg->scheduled_sync_enabled )
        return 0;
    if ( cfg->scheduled_type == SV_SCHED_TYPE_INTERVAL )
    {
        uint64_t interval = (uint64_t) ( cfg->scheduled_interval_min > 0 ? cfg->scheduled_interval_min : 60 ) * 60ULL;
        uint64_t base     = cfg->last_scheduled_run_unix ? cfg->last_scheduled_run_unix : cfg->scheduled_anchor_unix;
        if ( base == 0 )
            return now_unix_sec + interval;
        uint64_t next = base + interval;
        return next > now_unix_sec ? next : now_unix_sec;
    }
    time_t    now_t = (time_t) now_unix_sec;
    struct tm tm_loc;
    localtime_r ( &now_t, &tm_loc );
    tm_loc.tm_hour = cfg->scheduled_hour;
    tm_loc.tm_min  = cfg->scheduled_minute;
    tm_loc.tm_sec  = 0;
    time_t target  = mktime ( &tm_loc );
    if ( (uint64_t) target <= now_unix_sec
         || ( cfg->last_scheduled_run_unix >= (uint64_t) target && cfg->last_scheduled_run_unix != 0 ) )
    {
        tm_loc.tm_mday += 1;
        target = mktime ( &tm_loc );
    }
    return (uint64_t) target;
}

bool sv_schedule_is_due ( const SvConfig* cfg, uint64_t now_unix_sec )
{
    if ( !cfg || !cfg->scheduled_sync_enabled )
        return false;
    if ( cfg->scheduled_type == SV_SCHED_TYPE_INTERVAL )
    {
        uint64_t interval = (uint64_t) ( cfg->scheduled_interval_min > 0 ? cfg->scheduled_interval_min : 60 ) * 60ULL;
        uint64_t base     = cfg->last_scheduled_run_unix ? cfg->last_scheduled_run_unix : cfg->scheduled_anchor_unix;
        if ( base == 0 )
            return true;
        return now_unix_sec >= base + interval;
    }
    time_t    now_t = (time_t) now_unix_sec;
    struct tm tm_loc;
    localtime_r ( &now_t, &tm_loc );
    tm_loc.tm_hour      = cfg->scheduled_hour;
    tm_loc.tm_min       = cfg->scheduled_minute;
    tm_loc.tm_sec       = 0;
    time_t today_target = mktime ( &tm_loc );
    return now_unix_sec >= (uint64_t) today_target && cfg->last_scheduled_run_unix < (uint64_t) today_target
        && cfg->scheduled_anchor_unix < (uint64_t) today_target;
}

SvStatus sv_run_scheduled_task (
    SvConfig*              cfg,
    const struct SvGameDb* db,
    const SvLauncherInfo*  launcher,
    const SvGameEntry*     custom_games,
    size_t                 custom_count,
    SvProgressFn           prog_fn,
    void*                  prog_ctx,
    SvScheduleResult*      out_res,
    char*                  err_buf,
    size_t                 err_cap
)
{
    if ( !cfg )
        return SV_ERR_INVALID;
    SvScheduleResult res = { 0 };
    SvStatus         st  = SV_OK;

    if ( cfg->scheduled_action == SV_SCHED_BACKUP_AND_UPLOAD )
    {
        SvDetectedGame* games = nullptr;
        size_t          cnt   = 0;
        sv_scan_games ( db, launcher, cfg, custom_games, custom_count, false, &games, &cnt );
        sv_backup_games ( cfg, games, cnt, prog_fn, prog_ctx, &res.games_backed_up, &res.games_created );
        sv_detected_games_free ( games, cnt );
    }

    SvSyncMode sm =
        cfg->scheduled_action == SV_SCHED_CLOUD_DOWNLOAD_ONLY
            ? SV_SYNC_DOWNLOAD_ONLY
            : ( cfg->scheduled_action == SV_SCHED_CLOUD_SYNC_BIDIR ? SV_SYNC_BIDIRECTIONAL : SV_SYNC_INCREMENTAL );
    st = sv_cloud_sync_all_with_db (
        cfg,
        db,
        launcher,
        custom_games,
        custom_count,
        SV_CLOUD_NONE,
        sm,
        prog_fn,
        prog_ctx,
        &res.uploaded,
        &res.downloaded,
        err_buf,
        err_cap
    );
    cfg->last_scheduled_run_unix = sv_now_unix_sec ();
    if ( !sv_config_record_schedule_run ( cfg ) && st == SV_OK )
    {
        st = SV_ERR_IO;
        if ( err_buf )
            sv_strlcpy ( err_buf, "Could not record schedule completion.", err_cap );
    }
    if ( out_res )
        *out_res = res;
    return st;
}
