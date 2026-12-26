#include "sv_cloud.h"

#include "sv_backup.h"
#include "sv_config.h"
#include "sv_gamedb.h"
#include "sv_log.h"

#include <ctype.h>
#include <dirent.h>
#include <openssl/evp.h>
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
        else if ( sv_detect_local_gdrive ( gd, sizeof ( gd ), &app ) )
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
        else if ( sv_detect_local_onedrive ( od, sizeof ( od ), em, sizeof ( em ), &app ) )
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
        "-sS",
        "-o",
        "/dev/null",
        "-w",
        "%{http_code}",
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

    char tmp[ SV_MAX_PATH ];
    snprintf ( tmp, sizeof ( tmp ), "%s.tmp", local_file );

    char url[ 1024 ], userpass[ 512 ], out[ 256 ] = "";
    build_webdav_url ( wd, rel_path, url, sizeof ( url ) );
    snprintf ( userpass, sizeof ( userpass ), "%s:%s", wd->username, wd->password );
    const char* argv[] = {
        curl_exe,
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

SvStatus sv_webdav_list_files (
    const SvWebDavConfig* wd,
    const char*           rel_dir,
    SvStrList*            out_names,
    char*                 err_buf,
    size_t                err_cap
)
{
    if ( !wd || !wd->url[ 0 ] || !out_names )
        return SV_ERR_INVALID;
    char curl_exe[ SV_MAX_PATH ];
    if ( !has_curl ( curl_exe, sizeof ( curl_exe ) ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "curl binary not found.", err_cap );
        return SV_ERR_NOT_FOUND;
    }
    char url[ 1024 ], userpass[ 512 ];
    build_webdav_url ( wd, rel_dir, url, sizeof ( url ) );
    snprintf ( userpass, sizeof ( userpass ), "%s:%s", wd->username, wd->password );
    char* xml = (char*) calloc ( 1, 65536 );
    if ( !xml )
    {
        sv_secure_zero ( userpass, sizeof ( userpass ) );
        return SV_ERR_IO;
    }
    const char* argv[] = {
        curl_exe,
        "-sS",
        "-X",
        "PROPFIND",
        "-H",
        "Depth: 1",
        "-u",
        userpass,
        "--connect-timeout",
        "10",
        "--max-time",
        "25",
        url,
        nullptr
    };
    int rc = sv_exec_capture ( argv, xml, 65536, 30000 );
    sv_secure_zero ( userpass, sizeof ( userpass ) );
    if ( rc != 0 )
    {
        free ( xml );
        if ( err_buf )
            sv_strlcpy ( err_buf, "WebDAV PROPFIND failed.", err_cap );
        return SV_ERR_NET;
    }
    const char* p = xml;
    while ( ( p = sv_strcasestr ( p, "href>" ) ) != nullptr )
    {
        p += 5;
        const char* end = strchr ( p, '<' );
        if ( !end )
            break;
        size_t len = (size_t) ( end - p );
        if ( len > 0 && len < SV_MAX_PATH )
        {
            char href[ SV_MAX_PATH ];
            memcpy ( href, p, len );
            href[ len ] = '\0';
            while ( len > 0 && href[ len - 1 ] == '/' )
                href[ --len ] = '\0';
            const char* base = sv_path_basename ( href );
            if ( base && base[ 0 ] && strstr ( base, ".zip" ) )
            {
                sv_strlist_push_unique_ci ( out_names, base );
            }
        }
        p = end;
    }
    free ( xml );
    return SV_OK;
}

static void get_cloud_cache_dir ( const SvConfig* cfg, char* out, size_t cap )
{
    char datadir[ SV_MAX_PATH ];
    sv_get_data_dir ( datadir, sizeof ( datadir ) );
    sv_path_join ( out, cap, datadir, "cloud_cache" );
    (void) cfg;
    sv_ensure_dir ( out );
}

static SvStatus sync_local_folder_provider (
    const SvConfig*           cfg,
    const char*               provider_name,
    const SvOAuthCloudConfig* oc,
    SvSyncMode                mode,
    const char*               game_id_filter,
    SvProgressFn              prog_fn,
    void*                     prog_ctx,
    int*                      out_up,
    int*                      out_down,
    char*                     err_buf,
    size_t                    err_cap
)
{
    if ( !oc->enabled || !oc->local_sync_dir[ 0 ] )
        return SV_OK;
    if ( !sv_dir_exists ( oc->local_sync_dir ) )
    {
        if ( err_buf )
            snprintf ( err_buf, err_cap, "%s sync directory not found: %s", provider_name, oc->local_sync_dir );
        return SV_ERR_NOT_FOUND;
    }

    const char* rf = oc->remote_folder[ 0 ] ? oc->remote_folder : "game_saver";
    char        remote_root[ SV_MAX_PATH ], cache_dir[ SV_MAX_PATH ];
    sv_path_join ( remote_root, sizeof ( remote_root ), oc->local_sync_dir, rf );
    sv_ensure_dir ( remote_root );
    get_cloud_cache_dir ( cfg, cache_dir, sizeof ( cache_dir ) );

    SvBackupGameGroup* groups = nullptr;
    size_t             gcnt   = 0;
    if ( !sv_list_backups ( cfg, &groups, &gcnt ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Failed to list local backups.", err_cap );
        return SV_ERR_IO;
    }

    for ( size_t i = 0; i < gcnt; ++i )
    {
        if ( game_id_filter && game_id_filter[ 0 ] && strcmp ( groups[ i ].game_id, game_id_filter ) != 0 )
            continue;
        char g_remote[ SV_MAX_PATH ];
        sv_path_join ( g_remote, sizeof ( g_remote ), remote_root, groups[ i ].game_id );
        sv_ensure_dir ( g_remote );

        for ( size_t j = 0; j < groups[ i ].version_count; ++j )
        {
            const SvBackupVersion* v = &groups[ i ].versions[ j ];
            if ( prog_fn )
            {
                SvProgressInfo pi = {
                    .phase               = SV_PROG_CLOUD_UPLOAD,
                    .cur_done            = (int) j,
                    .cur_total           = (int) groups[ i ].version_count,
                    .overall_games_done  = (int) i,
                    .overall_games_total = (int) gcnt,
                };
                sv_strlcpy ( pi.cur_game_title, groups[ i ].game_title, sizeof ( pi.cur_game_title ) );
                sv_strlcpy ( pi.cur_provider, provider_name, sizeof ( pi.cur_provider ) );
                prog_fn ( prog_ctx, &pi );
            }

            char dst_zip[ SV_MAX_PATH * 2 ];
            snprintf ( dst_zip, sizeof ( dst_zip ), "%s/%s.zip", g_remote, v->version_id );
            if ( sv_file_exists ( dst_zip ) )
                continue;

            char cached_zip[ SV_MAX_PATH ];
            if ( !sv_pack_version_zip_cached ( v, cache_dir, cached_zip, sizeof ( cached_zip ), nullptr, nullptr ) )
            {
                if ( err_buf )
                    snprintf ( err_buf, err_cap, "Failed to pack %s %s", v->game_id, v->version_id );
                sv_backup_groups_free ( groups, gcnt );
                return SV_ERR_IO;
            }
            char sha[ 65 ] = "";
            if ( !sv_copy_file_atomic_sync ( cached_zip, dst_zip, sha, sizeof ( sha ) ) )
            {
                if ( err_buf )
                    snprintf ( err_buf, err_cap, "Atomic sync failed for %s", dst_zip );
                sv_backup_groups_free ( groups, gcnt );
                return SV_ERR_IO;
            }
            if ( out_up )
                ++( *out_up );
            SV_LOG_INFO (
                "cloud",
                "[%s] Uploaded %s/%s.zip (sha256=%s)",
                provider_name,
                groups[ i ].game_id,
                v->version_id,
                sha
            );
        }
    }
    sv_backup_groups_free ( groups, gcnt );

    if ( mode == SV_SYNC_BIDIRECTIONAL )
    {
        DIR* rd = opendir ( remote_root );
        if ( rd )
        {
            struct dirent* gent;
            while ( ( gent = readdir ( rd ) ) != nullptr )
            {
                if ( gent->d_name[ 0 ] == '.' )
                    continue;
                if ( game_id_filter && game_id_filter[ 0 ] && strcmp ( gent->d_name, game_id_filter ) != 0 )
                    continue;
                char g_remote[ SV_MAX_PATH ];
                sv_path_join ( g_remote, sizeof ( g_remote ), remote_root, gent->d_name );
                if ( !sv_dir_exists ( g_remote ) )
                    continue;

                DIR* vd = opendir ( g_remote );
                if ( !vd )
                    continue;
                struct dirent* vent;
                while ( ( vent = readdir ( vd ) ) != nullptr )
                {
                    size_t nlen = strlen ( vent->d_name );
                    if ( vent->d_name[ 0 ] == '.' || nlen <= 4 || strcmp ( vent->d_name + nlen - 4, ".zip" ) != 0 )
                        continue;
                    char   ver_id[ 64 ];
                    size_t vlen = nlen - 4;
                    if ( vlen >= sizeof ( ver_id ) )
                        continue;
                    memcpy ( ver_id, vent->d_name, vlen );
                    ver_id[ vlen ] = '\0';

                    char local_vdir[ SV_MAX_PATH * 2 ];
                    snprintf ( local_vdir, sizeof ( local_vdir ), "%s/%s/%s", cfg->backup_dir, gent->d_name, ver_id );
                    if ( sv_dir_exists ( local_vdir ) )
                        continue;

                    char remote_zip[ SV_MAX_PATH ];
                    sv_path_join ( remote_zip, sizeof ( remote_zip ), g_remote, vent->d_name );
                    if ( sv_unpack_version_zip ( remote_zip, cfg->backup_dir, gent->d_name, ver_id ) )
                    {
                        if ( out_down )
                            ++( *out_down );
                        SV_LOG_INFO ( "cloud", "[%s] Downloaded %s/%s", provider_name, gent->d_name, ver_id );
                    }
                }
                closedir ( vd );
            }
            closedir ( rd );
        }
    }
    return SV_OK;
}

static SvStatus sync_webdav_provider (
    const SvConfig* cfg,
    SvSyncMode      mode,
    const char*     game_id_filter,
    SvProgressFn    prog_fn,
    void*           prog_ctx,
    int*            out_up,
    int*            out_down,
    char*           err_buf,
    size_t          err_cap
)
{
    if ( !cfg->webdav.enabled || !cfg->webdav.url[ 0 ] )
        return SV_OK;
    (void) mode;
    char cache_dir[ SV_MAX_PATH ];
    get_cloud_cache_dir ( cfg, cache_dir, sizeof ( cache_dir ) );

    SvBackupGameGroup* groups = nullptr;
    size_t             gcnt   = 0;
    if ( !sv_list_backups ( cfg, &groups, &gcnt ) )
        return SV_ERR_IO;

    for ( size_t i = 0; i < gcnt; ++i )
    {
        if ( game_id_filter && game_id_filter[ 0 ] && strcmp ( groups[ i ].game_id, game_id_filter ) != 0 )
            continue;
        SvStrList remote_files;
        sv_strlist_init ( &remote_files );
        sv_webdav_list_files ( &cfg->webdav, groups[ i ].game_id, &remote_files, nullptr, 0 );

        for ( size_t j = 0; j < groups[ i ].version_count; ++j )
        {
            const SvBackupVersion* v = &groups[ i ].versions[ j ];
            char                   fname[ 96 ];
            snprintf ( fname, sizeof ( fname ), "%s.zip", v->version_id );
            if ( sv_strlist_contains_ci ( &remote_files, fname ) )
                continue;

            if ( prog_fn )
            {
                SvProgressInfo pi = {
                    .phase     = SV_PROG_CLOUD_UPLOAD,
                    .cur_done  = (int) j,
                    .cur_total = (int) groups[ i ].version_count
                };
                sv_strlcpy ( pi.cur_game_title, groups[ i ].game_title, sizeof ( pi.cur_game_title ) );
                sv_strlcpy ( pi.cur_provider, "WebDAV", sizeof ( pi.cur_provider ) );
                prog_fn ( prog_ctx, &pi );
            }

            char cached_zip[ SV_MAX_PATH ], rel[ SV_MAX_PATH ];
            if ( !sv_pack_version_zip_cached ( v, cache_dir, cached_zip, sizeof ( cached_zip ), nullptr, nullptr ) )
                continue;
            snprintf ( rel, sizeof ( rel ), "%s/%s", groups[ i ].game_id, fname );
            SvStatus st = sv_webdav_upload_file ( &cfg->webdav, rel, cached_zip, err_buf, err_cap );
            if ( st != SV_OK )
            {
                sv_strlist_free ( &remote_files );
                sv_backup_groups_free ( groups, gcnt );
                return st;
            }
            if ( out_up )
                ++( *out_up );
        }
        sv_strlist_free ( &remote_files );
    }
    sv_backup_groups_free ( groups, gcnt );
    (void) out_down;
    return SV_OK;
}

SvStatus sv_cloud_sync_game_ex (
    SvConfig*       cfg,
    SvCloudProvider provider_filter,
    SvSyncMode      mode,
    const char*     game_id,
    SvProgressFn    prog_fn,
    void*           prog_ctx,
    int*            out_uploaded,
    int*            out_downloaded,
    char*           err_buf,
    size_t          err_cap
)
{
    if ( out_uploaded )
        *out_uploaded = 0;
    if ( out_downloaded )
        *out_downloaded = 0;
    if ( !cfg )
        return SV_ERR_INVALID;

    // Ordered Google Drive -> OneDrive -> WebDAV
    static const SvCloudProvider order[ 3 ] = { SV_CLOUD_GDRIVE, SV_CLOUD_ONEDRIVE, SV_CLOUD_WEBDAV };
    SvStatus                     first_err  = SV_OK;
    bool                         ran_any    = false;

    for ( size_t i = 0; i < 3; ++i )
    {
        SvCloudProvider p = order[ i ];
        if ( provider_filter != SV_CLOUD_NONE && provider_filter != p )
            continue;
        if ( provider_filter == SV_CLOUD_NONE && !cfg->redundant_cloud_backup && cfg->active_cloud != SV_CLOUD_NONE
             && cfg->active_cloud != p )
            continue;

        SvStatus st = SV_OK;
        if ( p == SV_CLOUD_GDRIVE && cfg->gdrive.enabled )
        {
            ran_any = true;
            st      = sync_local_folder_provider (
                cfg,
                "Google Drive",
                &cfg->gdrive,
                mode,
                game_id,
                prog_fn,
                prog_ctx,
                out_uploaded,
                out_downloaded,
                err_buf,
                err_cap
            );
        }
        else if ( p == SV_CLOUD_ONEDRIVE && cfg->onedrive.enabled )
        {
            ran_any = true;
            st      = sync_local_folder_provider (
                cfg,
                "OneDrive",
                &cfg->onedrive,
                mode,
                game_id,
                prog_fn,
                prog_ctx,
                out_uploaded,
                out_downloaded,
                err_buf,
                err_cap
            );
        }
        else if ( p == SV_CLOUD_WEBDAV && cfg->webdav.enabled )
        {
            ran_any = true;
            st      = sync_webdav_provider (
                cfg,
                mode,
                game_id,
                prog_fn,
                prog_ctx,
                out_uploaded,
                out_downloaded,
                err_buf,
                err_cap
            );
        }
        if ( st != SV_OK && first_err == SV_OK )
            first_err = st;
    }

    if ( !ran_any && provider_filter != SV_CLOUD_NONE )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Selected cloud provider is not enabled.", err_cap );
        return SV_ERR_NOT_FOUND;
    }
    return first_err;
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
    return now_unix_sec >= (uint64_t) today_target && cfg->last_scheduled_run_unix < (uint64_t) today_target;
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
        for ( size_t i = 0; i < cnt; ++i )
        {
            bool created   = false;
            char ver[ 32 ] = "";
            if ( sv_backup_game_ex2 (
                     cfg,
                     &games[ i ],
                     ver,
                     sizeof ( ver ),
                     prog_fn,
                     prog_ctx,
                     (int) i,
                     (int) cnt,
                     &created,
                     true,
                     nullptr,
                     0
                 )
                 == SV_OK )
            {
                ++res.games_backed_up;
                if ( created )
                    ++res.games_created;
            }
        }
        sv_detected_games_free ( games, cnt );
    }

    SvSyncMode sm =
        ( cfg->scheduled_action == SV_SCHED_CLOUD_SYNC_BIDIR ) ? SV_SYNC_BIDIRECTIONAL : SV_SYNC_INCREMENTAL;
    st = sv_cloud_sync_all_ex (
        cfg,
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
    sv_config_save ( cfg, nullptr );
    if ( out_res )
        *out_res = res;
    return st;
}
