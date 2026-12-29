#include "sv_cloud.h"

#include "cJSON.h"
#include "sv_agent_ipc.h"
#include "sv_backup.h"
#include "sv_config.h"
#include "sv_gamedb.h"
#include "sv_http.h"
#include "sv_i18n.h"
#include "sv_launcher.h"
#include "sv_log.h"
#include "sv_names.h"
#include "sv_progress.h"

// clang-format off
#include <winsock2.h>
#include <ws2tcpip.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <winhttp.h>
// clang-format on

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static volatile LONG s_oauth_gen = 0;

void sv_cloud_cancel_oauth ( void )
{
    InterlockedIncrement ( &s_oauth_gen );
}

static const char BUILTIN_GD_CLIENT_ID[]  = "202264815644.apps.googleusercontent.com";
static const char BUILTIN_GD_SECRET_OBS[] = "eX8GpZTVx3vxMWVkuuBdDWmAUE6rGhTwVrvG9GhllYccSdj2-mvHVg";
static const char BUILTIN_GD_REDIRECT[]   = "http://127.0.0.1:53682/";

static const char BUILTIN_OD_CLIENT_ID[]  = "b15665d9-eda6-4092-8539-0eec376afd59";
static const char BUILTIN_OD_SECRET_OBS[] = "_JUdzh3LnKNqSPcf4Wu5fgMFIQOI8glZu_akYgR8yf6egowNBg-R";
static const char BUILTIN_OD_REDIRECT[]   = "http://localhost:53682/";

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
        SecureZeroMemory ( raw, raw_len );
        free ( raw );
        return false;
    }

    static const uint8_t key[ 32 ] = {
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

    BCRYPT_ALG_HANDLE alg  = nullptr;
    BCRYPT_KEY_HANDLE hkey = nullptr;
    uint8_t*          kobj = nullptr;
    bool              ok   = false;

    if ( BCryptOpenAlgorithmProvider ( &alg, BCRYPT_AES_ALGORITHM, nullptr, 0 ) == 0 )
    {
        DWORD obj_len = 0, res_len = 0;
        if ( BCryptSetProperty (
                 alg,
                 BCRYPT_CHAINING_MODE,
                 (PUCHAR) BCRYPT_CHAIN_MODE_ECB,
                 sizeof ( BCRYPT_CHAIN_MODE_ECB ),
                 0
             ) == 0
             && BCryptGetProperty ( alg, BCRYPT_OBJECT_LENGTH, (PUCHAR) &obj_len, sizeof ( obj_len ), &res_len, 0 ) == 0
             && obj_len > 0 )
        {
            kobj = (uint8_t*) malloc ( obj_len );
            if ( kobj
                 && BCryptGenerateSymmetricKey ( alg, &hkey, kobj, obj_len, (PUCHAR) key, sizeof ( key ), 0 ) == 0 )
            {
                uint8_t ctr[ 16 ];
                memcpy ( ctr, raw, 16 );
                ok = true;
                for ( size_t off = 0; off < ct_len; off += 16 )
                {
                    uint8_t block[ 16 ] = { 0 };
                    ULONG   cb          = 0;
                    if ( BCryptEncrypt ( hkey, ctr, 16, nullptr, nullptr, 0, block, 16, &cb, 0 ) != 0 || cb != 16 )
                    {
                        ok = false;
                        break;
                    }
                    size_t chunk = ( ct_len - off ) < 16 ? ( ct_len - off ) : 16;
                    for ( size_t i = 0; i < chunk; ++i )
                    {
                        out[ off + i ] = (char) ( raw[ 16 + off + i ] ^ block[ i ] );
                    }
                    SecureZeroMemory ( block, sizeof ( block ) );
                    for ( int b = 15; b >= 0; --b )
                    {
                        if ( ++ctr[ b ] != 0 )
                            break;
                    }
                }
                SecureZeroMemory ( ctr, sizeof ( ctr ) );
                if ( ok )
                    out[ ct_len ] = '\0';
                else
                    out[ 0 ] = '\0';
                BCryptDestroyKey ( hkey );
            }
        }
        BCryptCloseAlgorithmProvider ( alg, 0 );
    }

    if ( kobj )
    {
        SecureZeroMemory ( kobj, 64 );
        free ( kobj );
    }
    SecureZeroMemory ( raw, raw_len );
    free ( raw );
    return ok;
}

bool sv_obscure_encode ( const char* plain, char* out, size_t out_cap )
{
    if ( !plain || !out || out_cap == 0 )
        return false;
    out[ 0 ]      = '\0';
    size_t   plen = strlen ( plain );
    uint8_t* buf  = (uint8_t*) malloc ( 16 + plen );
    if ( !buf )
        return false;
    if ( !sv_random_bytes ( buf, 16 ) )
    {
        free ( buf );
        return false;
    }

    static const uint8_t key[ 32 ] = {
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

    BCRYPT_ALG_HANDLE alg     = nullptr;
    BCRYPT_KEY_HANDLE hkey    = nullptr;
    uint8_t*          kobj    = nullptr;
    DWORD             obj_len = 0;
    bool              ok      = false;

    if ( BCryptOpenAlgorithmProvider ( &alg, BCRYPT_AES_ALGORITHM, nullptr, 0 ) == 0 )
    {
        DWORD res_len = 0;
        if ( BCryptSetProperty (
                 alg,
                 BCRYPT_CHAINING_MODE,
                 (PUCHAR) BCRYPT_CHAIN_MODE_ECB,
                 sizeof ( BCRYPT_CHAIN_MODE_ECB ),
                 0
             ) == 0
             && BCryptGetProperty ( alg, BCRYPT_OBJECT_LENGTH, (PUCHAR) &obj_len, sizeof ( obj_len ), &res_len, 0 ) == 0
             && obj_len > 0 )
        {
            kobj = (uint8_t*) malloc ( obj_len );
            if ( kobj
                 && BCryptGenerateSymmetricKey ( alg, &hkey, kobj, obj_len, (PUCHAR) key, sizeof ( key ), 0 ) == 0 )
            {
                uint8_t ctr[ 16 ];
                memcpy ( ctr, buf, 16 );
                ok = true;
                for ( size_t off = 0; off < plen; off += 16 )
                {
                    uint8_t block[ 16 ] = { 0 };
                    ULONG   cb          = 0;
                    if ( BCryptEncrypt ( hkey, ctr, 16, nullptr, nullptr, 0, block, 16, &cb, 0 ) != 0 || cb != 16 )
                    {
                        ok = false;
                        break;
                    }
                    size_t chunk = ( plen - off ) < 16 ? ( plen - off ) : 16;
                    for ( size_t i = 0; i < chunk; ++i )
                    {
                        buf[ 16 + off + i ] = (uint8_t) ( (uint8_t) plain[ off + i ] ^ block[ i ] );
                    }
                    SecureZeroMemory ( block, sizeof ( block ) );
                    for ( int b = 15; b >= 0; --b )
                    {
                        if ( ++ctr[ b ] != 0 )
                            break;
                    }
                }
                SecureZeroMemory ( ctr, sizeof ( ctr ) );
                BCryptDestroyKey ( hkey );
            }
        }
        BCryptCloseAlgorithmProvider ( alg, 0 );
    }
    if ( kobj )
    {
        SecureZeroMemory ( kobj, obj_len );
        free ( kobj );
    }
    if ( ok )
    {
        char* b64 = sv_base64_encode ( buf, 16 + plen, true );
        if ( b64 )
        {
            size_t bl = strlen ( b64 );
            while ( bl > 0 && b64[ bl - 1 ] == '=' )
                b64[ --bl ] = '\0';
            if ( bl < out_cap )
            {
                memcpy ( out, b64, bl + 1 );
            }
            else
            {
                ok = false;
            }
            SecureZeroMemory ( b64, bl );
            free ( b64 );
        }
        else
        {
            ok = false;
        }
    }
    SecureZeroMemory ( buf, 16 + plen );
    free ( buf );
    return ok;
}

bool sv_find_rclone_exe ( char* out, size_t cap )
{
    if ( out && cap > 0 )
        out[ 0 ] = '\0';
    // 1. Explicit env override
    wchar_t env_rc[ SV_MAX_PATH ] = { 0 };
    DWORD   n                     = GetEnvironmentVariableW ( L"GAMESAVER_RCLONE_EXE", env_rc, SV_MAX_PATH );
    if ( n > 0 && n < SV_MAX_PATH )
    {
        char p[ SV_MAX_PATH ];
        sv_wide_to_utf8_buf ( env_rc, p, sizeof ( p ) );
        if ( sv_file_exists ( p ) )
        {
            if ( out )
                sv_strlcpy ( out, p, cap );
            return true;
        }
    }
    // 2. Next to executable
    char exe_dir[ SV_MAX_PATH ], cand[ SV_MAX_PATH ];
    sv_get_exe_dir ( exe_dir, sizeof ( exe_dir ) );
    sv_path_join ( cand, sizeof ( cand ), exe_dir, "rclone.exe" );
    if ( sv_file_exists ( cand ) )
    {
        if ( out )
            sv_strlcpy ( out, cand, cap );
        return true;
    }
    // 3. ~/GameSaver/bin/rclone.exe
    wchar_t prof[ SV_MAX_PATH ] = { 0 };
    if ( GetEnvironmentVariableW ( L"USERPROFILE", prof, SV_MAX_PATH ) > 0 )
    {
        char pu8[ SV_MAX_PATH ];
        sv_wide_to_utf8_buf ( prof, pu8, sizeof ( pu8 ) );
        sv_path_join ( cand, sizeof ( cand ), pu8, "GameSaver\\bin\\rclone.exe" );
        if ( sv_file_exists ( cand ) )
        {
            if ( out )
                sv_strlcpy ( out, cand, cap );
            return true;
        }
    }
    // 4. WinGet Links
    wchar_t local_app[ SV_MAX_PATH ] = { 0 };
    if ( GetEnvironmentVariableW ( L"LOCALAPPDATA", local_app, SV_MAX_PATH ) > 0 )
    {
        char lu8[ SV_MAX_PATH ];
        sv_wide_to_utf8_buf ( local_app, lu8, sizeof ( lu8 ) );
        sv_path_join ( cand, sizeof ( cand ), lu8, "Microsoft\\WinGet\\Links\\rclone.exe" );
        if ( sv_file_exists ( cand ) )
        {
            if ( out )
                sv_strlcpy ( out, cand, cap );
            return true;
        }
    }
    // 5. System PATH
    wchar_t found[ SV_MAX_PATH ] = { 0 };
    if ( SearchPathW ( nullptr, L"rclone.exe", nullptr, SV_MAX_PATH, found, nullptr ) > 0 )
    {
        char fu8[ SV_MAX_PATH ];
        sv_wide_to_utf8_buf ( found, fu8, sizeof ( fu8 ) );
        if ( out )
            sv_strlcpy ( out, fu8, cap );
        return true;
    }
    return false;
}

// ======================================================================
// Local OneDrive / Google Drive Desktop Auto-Detection & Sync Helpers
// ======================================================================
static bool find_onedrive_exe ( char* out_exe, size_t cap )
{
    if ( out_exe && cap > 0 )
        out_exe[ 0 ] = '\0';
    char cand[ SV_MAX_PATH ] = "";
    if ( sv_reg_read_str (
             "HKEY_CURRENT_USER\\Software\\Microsoft\\OneDrive",
             "OneDriveTrigger",
             cand,
             sizeof ( cand )
         )
         && cand[ 0 ] && sv_file_exists ( cand ) )
    {
        if ( out_exe )
            sv_strlcpy ( out_exe, cand, cap );
        return true;
    }
    const char* la = getenv ( "LOCALAPPDATA" );
    if ( la && la[ 0 ] )
    {
        sv_path_join ( cand, sizeof ( cand ), la, "Microsoft\\OneDrive\\OneDrive.exe" );
        if ( sv_file_exists ( cand ) )
        {
            if ( out_exe )
                sv_strlcpy ( out_exe, cand, cap );
            return true;
        }
    }
    static const char* const pf_cands[] = {
        "C:\\Program Files\\Microsoft OneDrive\\OneDrive.exe",
        "C:\\Program Files (x86)\\Microsoft OneDrive\\OneDrive.exe",
    };
    for ( size_t i = 0; i < sizeof ( pf_cands ) / sizeof ( pf_cands[ 0 ] ); ++i )
    {
        if ( sv_file_exists ( pf_cands[ i ] ) )
        {
            if ( out_exe )
                sv_strlcpy ( out_exe, pf_cands[ i ], cap );
            return true;
        }
    }
    return false;
}

static bool find_gdrive_exe ( char* out_exe, size_t cap )
{
    if ( out_exe && cap > 0 )
        out_exe[ 0 ] = '\0';
    static const char* const roots[] = {
        "C:\\Program Files\\Google\\Drive File Stream",
        "C:\\Program Files (x86)\\Google\\Drive File Stream",
    };
    for ( size_t r = 0; r < sizeof ( roots ) / sizeof ( roots[ 0 ] ); ++r )
    {
        if ( !sv_dir_exists ( roots[ r ] ) )
            continue;
        char pat[ SV_MAX_PATH ];
        sv_path_join ( pat, sizeof ( pat ), roots[ r ], "*" );
        wchar_t* wp = sv_utf8_to_wide ( pat );
        if ( !wp )
            continue;
        WIN32_FIND_DATAW fd;
        HANDLE           h = FindFirstFileW ( wp, &fd );
        free ( wp );
        if ( h == INVALID_HANDLE_VALUE )
            continue;
        bool found = false;
        do
        {
            if ( !( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) )
                continue;
            if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
                continue;
            char sub[ SV_MAX_PATH ], sub_dir[ SV_MAX_PATH ], exe[ SV_MAX_PATH ];
            sv_wide_to_utf8_buf ( fd.cFileName, sub, sizeof ( sub ) );
            sv_path_join ( sub_dir, sizeof ( sub_dir ), roots[ r ], sub );
            sv_path_join ( exe, sizeof ( exe ), sub_dir, "GoogleDriveFS.exe" );
            if ( sv_file_exists ( exe ) )
            {
                if ( out_exe )
                    sv_strlcpy ( out_exe, exe, cap );
                found = true;
                break;
            }
        }
        while ( FindNextFileW ( h, &fd ) );
        FindClose ( h );
        if ( found )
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
        *out_app_installed = find_onedrive_exe ( nullptr, 0 );

    char folder[ SV_MAX_PATH ] = "";
    char email[ 128 ]          = "";

    SvStrList accts;
    sv_strlist_init ( &accts );
    sv_reg_enum_subkeys ( "HKEY_CURRENT_USER\\Software\\Microsoft\\OneDrive\\Accounts", &accts );
    for ( size_t i = 0; i < accts.count; ++i )
    {
        char reg_key[ SV_MAX_PATH ], fcand[ SV_MAX_PATH ] = "", ecand[ 128 ] = "";
        snprintf (
            reg_key,
            sizeof ( reg_key ),
            "HKEY_CURRENT_USER\\Software\\Microsoft\\OneDrive\\Accounts\\%s",
            accts.items[ i ]
        );
        sv_reg_read_str ( reg_key, "UserFolder", fcand, sizeof ( fcand ) );
        sv_reg_read_str ( reg_key, "UserEmail", ecand, sizeof ( ecand ) );
        if ( ecand[ 0 ] && !email[ 0 ] )
            sv_strlcpy ( email, ecand, sizeof ( email ) );
        if ( fcand[ 0 ] )
        {
            sv_path_normalize_win ( fcand );
            if ( sv_dir_exists ( fcand ) )
            {
                sv_strlcpy ( folder, fcand, sizeof ( folder ) );
                if ( ecand[ 0 ] )
                    sv_strlcpy ( email, ecand, sizeof ( email ) );
                break;
            }
        }
    }
    sv_strlist_free ( &accts );

    if ( !folder[ 0 ] )
    {
        static const char* const envs[] = { "OneDriveConsumer", "OneDriveCommercial", "OneDrive" };
        for ( size_t i = 0; i < sizeof ( envs ) / sizeof ( envs[ 0 ] ); ++i )
        {
            const char* env = getenv ( envs[ i ] );
            if ( env && env[ 0 ] )
            {
                char cand[ SV_MAX_PATH ];
                sv_strlcpy ( cand, env, sizeof ( cand ) );
                sv_path_normalize_win ( cand );
                if ( sv_dir_exists ( cand ) )
                {
                    sv_strlcpy ( folder, cand, sizeof ( folder ) );
                    break;
                }
            }
        }
    }
    if ( !folder[ 0 ] )
    {
        const char* up = getenv ( "USERPROFILE" );
        if ( up && up[ 0 ] )
        {
            char cand[ SV_MAX_PATH ];
            sv_path_join ( cand, sizeof ( cand ), up, "OneDrive" );
            if ( sv_dir_exists ( cand ) )
                sv_strlcpy ( folder, cand, sizeof ( folder ) );
        }
    }
    if ( out_email && email_cap > 0 && email[ 0 ] )
        sv_strlcpy ( out_email, email, email_cap );
    if ( folder[ 0 ] && sv_dir_exists ( folder ) )
    {
        if ( out_dir && dir_cap > 0 )
            sv_strlcpy ( out_dir, folder, dir_cap );
        return true;
    }
    return false;
}

void sv_cloud_auto_resolve_modes ( SvConfig* cfg )
{
    if ( !cfg )
        return;
    // Google Drive: if DriveFS desktop client is installed/mounted, delegate sync to its local folder
    // unless the user explicitly forced OAuth API mode or explicitly configured a local_sync_dir.
    if ( cfg->gdrive.force_api_mode
         || ( ( cfg->gdrive.refresh_token[ 0 ] || cfg->gdrive.access_token[ 0 ] ) && !cfg->gdrive.use_local_sync ) )
    {
        cfg->gdrive.use_local_sync = false;
        cfg->gdrive.force_api_mode = true;
    }
    else if ( !( cfg->gdrive.use_local_sync && cfg->gdrive.local_sync_dir[ 0 ] ) )
    {
        char det_gd[ SV_MAX_PATH ] = "";
        if ( sv_detect_local_gdrive ( det_gd, sizeof ( det_gd ), nullptr ) && det_gd[ 0 ] )
        {
            cfg->gdrive.use_local_sync = true;
            sv_strlcpy ( cfg->gdrive.local_sync_dir, det_gd, sizeof ( cfg->gdrive.local_sync_dir ) );
            sv_path_normalize_win ( cfg->gdrive.local_sync_dir );
            if ( !cfg->gdrive.remote_folder[ 0 ]
                 || ( cfg->gdrive.enabled && sv_strcasecmp ( cfg->gdrive.remote_folder, "game_saver" ) == 0 ) )
            {
                char probe_gs[ SV_MAX_PATH ];
                sv_path_join ( probe_gs, sizeof ( probe_gs ), det_gd, "GameSaver" );
                if ( sv_dir_exists ( probe_gs ) )
                {
                    sv_strlcpy ( cfg->gdrive.remote_folder, "GameSaver", sizeof ( cfg->gdrive.remote_folder ) );
                }
                else if ( !cfg->gdrive.remote_folder[ 0 ] )
                {
                    sv_strlcpy ( cfg->gdrive.remote_folder, "game_saver", sizeof ( cfg->gdrive.remote_folder ) );
                }
            }
        }
        else
        {
            cfg->gdrive.use_local_sync = false;
        }
    }

    // Microsoft OneDrive: same auto-delegation rule.
    if ( cfg->onedrive.force_api_mode
         || ( ( cfg->onedrive.refresh_token[ 0 ] || cfg->onedrive.access_token[ 0 ] )
              && !cfg->onedrive.use_local_sync ) )
    {
        cfg->onedrive.use_local_sync = false;
        cfg->onedrive.force_api_mode = true;
    }
    else if ( !( cfg->onedrive.use_local_sync && cfg->onedrive.local_sync_dir[ 0 ] ) )
    {
        char det_od[ SV_MAX_PATH ] = "", det_email[ 128 ] = "";
        if ( sv_detect_local_onedrive ( det_od, sizeof ( det_od ), det_email, sizeof ( det_email ), nullptr )
             && det_od[ 0 ] )
        {
            cfg->onedrive.use_local_sync = true;
            sv_strlcpy ( cfg->onedrive.local_sync_dir, det_od, sizeof ( cfg->onedrive.local_sync_dir ) );
            sv_path_normalize_win ( cfg->onedrive.local_sync_dir );
            if ( !cfg->onedrive.account_email[ 0 ] && det_email[ 0 ] )
            {
                sv_strlcpy ( cfg->onedrive.account_email, det_email, sizeof ( cfg->onedrive.account_email ) );
            }
            if ( !cfg->onedrive.remote_folder[ 0 ]
                 || ( cfg->onedrive.enabled && sv_strcasecmp ( cfg->onedrive.remote_folder, "game_saver" ) == 0 ) )
            {
                char probe_gs[ SV_MAX_PATH ];
                sv_path_join ( probe_gs, sizeof ( probe_gs ), det_od, "GameSaver" );
                if ( sv_dir_exists ( probe_gs ) )
                {
                    sv_strlcpy ( cfg->onedrive.remote_folder, "GameSaver", sizeof ( cfg->onedrive.remote_folder ) );
                }
                else if ( !cfg->onedrive.remote_folder[ 0 ] )
                {
                    sv_strlcpy ( cfg->onedrive.remote_folder, "game_saver", sizeof ( cfg->onedrive.remote_folder ) );
                }
            }
        }
        else
        {
            cfg->onedrive.use_local_sync = false;
        }
    }
}

bool sv_detect_local_gdrive ( char* out_dir, size_t dir_cap, bool* out_app_installed )
{
    if ( out_dir && dir_cap > 0 )
        out_dir[ 0 ] = '\0';
    if ( out_app_installed )
    {
        *out_app_installed =
            sv_reg_key_exists ( "HKEY_CURRENT_USER\\Software\\Google\\DriveFS" ) || find_gdrive_exe ( nullptr, 0 );
    }
    // Check mounted Google DriveFS drive letters D:..Z: for "My Drive" / "我的云端硬盘"
    DWORD                    drives     = GetLogicalDrives ();
    static const char* const subnames[] = { "My Drive", "我的云端硬盘", "Meine Ablage", "Mon Drive" };
    for ( int d = 3; d < 26; ++d )
    {
        if ( !( drives & ( 1u << d ) ) )
            continue;
        char root[ 8 ];
        snprintf ( root, sizeof ( root ), "%c:\\", 'A' + d );
        for ( size_t s = 0; s < sizeof ( subnames ) / sizeof ( subnames[ 0 ] ); ++s )
        {
            char cand[ SV_MAX_PATH ];
            sv_path_join ( cand, sizeof ( cand ), root, subnames[ s ] );
            if ( sv_dir_exists ( cand ) )
            {
                if ( out_dir && dir_cap > 0 )
                    sv_strlcpy ( out_dir, cand, dir_cap );
                return true;
            }
        }
    }
    const char* up = getenv ( "USERPROFILE" );
    if ( up && up[ 0 ] )
    {
        char cand[ SV_MAX_PATH ];
        sv_path_join ( cand, sizeof ( cand ), up, "Google Drive" );
        if ( sv_dir_exists ( cand ) )
        {
            if ( out_dir && dir_cap > 0 )
                sv_strlcpy ( out_dir, cand, dir_cap );
            return true;
        }
    }
    return false;
}

static void normalize_remote_folder ( const SvOAuthCloudConfig* cfg, char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    const char* raw = ( cfg && cfg->remote_folder[ 0 ] ) ? cfg->remote_folder : "game_saver";
    while ( *raw == '/' || *raw == '\\' || *raw == ' ' )
        ++raw;
    sv_strlcpy ( out, raw, cap );
    size_t len = strlen ( out );
    while ( len > 0 && ( out[ len - 1 ] == '/' || out[ len - 1 ] == '\\' || out[ len - 1 ] == ' ' ) )
    {
        out[ --len ] = '\0';
    }
    for ( size_t i = 0; i < len; ++i )
    {
        if ( out[ i ] == '\\' )
            out[ i ] = '/';
    }
    if ( !out[ 0 ] )
        sv_strlcpy ( out, "game_saver", cap );
}

static bool has_archive_ext ( const char* name )
{
    if ( !name )
        return false;
    size_t nl = strlen ( name );
    if ( nl <= 4 )
        return false;
    const char* ext = name + nl - 4;
    return sv_strcasecmp ( ext, ".zip" ) == 0 || sv_strcasecmp ( ext, ".svb" ) == 0;
}

static void resolve_local_cloud_root ( const SvOAuthCloudConfig* cfg, char* out, size_t cap, char* legacy )
{
    char rf[ 256 ], selected[ SV_MAX_PATH ];
    normalize_remote_folder ( cfg, rf, sizeof ( rf ) );
    sv_path_normalize_win ( rf );
    sv_strlcpy ( selected, cfg->local_sync_dir, sizeof ( selected ) );
    sv_path_normalize_win ( selected );
    if ( legacy )
        legacy[ 0 ] = 0;

    // The picker accepts both the sync provider's root and the backup folder itself.
    size_t n = strlen ( selected ), m = strlen ( rf );
    bool   same_folder =
        n >= m && ( n == m || selected[ n - m - 1 ] == '\\' ) && sv_strcasecmp ( selected + n - m, rf ) == 0;
    const char* leaf = sv_path_basename ( selected );
    bool        default_alias =
        ( sv_strcasecmp ( rf, "game_saver" ) == 0
            && ( sv_strcasecmp ( leaf, "GameSaver" ) == 0 || sv_strcasecmp ( leaf, "SaveVault" ) == 0 ) )
        || ( sv_strcasecmp ( rf, "GameSaver" ) == 0 && sv_strcasecmp ( leaf, "game_saver" ) == 0 );
    if ( same_folder || default_alias )
    {
        sv_strlcpy ( out, selected, cap );
        // Older clients may have written here. Never use it as a write target.
        if ( legacy )
            sv_path_join ( legacy, SV_MAX_PATH, selected, rf );
    }
    else
    {
        sv_path_join ( out, cap, selected, rf );
    }
}

void sv_local_cloud_root ( const SvOAuthCloudConfig* cfg, char* out, size_t cap )
{
    resolve_local_cloud_root ( cfg, out, cap, nullptr );
}

static void local_cloud_collect_subdirs ( const char* root_dir, const char* skip, SvStrList* out_names )
{
    if ( !sv_dir_exists ( root_dir ) )
        return;
    char pat[ SV_MAX_PATH ];
    sv_path_join ( pat, sizeof ( pat ), root_dir, "*" );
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
        char name[ SV_MAX_NAME ];
        sv_wide_to_utf8_buf ( fd.cFileName, name, sizeof ( name ) );
        if ( skip && sv_strcasecmp ( name, skip ) == 0 )
            continue;
        sv_strlist_push_unique_ci ( out_names, name );
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );
}

static void local_cloud_list_subdirs ( const SvOAuthCloudConfig* cfg, SvStrList* out_names )
{
    char root[ SV_MAX_PATH ], legacy[ SV_MAX_PATH ];
    resolve_local_cloud_root ( cfg, root, sizeof ( root ), legacy );
    sv_strlist_init ( out_names );
    local_cloud_collect_subdirs ( root, legacy[ 0 ] ? sv_path_basename ( legacy ) : nullptr, out_names );
    if ( legacy[ 0 ] )
        local_cloud_collect_subdirs ( legacy, nullptr, out_names );
}

static uint64_t cloud_filetime_to_unix_ms ( FILETIME ft )
{
    ULARGE_INTEGER uli;
    uli.LowPart               = ft.dwLowDateTime;
    uli.HighPart              = ft.dwHighDateTime;
    const uint64_t epoch_diff = 116444736000000000ULL;
    if ( uli.QuadPart < epoch_diff )
        return 0;
    return ( uli.QuadPart - epoch_diff ) / 10000ULL;
}

static uint64_t parse_iso8601_utc_ms ( const char* s )
{
    if ( !s || !s[ 0 ] )
        return 0;
    int yr = 0, mo = 0, dy = 0, hr = 0, mn = 0, sc = 0;
    if ( sscanf ( s, "%4d-%2d-%2dT%2d:%2d:%2d", &yr, &mo, &dy, &hr, &mn, &sc ) != 6 )
    {
        if ( sscanf ( s, "%4d-%2d-%2d %2d:%2d:%2d", &yr, &mo, &dy, &hr, &mn, &sc ) != 6 )
            return 0;
    }
    struct tm ut = { 0 };
    ut.tm_year   = yr - 1900;
    ut.tm_mon    = mo - 1;
    ut.tm_mday   = dy;
    ut.tm_hour   = hr;
    ut.tm_min    = mn;
    ut.tm_sec    = sc;
    time_t sec   = _mkgmtime ( &ut );
    if ( sec == (time_t) -1 || sec < 0 )
        return 0;
    uint64_t    ms  = (uint64_t) sec * 1000ULL;
    const char* dot = strchr ( s + 19, '.' );
    if ( dot && isdigit ( (unsigned char) dot[ 1 ] ) )
    {
        uint64_t frac  = 0;
        int      scale = 100;
        for ( const char* p = dot + 1; isdigit ( (unsigned char) *p ) && scale >= 1; ++p, scale /= 10 )
        {
            frac += (uint64_t) ( *p - '0' ) * (uint64_t) scale;
        }
        ms += frac;
    }
    return ms;
}

static void local_cloud_collect_files (
    const char* root,
    const char* rel_dir,
    SvStrList*  out_names,
    SvStrList*  out_sizes,
    SvStrList*  out_mtimes
)
{
    char dir[ SV_MAX_PATH ], pat[ SV_MAX_PATH ];
    sv_path_join ( dir, sizeof ( dir ), root, rel_dir );
    if ( !sv_dir_exists ( dir ) )
        return;
    sv_path_join ( pat, sizeof ( pat ), dir, "*" );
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
        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
            continue;
        // Skip 0-byte corrupt/placeholder files so sync re-uploads and atomically replaces them
        if ( fd.nFileSizeHigh == 0 && fd.nFileSizeLow == 0 )
            continue;
        char name[ SV_MAX_NAME ];
        sv_wide_to_utf8_buf ( fd.cFileName, name, sizeof ( name ) );
        if ( !name[ 0 ] || name[ 0 ] == '.' )
            continue;
        if ( has_archive_ext ( name ) && !sv_strlist_contains_ci ( out_names, name ) )
        {
            uint64_t fsz = ( (uint64_t) fd.nFileSizeHigh << 32 ) | fd.nFileSizeLow;
            uint64_t fmt = cloud_filetime_to_unix_ms ( fd.ftLastWriteTime );
            char     s_sz[ 32 ], s_mt[ 32 ];
            snprintf ( s_sz, sizeof ( s_sz ), "%llu", (unsigned long long) fsz );
            snprintf ( s_mt, sizeof ( s_mt ), "%llu", (unsigned long long) fmt );
            sv_strlist_push ( out_names, name );
            if ( out_sizes )
                sv_strlist_push ( out_sizes, s_sz );
            if ( out_mtimes )
                sv_strlist_push ( out_mtimes, s_mt );
        }
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );
}

static SvStatus local_cloud_list_files (
    const SvOAuthCloudConfig* cfg,
    const char*               rel_dir,
    SvStrList*                out_names,
    SvStrList*                out_sizes,
    SvStrList*                out_mtimes,
    size_t*                   writable_count
)
{
    char root[ SV_MAX_PATH ], legacy[ SV_MAX_PATH ];
    resolve_local_cloud_root ( cfg, root, sizeof ( root ), legacy );
    sv_strlist_init ( out_names );
    if ( out_sizes )
        sv_strlist_init ( out_sizes );
    if ( out_mtimes )
        sv_strlist_init ( out_mtimes );
    local_cloud_collect_files ( root, rel_dir, out_names, out_sizes, out_mtimes );
    *writable_count = out_names->count;
    if ( legacy[ 0 ] )
        local_cloud_collect_files ( legacy, rel_dir, out_names, out_sizes, out_mtimes );
    return SV_OK;
}

static bool get_file_size_u64 ( const char* path, uint64_t* out_sz )
{
    if ( !path || !out_sz )
        return false;
    wchar_t* wp = sv_utf8_to_wide ( path );
    if ( !wp )
        return false;
    WIN32_FILE_ATTRIBUTE_DATA fad;
    bool                      ok = GetFileAttributesExW ( wp, GetFileExInfoStandard, &fad )
                                && !( fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY );
    free ( wp );
    if ( !ok )
        return false;
    *out_sz = ( (uint64_t) fad.nFileSizeHigh << 32 ) | fad.nFileSizeLow;
    return true;
}

static SvStatus local_cloud_upload_file_ex (
    const SvOAuthCloudConfig* cfg,
    const char*               rel_path,
    const char*               local_file,
    bool                      force_replace,
    char*                     err_buf,
    size_t                    err_cap
)
{
    static volatile LONG s_stage_seq = 0;
    char                 root[ SV_MAX_PATH ], dst[ SV_MAX_PATH ], parent[ SV_MAX_PATH ];
    sv_local_cloud_root ( cfg, root, sizeof ( root ) );
    sv_path_join ( dst, sizeof ( dst ), root, rel_path );
    sv_path_dirname ( parent, sizeof ( parent ), dst );
    if ( !sv_ensure_dir ( parent ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "无法创建本机云盘同步目录", err_cap );
        return SV_ERR_IO;
    }

    uint64_t src_sz = 0;
    if ( !get_file_size_u64 ( local_file, &src_sz ) || src_sz == 0 )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "本地备份归档无效或为空", err_cap );
        return SV_ERR_IO;
    }

    // If destination already exists with matching non-zero size, treat as already uploaded
    // unless an explicit timestamp-newer overwrite was requested.
    uint64_t dst_sz = 0;
    if ( !force_replace && get_file_size_u64 ( dst, &dst_sz ) && dst_sz == src_sz )
    {
        return SV_ERR_CONFLICT;
    }

    char src_sha[ 65 ] = "";
    if ( !sv_sha256_file_hex ( local_file, src_sha ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "计算本地归档 SHA-256 失败", err_cap );
        return SV_ERR_IO;
    }

    char tmp_name[ 96 ], tmp_path[ SV_MAX_PATH ];
    snprintf (
        tmp_name,
        sizeof ( tmp_name ),
        ".uploading_%lu_%ld.tmp",
        GetCurrentProcessId (),
        InterlockedIncrement ( &s_stage_seq )
    );
    sv_path_join ( tmp_path, sizeof ( tmp_path ), parent, tmp_name );

    wchar_t* ws = sv_utf8_to_wide ( local_file );
    wchar_t* wt = sv_utf8_to_wide ( tmp_path );
    wchar_t* wd = sv_utf8_to_wide ( dst );
    if ( !ws || !wt || !wd )
    {
        free ( ws );
        free ( wt );
        free ( wd );
        return SV_ERR_IO;
    }

    HANDLE hs = CreateFileW (
        ws,
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_SEQUENTIAL_SCAN,
        nullptr
    );
    HANDLE ht = CreateFileW (
        wt,
        GENERIC_WRITE,
        0,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_TEMPORARY,
        nullptr
    );
    bool write_ok = false;
    if ( hs != INVALID_HANDLE_VALUE && ht != INVALID_HANDLE_VALUE )
    {
        uint8_t* buf = (uint8_t*) malloc ( 262144 );
        if ( buf )
        {
            write_ok = true;
            for ( ;; )
            {
                DWORD rd = 0;
                if ( !ReadFile ( hs, buf, 262144, &rd, nullptr ) )
                {
                    write_ok = false;
                    break;
                }
                if ( rd == 0 )
                    break;
                DWORD wr = 0;
                if ( !WriteFile ( ht, buf, rd, &wr, nullptr ) || wr != rd )
                {
                    write_ok = false;
                    break;
                }
            }
            free ( buf );
        }
        if ( write_ok && !FlushFileBuffers ( ht ) )
            write_ok = false;
    }
    if ( hs != INVALID_HANDLE_VALUE )
        CloseHandle ( hs );
    if ( ht != INVALID_HANDLE_VALUE )
        CloseHandle ( ht );

    if ( !write_ok )
    {
        DeleteFileW ( wt );
        free ( ws );
        free ( wt );
        free ( wd );
        if ( err_buf )
            sv_strlcpy ( err_buf, "写入本机云盘暂存文件失败", err_cap );
        return SV_ERR_IO;
    }

    // Verify staged file size and SHA-256 match source before publishing
    uint64_t tmp_sz        = 0;
    char     tmp_sha[ 65 ] = "";
    if ( !get_file_size_u64 ( tmp_path, &tmp_sz ) || tmp_sz != src_sz || !sv_sha256_file_hex ( tmp_path, tmp_sha )
         || sv_strcasecmp ( tmp_sha, src_sha ) != 0 )
    {
        DeleteFileW ( wt );
        free ( ws );
        free ( wt );
        free ( wd );
        if ( err_buf )
            sv_strlcpy ( err_buf, "本机云盘写入完整性校验失败 (SHA-256 不一致)", err_cap );
        return SV_ERR_IO;
    }

    // Clear hidden attribute before atomic publish into sync folder
    SetFileAttributesW ( wt, FILE_ATTRIBUTE_NORMAL );
    BOOL moved = MoveFileExW ( wt, wd, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH );
    if ( !moved )
    {
        DeleteFileW ( wt );
        free ( ws );
        free ( wt );
        free ( wd );
        if ( err_buf )
            sv_strlcpy ( err_buf, "原子发布到本机云盘同步目录失败", err_cap );
        return SV_ERR_IO;
    }
    free ( ws );
    free ( wt );
    free ( wd );
    return SV_OK;
}

static SvStatus local_cloud_upload_file (
    const SvOAuthCloudConfig* cfg,
    const char*               rel_path,
    const char*               local_file,
    char*                     err_buf,
    size_t                    err_cap
)
{
    return local_cloud_upload_file_ex ( cfg, rel_path, local_file, false, err_buf, err_cap );
}

static SvStatus local_cloud_download_file (
    const SvOAuthCloudConfig* cfg,
    const char*               rel_path,
    const char*               local_file,
    char*                     err_buf,
    size_t                    err_cap
)
{
    char root[ SV_MAX_PATH ], legacy[ SV_MAX_PATH ], src[ SV_MAX_PATH ];
    resolve_local_cloud_root ( cfg, root, sizeof ( root ), legacy );
    sv_path_join ( src, sizeof ( src ), root, rel_path );
    uint64_t size = 0;
    if ( legacy[ 0 ] && ( !get_file_size_u64 ( src, &size ) || !size ) )
        sv_path_join ( src, sizeof ( src ), legacy, rel_path );
    if ( !sv_copy_file ( src, local_file ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "从本机云盘同步目录读取失败", err_cap );
        return SV_ERR_IO;
    }
    return SV_OK;
}

static SvStatus local_cloud_delete_file (
    const SvOAuthCloudConfig* cfg,
    const char*               rel_path,
    char*                     err_buf,
    size_t                    err_cap
)
{
    char root[ SV_MAX_PATH ], dst[ SV_MAX_PATH ];
    sv_local_cloud_root ( cfg, root, sizeof ( root ) );
    sv_path_join ( dst, sizeof ( dst ), root, rel_path );
    wchar_t* wd = sv_utf8_to_wide ( dst );
    if ( !wd )
        return SV_ERR_IO;
    BOOL  ok  = DeleteFileW ( wd );
    DWORD err = GetLastError ();
    free ( wd );
    if ( !ok && err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "删除本机云盘同步目录旧备份失败", err_cap );
        return SV_ERR_IO;
    }
    return SV_OK;
}

// ======================================================================
// Shared URL / Auth / OAuth2 Loopback helpers
// ======================================================================
static void join_url ( const char* base, const char* rel, char* out, size_t cap )
{
    char b[ 1024 ];
    sv_strlcpy ( b, base ? base : "", sizeof ( b ) );
    size_t bl = strlen ( b );
    while ( bl > 0 && b[ bl - 1 ] == '/' )
        b[ --bl ] = '\0';
    if ( !rel || !rel[ 0 ] )
    {
        sv_strlcpy ( out, b, cap );
        return;
    }
    while ( *rel == '/' )
        ++rel;
    snprintf ( out, cap, "%s/%s", b, rel );
}

static void url_decode_inplace ( char* s )
{
    char *r = s, *w = s;
    while ( *r )
    {
        if ( r[ 0 ] == '%' && isxdigit ( (unsigned char) r[ 1 ] ) && isxdigit ( (unsigned char) r[ 2 ] ) )
        {
            char hex[ 3 ] = { r[ 1 ], r[ 2 ], '\0' };
            *w++          = (char) strtol ( hex, nullptr, 16 );
            r += 3;
        }
        else if ( *r == '+' )
        {
            *w++ = ' ';
            ++r;
        }
        else
        {
            *w++ = *r++;
        }
    }
    *w = '\0';
}

// Use the same URL parser as the transport. A port or scheme change also
// crosses a credential boundary, even when the hostname stays the same.
typedef struct DavOrigin
{
    wchar_t host[ 256 ];
    INTERNET_SCHEME scheme;
    INTERNET_PORT   port;
} DavOrigin;

static bool dav_origin ( const char* url, DavOrigin* origin )
{
    if ( !url || !url[ 0 ] || strpbrk ( url, "\\\r\n\t?#" ) )
        return false;
    wchar_t wide[ 512 ];
    if ( !MultiByteToWideChar ( CP_UTF8, MB_ERR_INVALID_CHARS, url, -1, wide, 512 ) )
        return false;
    URL_COMPONENTS uc   = { 0 };
    uc.dwStructSize     = sizeof ( uc );
    uc.lpszHostName     = origin->host;
    uc.dwHostNameLength = _countof ( origin->host );
    if ( !WinHttpCrackUrl ( wide, 0, ICU_REJECT_USERPWD, &uc ) || !uc.dwHostNameLength || !uc.nPort
         || ( uc.nScheme != INTERNET_SCHEME_HTTP && uc.nScheme != INTERNET_SCHEME_HTTPS )
         || wcspbrk ( origin->host, L" @" ) )
        return false;
    origin->scheme = uc.nScheme;
    origin->port   = uc.nPort;
    return true;
}

bool sv_webdav_same_origin ( const char* a, const char* b )
{
    DavOrigin x, y;
    return dav_origin ( a, &x ) && dav_origin ( b, &y ) && x.scheme == y.scheme && x.port == y.port
        && CompareStringOrdinal ( x.host, -1, y.host, -1, TRUE ) == CSTR_EQUAL;
}

bool sv_webdav_is_jianguoyun ( const char* url )
{
    return sv_webdav_same_origin ( url, "https://dav.jianguoyun.com/" );
}

static bool build_basic_auth ( const char* user, const char* pass, char* out_hdr, size_t cap )
{
    char raw[ 512 ];
    int n = snprintf ( raw, sizeof ( raw ), "%s:%s", user ? user : "", pass ? pass : "" );
    char* b64 = n > 0 && (size_t) n < sizeof ( raw )
                    ? sv_base64_encode ( (const uint8_t*) raw, (size_t) n, false ) : nullptr;
    SecureZeroMemory ( raw, sizeof ( raw ) );
    if ( !b64 )
        return false;
    n = snprintf ( out_hdr, cap, "Basic %s", b64 );
    SecureZeroMemory ( b64, strlen ( b64 ) );
    free ( b64 );
    return n > 0 && (size_t) n < cap;
}

static void extract_oauth_error ( const char* body, int status_code, char* err_buf, size_t err_cap )
{
    if ( !err_buf || err_cap == 0 )
        return;
    if ( body )
    {
        cJSON* j = cJSON_Parse ( body );
        if ( j )
        {
            const cJSON* ed = cJSON_GetObjectItemCaseSensitive ( j, "error_description" );
            const cJSON* er = cJSON_GetObjectItemCaseSensitive ( j, "error" );
            if ( cJSON_IsString ( ed ) && ed->valuestring && ed->valuestring[ 0 ] )
            {
                snprintf ( err_buf, err_cap, "授权失败 (HTTP %d): %.160s", status_code, ed->valuestring );
                cJSON_Delete ( j );
                return;
            }
            if ( cJSON_IsString ( er ) && er->valuestring && er->valuestring[ 0 ] )
            {
                snprintf ( err_buf, err_cap, "授权失败 (HTTP %d): %.160s", status_code, er->valuestring );
                cJSON_Delete ( j );
                return;
            }
            cJSON_Delete ( j );
        }
    }
    snprintf ( err_buf, err_cap, "Token 交换失败 (HTTP %d)", status_code );
}

static bool extract_query_param ( const char* req, const char* key, char* out, size_t cap )
{
    if ( !req || !key || !out || cap == 0 )
        return false;
    out[ 0 ] = '\0';
    // Restrict search to the request line (first line)
    const char* eol      = strpbrk ( req, "\r\n" );
    size_t      line_len = eol ? (size_t) ( eol - req ) : strlen ( req );
    size_t      klen     = strlen ( key );
    for ( size_t i = 0; i + klen + 1 < line_len; ++i )
    {
        if ( ( i == 0 || req[ i - 1 ] == '?' || req[ i - 1 ] == '&' ) && strncmp ( req + i, key, klen ) == 0
             && req[ i + klen ] == '=' )
        {
            const char* val = req + i + klen + 1;
            size_t      w   = 0;
            while ( *val && *val != '&' && *val != ' ' && *val != '\r' && *val != '\n' && w + 1 < cap )
            {
                out[ w++ ] = *val++;
            }
            out[ w ] = '\0';
            url_decode_inplace ( out );
            return true;
        }
    }
    return false;
}

static bool oauth_pkce_browser_flow (
    const char* auth_endpoint,
    const char* token_endpoint,
    const char* client_id,
    const char* client_secret,
    const char* scope,
    const char* extra_params,
    int         preferred_port,
    const char* fixed_redirect_uri,
    char*       out_access,
    size_t      access_cap,
    char*       out_refresh,
    size_t      refresh_cap,
    uint64_t*   out_expires_at,
    char*       err_buf,
    size_t      err_cap
)
{
    if ( !client_id || !client_id[ 0 ] )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Client ID is required.", err_cap );
        return false;
    }

    LONG my_gen = InterlockedIncrement ( &s_oauth_gen );

    WSADATA wsa;
    if ( WSAStartup ( MAKEWORD ( 2, 2 ), &wsa ) != 0 )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "WSAStartup failed.", err_cap );
        return false;
    }

    SOCKET srv4   = INVALID_SOCKET;
    SOCKET srv6   = INVALID_SOCKET;
    int    port   = preferred_port;
    bool   bound4 = false;

    for ( int attempt = 0; attempt < ( preferred_port > 0 ? 8 : 1 ); ++attempt )
    {
        srv4 = socket ( AF_INET, SOCK_STREAM, IPPROTO_TCP );
        if ( srv4 == INVALID_SOCKET )
            break;
        BOOL reuse = TRUE;
        setsockopt ( srv4, SOL_SOCKET, SO_REUSEADDR, (const char*) &reuse, sizeof ( reuse ) );
        struct sockaddr_in addr4 = { 0 };
        addr4.sin_family         = AF_INET;
        addr4.sin_addr.s_addr    = htonl ( INADDR_LOOPBACK );
        addr4.sin_port           = htons ( (u_short) ( preferred_port > 0 ? preferred_port : 0 ) );
        if ( bind ( srv4, (struct sockaddr*) &addr4, sizeof ( addr4 ) ) == 0 && listen ( srv4, 4 ) == 0 )
        {
            int alen = sizeof ( addr4 );
            getsockname ( srv4, (struct sockaddr*) &addr4, &alen );
            port   = ntohs ( addr4.sin_port );
            bound4 = true;
            break;
        }
        closesocket ( srv4 );
        srv4 = INVALID_SOCKET;
        if ( preferred_port > 0 )
            Sleep ( 100 );
    }

    if ( preferred_port > 0 )
    {
        srv6 = socket ( AF_INET6, SOCK_STREAM, IPPROTO_TCP );
        if ( srv6 != INVALID_SOCKET )
        {
            int  v6only = 1;
            BOOL reuse  = TRUE;
            setsockopt ( srv6, IPPROTO_IPV6, IPV6_V6ONLY, (const char*) &v6only, sizeof ( v6only ) );
            setsockopt ( srv6, SOL_SOCKET, SO_REUSEADDR, (const char*) &reuse, sizeof ( reuse ) );
            struct sockaddr_in6 addr6 = { 0 };
            addr6.sin6_family         = AF_INET6;
            addr6.sin6_addr           = in6addr_loopback;
            addr6.sin6_port           = htons ( (u_short) port );
            if ( bind ( srv6, (struct sockaddr*) &addr6, sizeof ( addr6 ) ) != 0 || listen ( srv6, 4 ) != 0 )
            {
                closesocket ( srv6 );
                srv6 = INVALID_SOCKET;
            }
        }
    }

    if ( !bound4 && srv6 == INVALID_SOCKET )
    {
        WSACleanup ();
        if ( err_buf )
        {
            if ( preferred_port > 0 )
                snprintf ( err_buf, err_cap, "本地回调端口 %d 被占用，请关闭占用程序后重试。", preferred_port );
            else
                sv_strlcpy ( err_buf, "Failed to bind loopback callback server.", err_cap );
        }
        return false;
    }

    uint8_t rand_bytes[ 32 ];
    sv_random_bytes ( rand_bytes, sizeof ( rand_bytes ) );
    char*   verifier = sv_base64_encode ( rand_bytes, sizeof ( rand_bytes ), true );
    uint8_t chal_hash[ 32 ];
    sv_sha256_bytes ( verifier, strlen ( verifier ), chal_hash );
    char* challenge = sv_base64_encode ( chal_hash, 32, true );

    char redir[ 256 ], enc_redir[ 512 ], enc_cid[ 256 ], enc_scope[ 512 ];
    if ( fixed_redirect_uri && fixed_redirect_uri[ 0 ] )
    {
        sv_strlcpy ( redir, fixed_redirect_uri, sizeof ( redir ) );
    }
    else
    {
        snprintf ( redir, sizeof ( redir ), "http://127.0.0.1:%d/callback", port );
    }
    sv_url_encode ( redir, enc_redir, sizeof ( enc_redir ) );
    sv_url_encode ( client_id, enc_cid, sizeof ( enc_cid ) );
    sv_url_encode ( scope, enc_scope, sizeof ( enc_scope ) );

    char auth_url[ 2048 ];
    snprintf (
        auth_url,
        sizeof ( auth_url ),
        "%s?client_id=%s&response_type=code&redirect_uri=%s&scope=%s"
        "&code_challenge=%s&code_challenge_method=S256%s",
        auth_endpoint,
        enc_cid,
        enc_redir,
        enc_scope,
        challenge,
        extra_params ? extra_params : ""
    );

    bool     launched = false;
    wchar_t* wurl     = sv_utf8_to_wide ( auth_url );
    if ( wurl )
    {
        HINSTANCE sh = ShellExecuteW ( nullptr, L"open", wurl, nullptr, nullptr, SW_SHOWNORMAL );
        launched     = ( (INT_PTR) sh > 32 );
        free ( wurl );
    }

    if ( !launched )
    {
        if ( srv4 != INVALID_SOCKET )
            closesocket ( srv4 );
        if ( srv6 != INVALID_SOCKET )
            closesocket ( srv6 );
        WSACleanup ();
        free ( verifier );
        free ( challenge );
        if ( err_buf )
            sv_strlcpy ( err_buf, "无法拉起默认浏览器进行登录授权，请检查系统默认浏览器设置。", err_cap );
        return false;
    }

    char      auth_code[ 1024 ] = "";
    char      auth_err[ 256 ]   = "";
    bool      superseded        = false;
    ULONGLONG start_ms          = GetTickCount64 ();

    while ( GetTickCount64 () - start_ms < 150000ULL )
    {
        if ( InterlockedCompareExchange ( &s_oauth_gen, 0, 0 ) != my_gen )
        {
            superseded = true;
            break;
        }
        fd_set fds;
        FD_ZERO ( &fds );
        if ( srv4 != INVALID_SOCKET )
            FD_SET ( srv4, &fds );
        if ( srv6 != INVALID_SOCKET )
            FD_SET ( srv6, &fds );
        struct timeval tv  = { .tv_sec = 0, .tv_usec = 250000 };
        int            sel = select ( 0, &fds, nullptr, nullptr, &tv );
        if ( sel <= 0 )
            continue;

        SOCKET ready[ 2 ] = { INVALID_SOCKET, INVALID_SOCKET };
        int    rcnt       = 0;
        if ( srv4 != INVALID_SOCKET && FD_ISSET ( srv4, &fds ) )
            ready[ rcnt++ ] = srv4;
        if ( srv6 != INVALID_SOCKET && FD_ISSET ( srv6, &fds ) )
            ready[ rcnt++ ] = srv6;

        bool got_result = false;
        for ( int ri = 0; ri < rcnt && !got_result; ++ri )
        {
            SOCKET cli = accept ( ready[ ri ], nullptr, nullptr );
            if ( cli == INVALID_SOCKET )
                continue;
            struct timeval rtv = { .tv_sec = 2, .tv_usec = 0 };
            setsockopt ( cli, SOL_SOCKET, SO_RCVTIMEO, (const char*) &rtv, sizeof ( rtv ) );

            char req[ 4096 ] = { 0 };
            int  r           = recv ( cli, req, sizeof ( req ) - 1, 0 );
            if ( r > 0 )
            {
                if ( extract_query_param ( req, "code", auth_code, sizeof ( auth_code ) ) && auth_code[ 0 ] )
                {
                    const char* html =
                        "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\n\r\n"
                        "<!DOCTYPE html><html><meta charset='utf-8'><body style='font-family:Segoe UI,Microsoft YaHei "
                        "UI,sans-serif;text-align:center;padding:56px;background:#111318;color:#f3f4f6;'>"
                        "<h2 style='color:#60cdff;'>Game Saver 网页授权成功</h2><p>已允许 Game Saver "
                        "访问您的云端硬盘，后续备份将通过云端 API 自动同步。您可以关闭此标签页并返回 Game Saver。</p>"
                        "</body></html>";
                    send ( cli, html, (int) strlen ( html ), 0 );
                    got_result = true;
                }
                else if ( extract_query_param ( req, "error", auth_err, sizeof ( auth_err ) ) )
                {
                    const char* html =
                        "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\n\r\n"
                        "<!DOCTYPE html><html><meta charset='utf-8'><body style='font-family:Segoe UI,Microsoft YaHei "
                        "UI,sans-serif;text-align:center;padding:56px;background:#111318;color:#f3f4f6;'>"
                        "<h2 style='color:#f87171;'>授权已取消</h2><p>您可在 Game Saver 中重新发起浏览器登录。</p>"
                        "</body></html>";
                    send ( cli, html, (int) strlen ( html ), 0 );
                    got_result = true;
                }
                else
                {
                    // Ignore /favicon.ico or browser speculative connections without dropping the wait loop
                    const char* nocontent = "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n";
                    send ( cli, nocontent, (int) strlen ( nocontent ), 0 );
                }
            }
            closesocket ( cli );
        }
        if ( got_result )
            break;
    }

    if ( srv4 != INVALID_SOCKET )
        closesocket ( srv4 );
    if ( srv6 != INVALID_SOCKET )
        closesocket ( srv6 );
    WSACleanup ();

    if ( !auth_code[ 0 ] )
    {
        free ( verifier );
        free ( challenge );
        if ( err_buf )
        {
            if ( auth_err[ 0 ] )
                snprintf ( err_buf, err_cap, "浏览器授权未完成 (%s)", auth_err );
            else if ( superseded )
                sv_strlcpy ( err_buf, "已切换为新的浏览器登录请求。", err_cap );
            else
                sv_strlcpy ( err_buf, "浏览器登录超时或已取消，可重新点击一键登录。", err_cap );
        }
        return false;
    }

    char enc_code[ 1024 ], enc_ver[ 256 ], enc_sec[ 560 ] = "";
    sv_url_encode ( auth_code, enc_code, sizeof ( enc_code ) );
    sv_url_encode ( verifier, enc_ver, sizeof ( enc_ver ) );
    if ( client_secret && client_secret[ 0 ] )
    {
        char tmp_sec[ 512 ];
        sv_url_encode ( client_secret, tmp_sec, sizeof ( tmp_sec ) );
        snprintf ( enc_sec, sizeof ( enc_sec ), "&client_secret=%s", tmp_sec );
    }

    char post_body[ 2560 ];
    snprintf (
        post_body,
        sizeof ( post_body ),
        "grant_type=authorization_code&client_id=%s%s&code=%s&redirect_uri=%s&code_verifier=%s",
        enc_cid,
        enc_sec,
        enc_code,
        enc_redir,
        enc_ver
    );

    free ( verifier );
    free ( challenge );

    SvHttpHeader   hdrs[ 1 ] = { { "Content-Type", "application/x-www-form-urlencoded" } };
    SvHttpResponse resp;
    if ( !sv_http_request ( "POST", token_endpoint, hdrs, 1, post_body, strlen ( post_body ), &resp ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, resp.error_msg, err_cap );
        sv_http_response_free ( &resp );
        return false;
    }

    bool   ok   = false;
    cJSON* json = resp.body ? cJSON_Parse ( resp.body ) : nullptr;
    if ( resp.status_code >= 200 && resp.status_code < 300 && json )
    {
        const cJSON* at = cJSON_GetObjectItemCaseSensitive ( json, "access_token" );
        const cJSON* rt = cJSON_GetObjectItemCaseSensitive ( json, "refresh_token" );
        const cJSON* ex = cJSON_GetObjectItemCaseSensitive ( json, "expires_in" );
        if ( cJSON_IsString ( at ) && at->valuestring )
        {
            sv_strlcpy ( out_access, at->valuestring, access_cap );
            if ( cJSON_IsString ( rt ) && rt->valuestring )
                sv_strlcpy ( out_refresh, rt->valuestring, refresh_cap );
            uint64_t ttl = cJSON_IsNumber ( ex ) ? (uint64_t) ex->valuedouble : 3600ULL;
            if ( out_expires_at )
                *out_expires_at = sv_now_unix_sec () + ttl;
            ok = true;
        }
    }
    if ( !ok )
    {
        extract_oauth_error ( resp.body, resp.status_code, err_buf, err_cap );
    }
    if ( json )
        cJSON_Delete ( json );
    sv_http_response_free ( &resp );
    return ok;
}

static bool oauth_refresh_impl (
    const char*         token_endpoint,
    SvOAuthCloudConfig* cfg,
    const char*         effective_cid,
    const char*         effective_secret,
    bool                send_secret,
    char*               err_buf,
    size_t              err_cap
)
{
    if ( !cfg || !effective_cid || !effective_cid[ 0 ] || !cfg->refresh_token[ 0 ] )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "缺少 Refresh Token，请重新浏览器登录授权。", err_cap );
        return false;
    }
    char enc_cid[ 256 ], enc_rt[ 1024 ], enc_sec[ 560 ] = "";
    sv_url_encode ( effective_cid, enc_cid, sizeof ( enc_cid ) );
    sv_url_encode ( cfg->refresh_token, enc_rt, sizeof ( enc_rt ) );
    if ( send_secret && effective_secret && effective_secret[ 0 ] )
    {
        char ts[ 512 ];
        sv_url_encode ( effective_secret, ts, sizeof ( ts ) );
        snprintf ( enc_sec, sizeof ( enc_sec ), "&client_secret=%s", ts );
    }
    char body[ 2048 ];
    snprintf (
        body,
        sizeof ( body ),
        "grant_type=refresh_token&client_id=%s%s&refresh_token=%s",
        enc_cid,
        enc_sec,
        enc_rt
    );

    SvHttpHeader   hdrs[ 1 ] = { { "Content-Type", "application/x-www-form-urlencoded" } };
    SvHttpResponse resp;
    if ( !sv_http_request ( "POST", token_endpoint, hdrs, 1, body, strlen ( body ), &resp ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, resp.error_msg, err_cap );
        sv_http_response_free ( &resp );
        return false;
    }

    bool   ok   = false;
    cJSON* json = resp.body ? cJSON_Parse ( resp.body ) : nullptr;
    if ( resp.status_code >= 200 && resp.status_code < 300 && json )
    {
        const cJSON* at = cJSON_GetObjectItemCaseSensitive ( json, "access_token" );
        const cJSON* rt = cJSON_GetObjectItemCaseSensitive ( json, "refresh_token" );
        const cJSON* ex = cJSON_GetObjectItemCaseSensitive ( json, "expires_in" );
        if ( cJSON_IsString ( at ) && at->valuestring )
        {
            sv_strlcpy ( cfg->access_token, at->valuestring, sizeof ( cfg->access_token ) );
            if ( cJSON_IsString ( rt ) && rt->valuestring )
                sv_strlcpy ( cfg->refresh_token, rt->valuestring, sizeof ( cfg->refresh_token ) );
            uint64_t ttl         = cJSON_IsNumber ( ex ) ? (uint64_t) ex->valuedouble : 3600ULL;
            cfg->expires_at_unix = sv_now_unix_sec () + ttl;
            ok                   = true;
        }
    }
    if ( !ok )
        extract_oauth_error ( resp.body, resp.status_code, err_buf, err_cap );
    if ( json )
        cJSON_Delete ( json );
    sv_http_response_free ( &resp );
    return ok;
}

// ======================================================================
// WebDAV implementation (rclone.exe powered, with WinHTTP fallback)
// ======================================================================
static wchar_t* build_rclone_env_block ( const SvWebDavConfig* wd )
{
    char obs_pass[ 512 ] = "";
    if ( wd->password[ 0 ] )
    {
        if ( !sv_obscure_encode ( wd->password, obs_pass, sizeof ( obs_pass ) ) )
            return nullptr;
    }

    // Inherit current environment + append RCLONE_CONFIG_GSDAV_* (only in child block!)
    LPWCH  cur_env = GetEnvironmentStringsW ();
    size_t cur_len = 0;
    if ( cur_env )
    {
        const wchar_t* p = cur_env;
        while ( *p )
        {
            size_t l = wcslen ( p ) + 1;
            cur_len += l;
            p += l;
        }
    }

    char extra_kv[ 5 ][ 1024 ];
    int  extra_n = 0;
    snprintf ( extra_kv[ extra_n++ ], sizeof ( extra_kv[ 0 ] ), "RCLONE_CONFIG_GSDAV_TYPE=webdav" );
    snprintf ( extra_kv[ extra_n++ ], sizeof ( extra_kv[ 0 ] ), "RCLONE_CONFIG_GSDAV_URL=%s", wd->url );
    snprintf ( extra_kv[ extra_n++ ], sizeof ( extra_kv[ 0 ] ), "RCLONE_CONFIG_GSDAV_VENDOR=other" );
    if ( wd->username[ 0 ] )
    {
        snprintf ( extra_kv[ extra_n++ ], sizeof ( extra_kv[ 0 ] ), "RCLONE_CONFIG_GSDAV_USER=%s", wd->username );
    }
    if ( obs_pass[ 0 ] )
    {
        snprintf ( extra_kv[ extra_n++ ], sizeof ( extra_kv[ 0 ] ), "RCLONE_CONFIG_GSDAV_PASS=%s", obs_pass );
    }
    SecureZeroMemory ( obs_pass, sizeof ( obs_pass ) );

    size_t   extra_wlen = 0;
    wchar_t* wkv[ 5 ]   = { nullptr };
    for ( int i = 0; i < extra_n; ++i )
    {
        wkv[ i ] = sv_utf8_to_wide ( extra_kv[ i ] );
        SecureZeroMemory ( extra_kv[ i ], sizeof ( extra_kv[ i ] ) );
        if ( wkv[ i ] )
            extra_wlen += wcslen ( wkv[ i ] ) + 1;
    }

    wchar_t* block = (wchar_t*) calloc ( cur_len + extra_wlen + 2, sizeof ( wchar_t ) );
    if ( block )
    {
        size_t pos = 0;
        if ( cur_env && cur_len > 0 )
        {
            // Skip any pre-existing RCLONE_CONFIG_GSDAV_* from parent
            const wchar_t* p = cur_env;
            while ( *p )
            {
                size_t l = wcslen ( p ) + 1;
                if ( _wcsnicmp ( p, L"RCLONE_CONFIG_GSDAV_", 20 ) != 0 )
                {
                    memcpy ( block + pos, p, l * sizeof ( wchar_t ) );
                    pos += l;
                }
                p += l;
            }
        }
        for ( int i = 0; i < extra_n; ++i )
        {
            if ( !wkv[ i ] )
                continue;
            size_t l = wcslen ( wkv[ i ] ) + 1;
            memcpy ( block + pos, wkv[ i ], l * sizeof ( wchar_t ) );
            pos += l;
        }
        block[ pos ] = L'\0';
    }

    for ( int i = 0; i < extra_n; ++i )
    {
        if ( wkv[ i ] )
        {
            SecureZeroMemory ( wkv[ i ], wcslen ( wkv[ i ] ) * sizeof ( wchar_t ) );
            free ( wkv[ i ] );
        }
    }
    if ( cur_env )
        FreeEnvironmentStringsW ( cur_env );
    return block;
}

static bool rclone_webdav_run (
    const SvWebDavConfig* wd,
    const char*           args_utf8,
    DWORD*                out_exit,
    char**                out_stdout,
    char*                 err_buf,
    size_t                err_cap
)
{
    if ( out_exit )
        *out_exit = (DWORD) -1;
    if ( out_stdout )
        *out_stdout = nullptr;
    char rclone_exe[ SV_MAX_PATH ];
    if ( !sv_find_rclone_exe ( rclone_exe, sizeof ( rclone_exe ) ) )
        return false;

    wchar_t* env_block = build_rclone_env_block ( wd );
    if ( !env_block )
        return false;

    char cmd_u8[ 2400 ];
    snprintf (
        cmd_u8,
        sizeof ( cmd_u8 ),
        "\"%s\" --config NUL --retries 2 --low-level-retries 3 --contimeout 15s --timeout 60s %s",
        rclone_exe,
        args_utf8
    );
    wchar_t* wcmd = sv_utf8_to_wide ( cmd_u8 );
    if ( !wcmd )
    {
        free ( env_block );
        return false;
    }

    SECURITY_ATTRIBUTES sa     = { .nLength = sizeof ( sa ), .bInheritHandle = TRUE };
    HANDLE              hOutRd = nullptr, hOutWr = nullptr, hErrRd = nullptr, hErrWr = nullptr;
    if ( !CreatePipe ( &hOutRd, &hOutWr, &sa, 0 ) || !CreatePipe ( &hErrRd, &hErrWr, &sa, 0 ) )
    {
        if ( hOutRd )
            CloseHandle ( hOutRd );
        if ( hOutWr )
            CloseHandle ( hOutWr );
        if ( hErrRd )
            CloseHandle ( hErrRd );
        if ( hErrWr )
            CloseHandle ( hErrWr );
        free ( wcmd );
        free ( env_block );
        return false;
    }
    SetHandleInformation ( hOutRd, HANDLE_FLAG_INHERIT, 0 );
    SetHandleInformation ( hErrRd, HANDLE_FLAG_INHERIT, 0 );

    STARTUPINFOW si = {
        .cb          = sizeof ( si ),
        .dwFlags     = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW,
        .wShowWindow = SW_HIDE,
        .hStdOutput  = hOutWr,
        .hStdError   = hErrWr,
    };
    PROCESS_INFORMATION pi = { 0 };
    BOOL                ok = CreateProcessW (
        nullptr,
        wcmd,
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
        env_block,
        nullptr,
        &si,
        &pi
    );
    CloseHandle ( hOutWr );
    CloseHandle ( hErrWr );
    free ( wcmd );
    // Zero out environment block containing obscured password
    if ( env_block )
    {
        wchar_t* p = env_block;
        while ( *p )
        {
            size_t l = wcslen ( p ) + 1;
            SecureZeroMemory ( p, l * sizeof ( wchar_t ) );
            p += l;
        }
        free ( env_block );
    }
    if ( !ok )
    {
        CloseHandle ( hOutRd );
        CloseHandle ( hErrRd );
        return false;
    }

    // Drain stdout and stderr concurrently using PeekNamedPipe polling
    size_t ocap = 4096, olen = 0, ecap = 2048, elen = 0;
    char*  obuf = (char*) malloc ( ocap );
    char*  ebuf = (char*) malloc ( ecap );
    if ( obuf )
        obuf[ 0 ] = '\0';
    if ( ebuf )
        ebuf[ 0 ] = '\0';

    ULONGLONG start     = GetTickCount64 ();
    bool      timed_out = false;
    for ( ;; )
    {
        DWORD avail  = 0;
        bool  did_io = false;
        if ( PeekNamedPipe ( hOutRd, nullptr, 0, nullptr, &avail, nullptr ) && avail > 0 )
        {
            if ( obuf )
            {
                if ( olen + avail + 1 > ocap )
                {
                    size_t nc = ( ocap * 2 > olen + avail + 1 ) ? ocap * 2 : ( olen + avail + 1 );
                    char*  nb = (char*) realloc ( obuf, nc );
                    if ( nb )
                    {
                        obuf = nb;
                        ocap = nc;
                    }
                }
                DWORD rd    = 0;
                DWORD to_rd = ( olen + avail < ocap ) ? avail : (DWORD) ( ocap - olen - 1 );
                if ( to_rd > 0 && ReadFile ( hOutRd, obuf + olen, to_rd, &rd, nullptr ) && rd > 0 )
                {
                    olen += rd;
                    obuf[ olen ] = '\0';
                    did_io       = true;
                }
            }
        }
        if ( PeekNamedPipe ( hErrRd, nullptr, 0, nullptr, &avail, nullptr ) && avail > 0 )
        {
            if ( ebuf )
            {
                if ( elen + avail + 1 > ecap )
                {
                    size_t nc = ( ecap * 2 > elen + avail + 1 ) ? ecap * 2 : ( elen + avail + 1 );
                    char*  nb = (char*) realloc ( ebuf, nc );
                    if ( nb )
                    {
                        ebuf = nb;
                        ecap = nc;
                    }
                }
                DWORD rd    = 0;
                DWORD to_rd = ( elen + avail < ecap ) ? avail : (DWORD) ( ecap - elen - 1 );
                if ( to_rd > 0 && ReadFile ( hErrRd, ebuf + elen, to_rd, &rd, nullptr ) && rd > 0 )
                {
                    elen += rd;
                    ebuf[ elen ] = '\0';
                    did_io       = true;
                }
            }
        }
        DWORD wr = WaitForSingleObject ( pi.hProcess, did_io ? 0 : 25 );
        if ( wr == WAIT_OBJECT_0 )
        {
            // Final drain
            for ( int k = 0; k < 2; ++k )
            {
                HANDLE  hr   = ( k == 0 ) ? hOutRd : hErrRd;
                char**  pbuf = ( k == 0 ) ? &obuf : &ebuf;
                size_t* plen = ( k == 0 ) ? &olen : &elen;
                size_t* pcap = ( k == 0 ) ? &ocap : &ecap;
                for ( ;; )
                {
                    DWORD av = 0;
                    if ( !PeekNamedPipe ( hr, nullptr, 0, nullptr, &av, nullptr ) || av == 0 )
                        break;
                    if ( *pbuf )
                    {
                        if ( *plen + av + 1 > *pcap )
                        {
                            char* nb = (char*) realloc ( *pbuf, *plen + av + 1 );
                            if ( !nb )
                                break;
                            *pbuf = nb;
                            *pcap = *plen + av + 1;
                        }
                        DWORD rd = 0;
                        if ( !ReadFile ( hr, *pbuf + *plen, av, &rd, nullptr ) || rd == 0 )
                            break;
                        *plen += rd;
                        ( *pbuf )[ *plen ] = '\0';
                    }
                    else
                        break;
                }
            }
            break;
        }
        if ( GetTickCount64 () - start > 300000ULL )
        {
            TerminateProcess ( pi.hProcess, 1 );
            timed_out = true;
            break;
        }
    }

    DWORD code = 1;
    GetExitCodeProcess ( pi.hProcess, &code );
    CloseHandle ( pi.hProcess );
    CloseHandle ( pi.hThread );
    CloseHandle ( hOutRd );
    CloseHandle ( hErrRd );

    if ( out_exit )
        *out_exit = timed_out ? 124 : code;
    if ( out_stdout )
        *out_stdout = obuf;
    else
        free ( obuf );

    if ( code != 0 && err_buf && err_cap > 0 )
    {
        if ( timed_out )
        {
            sv_strlcpy ( err_buf, "rclone WebDAV 操作超时", err_cap );
        }
        else if ( ebuf && ebuf[ 0 ] )
        {
            // Strip newlines for clean single-line status
            for ( char* p = ebuf; *p; ++p )
                if ( *p == '\r' || *p == '\n' )
                    *p = ' ';
            sv_strlcpy ( err_buf, ebuf, err_cap );
        }
        else
        {
            snprintf ( err_buf, err_cap, "rclone WebDAV 退出码 %lu", (unsigned long) code );
        }
    }
    free ( ebuf );
    return true;
}

static void rclone_quote_arg ( const char* s, char* out, size_t cap )
{
    size_t pos = 0;
    if ( pos + 1 < cap )
        out[ pos++ ] = '"';
    for ( const char* p = s; *p && pos + 3 < cap; ++p )
    {
        if ( *p == '"' )
        {
            out[ pos++ ] = '\\';
            out[ pos++ ] = '"';
        }
        else
            out[ pos++ ] = *p;
    }
    if ( pos + 1 < cap )
        out[ pos++ ] = '"';
    out[ pos ] = '\0';
}

static SvStatus webdav_mkcol ( const SvWebDavConfig* wd, const char* rel_dir )
{
    char auth[ 544 ], url[ 1024 ];
    if ( !build_basic_auth ( wd->username, wd->password, auth, sizeof ( auth ) ) )
        return SV_ERR_INVALID;
    join_url ( wd->url, rel_dir, url, sizeof ( url ) );
    SvHttpHeader   hdrs[ 1 ] = { { "Authorization", auth } };
    SvHttpResponse resp;
    if ( !sv_http_request ( "MKCOL", url, hdrs, 1, nullptr, 0, &resp ) )
    {
        sv_http_response_free ( &resp );
        return SV_ERR_NET;
    }
    int sc = resp.status_code;
    sv_http_response_free ( &resp );
    // Some servers use 405 when a collection already exists.
    if ( sc == 201 || sc == 405 || sc == 200 || sc == 204 )
        return SV_OK;
    if ( sc == 401 || sc == 403 )
        return SV_ERR_AUTH;
    return SV_ERR_NET;
}

static void webdav_ensure_path ( const SvWebDavConfig* wd, const char* rel_dir )
{
    webdav_mkcol ( wd, "" );
    if ( !rel_dir || !rel_dir[ 0 ] )
        return;
    char tmp[ 512 ];
    sv_strlcpy ( tmp, rel_dir, sizeof ( tmp ) );
    for ( char* p = tmp; *p; ++p )
    {
        if ( *p == '\\' )
            *p = '/';
        if ( *p == '/' && p != tmp )
        {
            *p = '\0';
            webdav_mkcol ( wd, tmp );
            *p = '/';
        }
    }
    webdav_mkcol ( wd, tmp );
}

static void rclone_quote_arg ( const char* s, char* out, size_t cap );

static uint64_t parse_rfc1123_utc_ms ( const char* s )
{
    if ( !s || !s[ 0 ] )
        return 0;
    wchar_t ws[ 128 ];
    sv_utf8_to_wide_buf ( s, ws, sizeof ( ws ) / sizeof ( ws[ 0 ] ) );
    SYSTEMTIME st = { 0 };
    if ( !WinHttpTimeToSystemTime ( ws, &st ) )
        return 0;
    FILETIME ft = { 0 };
    if ( !SystemTimeToFileTime ( &st, &ft ) )
        return 0;
    ULARGE_INTEGER ui;
    ui.LowPart            = ft.dwLowDateTime;
    ui.HighPart           = ft.dwHighDateTime;
    const uint64_t kEpoch = 116444736000000000ULL;
    if ( ui.QuadPart < kEpoch )
        return 0;
    return ( ui.QuadPart - kEpoch ) / 10000ULL;
}

static bool rclone_resolve_config_file ( const char* custom_path, char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return false;
    out[ 0 ] = '\0';
    if ( custom_path && custom_path[ 0 ] )
    {
        if ( sv_file_exists ( custom_path ) )
        {
            sv_strlcpy ( out, custom_path, cap );
            return true;
        }
        return false;
    }
    const char* env_cfg = getenv ( "RCLONE_CONFIG" );
    if ( env_cfg && env_cfg[ 0 ] && sv_strcasecmp ( env_cfg, "NUL" ) != 0 && sv_file_exists ( env_cfg ) )
    {
        sv_strlcpy ( out, env_cfg, cap );
        return true;
    }
    char        cand[ SV_MAX_PATH ];
    const char* appdata = getenv ( "APPDATA" );
    if ( appdata && appdata[ 0 ] )
    {
        sv_path_join ( cand, sizeof ( cand ), appdata, "rclone\\rclone.conf" );
        if ( sv_file_exists ( cand ) )
        {
            sv_strlcpy ( out, cand, cap );
            return true;
        }
    }
    const char* up = getenv ( "USERPROFILE" );
    if ( up && up[ 0 ] )
    {
        sv_path_join ( cand, sizeof ( cand ), up, ".config\\rclone\\rclone.conf" );
        if ( sv_file_exists ( cand ) )
        {
            sv_strlcpy ( out, cand, cap );
            return true;
        }
    }
    char exe_dir[ SV_MAX_PATH ];
    sv_get_exe_dir ( exe_dir, sizeof ( exe_dir ) );
    if ( exe_dir[ 0 ] )
    {
        sv_path_join ( cand, sizeof ( cand ), exe_dir, "rclone.conf" );
        if ( sv_file_exists ( cand ) )
        {
            sv_strlcpy ( out, cand, cap );
            return true;
        }
    }
    return false;
}

SvStatus sv_rclone_list_remotes ( const char* config_path, SvStrList* out_remotes )
{
    if ( !out_remotes )
        return SV_ERR_INVALID;
    sv_strlist_init ( out_remotes );
    char cfg_file[ SV_MAX_PATH ];
    if ( !rclone_resolve_config_file ( config_path, cfg_file, sizeof ( cfg_file ) ) )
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
            while ( *name == ' ' || *name == '\t' )
                ++name;
            size_t nl2 = strlen ( name );
            while ( nl2 > 0 && ( name[ nl2 - 1 ] == ' ' || name[ nl2 - 1 ] == '\t' ) )
                name[ --nl2 ] = '\0';
            if ( nl2 > 0 && name[ 0 ] != '#' && name[ 0 ] != ';' )
                sv_strlist_push_unique_ci ( out_remotes, name );
        }
        if ( !nl )
            break;
        p = nl + 1;
    }
    free ( buf );
    return SV_OK;
}

static bool rclone_validate_and_join ( const SvRcloneConfig* rc, const char* rel_path, char* out, size_t cap )
{
    if ( !rc || !rc->remote[ 0 ] || !out || cap == 0 )
        return false;
    char base[ 512 ];
    sv_strlcpy ( base, rc->remote, sizeof ( base ) );
    size_t bl = strlen ( base );
    while ( bl > 0 && ( base[ bl - 1 ] == ' ' || base[ bl - 1 ] == '\t' ) )
        base[ --bl ] = '\0';
    if ( bl == 0 )
        return false;
    // Reject Windows drive paths like "C:\foo" or "D:/bar" so local paths aren't misused as rclone remotes.
    if ( bl >= 2 && isalpha ( (unsigned char) base[ 0 ] ) && base[ 1 ] == ':'
         && ( bl == 2 || base[ 2 ] == '\\' || base[ 2 ] == '/' ) )
        return false;
    const char* colon = strchr ( base, ':' );
    if ( !colon || colon == base )
        return false;
    while ( bl > 0 && base[ bl - 1 ] == '/' )
        base[ --bl ] = '\0';
    if ( !rel_path || !rel_path[ 0 ] )
    {
        sv_strlcpy ( out, base, cap );
        return true;
    }
    while ( *rel_path == '/' || *rel_path == '\\' )
        ++rel_path;
    if ( base[ bl - 1 ] == ':' )
        snprintf ( out, cap, "%s%s", base, rel_path );
    else
        snprintf ( out, cap, "%s/%s", base, rel_path );
    return true;
}

static bool rclone_exec (
    const SvRcloneConfig* rc,
    const char*           args_utf8,
    DWORD*                out_exit,
    char**                out_stdout,
    char*                 err_buf,
    size_t                err_cap
)
{
    if ( out_exit )
        *out_exit = (DWORD) -1;
    if ( out_stdout )
        *out_stdout = nullptr;
    char rclone_exe[ SV_MAX_PATH ];
    if ( !sv_find_rclone_exe ( rclone_exe, sizeof ( rclone_exe ) ) )
    {
        if ( err_buf && err_cap > 0 )
            sv_strlcpy ( err_buf, "未找到 rclone 可执行文件", err_cap );
        return false;
    }

    char cfg_arg[ SV_MAX_PATH + 32 ] = "";
    if ( rc && rc->config_path[ 0 ] )
    {
        char qcfg[ SV_MAX_PATH + 16 ];
        rclone_quote_arg ( rc->config_path, qcfg, sizeof ( qcfg ) );
        snprintf ( cfg_arg, sizeof ( cfg_arg ), "--config %s ", qcfg );
    }

    char cmd_u8[ 3200 ];
    snprintf (
        cmd_u8,
        sizeof ( cmd_u8 ),
        "\"%s\" %s--retries 2 --low-level-retries 3 --contimeout 15s --timeout 60s %s",
        rclone_exe,
        cfg_arg,
        args_utf8
    );
    wchar_t* wcmd = sv_utf8_to_wide ( cmd_u8 );
    if ( !wcmd )
        return false;

    SECURITY_ATTRIBUTES sa     = { .nLength = sizeof ( sa ), .bInheritHandle = TRUE };
    HANDLE              hOutRd = nullptr, hOutWr = nullptr, hErrRd = nullptr, hErrWr = nullptr;
    if ( !CreatePipe ( &hOutRd, &hOutWr, &sa, 0 ) || !CreatePipe ( &hErrRd, &hErrWr, &sa, 0 ) )
    {
        if ( hOutRd )
            CloseHandle ( hOutRd );
        if ( hOutWr )
            CloseHandle ( hOutWr );
        if ( hErrRd )
            CloseHandle ( hErrRd );
        if ( hErrWr )
            CloseHandle ( hErrWr );
        free ( wcmd );
        return false;
    }
    SetHandleInformation ( hOutRd, HANDLE_FLAG_INHERIT, 0 );
    SetHandleInformation ( hErrRd, HANDLE_FLAG_INHERIT, 0 );

    STARTUPINFOW si = {
        .cb          = sizeof ( si ),
        .dwFlags     = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW,
        .wShowWindow = SW_HIDE,
        .hStdOutput  = hOutWr,
        .hStdError   = hErrWr,
    };
    PROCESS_INFORMATION pi = { 0 };
    BOOL                ok = CreateProcessW (
        nullptr,
        wcmd,
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
        nullptr,
        nullptr,
        &si,
        &pi
    );
    CloseHandle ( hOutWr );
    CloseHandle ( hErrWr );
    free ( wcmd );
    if ( !ok )
    {
        CloseHandle ( hOutRd );
        CloseHandle ( hErrRd );
        return false;
    }

    size_t ocap = 4096, olen = 0, ecap = 2048, elen = 0;
    char*  obuf = (char*) malloc ( ocap );
    char*  ebuf = (char*) malloc ( ecap );
    if ( obuf )
        obuf[ 0 ] = '\0';
    if ( ebuf )
        ebuf[ 0 ] = '\0';

    ULONGLONG start     = GetTickCount64 ();
    bool      timed_out = false;
    for ( ;; )
    {
        DWORD avail  = 0;
        bool  did_io = false;
        if ( PeekNamedPipe ( hOutRd, nullptr, 0, nullptr, &avail, nullptr ) && avail > 0 && obuf )
        {
            if ( olen + avail + 1 > ocap )
            {
                size_t nc = ( ocap * 2 > olen + avail + 1 ) ? ocap * 2 : ( olen + avail + 1 );
                char*  nb = (char*) realloc ( obuf, nc );
                if ( nb )
                {
                    obuf = nb;
                    ocap = nc;
                }
            }
            DWORD rd    = 0;
            DWORD to_rd = ( olen + avail < ocap ) ? avail : (DWORD) ( ocap - olen - 1 );
            if ( to_rd > 0 && ReadFile ( hOutRd, obuf + olen, to_rd, &rd, nullptr ) && rd > 0 )
            {
                olen += rd;
                obuf[ olen ] = '\0';
                did_io       = true;
            }
        }
        if ( PeekNamedPipe ( hErrRd, nullptr, 0, nullptr, &avail, nullptr ) && avail > 0 && ebuf )
        {
            if ( elen + avail + 1 > ecap )
            {
                size_t nc = ( ecap * 2 > elen + avail + 1 ) ? ecap * 2 : ( elen + avail + 1 );
                char*  nb = (char*) realloc ( ebuf, nc );
                if ( nb )
                {
                    ebuf = nb;
                    ecap = nc;
                }
            }
            DWORD rd    = 0;
            DWORD to_rd = ( elen + avail < ecap ) ? avail : (DWORD) ( ecap - elen - 1 );
            if ( to_rd > 0 && ReadFile ( hErrRd, ebuf + elen, to_rd, &rd, nullptr ) && rd > 0 )
            {
                elen += rd;
                ebuf[ elen ] = '\0';
                did_io       = true;
            }
        }
        DWORD wr = WaitForSingleObject ( pi.hProcess, did_io ? 0 : 25 );
        if ( wr == WAIT_OBJECT_0 )
        {
            for ( int k = 0; k < 2; ++k )
            {
                HANDLE  hr   = ( k == 0 ) ? hOutRd : hErrRd;
                char**  pbuf = ( k == 0 ) ? &obuf : &ebuf;
                size_t* plen = ( k == 0 ) ? &olen : &elen;
                size_t* pcap = ( k == 0 ) ? &ocap : &ecap;
                for ( ;; )
                {
                    DWORD av = 0;
                    if ( !PeekNamedPipe ( hr, nullptr, 0, nullptr, &av, nullptr ) || av == 0 || !*pbuf )
                        break;
                    if ( *plen + av + 1 > *pcap )
                    {
                        char* nb = (char*) realloc ( *pbuf, *plen + av + 1 );
                        if ( !nb )
                            break;
                        *pbuf = nb;
                        *pcap = *plen + av + 1;
                    }
                    DWORD rd = 0;
                    if ( !ReadFile ( hr, *pbuf + *plen, av, &rd, nullptr ) || rd == 0 )
                        break;
                    *plen += rd;
                    ( *pbuf )[ *plen ] = '\0';
                }
            }
            break;
        }
        if ( GetTickCount64 () - start > 300000ULL )
        {
            TerminateProcess ( pi.hProcess, 1 );
            timed_out = true;
            break;
        }
    }

    DWORD code = 1;
    GetExitCodeProcess ( pi.hProcess, &code );
    CloseHandle ( pi.hProcess );
    CloseHandle ( pi.hThread );
    CloseHandle ( hOutRd );
    CloseHandle ( hErrRd );

    if ( out_exit )
        *out_exit = timed_out ? 124 : code;
    if ( out_stdout )
        *out_stdout = obuf;
    else
        free ( obuf );

    if ( code != 0 && err_buf && err_cap > 0 )
    {
        if ( timed_out )
            sv_strlcpy ( err_buf, "rclone 操作超时", err_cap );
        else if ( ebuf && ebuf[ 0 ] )
        {
            for ( char* p = ebuf; *p; ++p )
                if ( *p == '\r' || *p == '\n' )
                    *p = ' ';
            sv_strlcpy ( err_buf, ebuf, err_cap );
        }
        else
            snprintf ( err_buf, err_cap, "rclone 退出码 %lu", (unsigned long) code );
    }
    free ( ebuf );
    return true;
}

SvStatus sv_rclone_test ( const SvRcloneConfig* rc, char* msg_buf, size_t msg_cap )
{
    char target[ 640 ], qtarget[ 700 ], args[ 800 ];
    if ( !rclone_validate_and_join ( rc, "", target, sizeof ( target ) ) )
    {
        if ( msg_buf )
            sv_strlcpy ( msg_buf, "rclone 远端格式无效（例如 myremote:GameSaver）", msg_cap );
        return SV_ERR_INVALID;
    }
    rclone_quote_arg ( target, qtarget, sizeof ( qtarget ) );
    snprintf ( args, sizeof ( args ), "lsd %s", qtarget );
    DWORD code       = 0;
    char* out        = nullptr;
    char  err[ 256 ] = "";
    if ( !rclone_exec ( rc, args, &code, &out, err, sizeof ( err ) ) )
    {
        if ( msg_buf )
            sv_strlcpy ( msg_buf, err[ 0 ] ? err : "未找到 rclone 可执行文件", msg_cap );
        return SV_ERR_NOT_FOUND;
    }
    free ( out );
    if ( code == 0 )
    {
        if ( msg_buf )
            sv_strlcpy ( msg_buf, "rclone 连接正常", msg_cap );
        SV_LOG_INFO ( "云同步", "rclone 连接测试成功: %s", target );
        return SV_OK;
    }
    DWORD mrc         = 0;
    char  merr[ 256 ] = "";
    snprintf ( args, sizeof ( args ), "mkdir %s", qtarget );
    if ( rclone_exec ( rc, args, &mrc, nullptr, merr, sizeof ( merr ) ) && mrc == 0 )
    {
        if ( msg_buf )
            sv_strlcpy ( msg_buf, "rclone 连接成功（已创建目录）", msg_cap );
        SV_LOG_INFO ( "云同步", "rclone 连接测试成功并创建目录: %s", target );
        return SV_OK;
    }
    if ( msg_buf )
        sv_strlcpy ( msg_buf, err[ 0 ] ? err : "rclone 连接失败", msg_cap );
    SV_LOG_ERR ( "云同步", "rclone 连接测试失败: %s", err );
    return ( sv_strcasestr ( err, "401" ) || sv_strcasestr ( err, "403" ) || sv_strcasestr ( err, "unauthorized" ) )
             ? SV_ERR_AUTH
             : SV_ERR_NET;
}

static SvStatus rclone_list_files_ex (
    const SvRcloneConfig* rc,
    const char*           rel_dir,
    SvStrList*            out_names,
    SvStrList*            out_sizes,
    SvStrList*            out_mtimes,
    char*                 err_buf,
    size_t                err_cap
)
{
    sv_strlist_init ( out_names );
    if ( out_sizes )
        sv_strlist_init ( out_sizes );
    if ( out_mtimes )
        sv_strlist_init ( out_mtimes );
    char target[ 640 ], qtarget[ 700 ], args[ 800 ];
    if ( !rclone_validate_and_join ( rc, rel_dir, target, sizeof ( target ) ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "rclone 远端格式无效", err_cap );
        return SV_ERR_INVALID;
    }
    rclone_quote_arg ( target, qtarget, sizeof ( qtarget ) );
    snprintf ( args, sizeof ( args ), "lsf --files-only --max-depth 1 --format \"pst\" --separator \"|\" %s", qtarget );
    DWORD code        = 0;
    char* out         = nullptr;
    char  rerr[ 256 ] = "";
    if ( !rclone_exec ( rc, args, &code, &out, rerr, sizeof ( rerr ) ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, rerr[ 0 ] ? rerr : "未找到 rclone 可执行文件", err_cap );
        return SV_ERR_NOT_FOUND;
    }
    if ( code == 0 && out )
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
            {
                char* bar1 = strchr ( p, '|' );
                char* bar2 = bar1 ? strchr ( bar1 + 1, '|' ) : nullptr;
                if ( bar1 )
                    *bar1 = '\0';
                if ( bar2 )
                    *bar2 = '\0';
                if ( has_archive_ext ( p ) && !sv_strlist_contains_ci ( out_names, p ) )
                {
                    const char* sz_s = ( bar1 && bar1[ 1 ] ) ? ( bar1 + 1 ) : "unknown";
                    uint64_t    mt_v = ( bar2 && bar2[ 1 ] ) ? parse_iso8601_utc_ms ( bar2 + 1 ) : 0;
                    char        mt_s[ 32 ];
                    snprintf ( mt_s, sizeof ( mt_s ), "%llu", (unsigned long long) mt_v );
                    sv_strlist_push ( out_names, p );
                    if ( out_sizes )
                        sv_strlist_push ( out_sizes, sz_s );
                    if ( out_mtimes )
                        sv_strlist_push ( out_mtimes, mt_s );
                }
            }
            if ( !nl )
                break;
            p = nl + 1;
        }
        free ( out );
        return SV_OK;
    }
    free ( out );
    if ( code == 3 || sv_strcasestr ( rerr, "directory not found" ) || sv_strcasestr ( rerr, "404" ) )
        return SV_OK;
    if ( err_buf )
        sv_strlcpy ( err_buf, rerr, err_cap );
    return ( sv_strcasestr ( rerr, "401" ) || sv_strcasestr ( rerr, "403" ) ) ? SV_ERR_AUTH : SV_ERR_NET;
}

SvStatus sv_rclone_list_files (
    const SvRcloneConfig* rc,
    const char*           rel_dir,
    SvStrList*            out_names,
    char*                 err_buf,
    size_t                err_cap
)
{
    return rclone_list_files_ex ( rc, rel_dir, out_names, nullptr, nullptr, err_buf, err_cap );
}

SvStatus sv_rclone_upload_file (
    const SvRcloneConfig* rc,
    const char*           rel_path,
    const char*           local_file,
    char*                 err_buf,
    size_t                err_cap
)
{
    char target[ 640 ], qsrc[ SV_MAX_PATH + 32 ], qdst[ 700 ], args[ 2048 ];
    if ( !rclone_validate_and_join ( rc, rel_path, target, sizeof ( target ) ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "rclone 远端格式无效", err_cap );
        return SV_ERR_INVALID;
    }
    rclone_quote_arg ( local_file, qsrc, sizeof ( qsrc ) );
    rclone_quote_arg ( target, qdst, sizeof ( qdst ) );
    snprintf ( args, sizeof ( args ), "copyto --ignore-existing --transfers 2 --checkers 4 %s %s", qsrc, qdst );
    DWORD code        = 0;
    char  rerr[ 256 ] = "";
    if ( !rclone_exec ( rc, args, &code, nullptr, rerr, sizeof ( rerr ) ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, rerr[ 0 ] ? rerr : "未找到 rclone 可执行文件", err_cap );
        return SV_ERR_NOT_FOUND;
    }
    if ( code == 0 )
        return SV_OK;
    if ( err_buf )
        sv_strlcpy ( err_buf, rerr, err_cap );
    return ( sv_strcasestr ( rerr, "401" ) || sv_strcasestr ( rerr, "403" ) ) ? SV_ERR_AUTH : SV_ERR_NET;
}

SvStatus sv_rclone_download_file (
    const SvRcloneConfig* rc,
    const char*           rel_path,
    const char*           local_file,
    char*                 err_buf,
    size_t                err_cap
)
{
    char target[ 640 ], qsrc[ 700 ], qdst[ SV_MAX_PATH + 32 ], args[ 2048 ];
    if ( !rclone_validate_and_join ( rc, rel_path, target, sizeof ( target ) ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "rclone 远端格式无效", err_cap );
        return SV_ERR_INVALID;
    }
    rclone_quote_arg ( target, qsrc, sizeof ( qsrc ) );
    rclone_quote_arg ( local_file, qdst, sizeof ( qdst ) );
    snprintf ( args, sizeof ( args ), "copyto %s %s", qsrc, qdst );
    DWORD code        = 0;
    char  rerr[ 256 ] = "";
    if ( !rclone_exec ( rc, args, &code, nullptr, rerr, sizeof ( rerr ) ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, rerr[ 0 ] ? rerr : "未找到 rclone 可执行文件", err_cap );
        return SV_ERR_NOT_FOUND;
    }
    if ( code == 0 )
        return SV_OK;
    if ( err_buf )
        sv_strlcpy ( err_buf, rerr, err_cap );
    return ( sv_strcasestr ( rerr, "401" ) || sv_strcasestr ( rerr, "403" ) ) ? SV_ERR_AUTH : SV_ERR_NET;
}

static SvStatus rclone_delete_file ( const SvRcloneConfig* rc, const char* rel_path, char* err_buf, size_t err_cap )
{
    char target[ 640 ], qdst[ 700 ], args[ 800 ];
    if ( !rclone_validate_and_join ( rc, rel_path, target, sizeof ( target ) ) )
        return SV_ERR_INVALID;
    rclone_quote_arg ( target, qdst, sizeof ( qdst ) );
    snprintf ( args, sizeof ( args ), "deletefile %s", qdst );
    DWORD code        = 0;
    char  rerr[ 256 ] = "";
    if ( !rclone_exec ( rc, args, &code, nullptr, rerr, sizeof ( rerr ) ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, rerr[ 0 ] ? rerr : "未找到 rclone 可执行文件", err_cap );
        return SV_ERR_NOT_FOUND;
    }
    if ( code == 0 || code == 3 || sv_strcasestr ( rerr, "404" ) || sv_strcasestr ( rerr, "not found" ) )
        return SV_OK;
    if ( err_buf )
        sv_strlcpy ( err_buf, rerr, err_cap );
    return ( sv_strcasestr ( rerr, "401" ) || sv_strcasestr ( rerr, "403" ) ) ? SV_ERR_AUTH : SV_ERR_NET;
}

static SvStatus rclone_list_subdirs ( const SvRcloneConfig* rc, SvStrList* out_dirs )
{
    sv_strlist_init ( out_dirs );
    char target[ 640 ], qtarget[ 700 ], args[ 800 ];
    if ( !rclone_validate_and_join ( rc, "", target, sizeof ( target ) ) )
        return SV_ERR_INVALID;
    rclone_quote_arg ( target, qtarget, sizeof ( qtarget ) );
    snprintf ( args, sizeof ( args ), "lsf --dirs-only --max-depth 1 %s", qtarget );
    DWORD code = 0;
    char* out  = nullptr;
    if ( !rclone_exec ( rc, args, &code, &out, nullptr, 0 ) )
        return SV_ERR_NOT_FOUND;
    if ( code == 0 && out )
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
                sv_strlist_push_unique_ci ( out_dirs, p );
            if ( !nl )
                break;
            p = nl + 1;
        }
        free ( out );
        return SV_OK;
    }
    free ( out );
    if ( code == 3 )
        return SV_OK;
    return SV_ERR_NET;
}

#define PAIR_MARKER "#gamesaver-pair="

static bool pair_chars ( const char* text, size_t size )
{
    if ( !text || strlen ( text ) != size )
        return false;
    for ( const unsigned char* p = (const unsigned char*) text; *p; ++p )
        if ( !( ( *p >= 'A' && *p <= 'Z' ) || ( *p >= 'a' && *p <= 'z' ) || ( *p >= '0' && *p <= '9' ) || *p == '-'
                 || *p == '_' ) )
            return false;
    return true;
}

// Never save a pasted invitation as an ordinary DAV URL. Validate the exact
// endpoint before sending a secret, and derive the DAV endpoint locally.
bool sv_webdav_pair_base ( const char* link, char* base, size_t cap )
{
    if ( !link || !base || !cap )
        return false;
    base[ 0 ]          = 0;
    const char* marker = strstr ( link, PAIR_MARKER );
    if ( !marker || !pair_chars ( marker + strlen ( PAIR_MARKER ), 43 ) )
        return false;
    size_t n = (size_t) ( marker - link );
    if ( n < 10 || n > 481 || n >= cap || marker[ -1 ] != '/' )
        return false;
    bool local = strncmp ( link, "http://127.0.0.1:", 17 ) == 0;
    if ( !local && strncmp ( link, "https://", 8 ) )
        return false;
    const char* host  = link + ( local ? 7 : 8 );
    const char* p     = host;
    size_t      label = 0;
    for ( ; p < marker && *p != '/' && *p != ':'; ++p )
    {
        if ( *p == '.' )
        {
            if ( !label || p[ -1 ] == '-' )
                return false;
            label = 0;
        }
        else
        {
            if ( !( ( *p >= 'a' && *p <= 'z' ) || ( *p >= 'A' && *p <= 'Z' ) || ( *p >= '0' && *p <= '9' )
                     || ( label && *p == '-' ) )
                 || ++label > 63 )
                return false;
        }
    }
    if ( !label || p[ -1 ] == '-' || p - host > 253 )
        return false;
    if ( *p == ':' )
    {
        unsigned    port  = 0;
        const char* first = ++p;
        while ( p < marker && *p >= '0' && *p <= '9' )
        {
            if ( p - first >= 5 )
                return false;
            port = port * 10 + (unsigned) ( *p++ - '0' );
        }
        if ( !port || port > 65535 )
            return false;
    }
    if ( *p != '/' )
        return false;
    for ( ++p; p < marker; ++p )
        if ( !( ( *p >= 'a' && *p <= 'z' ) || ( *p >= 'A' && *p <= 'Z' ) || ( *p >= '0' && *p <= '9' ) || *p == '-'
                 || *p == '_' || ( *p == '/' && p[ -1 ] != '/' ) ) )
            return false;
    memcpy ( base, link, n );
    base[ n ] = 0;
    return true;
}

// A reverse proxy can answer PROPFIND with an HTTP 200 sign-in page. Saving
// that address would replace a working login without reaching a DAV server.
static bool dav_multistatus ( const SvHttpResponse* response )
{
    const char* xml = response->body;
    return xml && sv_strcasestr ( xml, "DAV:" )
        && ( sv_strcasestr ( xml, ":multistatus" ) || sv_strcasestr ( xml, "<multistatus" ) );
}

SvStatus sv_webdav_pair ( const char* link, SvWebDavConfig* out, char* msg, size_t cap )
{
    char base[ 512 ], endpoint[ 560 ], body[ 80 ], auth[ 544 ] = "";
    bool en = sv_i18n_get_lang () == SV_LANG_EN;
    if ( !out || !sv_webdav_pair_base ( link, base, sizeof ( base ) ) )
    {
        if ( msg )
            sv_strlcpy (
                msg,
                en ? "Copy a complete Game Saver pairing link." : "请复制完整的 Game Saver 配对链接。",
                cap
            );
        return SV_ERR_INVALID;
    }
    SvStatus    status = SV_ERR_NET;
    const char* reason =
        en ? "Check the server address and HTTPS certificate." : "连接失败，请检查服务器地址和 HTTPS 证书。";
    snprintf ( endpoint, sizeof ( endpoint ), "%sapi/v1/pair", base );
    snprintf ( body, sizeof ( body ), "{\"code\":\"%s\"}", link + strlen ( base ) + strlen ( PAIR_MARKER ) );
    SvHttpHeader   header = { "Content-Type", "application/json" };
    SvHttpResponse resp   = { 0 };
    bool           ok     = sv_http_fixed_request ( "POST", endpoint, &header, 1, body, strlen ( body ), &resp );
    SecureZeroMemory ( body, sizeof ( body ) );
    SvWebDavConfig candidate = { .enabled = true };
    cJSON*         root      = nullptr;
    if ( ok && resp.status_code == 200 && resp.body )
    {
        root               = cJSON_ParseWithOpts ( resp.body, nullptr, true );
        const char* user   = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( root, "username" ) );
        char*       secret = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( root, "password" ) );
        if ( user && !strncmp ( user, "gs-", 3 ) && strlen ( user ) == 27
             && strspn ( user + 3, "0123456789abcdef" ) == 24 && pair_chars ( secret, 43 ) )
        {
            sv_strlcpy ( candidate.url, base, sizeof ( candidate.url ) );
            memcpy ( candidate.url + strlen ( base ), "dav/", 5 );
            sv_strlcpy ( candidate.username, user, sizeof ( candidate.username ) );
            sv_strlcpy ( candidate.password, secret, sizeof ( candidate.password ) );
        }
        if ( secret )
            SecureZeroMemory ( secret, strlen ( secret ) );
        cJSON_Delete ( root );
        reason = en ? "Invalid server response. Request a new link." : "服务端返回无效，请重新生成配对链接。";
    }
    else if ( ok && ( resp.status_code == 403 || resp.status_code == 401 ) )
    {
        status = SV_ERR_AUTH;
        reason = en ? "The link expired or was already used. Generate a new one."
                    : "链接已失效或已使用，请在服务端生成新链接。";
    }
    if ( resp.body )
        SecureZeroMemory ( resp.body, resp.body_len );
    sv_http_response_free ( &resp );
    if ( candidate.url[ 0 ] && build_basic_auth ( candidate.username, candidate.password, auth, sizeof ( auth ) ) )
    {
        SvHttpHeader headers[] = { { "Authorization", auth }, { "Depth", "0" } };
        ok                     = sv_http_fixed_request ( "PROPFIND", candidate.url, headers, 2, nullptr, 0, &resp );
        if ( ok && resp.status_code == 207 && dav_multistatus ( &resp ) )
        {
            *out   = candidate;
            status = SV_OK;
            reason = en ? "Paired. WebDAV connection verified." : "配对成功，WebDAV 连接已验证。";
        }
        else
            reason = en ? "WebDAV verification failed. Check the proxy and generate a new link."
                        : "WebDAV 验证失败，请检查反向代理并重新生成链接。";
        sv_http_response_free ( &resp );
    }
    SecureZeroMemory ( auth, sizeof ( auth ) );
    SecureZeroMemory ( &candidate, sizeof ( candidate ) );
    if ( msg )
        sv_strlcpy ( msg, reason, cap );
    return status;
}

bool sv_webdav_save_pair ( SvConfig* cfg, const SvWebDavConfig* wd, const char* path_override )
{
    if ( !cfg || !wd || !wd->url[ 0 ] || !wd->username[ 0 ] || !wd->password[ 0 ] )
        return false;
    SvConfig next       = *cfg;
    next.webdav         = *wd;
    next.webdav.enabled = true;
    if ( !next.redundant_cloud_backup )
        next.onedrive.enabled = next.gdrive.enabled = next.rclone.enabled = false;
    if ( !next.redundant_cloud_backup || next.active_cloud == SV_CLOUD_NONE )
        next.active_cloud = SV_CLOUD_WEBDAV;
    bool ok = sv_config_save ( &next, path_override );
    if ( ok )
        *cfg = next;
    SecureZeroMemory ( &next, sizeof ( next ) );
    return ok;
}

SvStatus sv_webdav_test ( const SvWebDavConfig* wd, char* msg_buf, size_t msg_cap )
{
    bool en = sv_i18n_get_lang () == SV_LANG_EN;
    DavOrigin origin;
    const char* invalid = nullptr;
    if ( !wd || !dav_origin ( wd->url, &origin ) )
        invalid = en ? "Enter a WebDAV URL without login details or query parameters."
                     : "请填写 WebDAV 地址，账号和密码分开填，地址不要带参数。";
    else if ( !wd->username[ 0 ] || !wd->password[ 0 ] || strchr ( wd->username, ':' ) )
        invalid = sv_webdav_is_jianguoyun ( wd->url )
                    ? ( en ? "Enter your Nutstore account and app password." : "请填写坚果云账号和应用密码。" )
                    : ( en ? "Enter the WebDAV username and password." : "请填写 WebDAV 用户名和密码。" );
    if ( invalid )
    {
        if ( msg_buf )
            sv_strlcpy ( msg_buf, invalid, msg_cap );
        return SV_ERR_INVALID;
    }

    char auth[ 544 ];
    if ( !build_basic_auth ( wd->username, wd->password, auth, sizeof ( auth ) ) )
        return SV_ERR_INVALID;
    SvHttpHeader hdrs[] = { { "Authorization", auth }, { "Depth", "0" } };
    int sc = 0;
    bool verified = false;
    for ( int attempt = 0; attempt < 2; ++attempt )
    {
        SvHttpResponse resp;
        if ( !sv_http_fixed_request ( "PROPFIND", wd->url, hdrs, 2, nullptr, 0, &resp ) )
        {
            if ( msg_buf )
                sv_strlcpy ( msg_buf, resp.error_msg, msg_cap );
            sv_http_response_free ( &resp );
            SecureZeroMemory ( auth, sizeof ( auth ) );
            return SV_ERR_NET;
        }
        sc = resp.status_code;
        verified = ( sc == 207 || sc == 200 ) && dav_multistatus ( &resp );
        sv_http_response_free ( &resp );
        if ( sc != 404 || attempt != 0 )
            break;
        // A successful MKCOL alone does not establish that this login can read the folder.
        SvStatus status = webdav_mkcol ( wd, "" );
        if ( status != SV_OK )
        {
            if ( msg_buf )
                sv_strlcpy ( msg_buf, en ? "Cannot create folder. Check the path and permissions."
                                         : "无法创建目录，请检查路径和写入权限。", msg_cap );
            SecureZeroMemory ( auth, sizeof ( auth ) );
            return status;
        }
    }
    SecureZeroMemory ( auth, sizeof ( auth ) );
    if ( verified )
    {
        if ( msg_buf )
            sv_strlcpy ( msg_buf, en ? "WebDAV connected." : "WebDAV 连接成功。", msg_cap );
        SV_LOG_INFO ( "云同步", "WebDAV 连接成功 (HTTP %d)", sc );
        return SV_OK;
    }
    const char* reason = nullptr;
    if ( sc == 401 )
    {
        if ( sv_webdav_is_jianguoyun ( wd->url ) )
            reason = en ? "Nutstore requires an app password. Generate one in Security settings."
                        : "坚果云需要应用密码。请在「安全选项 → 第三方应用管理」生成。";
        else
            reason = en ? "Check your WebDAV username and password." : "请检查此服务器的 WebDAV 用户名和密码。";
    }
    else if ( sc == 403 )
        reason = en ? "This account cannot access the folder." : "当前账号无权访问此目录。";
    else if ( sc >= 300 && sc < 400 )
        reason = en ? "Enter the final WebDAV address directly." : "请直接填写跳转后的 WebDAV 地址。";
    else if ( sc >= 200 && sc < 300 )
        reason = en ? "No WebDAV response. Check the folder URL." : "未收到 WebDAV 目录信息，请检查地址。";
    else
        reason = en ? "Check the WebDAV folder path." : "请检查 WebDAV 目录地址。";
    if ( msg_buf )
        snprintf ( msg_buf, msg_cap, "HTTP %d · %s", sc, reason );
    SV_LOG_ERR ( "云同步", "WebDAV (HTTP %d) %s", sc, reason );
    return ( sc == 401 || sc == 403 ) ? SV_ERR_AUTH : SV_ERR_NET;
}

static SvStatus webdav_list_files_ex (
    const SvWebDavConfig* wd,
    const char*           rel_dir,
    SvStrList*            out_names,
    SvStrList*            out_sizes,
    SvStrList*            out_mtimes,
    char*                 err_buf,
    size_t                err_cap
)
{
    sv_strlist_init ( out_names );
    if ( out_sizes )
        sv_strlist_init ( out_sizes );
    if ( out_mtimes )
        sv_strlist_init ( out_mtimes );
    char auth[ 544 ], url[ 1024 ];
    if ( !build_basic_auth ( wd->username, wd->password, auth, sizeof ( auth ) ) )
        return SV_ERR_INVALID;
    join_url ( wd->url, rel_dir, url, sizeof ( url ) );

    SvHttpHeader hdrs[ 3 ] =
        { { "Authorization", auth }, { "Depth", "1" }, { "Content-Type", "application/xml; charset=utf-8" } };
    const char* prop_xml =
        "<?xml version=\"1.0\" encoding=\"utf-8\"?><D:propfind "
        "xmlns:D=\"DAV:\"><D:prop><D:resourcetype/><D:getcontentlength/><D:getlastmodified/></D:prop>"
        "</D:propfind>";
    SvHttpResponse resp;
    if ( !sv_http_request ( "PROPFIND", url, hdrs, 3, prop_xml, strlen ( prop_xml ), &resp ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, resp.error_msg, err_cap );
        sv_http_response_free ( &resp );
        return SV_ERR_NET;
    }
    int sc = resp.status_code;
    if ( sc == 404 )
    {
        sv_http_response_free ( &resp );
        return SV_OK;
    }
    if ( sc != 200 && sc != 207 )
    {
        if ( err_buf )
            snprintf ( err_buf, err_cap, "PROPFIND HTTP %d", sc );
        sv_http_response_free ( &resp );
        return ( sc == 401 || sc == 403 ) ? SV_ERR_AUTH : SV_ERR_NET;
    }

    if ( resp.body )
    {
        const char* p = resp.body;
        while ( *p )
        {
            const char* open = sv_strcasestr ( p, "href>" );
            if ( !open )
                break;
            const char* lt = open;
            while ( lt > p && *lt != '<' )
                --lt;
            const char* val_start = open + 5;
            const char* close     = sv_strcasestr ( val_start, "</" );
            if ( !close )
                break;
            bool        is_collection = false;
            char        sz_buf[ 32 ]  = "unknown";
            char        mt_buf[ 32 ]  = "0";
            const char* resp_end      = sv_strcasestr ( close, "response>" );
            if ( resp_end && (size_t) ( resp_end - close ) < 4096 )
            {
                char   blk[ 4096 ];
                size_t blen = (size_t) ( resp_end - close );
                memcpy ( blk, close, blen );
                blk[ blen ] = '\0';
                if ( sv_strcasestr ( blk, "collection" ) )
                    is_collection = true;
                const char* cl_open  = sv_strcasestr ( blk, "getcontentlength>" );
                const char* cl_close = cl_open ? sv_strcasestr ( cl_open + 17, "</" ) : nullptr;
                if ( cl_open && cl_close && (size_t) ( cl_close - ( cl_open + 17 ) ) < sizeof ( sz_buf ) )
                {
                    size_t sl = (size_t) ( cl_close - ( cl_open + 17 ) );
                    memcpy ( sz_buf, cl_open + 17, sl );
                    sz_buf[ sl ] = '\0';
                }
                const char* lm_open  = sv_strcasestr ( blk, "getlastmodified>" );
                const char* lm_close = lm_open ? sv_strcasestr ( lm_open + 16, "</" ) : nullptr;
                if ( lm_open && lm_close && (size_t) ( lm_close - ( lm_open + 16 ) ) < 120 )
                {
                    char   lm_s[ 128 ];
                    size_t ml = (size_t) ( lm_close - ( lm_open + 16 ) );
                    memcpy ( lm_s, lm_open + 16, ml );
                    lm_s[ ml ]    = '\0';
                    uint64_t mt_v = parse_rfc1123_utc_ms ( lm_s );
                    if ( mt_v > 0 )
                        snprintf ( mt_buf, sizeof ( mt_buf ), "%llu", (unsigned long long) mt_v );
                }
            }
            if ( *lt == '<' && !is_collection )
            {
                size_t len = (size_t) ( close - val_start );
                if ( len > 0 && len < 1024 )
                {
                    char href[ 1024 ];
                    memcpy ( href, val_start, len );
                    href[ len ] = '\0';
                    while ( len > 0 && href[ len - 1 ] == '/' )
                        href[ --len ] = '\0';
                    url_decode_inplace ( href );
                    const char* bn = sv_path_basename ( href );
                    if ( has_archive_ext ( bn ) && !sv_strlist_contains_ci ( out_names, bn ) )
                    {
                        sv_strlist_push ( out_names, bn );
                        if ( out_sizes )
                            sv_strlist_push ( out_sizes, sz_buf );
                        if ( out_mtimes )
                            sv_strlist_push ( out_mtimes, mt_buf );
                    }
                }
            }
            p = close + 2;
        }
    }
    sv_http_response_free ( &resp );
    return SV_OK;
}

SvStatus sv_webdav_list_files (
    const SvWebDavConfig* wd,
    const char*           rel_dir,
    SvStrList*            out_names,
    char*                 err_buf,
    size_t                err_cap
)
{
    return webdav_list_files_ex ( wd, rel_dir, out_names, nullptr, nullptr, err_buf, err_cap );
}

static SvStatus webdav_upload_file_ex (
    const SvWebDavConfig* wd,
    const char*           rel_path,
    const char*           local_file,
    bool                  force_replace,
    char*                 err_buf,
    size_t                err_cap
)
{
    char auth[ 544 ], url[ 1024 ];
    if ( !build_basic_auth ( wd->username, wd->password, auth, sizeof ( auth ) ) )
        return SV_ERR_INVALID;
    char dir_part[ 512 ];
    sv_strlcpy ( dir_part, rel_path, sizeof ( dir_part ) );
    char* slash = strrchr ( dir_part, '/' );
    if ( slash )
    {
        *slash = '\0';
        webdav_ensure_path ( wd, dir_part );
    }
    join_url ( wd->url, rel_path, url, sizeof ( url ) );

    SvHttpHeader hdrs[ 3 ] =
        { { "Authorization", auth }, { "Content-Type", "application/octet-stream" }, { "If-None-Match", "*" } };
    SvHttpResponse resp;
    bool           ok = sv_http_upload_file ( "PUT", url, hdrs, force_replace ? 2 : 3, local_file, &resp );
    int            sc = resp.status_code;
    // Some WebDAV servers reject If-None-Match: * on PUT with 400/501; retry without it.
    if ( ok && !force_replace && ( sc == 400 || sc == 501 ) )
    {
        sv_http_response_free ( &resp );
        ok = sv_http_upload_file ( "PUT", url, hdrs, 2, local_file, &resp );
        sc = resp.status_code;
    }
    if ( !ok )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, resp.error_msg[ 0 ] ? resp.error_msg : "WebDAV 流式上传失败", err_cap );
        sv_http_response_free ( &resp );
        return SV_ERR_NET;
    }
    sv_http_response_free ( &resp );
    if ( sc >= 200 && sc < 300 )
        return SV_OK;
    if ( sc == 412 )
        return SV_ERR_CONFLICT;
    if ( err_buf )
        snprintf ( err_buf, err_cap, "WebDAV PUT HTTP %d", sc );
    return ( sc == 401 || sc == 403 ) ? SV_ERR_AUTH : SV_ERR_NET;
}

SvStatus sv_webdav_upload_file (
    const SvWebDavConfig* wd,
    const char*           rel_path,
    const char*           local_file,
    char*                 err_buf,
    size_t                err_cap
)
{
    return webdav_upload_file_ex ( wd, rel_path, local_file, false, err_buf, err_cap );
}

SvStatus sv_webdav_download_file (
    const SvWebDavConfig* wd,
    const char*           rel_path,
    const char*           local_file,
    char*                 err_buf,
    size_t                err_cap
)
{
    char auth[ 544 ], url[ 1024 ];
    if ( !build_basic_auth ( wd->username, wd->password, auth, sizeof ( auth ) ) )
        return SV_ERR_INVALID;
    join_url ( wd->url, rel_path, url, sizeof ( url ) );
    char part[ SV_MAX_PATH + 16 ];
    snprintf ( part, sizeof ( part ), "%s.part", local_file );
    SvHttpHeader hdrs[ 1 ] = { { "Authorization", auth } };
    int          sc        = 0;
    if ( !sv_http_download_to_file ( url, hdrs, 1, part, &sc, err_buf, err_cap ) )
    {
        sv_remove_tree ( part );
        return ( sc == 401 || sc == 403 ) ? SV_ERR_AUTH : SV_ERR_NET;
    }
    wchar_t* wp     = sv_utf8_to_wide ( part );
    wchar_t* wd_dst = sv_utf8_to_wide ( local_file );
    bool     moved  = wp && wd_dst && MoveFileExW ( wp, wd_dst, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH );
    free ( wp );
    free ( wd_dst );
    if ( !moved )
    {
        sv_remove_tree ( part );
        if ( err_buf )
            sv_strlcpy ( err_buf, "写入 WebDAV 下载文件失败", err_cap );
        return SV_ERR_IO;
    }
    return SV_OK;
}

static SvStatus webdav_delete_file ( const SvWebDavConfig* wd, const char* rel_path, char* err_buf, size_t err_cap )
{
    char auth[ 544 ], url[ 1024 ];
    if ( !build_basic_auth ( wd->username, wd->password, auth, sizeof ( auth ) ) )
        return SV_ERR_INVALID;
    join_url ( wd->url, rel_path, url, sizeof ( url ) );
    SvHttpHeader   hdrs[ 1 ] = { { "Authorization", auth } };
    SvHttpResponse resp;
    if ( !sv_http_request ( "DELETE", url, hdrs, 1, nullptr, 0, &resp ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, resp.error_msg, err_cap );
        sv_http_response_free ( &resp );
        return SV_ERR_NET;
    }
    int sc = resp.status_code;
    sv_http_response_free ( &resp );
    if ( sc == 200 || sc == 202 || sc == 204 || sc == 404 )
        return SV_OK;
    if ( err_buf )
        snprintf ( err_buf, err_cap, "WebDAV DELETE HTTP %d", sc );
    return ( sc == 401 || sc == 403 ) ? SV_ERR_AUTH : SV_ERR_NET;
}

// ======================================================================
// OneDrive (Microsoft Graph API v1.0)
// ======================================================================
SvStatus sv_onedrive_bind_local_dir ( SvOAuthCloudConfig* od, const char* dir, char* msg_buf, size_t msg_cap )
{
    if ( !od || !dir || !dir[ 0 ] || !sv_dir_exists ( dir ) )
    {
        if ( msg_buf )
            sv_strlcpy ( msg_buf, "所选 OneDrive 目录不存在", msg_cap );
        return SV_ERR_INVALID;
    }
    od->use_local_sync = true;
    od->force_api_mode = false;
    sv_strlcpy ( od->local_sync_dir, dir, sizeof ( od->local_sync_dir ) );
    sv_path_normalize_win ( od->local_sync_dir );
    if ( !od->remote_folder[ 0 ] )
        sv_strlcpy ( od->remote_folder, "game_saver", sizeof ( od->remote_folder ) );
    if ( !od->account_email[ 0 ] )
    {
        char det_dir[ SV_MAX_PATH ] = "", email[ 128 ] = "";
        sv_detect_local_onedrive ( det_dir, sizeof ( det_dir ), email, sizeof ( email ), nullptr );
        sv_strlcpy ( od->account_email, email[ 0 ] ? email : "本机 OneDrive", sizeof ( od->account_email ) );
    }
    char root[ SV_MAX_PATH ];
    sv_local_cloud_root ( od, root, sizeof ( root ) );
    if ( !sv_ensure_dir ( root ) )
    {
        if ( msg_buf )
            sv_strlcpy ( msg_buf, "无法在所选目录创建 Game Saver 同步文件夹", msg_cap );
        return SV_ERR_IO;
    }
    od->enabled = true;
    if ( msg_buf )
        snprintf ( msg_buf, msg_cap, "OneDrive 一键连接成功 (%s)", od->account_email );
    return SV_OK;
}

SvStatus sv_onedrive_quick_connect ( SvOAuthCloudConfig* od, char* msg_buf, size_t msg_cap )
{
    return sv_onedrive_authorize ( od, msg_buf, msg_cap );
}

SvStatus sv_onedrive_authorize ( SvOAuthCloudConfig* od, char* msg_buf, size_t msg_cap )
{
    if ( !od )
        return SV_ERR_INVALID;
    bool        use_builtin        = ( od->client_id[ 0 ] == '\0' );
    const char* cid                = use_builtin ? BUILTIN_OD_CLIENT_ID : od->client_id;
    char        builtin_sec[ 128 ] = "";
    const char* sec                = nullptr;
    if ( use_builtin )
    {
        if ( !sv_obscure_reveal ( BUILTIN_OD_SECRET_OBS, builtin_sec, sizeof ( builtin_sec ) ) )
        {
            if ( msg_buf )
                sv_strlcpy ( msg_buf, "内置 OneDrive 客户端配置解码失败", msg_cap );
            return SV_ERR_INVALID;
        }
        sec = builtin_sec;
    }
    else if ( od->client_secret[ 0 ] )
    {
        sec = od->client_secret;
    }

    od->use_local_sync = false;
    od->force_api_mode = true;
    bool ok            = oauth_pkce_browser_flow (
        "https://login.microsoftonline.com/common/oauth2/v2.0/authorize",
        "https://login.microsoftonline.com/common/oauth2/v2.0/token",
        cid,
        sec,
        "Files.ReadWrite offline_access User.Read",
        "&prompt=select_account",
        use_builtin ? 53682 : 0,
        use_builtin ? BUILTIN_OD_REDIRECT : nullptr,
        od->access_token,
        sizeof ( od->access_token ),
        od->refresh_token,
        sizeof ( od->refresh_token ),
        &od->expires_at_unix,
        msg_buf,
        msg_cap
    );
    SecureZeroMemory ( builtin_sec, sizeof ( builtin_sec ) );
    if ( !ok )
        return SV_ERR_AUTH;

    if ( strcmp ( od->account_email, "本机 OneDrive" ) == 0 )
        od->account_email[ 0 ] = '\0';
    if ( !od->remote_folder[ 0 ] )
        sv_strlcpy ( od->remote_folder, "game_saver", sizeof ( od->remote_folder ) );
    od->enabled = true;
    SV_LOG_INFO ( "云端授权", "OneDrive 浏览器登录授权成功" );
    return sv_onedrive_test ( od, msg_buf, msg_cap );
}

SvStatus sv_onedrive_refresh ( SvOAuthCloudConfig* od, char* err_buf, size_t err_cap )
{
    if ( !od )
        return SV_ERR_INVALID;
    bool        use_builtin        = ( od->client_id[ 0 ] == '\0' );
    const char* cid                = use_builtin ? BUILTIN_OD_CLIENT_ID : od->client_id;
    char        builtin_sec[ 128 ] = "";
    const char* sec                = nullptr;
    if ( use_builtin )
    {
        sv_obscure_reveal ( BUILTIN_OD_SECRET_OBS, builtin_sec, sizeof ( builtin_sec ) );
        sec = builtin_sec;
    }
    else if ( od->client_secret[ 0 ] )
    {
        sec = od->client_secret;
    }
    bool ok = oauth_refresh_impl (
        "https://login.microsoftonline.com/common/oauth2/v2.0/token",
        od,
        cid,
        sec,
        sec && sec[ 0 ],
        err_buf,
        err_cap
    );
    SecureZeroMemory ( builtin_sec, sizeof ( builtin_sec ) );
    return ok ? SV_OK : SV_ERR_AUTH;
}

static SvStatus onedrive_ensure_valid_token ( SvOAuthCloudConfig* od, char* err_buf, size_t err_cap )
{
    static SRWLOCK s_od_tok_lock = SRWLOCK_INIT;
    AcquireSRWLockExclusive ( &s_od_tok_lock );
    SvStatus st = SV_OK;
    if ( !od || !od->access_token[ 0 ] )
    {
        if ( od && od->refresh_token[ 0 ] )
            st = sv_onedrive_refresh ( od, err_buf, err_cap );
        else
        {
            if ( err_buf )
                sv_strlcpy ( err_buf, "OneDrive 未登录授权", err_cap );
            st = SV_ERR_AUTH;
        }
    }
    else if ( od->expires_at_unix > 0 && sv_now_unix_sec () + 120 >= od->expires_at_unix && od->refresh_token[ 0 ] )
    {
        st = sv_onedrive_refresh ( od, err_buf, err_cap );
    }
    ReleaseSRWLockExclusive ( &s_od_tok_lock );
    return st;
}

SvStatus sv_onedrive_test ( SvOAuthCloudConfig* od, char* msg_buf, size_t msg_cap )
{
    if ( od && od->use_local_sync )
    {
        if ( !od->local_sync_dir[ 0 ] || !sv_dir_exists ( od->local_sync_dir ) )
        {
            char dir[ SV_MAX_PATH ] = "", email[ 128 ] = "";
            if ( !sv_detect_local_onedrive ( dir, sizeof ( dir ), email, sizeof ( email ), nullptr ) )
            {
                if ( msg_buf )
                    sv_strlcpy ( msg_buf, "本机 OneDrive 目录不可用", msg_cap );
                return SV_ERR_NOT_FOUND;
            }
            sv_strlcpy ( od->local_sync_dir, dir, sizeof ( od->local_sync_dir ) );
            if ( email[ 0 ] )
                sv_strlcpy ( od->account_email, email, sizeof ( od->account_email ) );
        }
        char root[ SV_MAX_PATH ];
        sv_local_cloud_root ( od, root, sizeof ( root ) );
        if ( !sv_ensure_dir ( root ) )
        {
            if ( msg_buf )
                sv_strlcpy ( msg_buf, "无法创建 OneDrive 同步目录", msg_cap );
            return SV_ERR_IO;
        }
        if ( msg_buf )
            snprintf (
                msg_buf,
                msg_cap,
                "OneDrive 本地同步就绪 (%s)",
                od->account_email[ 0 ] ? od->account_email : od->local_sync_dir
            );
        return SV_OK;
    }
    SvStatus st = onedrive_ensure_valid_token ( od, msg_buf, msg_cap );
    if ( st != SV_OK )
        return st;

    char auth[ 2200 ];
    snprintf ( auth, sizeof ( auth ), "Bearer %s", od->access_token );
    SvHttpHeader   hdrs[ 1 ] = { { "Authorization", auth } };
    SvHttpResponse resp;
    if ( !sv_http_request ( "GET", "https://graph.microsoft.com/v1.0/me", hdrs, 1, nullptr, 0, &resp ) )
    {
        if ( msg_buf )
            sv_strlcpy ( msg_buf, resp.error_msg, msg_cap );
        sv_http_response_free ( &resp );
        return SV_ERR_NET;
    }
    int sc = resp.status_code;
    if ( sc == 200 && resp.body )
    {
        cJSON* j = cJSON_Parse ( resp.body );
        if ( j )
        {
            const cJSON* mail = cJSON_GetObjectItemCaseSensitive ( j, "userPrincipalName" );
            if ( !cJSON_IsString ( mail ) )
                mail = cJSON_GetObjectItemCaseSensitive ( j, "mail" );
            if ( cJSON_IsString ( mail ) && mail->valuestring )
            {
                sv_strlcpy ( od->account_email, mail->valuestring, sizeof ( od->account_email ) );
            }
            cJSON_Delete ( j );
        }
        sv_http_response_free ( &resp );
        if ( msg_buf )
            snprintf ( msg_buf, msg_cap, "OneDrive 已连接 (%s)", od->account_email[ 0 ] ? od->account_email : "OK" );
        return SV_OK;
    }
    sv_http_response_free ( &resp );
    if ( msg_buf )
        snprintf ( msg_buf, msg_cap, "OneDrive 验证失败 (HTTP %d)", sc );
    return SV_ERR_AUTH;
}

// A null directory lists the game folders in the backup root.
static SvStatus onedrive_list_children_ex (
    SvOAuthCloudConfig* od,
    const char*         rel_dir,
    SvStrList*          out_names,
    SvStrList*          out_sizes,
    SvStrList*          out_mtimes,
    char*               err_buf,
    size_t              err_cap
)
{
    sv_strlist_init ( out_names );
    if ( out_sizes )
        sv_strlist_init ( out_sizes );
    if ( out_mtimes )
        sv_strlist_init ( out_mtimes );
    SvStatus st = onedrive_ensure_valid_token ( od, err_buf, err_cap );
    if ( st != SV_OK )
        return st;

    char url[ 2048 ], root_f[ 256 ];
    normalize_remote_folder ( od, root_f, sizeof ( root_f ) );
    snprintf (
        url,
        sizeof ( url ),
        "https://graph.microsoft.com/v1.0/me/drive/root:/%s%s%s:/"
        "children?$select=name,size,lastModifiedDateTime,file,folder",
        root_f,
        rel_dir ? "/" : "",
        rel_dir ? rel_dir : ""
    );
    bool refreshed = false, first_page = true;
    for ( ;; )
    {
        char auth[ 2200 ];
        snprintf ( auth, sizeof ( auth ), "Bearer %s", od->access_token );

        SvHttpHeader   hdrs[ 1 ] = { { "Authorization", auth } };
        SvHttpResponse resp;
        if ( !sv_http_request ( "GET", url, hdrs, 1, nullptr, 0, &resp ) )
        {
            if ( err_buf )
                sv_strlcpy ( err_buf, resp.error_msg[ 0 ] ? resp.error_msg : "OneDrive 网络请求失败", err_cap );
            sv_http_response_free ( &resp );
            return SV_ERR_NET;
        }
        if ( resp.status_code == 401 && !refreshed && od->refresh_token[ 0 ] )
        {
            refreshed = true;
            sv_http_response_free ( &resp );
            st = sv_onedrive_refresh ( od, err_buf, err_cap );
            if ( st == SV_OK )
                continue;
            return st;
        }
        if ( resp.status_code == 404 && first_page )
        {
            sv_http_response_free ( &resp );
            return SV_OK;
        }
        if ( resp.status_code != 200 )
        {
            int sc = resp.status_code;
            if ( err_buf )
                snprintf ( err_buf, err_cap, "OneDrive 读取目录失败 (HTTP %d)", sc );
            sv_http_response_free ( &resp );
            return sc == 401 || sc == 403 ? SV_ERR_AUTH : SV_ERR_NET;
        }
        cJSON* j = resp.body ? cJSON_Parse ( resp.body ) : nullptr;
        sv_http_response_free ( &resp );
        const cJSON* vals      = cJSON_GetObjectItemCaseSensitive ( j, "value" );
        const cJSON* next_item = cJSON_GetObjectItemCaseSensitive ( j, "@odata.nextLink" );
        const char*  next      = cJSON_GetStringValue ( next_item );
        const char   graph[]   = "https://graph.microsoft.com/";
        if ( !cJSON_IsArray ( vals )
             || ( next_item
                  && ( !next || strncmp ( next, graph, sizeof ( graph ) - 1 ) != 0 || strlen ( next ) >= sizeof ( url )
                       || strcmp ( url, next ) == 0 ) ) )
        {
            if ( err_buf )
                sv_strlcpy ( err_buf, "OneDrive 目录响应格式无效", err_cap );
            cJSON_Delete ( j );
            return SV_ERR_NET;
        }
        const cJSON* el = nullptr;
        cJSON_ArrayForEach ( el, vals )
        {
            const char* name = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( el, "name" ) );
            if ( !name || !name[ 0 ]
                 || !cJSON_IsObject ( cJSON_GetObjectItemCaseSensitive ( el, rel_dir ? "file" : "folder" ) ) )
                continue;
            if ( ( !rel_dir || has_archive_ext ( name ) ) && !sv_strlist_contains_ci ( out_names, name ) )
            {
                const cJSON* jsz = cJSON_GetObjectItemCaseSensitive ( el, "size" );
                const char*  jmt =
                    cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( el, "lastModifiedDateTime" ) );
                char s_sz[ 32 ] = "unknown", s_mt[ 32 ] = "0";
                if ( cJSON_IsNumber ( jsz ) && jsz->valuedouble >= 0 )
                    snprintf ( s_sz, sizeof ( s_sz ), "%llu", (unsigned long long) jsz->valuedouble );
                if ( jmt && jmt[ 0 ] )
                    snprintf ( s_mt, sizeof ( s_mt ), "%llu", (unsigned long long) parse_iso8601_utc_ms ( jmt ) );
                if ( !sv_strlist_push ( out_names, name ) || ( out_sizes && !sv_strlist_push ( out_sizes, s_sz ) )
                     || ( out_mtimes && !sv_strlist_push ( out_mtimes, s_mt ) ) )
                {
                    if ( err_buf )
                        sv_strlcpy ( err_buf, "内存不足，无法保存 OneDrive 目录列表", err_cap );
                    cJSON_Delete ( j );
                    return SV_ERR_IO;
                }
            }
        }
        bool more = next != nullptr;
        if ( more )
            sv_strlcpy ( url, next, sizeof ( url ) );
        cJSON_Delete ( j );
        if ( !more )
            return SV_OK;
        first_page = false;
    }
}

static SvStatus onedrive_list_children (
    SvOAuthCloudConfig* od,
    const char*         rel_dir,
    SvStrList*          out_names,
    char*               err_buf,
    size_t              err_cap
)
{
    return onedrive_list_children_ex ( od, rel_dir, out_names, nullptr, nullptr, err_buf, err_cap );
}

static SvStatus onedrive_upload_file_ex (
    SvOAuthCloudConfig* od,
    const char*         rel_path,
    const char*         local_file,
    bool                force_replace,
    char*               err_buf,
    size_t              err_cap
)
{
    SvStatus st = onedrive_ensure_valid_token ( od, err_buf, err_cap );
    if ( st != SV_OK )
        return st;

    wchar_t* wfp        = sv_utf8_to_wide ( local_file );
    HANDLE   hFile      = wfp ? CreateFileW (
                                    wfp,
                                    GENERIC_READ,
                                    FILE_SHARE_READ,
                                    nullptr,
                                    OPEN_EXISTING,
                                    FILE_FLAG_SEQUENTIAL_SCAN,
                                    nullptr
                                )
                              : INVALID_HANDLE_VALUE;
    DWORD    open_error = wfp ? GetLastError () : ERROR_INVALID_NAME;
    free ( wfp );
    if ( hFile == INVALID_HANDLE_VALUE )
    {
        if ( err_buf )
            snprintf ( err_buf, err_cap, "打开本地归档文件失败 (%lu)", open_error );
        return SV_ERR_IO;
    }
    LARGE_INTEGER fli = { 0 };
    if ( !GetFileSizeEx ( hFile, &fli ) || fli.QuadPart < 0 )
    {
        CloseHandle ( hFile );
        if ( err_buf )
            sv_strlcpy ( err_buf, "无法读取归档文件大小", err_cap );
        return SV_ERR_IO;
    }
    uint64_t len             = (uint64_t) fli.QuadPart;
    char     local_md5[ 40 ] = "";
    sv_hash_file_hex ( SV_HASH_MD5, local_file, local_md5, sizeof ( local_md5 ) );

    char root_f[ 256 ], url[ 1024 ];
    normalize_remote_folder ( od, root_f, sizeof ( root_f ) );

    if ( len <= 4ULL * 1024ULL * 1024ULL )
    {
        uint8_t* buf = len > 0 ? (uint8_t*) malloc ( (size_t) len ) : (uint8_t*) malloc ( 1 );
        if ( !buf )
        {
            CloseHandle ( hFile );
            if ( err_buf )
                sv_strlcpy ( err_buf, "内存不足，无法上传小文件", err_cap );
            return SV_ERR_IO;
        }
        DWORD rd      = 0;
        BOOL  read_ok = ReadFile ( hFile, buf, (DWORD) len, &rd, nullptr );
        if ( !read_ok || rd != (DWORD) len )
        {
            DWORD error = read_ok ? ERROR_HANDLE_EOF : GetLastError ();
            free ( buf );
            CloseHandle ( hFile );
            if ( err_buf )
                snprintf ( err_buf, err_cap, "读取本地归档失败 (%lu)", error );
            return SV_ERR_IO;
        }
        CloseHandle ( hFile );

        bool refreshed = false;
        for ( int attempt = 0; attempt < 2; ++attempt )
        {
            char auth[ 2200 ];
            snprintf ( auth, sizeof ( auth ), "Bearer %s", od->access_token );
            snprintf (
                url,
                sizeof ( url ),
                "https://graph.microsoft.com/v1.0/me/drive/root:/%s/%s:/content?@microsoft.graph.conflictBehavior=%s",
                root_f,
                rel_path,
                force_replace ? "replace" : "fail"
            );
            SvHttpHeader   hdrs[ 2 ] = { { "Authorization", auth }, { "Content-Type", "application/octet-stream" } };
            SvHttpResponse resp;
            bool           ok = sv_http_request ( "PUT", url, hdrs, 2, buf, (size_t) len, &resp );
            int            sc = resp.status_code;
            if ( ok && sc >= 200 && sc < 300 )
            {
                sv_http_response_free ( &resp );
                free ( buf );
                return SV_OK;
            }
            if ( sc == 401 && !refreshed && od->refresh_token[ 0 ] )
            {
                refreshed = true;
                sv_http_response_free ( &resp );
                if ( sv_onedrive_refresh ( od, err_buf, err_cap ) == SV_OK )
                    continue;
                free ( buf );
                return SV_ERR_AUTH;
            }
            if ( sc == 409 || sc == 412 )
            {
                sv_http_response_free ( &resp );
                free ( buf );
                return SV_ERR_CONFLICT;
            }
            if ( sc == 507 )
            {
                if ( err_buf )
                    sv_strlcpy ( err_buf, "OneDrive 云端空间已满 (HTTP 507)", err_cap );
                sv_http_response_free ( &resp );
                free ( buf );
                return SV_ERR_QUOTA;
            }
            if ( err_buf )
            {
                if ( !ok && resp.error_msg[ 0 ] )
                    sv_strlcpy ( err_buf, resp.error_msg, err_cap );
                else
                    snprintf ( err_buf, err_cap, "OneDrive upload HTTP %d", sc );
            }
            sv_http_response_free ( &resp );
            free ( buf );
            return ( sc == 401 || sc == 403 ) ? SV_ERR_AUTH : SV_ERR_NET;
        }
        free ( buf );
        return SV_ERR_NET;
    }

    // Large file (>4MB): stream 3.2 MiB chunks directly from file handle
    char upload_url[ 2048 ] = "";
    bool refreshed          = false;
    for ( int attempt = 0; attempt < 2; ++attempt )
    {
        char auth[ 2200 ];
        snprintf ( auth, sizeof ( auth ), "Bearer %s", od->access_token );
        snprintf (
            url,
            sizeof ( url ),
            "https://graph.microsoft.com/v1.0/me/drive/root:/%s/%s:/createUploadSession",
            root_f,
            rel_path
        );
        const char*    sess_body  = force_replace ? "{\"item\":{\"@microsoft.graph.conflictBehavior\":\"replace\"}}"
                                                  : "{\"item\":{\"@microsoft.graph.conflictBehavior\":\"fail\"}}";
        SvHttpHeader   shdrs[ 2 ] = { { "Authorization", auth }, { "Content-Type", "application/json" } };
        SvHttpResponse sresp;
        bool           sok = sv_http_request ( "POST", url, shdrs, 2, sess_body, strlen ( sess_body ), &sresp );
        int            sc  = sresp.status_code;
        if ( sok && sc >= 200 && sc < 300 )
        {
            cJSON* sj = sresp.body ? cJSON_Parse ( sresp.body ) : nullptr;
            if ( sj )
            {
                const cJSON* uu = cJSON_GetObjectItemCaseSensitive ( sj, "uploadUrl" );
                if ( cJSON_IsString ( uu ) && uu->valuestring )
                    sv_strlcpy ( upload_url, uu->valuestring, sizeof ( upload_url ) );
                cJSON_Delete ( sj );
            }
            sv_http_response_free ( &sresp );
            break;
        }
        if ( sc == 401 && !refreshed && od->refresh_token[ 0 ] )
        {
            refreshed = true;
            sv_http_response_free ( &sresp );
            if ( sv_onedrive_refresh ( od, err_buf, err_cap ) == SV_OK )
                continue;
            CloseHandle ( hFile );
            return SV_ERR_AUTH;
        }
        CloseHandle ( hFile );
        if ( sc == 409 )
        {
            sv_http_response_free ( &sresp );
            return SV_ERR_CONFLICT;
        }
        if ( sc == 507 )
        {
            if ( err_buf )
                sv_strlcpy ( err_buf, "OneDrive 云端空间已满 (HTTP 507)", err_cap );
            sv_http_response_free ( &sresp );
            return SV_ERR_QUOTA;
        }
        if ( err_buf )
        {
            if ( !sok && sresp.error_msg[ 0 ] )
                sv_strlcpy ( err_buf, sresp.error_msg, err_cap );
            else
                snprintf ( err_buf, err_cap, "OneDrive upload session HTTP %d", sc );
        }
        sv_http_response_free ( &sresp );
        return ( sc == 401 || sc == 403 ) ? SV_ERR_AUTH : SV_ERR_NET;
    }
    if ( !upload_url[ 0 ] )
    {
        CloseHandle ( hFile );
        if ( err_buf )
            sv_strlcpy ( err_buf, "OneDrive uploadUrl missing", err_cap );
        return SV_ERR_NET;
    }

    const size_t chunk_sz  = 3276800; // 10 * 320 KiB
    uint8_t*     chunk_buf = (uint8_t*) malloc ( chunk_sz );
    if ( !chunk_buf )
    {
        CloseHandle ( hFile );
        if ( err_buf )
            sv_strlcpy ( err_buf, "无法分配分片上传缓冲区", err_cap );
        return SV_ERR_IO;
    }

    uint64_t off = 0;
    while ( off < len )
    {
        size_t take    = ( ( len - off ) > (uint64_t) chunk_sz ) ? chunk_sz : (size_t) ( len - off );
        DWORD  rd      = 0;
        BOOL   read_ok = ReadFile ( hFile, chunk_buf, (DWORD) take, &rd, nullptr );
        if ( !read_ok || rd != (DWORD) take )
        {
            DWORD error = read_ok ? ERROR_HANDLE_EOF : GetLastError ();
            free ( chunk_buf );
            CloseHandle ( hFile );
            if ( err_buf )
                snprintf ( err_buf, err_cap, "读取分片数据失败 (%lu)", error );
            return SV_ERR_IO;
        }
        char crange[ 128 ];
        snprintf (
            crange,
            sizeof ( crange ),
            "bytes %llu-%llu/%llu",
            (unsigned long long) off,
            (unsigned long long) ( off + take - 1 ),
            (unsigned long long) len
        );
        SvHttpHeader chdrs[ 2 ] = { { "Content-Range", crange }, { "Content-Type", "application/octet-stream" } };

        bool chunk_ok = false;
        int  last_sc  = 0;
        for ( int ct = 0; ct < 3; ++ct )
        {
            SvHttpResponse cresp;
            bool           ok = sv_http_request ( "PUT", upload_url, chdrs, 2, chunk_buf, take, &cresp );
            last_sc           = cresp.status_code;
            bool final_chunk  = off + take == len;
            if ( ok && ( final_chunk ? ( last_sc == 200 || last_sc == 201 ) : last_sc == 202 ) )
            {
                sv_http_response_free ( &cresp );
                chunk_ok = true;
                break;
            }
            if ( last_sc == 409 || last_sc == 412 )
            {
                sv_http_response_free ( &cresp );
                free ( chunk_buf );
                CloseHandle ( hFile );
                return SV_ERR_CONFLICT;
            }
            if ( err_buf )
            {
                if ( !ok && cresp.error_msg[ 0 ] )
                    sv_strlcpy ( err_buf, cresp.error_msg, err_cap );
                else
                    snprintf ( err_buf, err_cap, "OneDrive chunk HTTP %d", last_sc );
            }
            DWORD delay = cresp.retry_after_ms ? cresp.retry_after_ms : (DWORD) ( 1000 * ( ct + 1 ) );
            sv_http_response_free ( &cresp );
            if ( ct < 2 && delay <= 30000 && ( !ok || last_sc == 429 || last_sc >= 500 ) )
            {
                Sleep ( delay );
                continue;
            }
            break;
        }
        if ( !chunk_ok )
        {
            free ( chunk_buf );
            CloseHandle ( hFile );
            return SV_ERR_NET;
        }
        off += (uint64_t) take;
    }
    free ( chunk_buf );
    CloseHandle ( hFile );
    return SV_OK;
}

static SvStatus onedrive_download_file (
    SvOAuthCloudConfig* od,
    const char*         rel_path,
    const char*         local_file,
    char*               err_buf,
    size_t              err_cap
)
{
    SvStatus st = onedrive_ensure_valid_token ( od, err_buf, err_cap );
    if ( st != SV_OK )
        return st;
    char auth[ 2200 ], url[ 1024 ], root_f[ 256 ];
    snprintf ( auth, sizeof ( auth ), "Bearer %s", od->access_token );
    normalize_remote_folder ( od, root_f, sizeof ( root_f ) );
    snprintf ( url, sizeof ( url ), "https://graph.microsoft.com/v1.0/me/drive/root:/%s/%s", root_f, rel_path );
    SvHttpHeader hdrs[ 1 ] = { { "Authorization", auth } };
    // Graph's /content redirects to a preauthenticated URL. Use that URL
    // directly so WinHTTP never sends the Graph bearer to the file host.
    SvHttpResponse resp = { 0 };
    if ( !sv_http_request ( "GET", url, hdrs, 1, nullptr, 0, &resp ) || resp.status_code != 200 )
    {
        int status = resp.status_code;
        if ( err_buf )
        {
            if ( status )
                snprintf ( err_buf, err_cap, "OneDrive HTTP %d", status );
            else
                sv_strlcpy ( err_buf, resp.error_msg, err_cap );
        }
        sv_http_response_free ( &resp );
        return status == 401 || status == 403 ? SV_ERR_AUTH : SV_ERR_NET;
    }
    cJSON* item = resp.body ? cJSON_Parse ( resp.body ) : nullptr;
    sv_http_response_free ( &resp );
    const char* download =
        cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( item, "@microsoft.graph.downloadUrl" ) );
    int sc = 0;
    if ( !download || strncmp ( download, "https://", 8 ) != 0 )
    {
        if ( err_buf )
            sv_strlcpy (
                err_buf,
                sv_i18n_get_lang () == SV_LANG_EN ? "Missing OneDrive download link." : "未获取到 OneDrive 下载链接。",
                err_cap
            );
        st = SV_ERR_NET;
    }
    else if ( !sv_http_download_to_file ( download, nullptr, 0, local_file, &sc, err_buf, err_cap ) )
    {
        st = SV_ERR_NET;
    }
    cJSON_Delete ( item );
    return st;
}

static SvStatus onedrive_delete_file ( SvOAuthCloudConfig* od, const char* rel_path, char* err_buf, size_t err_cap )
{
    SvStatus st = onedrive_ensure_valid_token ( od, err_buf, err_cap );
    if ( st != SV_OK )
        return st;
    char auth[ 2200 ], url[ 1024 ], root_f[ 256 ];
    snprintf ( auth, sizeof ( auth ), "Bearer %s", od->access_token );
    normalize_remote_folder ( od, root_f, sizeof ( root_f ) );
    snprintf ( url, sizeof ( url ), "https://graph.microsoft.com/v1.0/me/drive/root:/%s/%s", root_f, rel_path );
    SvHttpHeader   hdrs[ 1 ] = { { "Authorization", auth } };
    SvHttpResponse resp;
    if ( !sv_http_request ( "DELETE", url, hdrs, 1, nullptr, 0, &resp ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, resp.error_msg, err_cap );
        sv_http_response_free ( &resp );
        return SV_ERR_NET;
    }
    int sc = resp.status_code;
    sv_http_response_free ( &resp );
    if ( sc == 200 || sc == 202 || sc == 204 || sc == 404 )
        return SV_OK;
    if ( err_buf )
        snprintf ( err_buf, err_cap, "OneDrive delete HTTP %d", sc );
    return ( sc == 401 || sc == 403 ) ? SV_ERR_AUTH : SV_ERR_NET;
}

// ======================================================================
// Google Drive (Drive API v3 + Local DriveFS 1-Click)
// ======================================================================
bool sv_gdrive_import_oauth_json ( const char* json_path, SvOAuthCloudConfig* gd, char* err_buf, size_t err_cap )
{
    if ( !json_path || !gd )
        return false;
    char* text = nullptr;
    if ( !sv_read_entire_file ( json_path, &text, nullptr ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "无法读取 Google OAuth JSON 文件", err_cap );
        return false;
    }
    cJSON* root = cJSON_Parse ( text );
    SecureZeroMemory ( text, strlen ( text ) );
    free ( text );
    if ( !root )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Google OAuth JSON 格式无效", err_cap );
        return false;
    }
    const cJSON* sec = cJSON_GetObjectItemCaseSensitive ( root, "installed" );
    if ( !sec )
        sec = root;
    const cJSON* cid  = cJSON_GetObjectItemCaseSensitive ( sec, "client_id" );
    const cJSON* csec = cJSON_GetObjectItemCaseSensitive ( sec, "client_secret" );
    bool         ok   = false;
    if ( cJSON_IsString ( cid ) && cid->valuestring[ 0 ] && strlen ( cid->valuestring ) < sizeof ( gd->client_id )
         && cJSON_IsString ( csec ) && csec->valuestring[ 0 ]
         && strlen ( csec->valuestring ) < sizeof ( gd->client_secret ) )
    {
        // A new desktop OAuth grant must never inherit the previous grant's tokens.
        SecureZeroMemory ( gd->access_token, sizeof ( gd->access_token ) );
        SecureZeroMemory ( gd->refresh_token, sizeof ( gd->refresh_token ) );
        SecureZeroMemory ( gd->client_secret, sizeof ( gd->client_secret ) );
        gd->expires_at_unix    = 0;
        gd->account_email[ 0 ] = '\0';
        gd->enabled            = false;
        sv_strlcpy ( gd->client_id, cid->valuestring, sizeof ( gd->client_id ) );
        sv_strlcpy ( gd->client_secret, csec->valuestring, sizeof ( gd->client_secret ) );
        gd->use_local_sync = false;
        gd->force_api_mode = true;
        ok                 = true;
    }
    else if ( err_buf )
    {
        sv_strlcpy ( err_buf, "请选择包含完整客户端 ID 和密钥的 Google 桌面应用 JSON 文件", err_cap );
    }
    if ( cJSON_IsString ( csec ) )
        SecureZeroMemory ( csec->valuestring, strlen ( csec->valuestring ) );
    cJSON_Delete ( root );
    return ok;
}

SvStatus sv_gdrive_bind_local_dir ( SvOAuthCloudConfig* gd, const char* dir, char* msg_buf, size_t msg_cap )
{
    if ( !gd || !dir || !dir[ 0 ] || !sv_dir_exists ( dir ) )
    {
        if ( msg_buf )
            sv_strlcpy ( msg_buf, "所选 Google Drive 目录不存在", msg_cap );
        return SV_ERR_INVALID;
    }
    gd->use_local_sync = true;
    gd->force_api_mode = false;
    sv_strlcpy ( gd->local_sync_dir, dir, sizeof ( gd->local_sync_dir ) );
    sv_path_normalize_win ( gd->local_sync_dir );
    if ( !gd->account_email[ 0 ] || strchr ( gd->account_email, '@' ) == nullptr )
    {
        sv_strlcpy ( gd->account_email, "本机 Google Drive", sizeof ( gd->account_email ) );
    }
    if ( !gd->remote_folder[ 0 ] )
        sv_strlcpy ( gd->remote_folder, "game_saver", sizeof ( gd->remote_folder ) );
    char root[ SV_MAX_PATH ];
    sv_local_cloud_root ( gd, root, sizeof ( root ) );
    if ( !sv_ensure_dir ( root ) )
    {
        if ( msg_buf )
            sv_strlcpy ( msg_buf, "无法在所选目录创建 Game Saver 同步文件夹", msg_cap );
        return SV_ERR_IO;
    }
    gd->enabled = true;
    if ( msg_buf )
        snprintf ( msg_buf, msg_cap, "Google Drive 一键关联成功 (%s)", gd->local_sync_dir );
    return SV_OK;
}

SvStatus sv_gdrive_quick_connect ( SvOAuthCloudConfig* gd, char* msg_buf, size_t msg_cap )
{
    return sv_gdrive_authorize ( gd, msg_buf, msg_cap );
}

SvStatus sv_gdrive_authorize ( SvOAuthCloudConfig* gd, char* msg_buf, size_t msg_cap )
{
    if ( !gd )
        return SV_ERR_INVALID;
    bool        use_builtin        = ( gd->client_id[ 0 ] == '\0' );
    const char* cid                = use_builtin ? BUILTIN_GD_CLIENT_ID : gd->client_id;
    char        builtin_sec[ 128 ] = "";
    const char* sec                = gd->client_secret;
    if ( use_builtin )
    {
        if ( !sv_obscure_reveal ( BUILTIN_GD_SECRET_OBS, builtin_sec, sizeof ( builtin_sec ) ) )
        {
            if ( msg_buf )
                sv_strlcpy ( msg_buf, "内置 Google OAuth 客户端配置解码失败", msg_cap );
            return SV_ERR_INVALID;
        }
        sec = builtin_sec;
    }

    gd->use_local_sync = false;
    gd->force_api_mode = true;
    bool ok            = oauth_pkce_browser_flow (
        "https://accounts.google.com/o/oauth2/v2/auth",
        "https://oauth2.googleapis.com/token",
        cid,
        sec,
        "openid email profile https://www.googleapis.com/auth/drive.file",
        "&access_type=offline&prompt=select_account%20consent",
        use_builtin ? 53682 : 0,
        use_builtin ? BUILTIN_GD_REDIRECT : nullptr,
        gd->access_token,
        sizeof ( gd->access_token ),
        gd->refresh_token,
        sizeof ( gd->refresh_token ),
        &gd->expires_at_unix,
        msg_buf,
        msg_cap
    );
    SecureZeroMemory ( builtin_sec, sizeof ( builtin_sec ) );
    if ( !ok )
        return SV_ERR_AUTH;

    if ( strcmp ( gd->account_email, "本机 Google Drive" ) == 0 )
        gd->account_email[ 0 ] = '\0';
    if ( !gd->remote_folder[ 0 ] )
        sv_strlcpy ( gd->remote_folder, "game_saver", sizeof ( gd->remote_folder ) );
    gd->enabled = true;
    SV_LOG_INFO ( "云端授权", "Google Drive 浏览器登录授权成功" );
    return sv_gdrive_test ( gd, msg_buf, msg_cap );
}

SvStatus sv_gdrive_refresh ( SvOAuthCloudConfig* gd, char* err_buf, size_t err_cap )
{
    if ( !gd )
        return SV_ERR_INVALID;
    bool        use_builtin        = ( gd->client_id[ 0 ] == '\0' );
    const char* cid                = use_builtin ? BUILTIN_GD_CLIENT_ID : gd->client_id;
    char        builtin_sec[ 128 ] = "";
    const char* sec                = gd->client_secret;
    if ( use_builtin )
    {
        sv_obscure_reveal ( BUILTIN_GD_SECRET_OBS, builtin_sec, sizeof ( builtin_sec ) );
        sec = builtin_sec;
    }
    bool ok = oauth_refresh_impl ( "https://oauth2.googleapis.com/token", gd, cid, sec, true, err_buf, err_cap );
    SecureZeroMemory ( builtin_sec, sizeof ( builtin_sec ) );
    return ok ? SV_OK : SV_ERR_AUTH;
}

static SvStatus gdrive_ensure_valid_token ( SvOAuthCloudConfig* gd, char* err_buf, size_t err_cap )
{
    static SRWLOCK s_gd_tok_lock = SRWLOCK_INIT;
    AcquireSRWLockExclusive ( &s_gd_tok_lock );
    SvStatus st = SV_OK;
    if ( !gd || !gd->access_token[ 0 ] )
    {
        if ( gd && gd->refresh_token[ 0 ] )
            st = sv_gdrive_refresh ( gd, err_buf, err_cap );
        else
        {
            if ( err_buf )
                sv_strlcpy ( err_buf, "Google Drive 未登录授权", err_cap );
            st = SV_ERR_AUTH;
        }
    }
    else if ( gd->expires_at_unix > 0 && sv_now_unix_sec () + 120 >= gd->expires_at_unix && gd->refresh_token[ 0 ] )
    {
        st = sv_gdrive_refresh ( gd, err_buf, err_cap );
    }
    ReleaseSRWLockExclusive ( &s_gd_tok_lock );
    return st;
}

static SRWLOCK   s_drive_rate_lock = SRWLOCK_INIT;
static ULONGLONG s_drive_next_request;
static ULONGLONG s_drive_pace_until;
static ULONGLONG s_drive_stop_until;

static bool gdrive_quota_response ( int status, const char* body )
{
    if ( status == 429 )
        return true;
    if ( status != 403 || !body )
        return false;
    return sv_strcasestr ( body, "userRateLimitExceeded" ) || sv_strcasestr ( body, "rateLimitExceeded" )
        || sv_strcasestr ( body, "RATE_LIMIT_EXCEEDED" )
        || ( sv_strcasestr ( body, "quota exceeded" )
             && ( sv_strcasestr ( body, "per minute" ) || sv_strcasestr ( body, "per 100 seconds" ) ) );
}

// A quota stop is global: instead of failing the request, sleep out the announced
// cooldown and retry until the deadline (absolute GetTickCount64 value), so a large
// multi-file sync survives the per-minute Drive query quota.
static bool gdrive_wait_for_budget ( char* err, size_t cap, ULONGLONG deadline )
{
    for ( ;; )
    {
        AcquireSRWLockExclusive ( &s_drive_rate_lock );
        ULONGLONG now     = GetTickCount64 ();
        ULONGLONG stopped = s_drive_stop_until > now ? s_drive_stop_until - now : 0;
        DWORD     wait    = s_drive_next_request > now ? (DWORD) ( s_drive_next_request - now ) : 0;
        if ( !stopped && !wait && now < s_drive_pace_until )
            s_drive_next_request = now + 250; // spread the waiting upload threads after a quota response
        ReleaseSRWLockExclusive ( &s_drive_rate_lock );
        if ( stopped )
        {
            if ( now >= deadline )
            {
                if ( err && cap )
                    snprintf ( err, cap, "Google Drive 请求配额受限，%llu 秒后可重试。", ( stopped + 999 ) / 1000 );
                return false;
            }
            Sleep ( stopped > 2000 ? 2000 : (DWORD) stopped );
            continue;
        }
        if ( !wait )
            return true;
        Sleep ( wait );
    }
}

static void gdrive_cooldown ( DWORD delay, bool stop )
{
    ULONGLONG until = GetTickCount64 () + delay;
    AcquireSRWLockExclusive ( &s_drive_rate_lock );
    if ( until > s_drive_next_request )
        s_drive_next_request = until;
    if ( until + 60000 > s_drive_pace_until )
        s_drive_pace_until = until + 60000;
    if ( stop && until > s_drive_stop_until )
        s_drive_stop_until = until;
    ReleaseSRWLockExclusive ( &s_drive_rate_lock );
}

static bool gdrive_retry_quota (
    unsigned    attempt,
    ULONGLONG   start,
    const char* body,
    DWORD       retry_after,
    int         status,
    char*       err,
    size_t      cap
)
{
    DWORD delay = ( 1000u << attempt ) + ( GetTickCount () % 900 );
    if ( body && sv_strcasestr ( body, "per minute" ) && delay < 60000 )
        delay = 60000;
    if ( body && sv_strcasestr ( body, "per 100 seconds" ) && delay < 100000 )
        delay = 100000;
    if ( retry_after > delay )
        delay = retry_after;
    bool exhausted = attempt >= 6 || GetTickCount64 () - start + delay > 135000;
    if ( exhausted && delay < 60000 )
        delay = 60000;
    gdrive_cooldown ( delay, exhausted );
    if ( exhausted && err && cap )
    {
        snprintf (
            err,
            cap,
            "Google Drive HTTP %d：服务端限制请求配额，%llu 秒后可重试。",
            status,
            ( (unsigned long long) delay + 999 ) / 1000
        );
    }
    return !exhausted;
}

// A rejected quota request can be retried, including a POST. An indeterminate
// multipart POST cannot: the server may already have stored that version.
static const char* gdrive_rewrite_api_url ( const char* url, char* buf, size_t cap )
{
    static const char kGapiPrefix[] = "https://www.googleapis.com";
    if ( url && strncmp ( url, kGapiPrefix, sizeof ( kGapiPrefix ) - 1 ) == 0 )
    {
        char  base_ovr[ 256 ] = "";
        DWORD n = GetEnvironmentVariableA ( "GAMESAVER_GDRIVE_API_BASE", base_ovr, (DWORD) sizeof ( base_ovr ) );
        if ( n > 0 && n < sizeof ( base_ovr ) )
        {
            snprintf ( buf, cap, "%s%s", base_ovr, url + ( sizeof ( kGapiPrefix ) - 1 ) );
            return buf;
        }
    }
    return url;
}

// Timeout-aware variant: the resumable chunk PUT needs a far longer send window than
// ordinary JSON calls (a 64 MiB chunk can take minutes on a slow uplink).
static bool gdrive_request_to (
    const char*         method,
    const char*         url,
    const SvHttpHeader* hdrs,
    size_t              count,
    const void*         data,
    size_t              size,
    DWORD               send_timeout_ms,
    DWORD               recv_timeout_ms,
    SvHttpResponse*     resp
)
{
    char        rewritten[ 2048 ];
    const char* eff_url  = gdrive_rewrite_api_url ( url, rewritten, sizeof ( rewritten ) );
    ULONGLONG   start    = GetTickCount64 ();
    ULONGLONG   deadline = start + 600000; // wait out quota cooldowns for up to 10 minutes
    for ( unsigned attempt = 0;; ++attempt )
    {
        memset ( resp, 0, sizeof ( *resp ) );
        if ( !gdrive_wait_for_budget ( resp->error_msg, sizeof ( resp->error_msg ), deadline ) )
        {
            resp->status_code = 429;
            return true;
        }
        bool ok =
            sv_http_request_ex ( method, eff_url, hdrs, count, data, size, send_timeout_ms, recv_timeout_ms, resp );
        if ( !ok || !gdrive_quota_response ( resp->status_code, resp->body ) )
            return ok;
        bool retry = gdrive_retry_quota (
            attempt,
            start,
            resp->body,
            resp->retry_after_ms,
            resp->status_code,
            resp->error_msg,
            sizeof ( resp->error_msg )
        );
        if ( !retry && GetTickCount64 () >= deadline )
            return true;
        sv_http_response_free ( resp );
    }
}

static bool gdrive_request (
    const char*         method,
    const char*         url,
    const SvHttpHeader* hdrs,
    size_t              count,
    const void*         data,
    size_t              size,
    SvHttpResponse*     resp
)
{
    return gdrive_request_to ( method, url, hdrs, count, data, size, 30000, 60000, resp );
}

static void gdrive_response_error ( const SvHttpResponse* resp, const char* op, char* err, size_t cap )
{
    if ( !err || !cap )
        return;
    if ( resp->error_msg[ 0 ] )
    {
        sv_strlcpy ( err, resp->error_msg, cap );
        return;
    }
    cJSON*       json   = resp->body ? cJSON_Parse ( resp->body ) : nullptr;
    const cJSON* error  = cJSON_GetObjectItemCaseSensitive ( json, "error" );
    const char*  detail = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( error, "message" ) );
    snprintf (
        err,
        cap,
        "Google Drive %s HTTP %d%s%s",
        op,
        resp->status_code,
        detail ? ": " : "",
        detail ? detail : ""
    );
    cJSON_Delete ( json );
}

SvStatus sv_gdrive_test ( SvOAuthCloudConfig* gd, char* msg_buf, size_t msg_cap )
{
    if ( gd && gd->use_local_sync )
    {
        if ( !gd->local_sync_dir[ 0 ] || !sv_dir_exists ( gd->local_sync_dir ) )
        {
            char dir[ SV_MAX_PATH ] = "";
            if ( !sv_detect_local_gdrive ( dir, sizeof ( dir ), nullptr ) )
            {
                if ( msg_buf )
                    sv_strlcpy ( msg_buf, "本机 Google Drive 目录未挂载", msg_cap );
                return SV_ERR_NOT_FOUND;
            }
            sv_strlcpy ( gd->local_sync_dir, dir, sizeof ( gd->local_sync_dir ) );
        }
        char root[ SV_MAX_PATH ];
        sv_local_cloud_root ( gd, root, sizeof ( root ) );
        if ( !sv_ensure_dir ( root ) )
        {
            if ( msg_buf )
                sv_strlcpy ( msg_buf, "无法创建 Google Drive 同步目录", msg_cap );
            return SV_ERR_IO;
        }
        if ( msg_buf )
            snprintf ( msg_buf, msg_cap, "Google Drive 本地同步就绪 (%s)", gd->local_sync_dir );
        return SV_OK;
    }
    SvStatus st = gdrive_ensure_valid_token ( gd, msg_buf, msg_cap );
    if ( st != SV_OK )
        return st;

    char auth[ 2200 ];
    snprintf ( auth, sizeof ( auth ), "Bearer %s", gd->access_token );
    SvHttpHeader   hdrs[ 1 ] = { { "Authorization", auth } };
    SvHttpResponse resp;
    if ( !gdrive_request (
             "GET",
             "https://www.googleapis.com/drive/v3/about?fields=user",
             hdrs,
             1,
             nullptr,
             0,
             &resp
         ) )
    {
        if ( msg_buf )
            sv_strlcpy ( msg_buf, resp.error_msg, msg_cap );
        sv_http_response_free ( &resp );
        return SV_ERR_NET;
    }
    int sc = resp.status_code;
    if ( sc == 200 && resp.body )
    {
        cJSON* j = cJSON_Parse ( resp.body );
        if ( j )
        {
            const cJSON* usr = cJSON_GetObjectItemCaseSensitive ( j, "user" );
            const cJSON* em  = cJSON_GetObjectItemCaseSensitive ( usr, "emailAddress" );
            if ( cJSON_IsString ( em ) && em->valuestring )
                sv_strlcpy ( gd->account_email, em->valuestring, sizeof ( gd->account_email ) );
            cJSON_Delete ( j );
        }
        sv_http_response_free ( &resp );
        if ( msg_buf )
            snprintf (
                msg_buf,
                msg_cap,
                "Google Drive 已连接 (%s)",
                gd->account_email[ 0 ] ? gd->account_email : "OK"
            );
        return SV_OK;
    }
    gdrive_response_error ( &resp, "验证", msg_buf, msg_cap );
    sv_http_response_free ( &resp );
    return sc == 401 ? SV_ERR_AUTH : SV_ERR_NET;
}

static void gdrive_escape_query_str ( const char* in, char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    size_t w = 0;
    for ( const char* p = in ? in : ""; *p && w + 2 < cap; ++p )
    {
        if ( *p == '\\' || *p == '\'' )
        {
            if ( w + 3 >= cap )
                break;
            out[ w++ ] = '\\';
        }
        out[ w++ ] = *p;
    }
    out[ w ] = '\0';
}

static bool gdrive_http_json_req (
    SvOAuthCloudConfig* gd,
    const char*         method,
    const char*         url,
    const char*         body,
    cJSON**             out_json,
    int*                out_sc,
    char*               err_buf,
    size_t              err_cap
)
{
    if ( out_json )
        *out_json = nullptr;
    if ( out_sc )
        *out_sc = 0;
    bool refreshed = false;
    for ( ;; )
    {
        char auth[ 2200 ];
        snprintf ( auth, sizeof ( auth ), "Bearer %s", gd->access_token );
        SvHttpHeader   hdrs[ 2 ] = { { "Authorization", auth }, { "Content-Type", "application/json" } };
        size_t         nhdrs     = body ? 2 : 1;
        SvHttpResponse resp;
        bool           ok = gdrive_request ( method, url, hdrs, nhdrs, body, body ? strlen ( body ) : 0, &resp );
        if ( !ok )
        {
            if ( err_buf )
                sv_strlcpy ( err_buf, resp.error_msg[ 0 ] ? resp.error_msg : "Google Drive 网络请求失败", err_cap );
            sv_http_response_free ( &resp );
            return false;
        }
        if ( out_sc )
            *out_sc = resp.status_code;
        if ( resp.status_code == 401 && !refreshed && gd->refresh_token[ 0 ] )
        {
            refreshed = true;
            sv_http_response_free ( &resp );
            if ( sv_gdrive_refresh ( gd, err_buf, err_cap ) == SV_OK )
                continue;
            return false;
        }
        if ( resp.status_code >= 200 && resp.status_code < 300 )
        {
            if ( out_json && resp.body && resp.body[ 0 ] )
            {
                *out_json = cJSON_Parse ( resp.body );
            }
            sv_http_response_free ( &resp );
            return true;
        }
        gdrive_response_error ( &resp, "请求", err_buf, err_cap );
        sv_http_response_free ( &resp );
        return false;
    }
    return false;
}

static SvStatus gdrive_trash_file_id ( SvOAuthCloudConfig* gd, const char* file_id, char* err_buf, size_t err_cap )
{
    if ( !gd || !file_id || !file_id[ 0 ] )
        return SV_ERR_INVALID;
    SvStatus st = gdrive_ensure_valid_token ( gd, err_buf, err_cap );
    if ( st != SV_OK )
        return st;
    char url[ 512 ];
    snprintf ( url, sizeof ( url ), "https://www.googleapis.com/drive/v3/files/%s?supportsAllDrives=true", file_id );
    int sc = 0;
    if ( gdrive_http_json_req ( gd, "PATCH", url, "{\"trashed\":true}", nullptr, &sc, err_buf, err_cap ) || sc == 404 )
    {
        return SV_OK;
    }
    return ( sc == 401 || sc == 403 ) ? SV_ERR_AUTH : SV_ERR_NET;
}

static const char* drive_text ( const cJSON* object, const char* key )
{
    const cJSON* value = cJSON_GetObjectItemCaseSensitive ( object, key );
    return cJSON_IsString ( value ) ? value->valuestring : "";
}

static bool drive_recovery ( const cJSON* item )
{
    return strcmp (
               drive_text ( cJSON_GetObjectItemCaseSensitive ( item, "appProperties" ), "gameSaverRole" ),
               "recovery"
           )
        == 0;
}

static bool drive_folder ( const cJSON* item )
{
    return strcmp ( drive_text ( item, "mimeType" ), "application/vnd.google-apps.folder" ) == 0;
}

// Drive returns "size" as a JSON string (int64); tolerate a numeric value as well.
static uint64_t drive_size ( const cJSON* item )
{
    const cJSON* value = cJSON_GetObjectItemCaseSensitive ( item, "size" );
    if ( cJSON_IsString ( value ) && value->valuestring )
        return strtoull ( value->valuestring, nullptr, 10 );
    if ( cJSON_IsNumber ( value ) )
        return (uint64_t) value->valuedouble;
    return 0;
}

// Inspect every page before moving anything. Drive may return empty intermediate pages.
static cJSON* drive_list ( SvOAuthCloudConfig* gd, const char* query, char* err, size_t errcap )
{
    char encoded[ 4096 ], url[ 8192 ], token[ 3072 ] = "";
    sv_url_encode ( query, encoded, sizeof ( encoded ) );
    cJSON*    all    = cJSON_CreateArray ();
    SvStrList tokens = { 0 };
    if ( !all )
        return nullptr;
    for ( ;; )
    {
        snprintf (
            url,
            sizeof ( url ),
            "https://www.googleapis.com/drive/v3/files?q=%s&pageSize=1000"
            "&fields=nextPageToken,incompleteSearch,files(id,name,mimeType,createdTime,modifiedTime,size,md5Checksum,"
            "sha256Checksum,"
            "appProperties,parents)"
            "&orderBy=createdTime%s%s",
            encoded,
            token[ 0 ] ? "&pageToken=" : "",
            token
        );
        cJSON*       page  = nullptr;
        bool         ok    = gdrive_http_json_req ( gd, "GET", url, nullptr, &page, nullptr, err, errcap );
        cJSON*       items = cJSON_GetObjectItemCaseSensitive ( page, "files" );
        const cJSON* next  = cJSON_GetObjectItemCaseSensitive ( page, "nextPageToken" );
        ok                 = ok && cJSON_IsArray ( items )
                          && !cJSON_IsTrue ( cJSON_GetObjectItemCaseSensitive ( page, "incompleteSearch" ) )
                          && ( !next || cJSON_IsString ( next ) );
        while ( ok && items->child )
        {
            cJSON* entry = cJSON_DetachItemViaPointer ( items, items->child );
            if ( !drive_text ( entry, "id" )[ 0 ] || !drive_text ( entry, "name" )[ 0 ]
                 || !drive_text ( entry, "mimeType" )[ 0 ] || !cJSON_AddItemToArray ( all, entry ) )
            {
                cJSON_Delete ( entry );
                ok = false;
            }
        }
        bool more = ok && next && next->valuestring[ 0 ];
        if ( more )
        {
            const char* value = next->valuestring;
            ok = strlen ( value ) <= ( sizeof ( token ) - 1 ) / 3 && !sv_strlist_contains_ci ( &tokens, value )
              && sv_strlist_push ( &tokens, value );
            if ( ok )
                sv_url_encode ( value, token, sizeof ( token ) );
        }
        cJSON_Delete ( page );
        if ( !ok )
        {
            if ( err && errcap && !err[ 0 ] )
                sv_strlcpy ( err, "未能完整读取 Google Drive 目录列表，已停止本次同步。", errcap );
            cJSON_Delete ( all );
            all = nullptr;
        }
        if ( !more || !ok )
            break;
    }
    sv_strlist_free ( &tokens );
    return all;
}

#include "sv_drive_folder_id.inc"

static const cJSON* drive_first ( const cJSON* list, const char* name, bool folder, bool recovery )
{
    const cJSON *pick = nullptr, *item;
    cJSON_ArrayForEach ( item, list )
    {
        if ( drive_folder ( item ) != folder || drive_recovery ( item ) != recovery )
            continue;
        if ( name && strcmp ( drive_text ( item, "name" ), name ) != 0 )
            continue;
        int cmp = pick ? strcmp ( drive_text ( item, "createdTime" ), drive_text ( pick, "createdTime" ) ) : -1;
        if ( cmp < 0 || ( cmp == 0 && strcmp ( drive_text ( item, "id" ), drive_text ( pick, "id" ) ) < 0 ) )
            pick = item;
    }
    return pick;
}

static cJSON* drive_children ( SvOAuthCloudConfig* gd, const char* parent, char* err, size_t cap )
{
    char q[ 512 ];
    snprintf ( q, sizeof ( q ), "'%s' in parents and trashed=false", parent );
    return drive_list ( gd, q, err, cap );
}

static bool drive_move (
    SvOAuthCloudConfig* gd,
    const char*         id,
    const char*         from,
    const char*         to,
    char*               err,
    size_t              cap
)
{
    char url[ 768 ];
    snprintf (
        url,
        sizeof ( url ),
        "https://www.googleapis.com/drive/v3/files/%s?addParents=%s&removeParents=%s&supportsAllDrives=true",
        id,
        to,
        from
    );
    return gdrive_http_json_req ( gd, "PATCH", url, "{}", nullptr, nullptr, err, cap );
}

// The backup layout has two levels: games in the root, versions in a game.
// Keep name collisions and items outside this layout in the original directory.
static bool drive_collect_versions (
    SvOAuthCloudConfig* gd,
    const char*         from,
    const char*         to,
    bool                at_root,
    char*               err,
    size_t              cap
)
{
    cJSON*       src = drive_children ( gd, from, err, cap );
    cJSON*       dst = src ? drive_children ( gd, to, err, cap ) : nullptr;
    bool         ok  = src && dst;
    const cJSON* item;
    cJSON_ArrayForEach ( item, src )
    {
        if ( !ok )
            break;
        const char *id = drive_text ( item, "id" ), *name = drive_text ( item, "name" );
        if ( drive_recovery ( item ) || drive_folder ( item ) != at_root || ( !at_root && !has_archive_ext ( name ) ) )
            continue;
        const cJSON* match = drive_first ( dst, name, at_root, false );
        if ( !match )
        {
            ok = drive_move ( gd, id, from, to, err, cap );
            if ( ok )
            {
                cJSON* copy = cJSON_Duplicate ( item, true );
                ok          = copy && cJSON_AddItemToArray ( dst, copy );
                if ( !ok )
                    cJSON_Delete ( copy );
            }
        }
        else if ( at_root )
        {
            ok = drive_collect_versions ( gd, id, drive_text ( match, "id" ), false, err, cap );
        }
    }
    cJSON_Delete ( src );
    cJSON_Delete ( dst );
    return ok;
}

typedef enum
{
    DRIVE_PREFIX,
    DRIVE_ROOT,
    DRIVE_GAME
} DriveFolderRole;

static cJSON* drive_lookup_folders (
    SvOAuthCloudConfig* gd,
    const char*         name,
    const char*         parent,
    bool                aliases,
    char*               err,
    size_t              errcap
)
{
    char esc[ 768 ], q[ 1536 ];
    gdrive_escape_query_str ( name, esc, sizeof ( esc ) );
    char names[ 1024 ];
    if ( aliases )
        snprintf (
            names,
            sizeof ( names ),
            "(name='%s' or name='GameSaver' or name='game_saver' or name='SaveVault')",
            esc
        );
    else
        snprintf ( names, sizeof ( names ), "name='%s'", esc );
    snprintf (
        q,
        sizeof ( q ),
        "%s and '%s' in parents and mimeType='application/vnd.google-apps.folder' and trashed=false",
        names,
        parent
    );
    return drive_list ( gd, q, err, errcap );
}

// Normal sync can merge same-name folders even when creation is disabled.
// Downloads only enumerate visible folders, keeping duplicate IDs separate.
static bool gdrive_download_folders ( SvOAuthCloudConfig* gd, SvStrList* names, SvStrList* ids, char* err, size_t cap )
{
    char path[ 256 ];
    normalize_remote_folder ( gd, path, sizeof ( path ) );
    bool      aliases = sv_strcasecmp ( path, "game_saver" ) == 0 || sv_strcasecmp ( path, "GameSaver" ) == 0
                     || sv_strcasecmp ( path, "SaveVault" ) == 0;
    SvStrList parents = { 0 };
    bool      ok      = sv_strlist_push ( &parents, "root" );
    for ( char* part = path; ok && *part; )
    {
        char* next = strchr ( part, '/' );
        if ( next )
            *next++ = 0;
        if ( *part )
        {
            SvStrList matches = { 0 };
            for ( size_t i = 0; ok && i < parents.count; ++i )
            {
                cJSON* folders = drive_lookup_folders ( gd, part, parents.items[ i ], aliases, err, cap );
                ok             = folders != nullptr;
                const cJSON* item;
                cJSON_ArrayForEach ( item, folders )
                {
                    if ( !drive_folder ( item ) || drive_recovery ( item ) )
                        continue;
                    if ( !sv_strlist_push ( &matches, drive_text ( item, "id" ) ) )
                    {
                        ok = false;
                        break;
                    }
                }
                cJSON_Delete ( folders );
            }
            sv_strlist_free ( &parents );
            parents = matches;
        }
        if ( !next )
            break;
        part = next;
    }
    for ( size_t i = 0; ok && i < parents.count; ++i )
    {
        cJSON* folders = drive_children ( gd, parents.items[ i ], err, cap );
        ok             = folders != nullptr;
        const cJSON* item;
        cJSON_ArrayForEach ( item, folders )
        {
            if ( !drive_folder ( item ) || drive_recovery ( item ) )
                continue;
            if ( !sv_strlist_push ( names, drive_text ( item, "name" ) )
                 || !sv_strlist_push ( ids, drive_text ( item, "id" ) ) )
            {
                ok = false;
                break;
            }
        }
        cJSON_Delete ( folders );
    }
    sv_strlist_free ( &parents );
    return ok;
}

static bool drive_resolve_locked (
    SvOAuthCloudConfig* gd,
    const char*         name,
    const char*         parent,
    bool                create,
    DriveFolderRole     role,
    bool                aliases,
    char*               out,
    size_t              cap,
    char*               err,
    size_t              errcap
)
{
    cJSON* folders = drive_lookup_folders ( gd, name, parent, aliases, err, errcap );
    if ( !folders )
        return false;
    const cJSON* keep = drive_first ( folders, nullptr, true, false );
    bool         ok   = false;
    const char*  key  = aliases ? "game_saver" : name;
    if ( !keep )
    {
        ok = gdrive_reserved_folder ( gd, parent, key, false, aliases, create, out, cap, err, errcap );
    }
    else
    {
        const char* id             = drive_text ( keep, "id" );
        char        history[ 128 ] = "";
        ok                         = gdrive_remember_folder ( parent, key, false, id, err, errcap );
        const cJSON* dup;
        cJSON_ArrayForEach ( dup, folders )
        {
            if ( !ok )
                break;
            const char* dup_id = drive_text ( dup, "id" );
            if ( role == DRIVE_PREFIX || drive_recovery ( dup ) || strcmp ( dup_id, id ) == 0 )
                continue;
            const char* history_parent = role == DRIVE_ROOT ? id : parent;
            if ( !history[ 0 ] )
            {
                cJSON* siblings = drive_children ( gd, history_parent, err, errcap );
                if ( !siblings )
                {
                    ok = false;
                    break;
                }
                const cJSON* archive = drive_first ( siblings, nullptr, true, true );
                if ( archive )
                {
                    sv_strlcpy ( history, drive_text ( archive, "id" ), sizeof ( history ) );
                    ok = gdrive_remember_folder ( history_parent, "历史重复目录", true, history, err, errcap );
                }
                cJSON_Delete ( siblings );
                if ( !ok )
                    break;
                if ( !history[ 0 ]
                     && !gdrive_create_reserved_folder (
                         gd,
                         history_parent,
                         "历史重复目录",
                         true,
                         history,
                         sizeof ( history ),
                         err,
                         errcap
                     ) )
                {
                    ok = false;
                    break;
                }
            }
            // A drive.file listing cannot establish that an apparently empty folder has no
            // children visible to its owner. Reparent the intact folder instead of deleting it.
            if ( !drive_collect_versions ( gd, dup_id, id, role == DRIVE_ROOT, err, errcap )
                 || !drive_move ( gd, dup_id, parent, history, err, errcap ) )
            {
                ok = false;
                break;
            }
        }
        if ( ok )
            sv_strlcpy ( out, id, cap );
    }
    cJSON_Delete ( folders );
    return ok;
}

static bool drive_resolve (
    SvOAuthCloudConfig* gd,
    const char*         name,
    const char*         parent,
    bool                create,
    DriveFolderRole     role,
    bool                aliases,
    char*               out,
    size_t              cap,
    char*               err,
    size_t              errcap
)
{
    out[ 0 ]      = 0;
    HANDLE lock   = CreateMutexW ( nullptr, FALSE, L"Local\\GameSaver.GDriveDir" );
    DWORD  result = lock ? WaitForSingleObject ( lock, 30000 ) : WAIT_FAILED;
    if ( result != WAIT_OBJECT_0 && result != WAIT_ABANDONED )
    {
        if ( lock )
            CloseHandle ( lock );
        if ( err )
            sv_strlcpy ( err, "另一个同步任务正在整理云端目录，请稍后重试。", errcap );
        return false;
    }
    bool ok = drive_resolve_locked ( gd, name, parent, create, role, aliases, out, cap, err, errcap );
    ReleaseMutex ( lock );
    CloseHandle ( lock );
    return ok;
}

static bool gdrive_find_or_create_folder (
    SvOAuthCloudConfig* gd,
    const char*         name,
    const char*         parent,
    bool                create,
    char*               out,
    size_t              cap,
    char*               err,
    size_t              errcap
)
{
    return drive_resolve ( gd, name, parent, create, DRIVE_GAME, false, out, cap, err, errcap );
}

static bool gdrive_resolve_remote_root (
    SvOAuthCloudConfig* gd,
    bool                create,
    char*               out,
    size_t              cap,
    char*               err,
    size_t              errcap
)
{
    char path[ 256 ], parent[ 128 ];
    out[ 0 ] = 0;
    // Some accounts (e.g. Google One storage backed by shared-drive style roots) return
    // HTTP 404 for GET files/root, while search queries accept the literal 'root'
    // parent reference. Always resolve through queries using the literal root.
    sv_strlcpy ( parent, "root", sizeof ( parent ) );
    normalize_remote_folder ( gd, path, sizeof ( path ) );
    bool aliases = sv_strcasecmp ( path, "game_saver" ) == 0 || sv_strcasecmp ( path, "GameSaver" ) == 0
                || sv_strcasecmp ( path, "SaveVault" ) == 0;
    for ( char* p = path; *p; )
    {
        char* next = strchr ( p, '/' );
        if ( next )
            *next++ = 0;
        if ( *p )
        {
            char id[ 128 ];
            if ( !drive_resolve (
                     gd,
                     p,
                     parent,
                     create,
                     next ? DRIVE_PREFIX : DRIVE_ROOT,
                     aliases,
                     id,
                     sizeof ( id ),
                     err,
                     errcap
                 ) )
                return false;
            sv_strlcpy ( parent, id, sizeof ( parent ) );
        }
        if ( !next )
            break;
        p = next;
    }
    sv_strlcpy ( out, parent, cap );
    return true;
}

static const char* gdrive_item_parent ( const cJSON* item )
{
    const cJSON* parents = cJSON_GetObjectItemCaseSensitive ( item, "parents" );
    if ( !cJSON_IsArray ( parents ) || cJSON_GetArraySize ( parents ) != 1 )
        return nullptr;
    return cJSON_GetStringValue ( cJSON_GetArrayItem ( parents, 0 ) );
}

static SvStatus gdrive_collect_archive_files (
    const cJSON* files,
    const char*  folder,
    SvStrList*   names,
    SvStrList*   ids,
    SvStrList*   sizes,
    SvStrList*   mtimes,
    SvStrList*   md5s,
    SvStrList*   sha256s
)
{
    // Pass 0 collects non-empty archives; pass 1 appends 0-byte placeholders so valid
    // copies always win the primary slot while duplicate same-name files stay visible.
    for ( int pass = 0; pass < 2; ++pass )
    {
        const cJSON* item;
        cJSON_ArrayForEach ( item, files )
        {
            if ( folder )
            {
                const char* parent = gdrive_item_parent ( item );
                if ( !parent || strcmp ( parent, folder ) != 0 )
                    continue;
            }
            const char* name = drive_text ( item, "name" );
            if ( drive_folder ( item ) || !has_archive_ext ( name ) )
                continue;
            char         size_text[ 32 ], mtime_text[ 32 ];
            const cJSON* size = cJSON_GetObjectItemCaseSensitive ( item, "size" );
            if ( cJSON_IsNumber ( size )
                 || ( cJSON_IsString ( size ) && size->valuestring[ 0 ]
                      && strspn ( size->valuestring, "0123456789" ) == strlen ( size->valuestring ) ) )
                snprintf ( size_text, sizeof ( size_text ), "%llu", (unsigned long long) drive_size ( item ) );
            else
                sv_strlcpy ( size_text, "unknown", sizeof ( size_text ) );
            const char* mt_iso = drive_text ( item, "modifiedTime" );
            if ( !mt_iso[ 0 ] )
                mt_iso = drive_text ( item, "createdTime" );
            snprintf (
                mtime_text,
                sizeof ( mtime_text ),
                "%llu",
                (unsigned long long) parse_iso8601_utc_ms ( mt_iso )
            );
            bool is_zero = ( strcmp ( size_text, "0" ) == 0 );
            if ( ( pass == 0 ) ? is_zero : !is_zero )
                continue;
            if ( !sv_strlist_push ( names, name ) || !sv_strlist_push ( ids, drive_text ( item, "id" ) )
                 || ( sizes && !sv_strlist_push ( sizes, size_text ) )
                 || ( mtimes && !sv_strlist_push ( mtimes, mtime_text ) )
                 || ( md5s && !sv_strlist_push ( md5s, drive_text ( item, "md5Checksum" ) ) )
                 || ( sha256s && !sv_strlist_push ( sha256s, drive_text ( item, "sha256Checksum" ) ) ) )
                return SV_ERR_IO;
        }
    }
    return SV_OK;
}

static SvStatus gdrive_list_folder_files (
    SvOAuthCloudConfig* gd,
    const char*         folder,
    SvStrList*          names,
    SvStrList*          ids,
    SvStrList*          sizes,
    SvStrList*          mtimes,
    SvStrList*          md5s,
    SvStrList*          sha256s,
    char*               err,
    size_t              cap
)
{
    cJSON* files = drive_children ( gd, folder, err, cap );
    if ( !files )
        return SV_ERR_NET;
    SvStatus status = gdrive_collect_archive_files ( files, nullptr, names, ids, sizes, mtimes, md5s, sha256s );
    cJSON_Delete ( files );
    return status;
}

// The ordinary files.list q filter can query several already-resolved game
// folders together. Keep canonical parent IDs and verify every page before
// allowing the sync planner to treat a remote version as absent.
static cJSON* gdrive_load_archive_inventory ( SvOAuthCloudConfig* gd, const SvStrList* folders, char* err, size_t cap )
{
    cJSON* inventory = cJSON_CreateArray ();
    if ( !inventory )
        goto failed;
    for ( size_t begin = 0; begin < folders->count; )
    {
        static const char suffix[]      = ") and mimeType != 'application/vnd.google-apps.folder'";
        char              query[ 1180 ] = "trashed=false and (";
        size_t            used          = strlen ( query );
        size_t            end           = begin;
        for ( ; end < folders->count && end - begin < 12; ++end )
        {
            const char* id = folders->items[ end ];
            char        escaped[ 260 ], clause[ 300 ];
            if ( !id[ 0 ] || strlen ( id ) >= 128 )
                goto failed;
            gdrive_escape_query_str ( id, escaped, sizeof ( escaped ) );
            int length =
                snprintf ( clause, sizeof ( clause ), "%s'%s' in parents", end == begin ? "" : " or ", escaped );
            if ( length <= 0 || (size_t) length >= sizeof ( clause ) )
                goto failed;
            if ( used + (size_t) length + sizeof ( suffix ) > sizeof ( query ) )
                break;
            memcpy ( query + used, clause, (size_t) length );
            used += (size_t) length;
        }
        if ( end == begin )
            goto failed;
        memcpy ( query + used, suffix, sizeof ( suffix ) );

        cJSON* files = drive_list ( gd, query, err, cap );
        if ( !files )
            goto failed;
        bool complete = true;
        while ( files->child )
        {
            cJSON*      item         = cJSON_DetachItemViaPointer ( files, files->child );
            const char* parent       = gdrive_item_parent ( item );
            size_t      folder_index = begin;
            while ( parent && folder_index < end && strcmp ( folders->items[ folder_index ], parent ) != 0 )
                ++folder_index;
            if ( !parent || folder_index == end || !cJSON_AddItemToArray ( inventory, item ) )
            {
                cJSON_Delete ( item );
                complete = false;
                break;
            }
        }
        cJSON_Delete ( files );
        if ( !complete )
            goto failed;
        begin = end;
    }
    return inventory;

failed:
    cJSON_Delete ( inventory );
    if ( err && cap && !err[ 0 ] )
        sv_strlcpy ( err, "Google Drive 批量目录结果不完整，已停止本次同步。", cap );
    return nullptr;
}

static bool gdrive_load_root_subdirs (
    SvOAuthCloudConfig* gd,
    const char*         root,
    SvStrList*          names,
    SvStrList*          ids,
    char*               err,
    size_t              cap
)
{
    sv_strlist_init ( names );
    sv_strlist_init ( ids );
    if ( !root || !*root )
        return true;
    cJSON* folders = drive_children ( gd, root, err, cap );
    if ( !folders )
        return false;
    bool         ok = true;
    const cJSON* item;
    cJSON_ArrayForEach ( item, folders )
    {
        const char* name = drive_text ( item, "name" );
        if ( !drive_folder ( item ) || drive_recovery ( item ) || sv_strlist_contains_ci ( names, name ) )
            continue;
        const char*  id = drive_text ( item, "id" );
        char         merged[ 128 ];
        const cJSON* other;
        cJSON_ArrayForEach ( other, folders )
        {
            if ( other != item && drive_folder ( other ) && !drive_recovery ( other )
                 && strcmp ( drive_text ( other, "name" ), name ) == 0 )
            {
                ok = gdrive_find_or_create_folder ( gd, name, root, false, merged, sizeof ( merged ), err, cap );
                id = merged;
                break;
            }
        }
        if ( !ok || !sv_strlist_push ( names, name ) || !sv_strlist_push ( ids, id ) )
        {
            ok = false;
            break;
        }
    }
    cJSON_Delete ( folders );
    return ok;
}

static SvStatus gdrive_list_game_files_with_root (
    SvOAuthCloudConfig* gd,
    const char*         cached_root_id,
    const char*         game_id,
    char*               game_fid,
    size_t              game_cap,
    SvStrList*          out_names,
    SvStrList*          out_ids,
    SvStrList*          out_sizes,
    SvStrList*          out_mtimes,
    SvStrList*          out_md5s,
    SvStrList*          out_sha256s,
    char*               err_buf,
    size_t              err_cap
)
{
    sv_strlist_init ( out_names );
    sv_strlist_init ( out_ids );
    if ( out_sizes )
        sv_strlist_init ( out_sizes );
    if ( out_mtimes )
        sv_strlist_init ( out_mtimes );
    if ( out_md5s )
        sv_strlist_init ( out_md5s );
    if ( out_sha256s )
        sv_strlist_init ( out_sha256s );
    SvStatus st = gdrive_ensure_valid_token ( gd, err_buf, err_cap );
    if ( st != SV_OK )
        return st;

    char root_id[ 128 ] = "";
    if ( cached_root_id && cached_root_id[ 0 ] )
    {
        sv_strlcpy ( root_id, cached_root_id, sizeof ( root_id ) );
    }
    else if ( !gdrive_resolve_remote_root ( gd, false, root_id, sizeof ( root_id ), err_buf, err_cap ) )
    {
        return ( err_buf && err_buf[ 0 ] ) ? SV_ERR_NET : SV_OK;
    }
    if ( !gdrive_find_or_create_folder ( gd, game_id, root_id, false, game_fid, game_cap, err_buf, err_cap ) )
    {
        return ( err_buf && err_buf[ 0 ] ) ? SV_ERR_NET : SV_OK;
    }
    return gdrive_list_folder_files (
        gd,
        game_fid,
        out_names,
        out_ids,
        out_sizes,
        out_mtimes,
        out_md5s,
        out_sha256s,
        err_buf,
        err_cap
    );
}

// skip_existing_check: the caller already listed this remote folder during the current
// sync, so the extra per-file "name = 'x'" query (one Drive query, i.e. ~4 s of the
// shared per-minute quota, per uploaded version) can be skipped.
static SvStatus gdrive_upload_game_file (
    SvOAuthCloudConfig* gd,
    const char*         game_fid,
    const char*         filename,
    const char*         local_file,
    bool                skip_existing_check,
    char*               err_buf,
    size_t              err_cap
)
{
    SvStatus st = gdrive_ensure_valid_token ( gd, err_buf, err_cap );
    if ( st != SV_OK )
        return st;

    if ( !skip_existing_check )
    {
        char escaped_name[ 768 ], query[ 1280 ];
        gdrive_escape_query_str ( filename, escaped_name, sizeof ( escaped_name ) );
        snprintf ( query, sizeof ( query ), "name='%s' and '%s' in parents and trashed=false", escaped_name, game_fid );
        cJSON* existing = drive_list ( gd, query, err_buf, err_cap );
        if ( !existing )
            return SV_ERR_NET;
        bool already_uploaded = drive_first ( existing, filename, false, false ) != nullptr;
        cJSON_Delete ( existing );
        if ( already_uploaded )
            return SV_ERR_CONFLICT;
    }

    wchar_t* wfp   = sv_utf8_to_wide ( local_file );
    HANDLE   hFile = wfp ? CreateFileW (
                               wfp,
                               GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr,
                               OPEN_EXISTING,
                               FILE_FLAG_SEQUENTIAL_SCAN,
                               nullptr
                           )
                         : INVALID_HANDLE_VALUE;
    free ( wfp );
    if ( hFile == INVALID_HANDLE_VALUE )
    {
        if ( err_buf )
            snprintf ( err_buf, err_cap, "打开本地归档失败 (%lu)", GetLastError () );
        return SV_ERR_IO;
    }
    LARGE_INTEGER fli = { 0 };
    if ( !GetFileSizeEx ( hFile, &fli ) || fli.QuadPart < 0 )
    {
        CloseHandle ( hFile );
        if ( err_buf )
            sv_strlcpy ( err_buf, "无法读取归档文件大小", err_cap );
        return SV_ERR_IO;
    }
    uint64_t len             = (uint64_t) fli.QuadPart;
    char     local_md5[ 40 ] = "";
    sv_hash_file_hex ( SV_HASH_MD5, local_file, local_md5, sizeof ( local_md5 ) );

    cJSON* meta = cJSON_CreateObject ();
    cJSON_AddStringToObject ( meta, "name", filename );
    cJSON* pars = cJSON_AddArrayToObject ( meta, "parents" );
    cJSON_AddItemToArray ( pars, cJSON_CreateString ( game_fid ) );
    char* meta_str = cJSON_PrintUnformatted ( meta );
    cJSON_Delete ( meta );
    if ( !meta_str )
    {
        CloseHandle ( hFile );
        if ( err_buf )
            sv_strlcpy ( err_buf, "序列化元数据失败", err_cap );
        return SV_ERR_IO;
    }

    if ( len <= 4ULL * 1024ULL * 1024ULL )
    {
        char* data = len > 0 ? (char*) malloc ( (size_t) len ) : (char*) malloc ( 1 );
        if ( !data )
        {
            free ( meta_str );
            CloseHandle ( hFile );
            if ( err_buf )
                sv_strlcpy ( err_buf, "内存不足，无法读取小文件", err_cap );
            return SV_ERR_IO;
        }
        DWORD rd = 0;
        if ( len > 0 && ( !ReadFile ( hFile, data, (DWORD) len, &rd, nullptr ) || rd != (DWORD) len ) )
        {
            free ( data );
            free ( meta_str );
            CloseHandle ( hFile );
            if ( err_buf )
                snprintf ( err_buf, err_cap, "读取本地归档失败 (%lu)", GetLastError () );
            return SV_ERR_IO;
        }
        CloseHandle ( hFile );

        const char* boundary = "===GameSaverMultipartBoundary===";
        char        head_part[ 1024 ], tail_part[ 128 ];
        int         hlen = snprintf (
            head_part,
            sizeof ( head_part ),
            "--%s\r\nContent-Type: application/json; charset=UTF-8\r\n\r\n%s\r\n"
            "--%s\r\nContent-Type: application/octet-stream\r\n\r\n",
            boundary,
            meta_str,
            boundary
        );
        free ( meta_str );
        int tlen = snprintf ( tail_part, sizeof ( tail_part ), "\r\n--%s--\r\n", boundary );

        size_t   total_len = (size_t) hlen + (size_t) len + (size_t) tlen;
        uint8_t* payload   = (uint8_t*) malloc ( total_len );
        if ( !payload )
        {
            free ( data );
            if ( err_buf )
                sv_strlcpy ( err_buf, "内存不足，无法封装上传报文", err_cap );
            return SV_ERR_IO;
        }
        memcpy ( payload, head_part, (size_t) hlen );
        if ( len > 0 )
            memcpy ( payload + hlen, data, (size_t) len );
        memcpy ( payload + hlen + (size_t) len, tail_part, (size_t) tlen );
        free ( data );

        bool refreshed = false;
        for ( ;; )
        {
            char auth[ 2200 ], ctype[ 128 ];
            snprintf ( auth, sizeof ( auth ), "Bearer %s", gd->access_token );
            snprintf ( ctype, sizeof ( ctype ), "multipart/related; boundary=%s", boundary );
            SvHttpHeader   hdrs[ 2 ] = { { "Authorization", auth }, { "Content-Type", ctype } };
            SvHttpResponse resp;
            bool           ok = gdrive_request (
                "POST",
                "https://www.googleapis.com/upload/drive/v3/"
                "files?uploadType=multipart&supportsAllDrives=true&fields=id,size,md5Checksum",
                hdrs,
                2,
                payload,
                total_len,
                &resp
            );
            int sc = resp.status_code;
            if ( !ok )
            {
                if ( err_buf )
                    sv_strlcpy (
                        err_buf,
                        resp.error_msg[ 0 ] ? resp.error_msg : "Google Drive upload failed",
                        err_cap
                    );
                sv_http_response_free ( &resp );
                free ( payload );
                return SV_ERR_NET;
            }
            if ( sc == 401 && !refreshed && gd->refresh_token[ 0 ] )
            {
                refreshed = true;
                sv_http_response_free ( &resp );
                if ( sv_gdrive_refresh ( gd, err_buf, err_cap ) == SV_OK )
                    continue;
                free ( payload );
                return SV_ERR_AUTH;
            }
            if ( sc >= 200 && sc < 300 )
            {
                bool integrity_ok  = true;
                char bad_id[ 128 ] = "";
                if ( resp.body && resp.body[ 0 ] )
                {
                    cJSON* rj = cJSON_Parse ( resp.body );
                    if ( cJSON_IsObject ( rj ) )
                    {
                        const cJSON* jid  = cJSON_GetObjectItemCaseSensitive ( rj, "id" );
                        const cJSON* jsz  = cJSON_GetObjectItemCaseSensitive ( rj, "size" );
                        const cJSON* jmd5 = cJSON_GetObjectItemCaseSensitive ( rj, "md5Checksum" );
                        if ( cJSON_IsString ( jid ) && jid->valuestring )
                            sv_strlcpy ( bad_id, jid->valuestring, sizeof ( bad_id ) );
                        if ( cJSON_IsString ( jsz ) && jsz->valuestring
                             && strtoull ( jsz->valuestring, nullptr, 10 ) != len )
                        {
                            integrity_ok = false;
                        }
                        if ( local_md5[ 0 ] && cJSON_IsString ( jmd5 ) && jmd5->valuestring
                             && sv_strcasecmp ( jmd5->valuestring, local_md5 ) != 0 )
                        {
                            integrity_ok = false;
                        }
                    }
                    cJSON_Delete ( rj );
                }
                sv_http_response_free ( &resp );
                free ( payload );
                if ( !integrity_ok )
                {
                    bool trashed = bad_id[ 0 ] && gdrive_trash_file_id ( gd, bad_id, nullptr, 0 ) == SV_OK;
                    if ( err_buf )
                    {
                        sv_strlcpy (
                            err_buf,
                            trashed ? "Google Drive 上传完整性校验失败 (MD5/大小不一致，已将远端损坏文件移入回收站)"
                                    : "Google Drive 上传完整性校验失败 (MD5/大小不一致，远端损坏文件移入回收站未确认)",
                            err_cap
                        );
                    }
                    SV_LOG_ERR (
                        "云同步",
                        "Google Drive 上传完整性校验失败 (%s): %s",
                        trashed ? "已移入回收站" : "回收站清理失败",
                        filename
                    );
                    return SV_ERR_NET;
                }
                return SV_OK;
            }
            gdrive_response_error ( &resp, "上传", err_buf, err_cap );
            sv_http_response_free ( &resp );
            free ( payload );
            return sc == 401 ? SV_ERR_AUTH : SV_ERR_NET;
        }
        free ( payload );
        return SV_ERR_NET;
    }

    // Large file (>4MB): Google Drive Resumable Upload (64 MiB chunk streaming)
    char upload_url[ 2048 ] = "";
    bool refreshed          = false;
    char total_hdr[ 32 ];
    snprintf ( total_hdr, sizeof ( total_hdr ), "%llu", (unsigned long long) len );
    for ( ;; )
    {
        char auth[ 2200 ];
        snprintf ( auth, sizeof ( auth ), "Bearer %s", gd->access_token );
        SvHttpHeader shdrs[ 4 ] = {
            { "Authorization", auth },
            { "Content-Type", "application/json; charset=UTF-8" },
            { "X-Upload-Content-Type", "application/octet-stream" },
            { "X-Upload-Content-Length", total_hdr }
        };
        SvHttpResponse sresp;
        bool           sok = gdrive_request (
            "POST",
            "https://www.googleapis.com/upload/drive/v3/"
            "files?uploadType=resumable&supportsAllDrives=true&fields=id,size,md5Checksum",
            shdrs,
            4,
            meta_str,
            strlen ( meta_str ),
            &sresp
        );
        int sc = sresp.status_code;
        if ( !sok )
        {
            if ( err_buf )
                sv_strlcpy (
                    err_buf,
                    sresp.error_msg[ 0 ] ? sresp.error_msg : "Google Drive resumable init failed",
                    err_cap
                );
            sv_http_response_free ( &sresp );
            free ( meta_str );
            CloseHandle ( hFile );
            return SV_ERR_NET;
        }
        if ( sc == 401 && !refreshed && gd->refresh_token[ 0 ] )
        {
            refreshed = true;
            sv_http_response_free ( &sresp );
            if ( sv_gdrive_refresh ( gd, err_buf, err_cap ) == SV_OK )
                continue;
            free ( meta_str );
            CloseHandle ( hFile );
            return SV_ERR_AUTH;
        }
        if ( sc >= 200 && sc < 300 && sresp.location[ 0 ] )
        {
            sv_strlcpy ( upload_url, sresp.location, sizeof ( upload_url ) );
            sv_http_response_free ( &sresp );
            break;
        }
        gdrive_response_error ( &sresp, "创建上传会话", err_buf, err_cap );
        sv_http_response_free ( &sresp );
        free ( meta_str );
        CloseHandle ( hFile );
        return sc == 401 ? SV_ERR_AUTH : SV_ERR_NET;
    }
    free ( meta_str );
    if ( !upload_url[ 0 ] )
    {
        CloseHandle ( hFile );
        if ( err_buf && !err_buf[ 0 ] )
            sv_strlcpy ( err_buf, "Google Drive upload session URL missing", err_cap );
        return SV_ERR_NET;
    }

    // 64 MiB chunks (still a multiple of the 256 KiB the Drive API requires). The
    // built-in consumer OAuth project shares an effective quota of roughly 15 queries
    // per minute, so request COUNT -- not bandwidth -- decides sync time: an 897 MB
    // archive costs 113 quota units at 8 MiB versus 15 at 64 MiB.
    const size_t chunk_sz    = 64 * 1024 * 1024;
    size_t       chunk_alloc = ( len < (uint64_t) chunk_sz ) ? (size_t) len : chunk_sz;
    if ( chunk_alloc == 0 )
        chunk_alloc = 1;
    uint8_t* chunk_buf = (uint8_t*) malloc ( chunk_alloc );
    if ( !chunk_buf )
    {
        CloseHandle ( hFile );
        if ( err_buf )
            sv_strlcpy ( err_buf, "无法分配 Drive 分片上传缓冲区", err_cap );
        return SV_ERR_IO;
    }

    uint64_t off = 0, sent_end = 0;
    unsigned stalls = 0, failures = 0;
    bool     probe = false;
    st             = SV_ERR_NET;
    for ( ;; )
    {
        char  crange[ 128 ];
        DWORD take = 0;
        if ( probe )
        {
            // A lost reply does not imply the server discarded the chunk.
            snprintf ( crange, sizeof ( crange ), "bytes */%s", total_hdr );
        }
        else
        {
            take              = (DWORD) ( ( len - off > chunk_sz ) ? chunk_sz : len - off );
            DWORD         rd  = 0;
            LARGE_INTEGER pos = { .QuadPart = (LONGLONG) off };
            if ( !SetFilePointerEx ( hFile, pos, nullptr, FILE_BEGIN )
                 || !ReadFile ( hFile, chunk_buf, take, &rd, nullptr ) || rd != take )
            {
                if ( err_buf )
                    snprintf ( err_buf, err_cap, "读取分片数据失败 (%lu)", GetLastError () );
                st = SV_ERR_IO;
                break;
            }
            sent_end = off + take;
            snprintf (
                crange,
                sizeof ( crange ),
                "bytes %llu-%llu/%s",
                (unsigned long long) off,
                (unsigned long long) ( sent_end - 1 ),
                total_hdr
            );
        }
        SvHttpHeader   chdrs[ 2 ] = { { "Content-Range", crange }, { "Content-Type", "application/octet-stream" } };
        SvHttpResponse resp;
        bool           ok = gdrive_request_to ( "PUT", upload_url, chdrs, 2, chunk_buf, take, 600000, 300000, &resp );
        int            sc = resp.status_code;
        if ( ok && sc == 308 )
        {
            // No Range means no bytes committed. Resume at the actual offset,
            // even when only part of our last chunk was accepted.
            uint64_t next  = 0;
            bool     valid = true;
            if ( resp.range[ 0 ] )
            {
                char* end = nullptr;
                valid     = !strncmp ( resp.range, "bytes=0-", 8 ) && isdigit ( (unsigned char) resp.range[ 8 ] );
                if ( valid )
                {
                    uint64_t last = strtoull ( resp.range + 8, &end, 10 );
                    valid         = !*end && last < sent_end && last < len - 1;
                    if ( valid )
                        next = last + 1;
                }
            }
            sv_http_response_free ( &resp );
            if ( !valid || next < off || ( next == off && ++stalls > 2 ) )
            {
                if ( err_buf )
                    snprintf (
                        err_buf,
                        err_cap,
                        "Google Drive 分片确认异常或停滞 (%s, %llu/%s)",
                        filename,
                        (unsigned long long) off,
                        total_hdr
                    );
                break;
            }
            if ( next > off )
                stalls = failures = 0;
            off   = next;
            probe = false;
            continue;
        }
        if ( ok && ( sc == 200 || sc == 201 ) )
        {
            cJSON*      rj   = resp.body ? cJSON_Parse ( resp.body ) : nullptr;
            const char* id   = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( rj, "id" ) );
            const char* size = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( rj, "size" ) );
            const char* md5  = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( rj, "md5Checksum" ) );
            if ( sent_end == len && id && *id && size && !strcmp ( size, total_hdr ) && md5 && local_md5[ 0 ]
                 && !sv_strcasecmp ( md5, local_md5 ) )
            {
                st = SV_OK;
            }
            else
            {
                bool trashed = id && *id && gdrive_trash_file_id ( gd, id, nullptr, 0 ) == SV_OK;
                if ( err_buf )
                {
                    snprintf (
                        err_buf,
                        err_cap,
                        "Google Drive 未确认完整上传或 MD5 不符 (%s, %s)",
                        filename,
                        trashed ? "已移入回收站" : "未确认移入回收站"
                    );
                }
            }
            cJSON_Delete ( rj );
        }
        else if ( ( !ok || sc >= 500 ) && ++failures <= 3 )
        {
            sv_http_response_free ( &resp );
            Sleep ( 1500u * failures );
            probe = true;
            continue;
        }
        else
        {
            gdrive_response_error ( &resp, "上传分片", err_buf, err_cap );
            if ( sc == 401 )
                st = SV_ERR_AUTH;
        }
        sv_http_response_free ( &resp );
        break;
    }
    free ( chunk_buf );
    CloseHandle ( hFile );
    return st;
}

static SvStatus gdrive_download_file (
    SvOAuthCloudConfig* gd,
    const char*         file_id,
    const char*         local_file,
    char*               err_buf,
    size_t              err_cap
)
{
    SvStatus st = gdrive_ensure_valid_token ( gd, err_buf, err_cap );
    if ( st != SV_OK )
        return st;
    char raw_url[ 512 ], rewritten[ 1024 ];
    snprintf (
        raw_url,
        sizeof ( raw_url ),
        "https://www.googleapis.com/drive/v3/files/%s?alt=media&supportsAllDrives=true",
        file_id
    );
    const char* url       = gdrive_rewrite_api_url ( raw_url, rewritten, sizeof ( rewritten ) );
    ULONGLONG   start     = GetTickCount64 ();
    bool        refreshed = false;
    for ( unsigned attempt = 0;; )
    {
        if ( !gdrive_wait_for_budget ( err_buf, err_cap, start + 600000 ) )
            return SV_ERR_NET;
        char auth[ 2200 ], detail[ 512 ] = "";
        snprintf ( auth, sizeof ( auth ), "Bearer %s", gd->access_token );
        SvHttpHeader hdrs[]      = { { "Authorization", auth } };
        int          sc          = 0;
        DWORD        retry_after = 0;
        if ( sv_http_download_to_file_ex ( url, hdrs, 1, local_file, &sc, detail, sizeof ( detail ), &retry_after ) )
            return SV_OK;
        if ( sc == 401 && !refreshed && gd->refresh_token[ 0 ] )
        {
            refreshed = true;
            if ( sv_gdrive_refresh ( gd, err_buf, err_cap ) == SV_OK )
                continue;
            return SV_ERR_AUTH;
        }
        if ( gdrive_quota_response ( sc, detail ) )
        {
            if ( gdrive_retry_quota ( attempt++, start, detail, retry_after, sc, err_buf, err_cap )
                 || GetTickCount64 () < start + 600000 )
                continue;
        }
        else if ( err_buf && err_cap )
        {
            sv_strlcpy ( err_buf, detail, err_cap );
        }
        return sc == 401 ? SV_ERR_AUTH : SV_ERR_NET;
    }
}

static SvStatus webdav_list_subdirs ( const SvWebDavConfig* wd, SvStrList* out_dirs )
{
    sv_strlist_init ( out_dirs );
    char auth[ 544 ];
    if ( !build_basic_auth ( wd->username, wd->password, auth, sizeof ( auth ) ) )
        return SV_ERR_INVALID;

    // Extract normalized path of wd->url (e.g. "/dav/SaveVault") to skip self-entry in PROPFIND Depth:1
    char        root_path[ 512 ] = "";
    const char* scheme           = strstr ( wd->url, "://" );
    const char* p_start          = scheme ? strchr ( scheme + 3, '/' ) : strchr ( wd->url, '/' );
    if ( p_start )
        sv_strlcpy ( root_path, p_start, sizeof ( root_path ) );
    // DAV hrefs below are decoded before comparing against the configured URL.
    root_path[ strcspn ( root_path, "?#" ) ] = '\0';
    url_decode_inplace ( root_path );
    size_t rplen = strlen ( root_path );
    while ( rplen > 1 && root_path[ rplen - 1 ] == '/' )
        root_path[ --rplen ] = '\0';

    SvHttpHeader hdrs[ 3 ] =
        { { "Authorization", auth }, { "Depth", "1" }, { "Content-Type", "application/xml; charset=utf-8" } };
    const char*    prop_xml = "<?xml version=\"1.0\" encoding=\"utf-8\"?><D:propfind "
                              "xmlns:D=\"DAV:\"><D:prop><D:resourcetype/></D:prop></D:propfind>";
    SvHttpResponse resp;
    if ( !sv_http_request ( "PROPFIND", wd->url, hdrs, 3, prop_xml, strlen ( prop_xml ), &resp ) )
    {
        sv_http_response_free ( &resp );
        return SV_ERR_NET;
    }
    if ( ( resp.status_code == 200 || resp.status_code == 207 ) && resp.body )
    {
        const char* p = resp.body;
        while ( *p )
        {
            const char* open = sv_strcasestr ( p, "href>" );
            if ( !open )
                break;
            const char* lt = open;
            while ( lt > p && *lt != '<' )
                --lt;
            const char* val_start = open + 5;
            const char* close     = sv_strcasestr ( val_start, "</" );
            if ( !close )
                break;

            // Check if enclosing <response> element specifies a non-collection resourcetype
            bool        skip_non_dir = false;
            const char* resp_end     = sv_strcasestr ( close, "response>" );
            if ( resp_end )
            {
                size_t blk_len = (size_t) ( resp_end - close );
                if ( blk_len < 4096 )
                {
                    char blk[ 4096 ];
                    memcpy ( blk, close, blk_len );
                    blk[ blk_len ] = '\0';
                    if ( sv_strcasestr ( blk, "resourcetype" ) && !sv_strcasestr ( blk, "collection" ) )
                    {
                        skip_non_dir = true;
                    }
                }
            }

            if ( *lt == '<' && !skip_non_dir )
            {
                size_t len = (size_t) ( close - val_start );
                if ( len > 0 && len < 1024 )
                {
                    char href[ 1024 ];
                    memcpy ( href, val_start, len );
                    href[ len ] = '\0';
                    while ( len > 1 && href[ len - 1 ] == '/' )
                        href[ --len ] = '\0';
                    url_decode_inplace ( href );
                    const char* hpath = href;
                    const char* hs    = strstr ( href, "://" );
                    if ( hs )
                    {
                        const char* hp = strchr ( hs + 3, '/' );
                        if ( hp )
                            hpath = hp;
                    }
                    bool        is_self = ( root_path[ 0 ] && sv_strcasecmp ( hpath, root_path ) == 0 );
                    const char* bn      = sv_path_basename ( hpath );
                    if ( !is_self && bn[ 0 ] && !has_archive_ext ( bn ) )
                    {
                        sv_strlist_push_unique_ci ( out_dirs, bn );
                    }
                }
            }
            p = close + 2;
        }
    }
    int sc = resp.status_code;
    sv_http_response_free ( &resp );
    if ( sc == 200 || sc == 207 || sc == 404 )
        return SV_OK;
    return ( sc == 401 || sc == 403 ) ? SV_ERR_AUTH : SV_ERR_NET;
}

static void gdrive_list_subdirs_with_root ( SvOAuthCloudConfig* gd, const char* cached_root_id, SvStrList* out_dirs )
{
    sv_strlist_init ( out_dirs );
    if ( gd->use_local_sync )
    {
        local_cloud_list_subdirs ( gd, out_dirs );
        return;
    }
    if ( gdrive_ensure_valid_token ( gd, nullptr, 0 ) != SV_OK )
        return;
    char root_id[ 128 ] = "";
    if ( cached_root_id && cached_root_id[ 0 ] )
    {
        sv_strlcpy ( root_id, cached_root_id, sizeof ( root_id ) );
    }
    else if ( !gdrive_resolve_remote_root ( gd, false, root_id, sizeof ( root_id ), nullptr, 0 ) )
    {
        return;
    }

    SvStrList ids = { 0 };
    gdrive_load_root_subdirs ( gd, root_id, out_dirs, &ids, nullptr, 0 );
    sv_strlist_free ( &ids );
}

// ======================================================================
// Unified Redundant Multi-Cloud & Configurable Concurrent Sync Pool
// ======================================================================
static const char* provider_display_name ( SvCloudProvider p )
{
    switch ( p )
    {
    case SV_CLOUD_WEBDAV:
        return "WebDAV";
    case SV_CLOUD_ONEDRIVE:
        return "OneDrive";
    case SV_CLOUD_GDRIVE:
        return "Google Drive";
    case SV_CLOUD_RCLONE:
        return "rclone";
    default:
        return "Cloud";
    }
}

static int clamp_conc ( int v )
{
    return ( v < 1 ) ? 1 : ( v > 32 ? 32 : v );
}

static bool is_provider_enabled ( const SvConfig* cfg, SvCloudProvider p )
{
    if ( !cfg )
        return false;
    switch ( p )
    {
    case SV_CLOUD_WEBDAV:
        return cfg->webdav.enabled;
    case SV_CLOUD_ONEDRIVE:
        return cfg->onedrive.enabled;
    case SV_CLOUD_GDRIVE:
        return cfg->gdrive.enabled;
    case SV_CLOUD_RCLONE:
        return cfg->rclone.enabled;
    default:
        return false;
    }
}

static int select_target_providers ( const SvConfig* cfg, SvCloudProvider filter, SvCloudProvider out[ 4 ] )
{
    static const SvCloudProvider kAll[ 4 ] = { SV_CLOUD_WEBDAV, SV_CLOUD_ONEDRIVE, SV_CLOUD_GDRIVE, SV_CLOUD_RCLONE };
    if ( !cfg )
        return 0;
    if ( filter != SV_CLOUD_NONE )
    {
        if ( is_provider_enabled ( cfg, filter ) )
        {
            out[ 0 ] = filter;
            return 1;
        }
        return 0;
    }
    if ( cfg->redundant_cloud_backup )
    {
        int n = 0;
        for ( int i = 0; i < 4; ++i )
        {
            if ( is_provider_enabled ( cfg, kAll[ i ] ) )
                out[ n++ ] = kAll[ i ];
        }
        return n;
    }
    if ( cfg->active_cloud != SV_CLOUD_NONE && is_provider_enabled ( cfg, cfg->active_cloud ) )
    {
        out[ 0 ] = cfg->active_cloud;
        return 1;
    }
    for ( int i = 0; i < 4; ++i )
    {
        if ( is_provider_enabled ( cfg, kAll[ i ] ) )
        {
            out[ 0 ] = kAll[ i ];
            return 1;
        }
    }
    return 0;
}

typedef struct ProviderSyncSlot
{
    SvCloudProvider provider;
    SvStatus        st;
    char            err[ 256 ];
    int             up;
    int             down;
    int             deleted;
} ProviderSyncSlot;

typedef struct CloudUploadTask
{
    int                    slot_idx;
    int                    game_prog_idx;
    char                   game_id[ SV_MAX_ID ];
    const SvBackupVersion* ver;
    char                   gdrive_folder_id[ 128 ];
    // Set when the remote already holds a same-named copy whose size no longer matches
    // the local archive: delete it before uploading instead of skipping the version.
    char replace_id[ 128 ];
    // The scan already listed this remote folder during the current sync, so the
    // per-file existence query inside the upload helper is redundant.
    bool skip_existing_check;
} CloudUploadTask;

typedef struct CloudDownloadTask
{
    int  slot_idx;
    int  game_prog_idx;
    char game_id[ SV_MAX_ID ];
    char rname[ SV_MAX_NAME ];
    char remote_id[ 128 ];
    char ver_id[ 64 ];
} CloudDownloadTask;

typedef struct CloudDeleteTask
{
    int  slot_idx;
    char game_id[ SV_MAX_ID ];
    char rname[ SV_MAX_NAME ];
    char remote_id[ 128 ];
} CloudDeleteTask;

typedef struct VersionProgress
{
    char id[ 64 ];
    int  pending;
} VersionProgress;

typedef struct GameProgressEntry
{
    char             game_id[ SV_MAX_ID ];
    char             game_title[ SV_MAX_NAME ];
    VersionProgress* versions;
    int              version_count;
    int              version_cap;
    int              done_versions;
} GameProgressEntry;

// Upper bound for the re-usable version-ZIP cache under SyncTemp\PackCache.
static const uint64_t k_pack_cache_max_bytes = 6ULL * 1024ULL * 1024ULL * 1024ULL;

typedef struct CloudPoolCtx
{
    SvConfig*          cfg;
    const char*        tmp_dir;
    const char*        mode_label;
    ProviderSyncSlot*  slots;
    SRWLOCK            stat_lock;
    SRWLOCK            build_lock;
    SRWLOCK            progress_lock;
    SvProgressFn       prog_fn;
    void*              prog_ctx;
    char               gdrive_root_id[ 128 ];
    SvStrList          gdrive_sub_names;
    SvStrList          gdrive_sub_ids;
    bool               gdrive_subs_loaded;
    cJSON*             gdrive_archive_inventory;
    GameProgressEntry* gitems;
    size_t             gitem_count;
    size_t             gitem_cap;
    int                total_games;
    int                done_games;
    int                total_ops;
    int                done_ops;
    int                scans_done;
    SvCloudProvider    last_scan;
    struct
    {
        int total;
        int done;
        int active;
    } provider_work[ SV_CLOUD_RCLONE + 1 ];
    CloudUploadTask*   up_tasks;
    size_t             up_count;
    size_t             up_cap;
    volatile LONG      next_up;
    CloudDownloadTask* dl_tasks;
    size_t             dl_count;
    size_t             dl_cap;
    volatile LONG      next_dl;
    CloudDeleteTask*   del_tasks;
    size_t             del_count;
    size_t             del_cap;
    volatile LONG      next_del;
} CloudPoolCtx;

static int get_or_add_game_progress_nolock ( CloudPoolCtx* ctx, const char* game_id, const char* title )
{
    for ( size_t i = 0; i < ctx->gitem_count; ++i )
    {
        if ( sv_strcasecmp ( ctx->gitems[ i ].game_id, game_id ) == 0 )
        {
            if ( title && title[ 0 ] && sv_strcasecmp ( ctx->gitems[ i ].game_title, game_id ) == 0 )
            {
                sv_strlcpy ( ctx->gitems[ i ].game_title, title, sizeof ( ctx->gitems[ i ].game_title ) );
            }
            return (int) i;
        }
    }
    if ( ctx->gitem_count == ctx->gitem_cap )
    {
        size_t             ncap = ctx->gitem_cap ? ctx->gitem_cap * 2 : 16;
        GameProgressEntry* nb   = (GameProgressEntry*) realloc ( ctx->gitems, ncap * sizeof ( GameProgressEntry ) );
        if ( !nb )
            return -1;
        ctx->gitems    = nb;
        ctx->gitem_cap = ncap;
    }
    int                idx = (int) ctx->gitem_count++;
    GameProgressEntry* ge  = &ctx->gitems[ idx ];
    memset ( ge, 0, sizeof ( *ge ) );
    sv_strlcpy ( ge->game_id, game_id, sizeof ( ge->game_id ) );
    sv_strlcpy ( ge->game_title, ( title && title[ 0 ] ) ? title : game_id, sizeof ( ge->game_title ) );
    return idx;
}

static int get_or_add_game_progress ( CloudPoolCtx* ctx, const char* game_id, const char* title )
{
    AcquireSRWLockExclusive ( &ctx->build_lock );
    int r = get_or_add_game_progress_nolock ( ctx, game_id, title );
    ReleaseSRWLockExclusive ( &ctx->build_lock );
    return r;
}

static void emit_cloud_progress ( CloudPoolCtx* ctx, SvProgressPhase phase, int game_prog_idx, SvCloudProvider prov )
{
    if ( !ctx->prog_fn )
        return;
    SvProgressInfo info = { 0 };
    AcquireSRWLockExclusive ( &ctx->progress_lock );
    AcquireSRWLockShared ( &ctx->stat_lock );
    info.phase           = phase;
    info.provider        = prov;
    info.provider_total  = ctx->provider_work[ prov ].total;
    info.provider_done   = ctx->provider_work[ prov ].done;
    info.provider_active = ctx->provider_work[ prov ].active > 0;
    sv_strlcpy ( info.mode_label, ctx->mode_label ? ctx->mode_label : "云端操作", sizeof ( info.mode_label ) );
    if ( game_prog_idx >= 0 && (size_t) game_prog_idx < ctx->gitem_count )
    {
        sv_strlcpy ( info.cur_game_title, ctx->gitems[ game_prog_idx ].game_title, sizeof ( info.cur_game_title ) );
        info.cur_done  = ctx->gitems[ game_prog_idx ].done_versions;
        info.cur_total = ctx->gitems[ game_prog_idx ].version_count;
    }
    sv_strlcpy ( info.cur_provider, provider_display_name ( prov ), sizeof ( info.cur_provider ) );
    info.overall_games_done  = ctx->done_games;
    info.overall_games_total = ctx->total_games;
    info.overall_items_done  = ctx->done_ops;
    info.overall_items_total = ctx->total_ops;
    if ( phase == SV_PROG_CLOUD_PRUNE )
    {
        info.overall_items_total = info.overall_items_done = 0;
        for ( int i = SV_CLOUD_NONE + 1; i <= SV_CLOUD_RCLONE; ++i )
        {
            info.overall_items_total += ctx->provider_work[ i ].total;
            info.overall_items_done += ctx->provider_work[ i ].done;
        }
    }
    ReleaseSRWLockShared ( &ctx->stat_lock );
    ctx->prog_fn ( ctx->prog_ctx, &info );
    ReleaseSRWLockExclusive ( &ctx->progress_lock );
}

// A provider may own several concurrent scans or transfers. Count each until
// it finishes instead of treating the most recent progress event as exclusive.
static volatile LONG s_provider_workers[ SV_CLOUD_RCLONE + 1 ];

bool sv_cloud_provider_busy ( SvCloudProvider provider )
{
    return provider > SV_CLOUD_NONE && provider <= SV_CLOUD_RCLONE
        && InterlockedCompareExchange ( &s_provider_workers[ provider ], 0, 0 ) > 0;
}

// One backup version can require several transfers across providers.
// The game advances only after all required copies of that version succeed.
static bool track_version ( CloudPoolCtx* ctx, int idx, const char* id )
{
    if ( idx < 0 || (size_t) idx >= ctx->gitem_count )
        return false;
    GameProgressEntry* ge = &ctx->gitems[ idx ];
    for ( int i = 0; i < ge->version_count; ++i )
    {
        if ( sv_strcasecmp ( ge->versions[ i ].id, id ) == 0 )
        {
            ++ge->versions[ i ].pending;
            return true;
        }
    }
    if ( ge->version_count == ge->version_cap )
    {
        int              cap      = ge->version_cap ? ge->version_cap * 2 : 8;
        VersionProgress* versions = realloc ( ge->versions, (size_t) cap * sizeof ( *versions ) );
        if ( !versions )
            return false;
        ge->versions    = versions;
        ge->version_cap = cap;
    }
    VersionProgress* v = &ge->versions[ ge->version_count++ ];
    sv_strlcpy ( v->id, id, sizeof ( v->id ) );
    v->pending = 1;
    return true;
}

static void mark_game_op_done (
    CloudPoolCtx*   ctx,
    SvProgressPhase phase,
    int             game_prog_idx,
    SvCloudProvider prov,
    const char*     id,
    bool            success
)
{
    AcquireSRWLockExclusive ( &ctx->stat_lock );
    ctx->done_ops += 1;
    --ctx->provider_work[ prov ].active;
    if ( success )
    {
        ++ctx->provider_work[ prov ].done;
        GameProgressEntry* ge = &ctx->gitems[ game_prog_idx ];
        for ( int i = 0; i < ge->version_count; ++i )
        {
            VersionProgress* v = &ge->versions[ i ];
            if ( sv_strcasecmp ( v->id, id ) != 0 )
                continue;
            if ( --v->pending == 0 && ++ge->done_versions == ge->version_count )
                ++ctx->done_games;
            break;
        }
    }
    ReleaseSRWLockExclusive ( &ctx->stat_lock );
    emit_cloud_progress ( ctx, phase, game_prog_idx, prov );
    InterlockedDecrement ( &s_provider_workers[ prov ] );
}

static void record_slot_error ( CloudPoolCtx* ctx, int slot_idx, SvStatus st, const char* err_msg )
{
    AcquireSRWLockExclusive ( &ctx->stat_lock );
    ProviderSyncSlot* s = &ctx->slots[ slot_idx ];
    if ( s->st == SV_OK )
    {
        s->st = st;
        if ( err_msg && err_msg[ 0 ] )
            sv_strlcpy ( s->err, err_msg, sizeof ( s->err ) );
    }
    ReleaseSRWLockExclusive ( &ctx->stat_lock );
}

static bool enqueue_upload_task_nolock (
    CloudPoolCtx*          ctx,
    int                    slot_idx,
    int                    game_prog_idx,
    const char*            game_id,
    const SvBackupVersion* ver,
    const char*            gdrive_folder_id,
    const char*            replace_id,
    bool                   skip_existing_check
)
{
    if ( ctx->up_count == ctx->up_cap )
    {
        size_t           ncap = ctx->up_cap ? ctx->up_cap * 2 : 32;
        CloudUploadTask* nb   = (CloudUploadTask*) realloc ( ctx->up_tasks, ncap * sizeof ( CloudUploadTask ) );
        if ( !nb )
            return false;
        ctx->up_tasks = nb;
        ctx->up_cap   = ncap;
    }
    if ( !track_version ( ctx, game_prog_idx, ver->version_id ) )
        return false;
    ++ctx->provider_work[ ctx->slots[ slot_idx ].provider ].total;
    CloudUploadTask* t = &ctx->up_tasks[ ctx->up_count++ ];
    memset ( t, 0, sizeof ( *t ) );
    t->slot_idx      = slot_idx;
    t->game_prog_idx = game_prog_idx;
    sv_strlcpy ( t->game_id, game_id, sizeof ( t->game_id ) );
    t->ver = ver;
    sv_strlcpy ( t->gdrive_folder_id, gdrive_folder_id, sizeof ( t->gdrive_folder_id ) );
    if ( replace_id && replace_id[ 0 ] )
        sv_strlcpy ( t->replace_id, replace_id, sizeof ( t->replace_id ) );
    t->skip_existing_check = skip_existing_check;
    return true;
}

static bool enqueue_download_task_nolock (
    CloudPoolCtx* ctx,
    int           slot_idx,
    int           game_prog_idx,
    const char*   game_id,
    const char*   rname,
    const char*   remote_id,
    const char*   ver_id
)
{
    if ( ctx->dl_count == ctx->dl_cap )
    {
        size_t             ncap = ctx->dl_cap ? ctx->dl_cap * 2 : 32;
        CloudDownloadTask* nb   = (CloudDownloadTask*) realloc ( ctx->dl_tasks, ncap * sizeof ( CloudDownloadTask ) );
        if ( !nb )
            return false;
        ctx->dl_tasks = nb;
        ctx->dl_cap   = ncap;
    }
    if ( !track_version ( ctx, game_prog_idx, ver_id ) )
        return false;
    ++ctx->provider_work[ ctx->slots[ slot_idx ].provider ].total;
    CloudDownloadTask* t = &ctx->dl_tasks[ ctx->dl_count++ ];
    memset ( t, 0, sizeof ( *t ) );
    t->slot_idx      = slot_idx;
    t->game_prog_idx = game_prog_idx;
    sv_strlcpy ( t->game_id, game_id, sizeof ( t->game_id ) );
    sv_strlcpy ( t->rname, rname, sizeof ( t->rname ) );
    if ( remote_id )
        sv_strlcpy ( t->remote_id, remote_id, sizeof ( t->remote_id ) );
    sv_strlcpy ( t->ver_id, ver_id, sizeof ( t->ver_id ) );
    return true;
}

static bool enqueue_delete_task_nolock (
    CloudPoolCtx* ctx,
    int           slot_idx,
    const char*   game_id,
    const char*   rname,
    const char*   remote_id
)
{
    if ( ctx->del_count == ctx->del_cap )
    {
        size_t           ncap = ctx->del_cap ? ctx->del_cap * 2 : 32;
        CloudDeleteTask* nb   = (CloudDeleteTask*) realloc ( ctx->del_tasks, ncap * sizeof ( CloudDeleteTask ) );
        if ( !nb )
            return false;
        ctx->del_tasks = nb;
        ctx->del_cap   = ncap;
    }
    CloudDeleteTask* t = &ctx->del_tasks[ ctx->del_count++ ];
    memset ( t, 0, sizeof ( *t ) );
    t->slot_idx = slot_idx;
    sv_strlcpy ( t->game_id, game_id, sizeof ( t->game_id ) );
    sv_strlcpy ( t->rname, rname, sizeof ( t->rname ) );
    if ( remote_id )
        sv_strlcpy ( t->remote_id, remote_id, sizeof ( t->remote_id ) );
    return true;
}

static bool enqueue_upload_task (
    CloudPoolCtx*          ctx,
    int                    slot_idx,
    int                    game_prog_idx,
    const char*            game_id,
    const SvBackupVersion* ver,
    const char*            gdrive_folder_id,
    const char*            replace_id,
    bool                   skip_existing_check
)
{
    AcquireSRWLockExclusive ( &ctx->build_lock );
    bool r = enqueue_upload_task_nolock (
        ctx,
        slot_idx,
        game_prog_idx,
        game_id,
        ver,
        gdrive_folder_id,
        replace_id,
        skip_existing_check
    );
    ReleaseSRWLockExclusive ( &ctx->build_lock );
    return r;
}

static bool enqueue_download_task (
    CloudPoolCtx* ctx,
    int           slot_idx,
    int           game_prog_idx,
    const char*   game_id,
    const char*   rname,
    const char*   remote_id,
    const char*   ver_id
)
{
    AcquireSRWLockExclusive ( &ctx->build_lock );
    bool r = enqueue_download_task_nolock ( ctx, slot_idx, game_prog_idx, game_id, rname, remote_id, ver_id );
    ReleaseSRWLockExclusive ( &ctx->build_lock );
    return r;
}

static bool enqueue_delete_task (
    CloudPoolCtx* ctx,
    int           slot_idx,
    const char*   game_id,
    const char*   rname,
    const char*   remote_id
)
{
    AcquireSRWLockExclusive ( &ctx->build_lock );
    bool r = enqueue_delete_task_nolock ( ctx, slot_idx, game_id, rname, remote_id );
    ReleaseSRWLockExclusive ( &ctx->build_lock );
    return r;
}

static DWORD WINAPI cloud_upload_worker ( LPVOID param )
{
    CloudPoolCtx* ctx = (CloudPoolCtx*) param;
    for ( ;; )
    {
        LONG idx = InterlockedIncrement ( &ctx->next_up ) - 1;
        if ( idx < 0 || (size_t) idx >= ctx->up_count )
            break;
        const CloudUploadTask* t = &ctx->up_tasks[ idx ];
        SvCloudProvider        p = ctx->slots[ t->slot_idx ].provider;
        InterlockedIncrement ( &s_provider_workers[ p ] );

        // Fast-fail remaining uploads on a provider whose storage quota is already full (e.g. OneDrive HTTP 507)
        AcquireSRWLockExclusive ( &ctx->stat_lock );
        ++ctx->provider_work[ p ].active;
        bool slot_quota_full = ( ctx->slots[ t->slot_idx ].st == SV_ERR_QUOTA );
        ReleaseSRWLockExclusive ( &ctx->stat_lock );
        if ( slot_quota_full )
        {
            mark_game_op_done ( ctx, SV_PROG_CLOUD_UPLOAD, t->game_prog_idx, p, t->ver->version_id, false );
            continue;
        }

        emit_cloud_progress ( ctx, SV_PROG_CLOUD_UPLOAD, t->game_prog_idx, p );

        char   zip_name[ 64 ], local_zip[ SV_MAX_PATH ] = "", rel_path[ 512 ], terr[ 256 ] = "";
        HANDLE permit = sv_acquire_work_slot ( "Upload", ctx->cfg->cloud_upload_concurrency );
        if ( !permit )
        {
            record_slot_error ( ctx, t->slot_idx, SV_ERR_IO, "无法获取上传并发槽" );
            mark_game_op_done ( ctx, SV_PROG_CLOUD_UPLOAD, t->game_prog_idx, p, t->ver->version_id, false );
            continue;
        }
        snprintf ( zip_name, sizeof ( zip_name ), "%s.zip", t->ver->version_id );
        // Re-use the ZIP cached in SyncTemp\PackCache when the version tree on disk is
        // unchanged; re-compressing a multi-hundred-MB save on every sync is pure waste.
        char cache_dir[ SV_MAX_PATH ];
        sv_path_join ( cache_dir, sizeof ( cache_dir ), ctx->tmp_dir, "PackCache" );
        if ( !sv_pack_version_zip_cached ( t->ver, cache_dir, local_zip, sizeof ( local_zip ), nullptr, nullptr ) )
        {
            record_slot_error ( ctx, t->slot_idx, SV_ERR_IO, "无法打包本地备份版本" );
            sv_release_work_slot ( permit );
            mark_game_op_done ( ctx, SV_PROG_CLOUD_UPLOAD, t->game_prog_idx, p, t->ver->version_id, false );
            continue;
        }

        snprintf ( rel_path, sizeof ( rel_path ), "%s/%s", t->game_id, zip_name );
        SvStatus ust = SV_OK;
        if ( p == SV_CLOUD_WEBDAV )
        {
            ust = sv_webdav_upload_file ( &ctx->cfg->webdav, rel_path, local_zip, terr, sizeof ( terr ) );
        }
        else if ( p == SV_CLOUD_RCLONE )
        {
            ust = sv_rclone_upload_file ( &ctx->cfg->rclone, rel_path, local_zip, terr, sizeof ( terr ) );
        }
        else if ( p == SV_CLOUD_ONEDRIVE )
        {
            ust = ctx->cfg->onedrive.use_local_sync
                    ? local_cloud_upload_file ( &ctx->cfg->onedrive, rel_path, local_zip, terr, sizeof ( terr ) )
                    : onedrive_upload_file_ex (
                          &ctx->cfg->onedrive,
                          rel_path,
                          local_zip,
                          false,
                          terr,
                          sizeof ( terr )
                      );
        }
        else if ( p == SV_CLOUD_GDRIVE )
        {
            if ( ctx->cfg->gdrive.use_local_sync )
            {
                ust = local_cloud_upload_file ( &ctx->cfg->gdrive, rel_path, local_zip, terr, sizeof ( terr ) );
            }
            else
            {
                ust = gdrive_upload_game_file (
                    &ctx->cfg->gdrive,
                    t->gdrive_folder_id,
                    zip_name,
                    local_zip,
                    t->skip_existing_check,
                    terr,
                    sizeof ( terr )
                );
                // Only move a confirmed empty placeholder to Trash after the new upload succeeds.
                if ( ust == SV_OK && t->replace_id[ 0 ] )
                    ust = gdrive_trash_file_id ( &ctx->cfg->gdrive, t->replace_id, terr, sizeof ( terr ) );
            }
        }
        // The archive stays in PackCache on purpose: the next sync re-uses it.
        if ( ust == SV_OK )
        {
            AcquireSRWLockExclusive ( &ctx->stat_lock );
            ctx->slots[ t->slot_idx ].up += 1;
            ReleaseSRWLockExclusive ( &ctx->stat_lock );
        }
        else if ( ust != SV_ERR_CONFLICT )
        {
            record_slot_error ( ctx, t->slot_idx, ust, terr );
        }
        sv_release_work_slot ( permit );
        mark_game_op_done (
            ctx,
            SV_PROG_CLOUD_UPLOAD,
            t->game_prog_idx,
            p,
            t->ver->version_id,
            ust == SV_OK || ust == SV_ERR_CONFLICT
        );
    }
    return 0;
}

static DWORD WINAPI cloud_download_worker ( LPVOID param )
{
    CloudPoolCtx* ctx = (CloudPoolCtx*) param;
    DWORD         pid = GetCurrentProcessId ();
    DWORD         tid = GetCurrentThreadId ();
    for ( ;; )
    {
        LONG idx = InterlockedIncrement ( &ctx->next_dl ) - 1;
        if ( idx < 0 || (size_t) idx >= ctx->dl_count )
            break;
        const CloudDownloadTask* t = &ctx->dl_tasks[ idx ];
        SvCloudProvider          p = ctx->slots[ t->slot_idx ].provider;
        InterlockedIncrement ( &s_provider_workers[ p ] );

        AcquireSRWLockExclusive ( &ctx->stat_lock );
        ++ctx->provider_work[ p ].active;
        ReleaseSRWLockExclusive ( &ctx->stat_lock );
        emit_cloud_progress ( ctx, SV_PROG_CLOUD_DOWNLOAD, t->game_prog_idx, p );

        // Skip downloading over network if already present locally (e.g. pulled by another provider)
        char gdir[ SV_MAX_PATH ], vdir[ SV_MAX_PATH ], info_p[ SV_MAX_PATH ];
        sv_path_join ( gdir, sizeof ( gdir ), ctx->cfg->backup_dir, t->game_id );
        sv_path_join ( vdir, sizeof ( vdir ), gdir, t->ver_id );
        sv_path_join ( info_p, sizeof ( info_p ), vdir, "backup_info.json" );
        if ( sv_file_exists ( info_p ) )
        {
            mark_game_op_done ( ctx, SV_PROG_CLOUD_DOWNLOAD, t->game_prog_idx, p, t->ver_id, true );
            continue;
        }
        HANDLE permit = sv_acquire_work_slot ( "Download", ctx->cfg->cloud_download_concurrency );
        if ( !permit )
        {
            record_slot_error ( ctx, t->slot_idx, SV_ERR_IO, "无法获取下载并发槽" );
            mark_game_op_done ( ctx, SV_PROG_CLOUD_DOWNLOAD, t->game_prog_idx, p, t->ver_id, false );
            continue;
        }

        char uniq_name[ 256 ], local_zip[ SV_MAX_PATH ], rel_path[ 512 ], terr[ 256 ] = "";
        snprintf (
            uniq_name,
            sizeof ( uniq_name ),
            "dl_%lu_%lu_%ld_%.40s_%.120s",
            (unsigned long) pid,
            (unsigned long) tid,
            idx,
            t->game_id,
            t->rname
        );
        sv_path_join ( local_zip, sizeof ( local_zip ), ctx->tmp_dir, uniq_name );
        snprintf ( rel_path, sizeof ( rel_path ), "%s/%s", t->game_id, t->rname );

        SvStatus dst = SV_OK;
        if ( p == SV_CLOUD_WEBDAV )
        {
            dst = sv_webdav_download_file ( &ctx->cfg->webdav, rel_path, local_zip, terr, sizeof ( terr ) );
        }
        else if ( p == SV_CLOUD_RCLONE )
        {
            dst = sv_rclone_download_file ( &ctx->cfg->rclone, rel_path, local_zip, terr, sizeof ( terr ) );
        }
        else if ( p == SV_CLOUD_ONEDRIVE )
        {
            dst = ctx->cfg->onedrive.use_local_sync
                    ? local_cloud_download_file ( &ctx->cfg->onedrive, rel_path, local_zip, terr, sizeof ( terr ) )
                    : onedrive_download_file ( &ctx->cfg->onedrive, rel_path, local_zip, terr, sizeof ( terr ) );
        }
        else if ( p == SV_CLOUD_GDRIVE )
        {
            if ( ctx->cfg->gdrive.use_local_sync )
            {
                dst = local_cloud_download_file ( &ctx->cfg->gdrive, rel_path, local_zip, terr, sizeof ( terr ) );
            }
            else if ( t->remote_id[ 0 ] )
            {
                dst = gdrive_download_file ( &ctx->cfg->gdrive, t->remote_id, local_zip, terr, sizeof ( terr ) );
            }
            else
            {
                dst = SV_ERR_NOT_FOUND;
            }
        }
        if ( dst == SV_OK )
        {
            if ( sv_unpack_version_zip ( local_zip, ctx->cfg->backup_dir, t->game_id, t->ver_id ) )
            {
                AcquireSRWLockExclusive ( &ctx->stat_lock );
                ctx->slots[ t->slot_idx ].down += 1;
                ReleaseSRWLockExclusive ( &ctx->stat_lock );
            }
            else if ( !sv_file_exists ( info_p ) )
            {
                dst = SV_ERR_IO;
                record_slot_error ( ctx, t->slot_idx, SV_ERR_IO, "下载的备份包无效或无法写入本地目录" );
            }
        }
        else
        {
            record_slot_error ( ctx, t->slot_idx, dst, terr );
        }
        sv_remove_tree ( local_zip );
        sv_release_work_slot ( permit );
        mark_game_op_done ( ctx, SV_PROG_CLOUD_DOWNLOAD, t->game_prog_idx, p, t->ver_id, dst == SV_OK );
    }
    return 0;
}

static DWORD WINAPI cloud_delete_worker ( LPVOID param )
{
    CloudPoolCtx* ctx = (CloudPoolCtx*) param;
    for ( ;; )
    {
        LONG idx = InterlockedIncrement ( &ctx->next_del ) - 1;
        if ( idx < 0 || (size_t) idx >= ctx->del_count )
            break;
        const CloudDeleteTask* t = &ctx->del_tasks[ idx ];
        AcquireSRWLockExclusive ( &ctx->stat_lock );
        SvStatus        slot_st = ctx->slots[ t->slot_idx ].st;
        SvCloudProvider p       = ctx->slots[ t->slot_idx ].provider;
        if ( slot_st == SV_OK )
            ++ctx->provider_work[ p ].active;
        ReleaseSRWLockExclusive ( &ctx->stat_lock );
        if ( slot_st != SV_OK )
            continue;
        InterlockedIncrement ( &s_provider_workers[ p ] );
        emit_cloud_progress ( ctx, SV_PROG_CLOUD_PRUNE, -1, p );

        char rel_path[ 512 ], derr[ 256 ] = "";
        snprintf ( rel_path, sizeof ( rel_path ), "%s/%s", t->game_id, t->rname );
        SvStatus dst = SV_OK;
        if ( p == SV_CLOUD_WEBDAV )
        {
            dst = webdav_delete_file ( &ctx->cfg->webdav, rel_path, derr, sizeof ( derr ) );
        }
        else if ( p == SV_CLOUD_RCLONE )
        {
            dst = rclone_delete_file ( &ctx->cfg->rclone, rel_path, derr, sizeof ( derr ) );
        }
        else if ( p == SV_CLOUD_ONEDRIVE )
        {
            dst = ctx->cfg->onedrive.use_local_sync
                    ? local_cloud_delete_file ( &ctx->cfg->onedrive, rel_path, derr, sizeof ( derr ) )
                    : onedrive_delete_file ( &ctx->cfg->onedrive, rel_path, derr, sizeof ( derr ) );
        }
        else if ( p == SV_CLOUD_GDRIVE )
        {
            if ( ctx->cfg->gdrive.use_local_sync )
            {
                dst = local_cloud_delete_file ( &ctx->cfg->gdrive, rel_path, derr, sizeof ( derr ) );
            }
            else if ( t->remote_id[ 0 ] )
            {
                dst = gdrive_trash_file_id ( &ctx->cfg->gdrive, t->remote_id, derr, sizeof ( derr ) );
            }
        }
        if ( dst != SV_OK )
            record_slot_error ( ctx, t->slot_idx, dst, derr[ 0 ] ? derr : "清理远端旧版归档失败" );
        AcquireSRWLockExclusive ( &ctx->stat_lock );
        --ctx->provider_work[ p ].active;
        if ( dst == SV_OK )
        {
            ++ctx->slots[ t->slot_idx ].deleted;
            ++ctx->provider_work[ p ].done;
        }
        ReleaseSRWLockExclusive ( &ctx->stat_lock );
        emit_cloud_progress ( ctx, SV_PROG_CLOUD_PRUNE, -1, p );
        InterlockedDecrement ( &s_provider_workers[ p ] );
    }
    return 0;
}

static int cmp_cloud_ver_str_asc ( const void* a, const void* b )
{
    const char* sa = *(const char* const*) a;
    const char* sb = *(const char* const*) b;
    return sv_compare_version_ids_asc ( sa, sb );
}

static bool extract_archive_ver_id ( const char* rname, char* ver_id, size_t cap )
{
    if ( !rname || !ver_id || cap == 0 )
        return false;
    size_t rl = strlen ( rname );
    if ( rl <= 4 )
        return false;
    size_t vlen = rl - 4;
    if ( vlen >= cap )
        return false;
    memcpy ( ver_id, rname, vlen );
    ver_id[ vlen ] = '\0';
    return true;
}

static size_t remote_name_index_ci ( const SvStrList* list, const char* name )
{
    if ( !list || !name )
        return (size_t) -1;
    for ( size_t i = 0; i < list->count; ++i )
    {
        if ( sv_strcasecmp ( list->items[ i ], name ) == 0 )
            return i;
    }
    return (size_t) -1;
}

static bool gdrive_duplicate_safe_to_trash (
    const SvStrList* names,
    const SvStrList* sizes,
    const SvStrList* md5s,
    const SvStrList* sha256s,
    size_t           first_idx,
    size_t           dup_idx
)
{
    if ( first_idx >= names->count || dup_idx >= names->count )
        return false;
    if ( sv_strcasecmp ( names->items[ first_idx ], names->items[ dup_idx ] ) != 0 )
        return false;
    const char* sz1             = ( first_idx < sizes->count ) ? sizes->items[ first_idx ] : "unknown";
    const char* sz2             = ( dup_idx < sizes->count ) ? sizes->items[ dup_idx ] : "unknown";
    bool        first_non_empty = strcmp ( sz1, "0" ) != 0 && strcmp ( sz1, "unknown" ) != 0;
    if ( strcmp ( sz2, "0" ) == 0 )
    {
        return first_non_empty;
    }
    if ( !first_non_empty || strcmp ( sz1, sz2 ) != 0 )
        return false;
    const char* sha1 = ( first_idx < sha256s->count ) ? sha256s->items[ first_idx ] : "";
    const char* sha2 = ( dup_idx < sha256s->count ) ? sha256s->items[ dup_idx ] : "";
    if ( sha1[ 0 ] && sha2[ 0 ] )
    {
        return sv_strcasecmp ( sha1, sha2 ) == 0;
    }
    const char* md5_1 = ( first_idx < md5s->count ) ? md5s->items[ first_idx ] : "";
    const char* md5_2 = ( dup_idx < md5s->count ) ? md5s->items[ dup_idx ] : "";
    if ( md5_1[ 0 ] && md5_2[ 0 ] )
    {
        return sv_strcasecmp ( md5_1, md5_2 ) == 0;
    }
    return false;
}

static void inspect_game_for_provider (
    CloudPoolCtx*            ctx,
    int                      slot_idx,
    SvSyncMode               mode,
    const char*              game_id,
    const SvBackupGameGroup* local_grp
)
{
    SvCloudProvider p = ctx->slots[ slot_idx ].provider;
    SvStrList       remote_names, remote_ids, remote_sizes, remote_mtimes, remote_md5s, remote_sha256s;
    sv_strlist_init ( &remote_names );
    sv_strlist_init ( &remote_ids );
    sv_strlist_init ( &remote_sizes );
    sv_strlist_init ( &remote_mtimes );
    sv_strlist_init ( &remote_md5s );
    sv_strlist_init ( &remote_sha256s );
    size_t   writable_count = (size_t) -1;
    char     lerr[ 256 ] = "", game_fid[ 128 ] = "";
    SvStatus st = SV_OK;

    if ( p == SV_CLOUD_WEBDAV )
    {
        st = webdav_list_files_ex (
            &ctx->cfg->webdav,
            game_id,
            &remote_names,
            &remote_sizes,
            &remote_mtimes,
            lerr,
            sizeof ( lerr )
        );
    }
    else if ( p == SV_CLOUD_RCLONE )
    {
        st = rclone_list_files_ex (
            &ctx->cfg->rclone,
            game_id,
            &remote_names,
            &remote_sizes,
            &remote_mtimes,
            lerr,
            sizeof ( lerr )
        );
    }
    else if ( p == SV_CLOUD_ONEDRIVE )
    {
        st = ctx->cfg->onedrive.use_local_sync ? local_cloud_list_files (
                                                     &ctx->cfg->onedrive,
                                                     game_id,
                                                     &remote_names,
                                                     &remote_sizes,
                                                     &remote_mtimes,
                                                     &writable_count
                                                 )
                                               : onedrive_list_children_ex (
                                                     &ctx->cfg->onedrive,
                                                     game_id,
                                                     &remote_names,
                                                     &remote_sizes,
                                                     &remote_mtimes,
                                                     lerr,
                                                     sizeof ( lerr )
                                                 );
    }
    else if ( p == SV_CLOUD_GDRIVE )
    {
        if ( ctx->cfg->gdrive.use_local_sync )
        {
            st = local_cloud_list_files (
                &ctx->cfg->gdrive,
                game_id,
                &remote_names,
                &remote_sizes,
                &remote_mtimes,
                &writable_count
            );
        }
        else if ( ctx->gdrive_subs_loaded )
        {
            for ( size_t i = 0; i < ctx->gdrive_sub_names.count; ++i )
            {
                if ( sv_strcasecmp ( ctx->gdrive_sub_names.items[ i ], game_id ) != 0 )
                    continue;
                const char* found_fid = ctx->gdrive_sub_ids.items[ i ];
                sv_strlcpy ( game_fid, found_fid, sizeof ( game_fid ) );
                st = ctx->gdrive_archive_inventory ? gdrive_collect_archive_files (
                                                         ctx->gdrive_archive_inventory,
                                                         found_fid,
                                                         &remote_names,
                                                         &remote_ids,
                                                         &remote_sizes,
                                                         &remote_mtimes,
                                                         &remote_md5s,
                                                         &remote_sha256s
                                                     )
                                                   : gdrive_list_folder_files (
                                                         &ctx->cfg->gdrive,
                                                         found_fid,
                                                         &remote_names,
                                                         &remote_ids,
                                                         &remote_sizes,
                                                         &remote_mtimes,
                                                         &remote_md5s,
                                                         &remote_sha256s,
                                                         lerr,
                                                         sizeof ( lerr )
                                                     );
                if ( st != SV_OK || mode != SV_SYNC_DOWNLOAD_ONLY )
                    break;
            }
        }
        else
        {
            st = gdrive_list_game_files_with_root (
                &ctx->cfg->gdrive,
                ctx->gdrive_root_id,
                game_id,
                game_fid,
                sizeof ( game_fid ),
                &remote_names,
                &remote_ids,
                &remote_sizes,
                &remote_mtimes,
                &remote_md5s,
                &remote_sha256s,
                lerr,
                sizeof ( lerr )
            );
        }
    }
    if ( st != SV_OK )
    {
        record_slot_error ( ctx, slot_idx, st, lerr );
        sv_strlist_free ( &remote_names );
        sv_strlist_free ( &remote_ids );
        sv_strlist_free ( &remote_sizes );
        sv_strlist_free ( &remote_mtimes );
        sv_strlist_free ( &remote_md5s );
        sv_strlist_free ( &remote_sha256s );
        return;
    }

    int       max_keep = mode == SV_SYNC_DOWNLOAD_ONLY ? 0 : ctx->cfg->max_backups;
    SvStrList keep_vers, candidates, seen_remote_vers;
    sv_strlist_init ( &keep_vers );
    sv_strlist_init ( &candidates );
    sv_strlist_init ( &seen_remote_vers );

    if ( max_keep > 0 )
    {
        if ( local_grp )
        {
            for ( size_t i = 0; i < local_grp->version_count; ++i )
            {
                const char* vid = local_grp->versions[ i ].version_id;
                if ( local_grp->versions[ i ].is_permanent
                     || ( sv_progress_scoped ( game_id ) && !local_grp->versions[ i ].progress_schema ) )
                {
                    sv_strlist_push_unique_ci ( &keep_vers, vid );
                }
                else if ( sv_is_timestamp_version_id ( vid ) )
                {
                    sv_strlist_push_unique_ci ( &candidates, vid );
                }
            }
        }
        for ( size_t r = 0; r < remote_names.count; ++r )
        {
            char vid[ 64 ] = "";
            if ( !extract_archive_ver_id ( remote_names.items[ r ], vid, sizeof ( vid ) ) )
                continue;
            if ( sv_is_timestamp_version_id ( vid ) && !sv_strlist_contains_ci ( &keep_vers, vid ) )
            {
                sv_strlist_push_unique_ci ( &candidates, vid );
            }
        }
        if ( candidates.count > 1 )
        {
            qsort ( candidates.items, candidates.count, sizeof ( char* ), cmp_cloud_ver_str_asc );
        }
        size_t start = ( candidates.count > (size_t) max_keep ) ? ( candidates.count - (size_t) max_keep ) : 0;
        for ( size_t i = start; i < candidates.count; ++i )
        {
            sv_strlist_push_unique_ci ( &keep_vers, candidates.items[ i ] );
        }
    }

    const char* gtitle    = ( local_grp && local_grp->game_title[ 0 ] ) ? local_grp->game_title : game_id;
    int         gprog_idx = -1;

    if ( mode != SV_SYNC_DOWNLOAD_ONLY && local_grp )
    {
        for ( size_t i = 0; i < local_grp->version_count; ++i )
        {
            const char* vid = local_grp->versions[ i ].version_id;
            if ( max_keep > 0 && !local_grp->versions[ i ].is_permanent && sv_is_timestamp_version_id ( vid )
                 && !sv_strlist_contains_ci ( &keep_vers, vid ) )
            {
                continue;
            }
            char zip_name[ 64 ], svb_name[ 64 ];
            snprintf ( zip_name, sizeof ( zip_name ), "%s.zip", vid );
            snprintf ( svb_name, sizeof ( svb_name ), "%s.svb", vid );
            const char* replace_id = nullptr;
            size_t      zip_idx    = remote_name_index_ci ( &remote_names, zip_name );
            // A remote single-file .svb export already carries this version; keep the
            // historical name-only skip for it instead of treating it as a stale .zip.
            if ( zip_idx == (size_t) -1 && remote_name_index_ci ( &remote_names, svb_name ) != (size_t) -1 )
                continue;
            if ( zip_idx != (size_t) -1 )
            {
                if ( p != SV_CLOUD_GDRIVE || ctx->cfg->gdrive.use_local_sync )
                    continue;
                // A repack may have a different size even for identical saves.
                // Never replace an existing non-empty archive on this basis.
                if ( zip_idx >= remote_sizes.count || strcmp ( remote_sizes.items[ zip_idx ], "0" )
                     || zip_idx >= remote_ids.count || !remote_ids.items[ zip_idx ][ 0 ] )
                    continue;
                replace_id = remote_ids.items[ zip_idx ];
            }
            if ( !sv_backup_has_progress ( &local_grp->versions[ i ] ) )
                continue;
            if ( p == SV_CLOUD_GDRIVE && !ctx->cfg->gdrive.use_local_sync && !game_fid[ 0 ]
                 && !gdrive_find_or_create_folder (
                     &ctx->cfg->gdrive,
                     game_id,
                     ctx->gdrive_root_id,
                     true,
                     game_fid,
                     sizeof ( game_fid ),
                     lerr,
                     sizeof ( lerr )
                 ) )
            {
                record_slot_error ( ctx, slot_idx, SV_ERR_NET, lerr[ 0 ] ? lerr : "无法定位 Google Drive 游戏目录" );
                break;
            }
            if ( gprog_idx < 0 )
                gprog_idx = get_or_add_game_progress ( ctx, game_id, gtitle );
            if ( !enqueue_upload_task (
                     ctx,
                     slot_idx,
                     gprog_idx,
                     game_id,
                     &local_grp->versions[ i ],
                     game_fid,
                     replace_id,
                     true
                 ) )
                record_slot_error ( ctx, slot_idx, SV_ERR_IO, "无法分配上传队列" );
        }
    }

    size_t* seen_first_idx =
        remote_names.count > 0 ? (size_t*) calloc ( remote_names.count, sizeof ( size_t ) ) : nullptr;
    if ( remote_names.count > 0 && !seen_first_idx )
    {
        record_slot_error ( ctx, slot_idx, SV_ERR_IO, "无法分配远端版本索引" );
        sv_strlist_free ( &keep_vers );
        sv_strlist_free ( &candidates );
        sv_strlist_free ( &seen_remote_vers );
        sv_strlist_free ( &remote_names );
        sv_strlist_free ( &remote_ids );
        sv_strlist_free ( &remote_sizes );
        sv_strlist_free ( &remote_mtimes );
        sv_strlist_free ( &remote_md5s );
        sv_strlist_free ( &remote_sha256s );
        return;
    }

    for ( size_t r = 0; r < remote_names.count; ++r )
    {
        const char* rname        = remote_names.items[ r ];
        char        ver_id[ 64 ] = "";
        if ( !extract_archive_ver_id ( rname, ver_id, sizeof ( ver_id ) ) )
            continue;
        const char* rid = ( r < remote_ids.count ) ? remote_ids.items[ r ] : "";

        size_t seen_pos = remote_name_index_ci ( &seen_remote_vers, ver_id );
        if ( seen_pos != (size_t) -1 )
        {
            if ( mode != SV_SYNC_DOWNLOAD_ONLY && r < writable_count )
            {
                bool   can_delete = false;
                size_t first_idx  = seen_first_idx[ seen_pos ];
                if ( p == SV_CLOUD_GDRIVE && !ctx->cfg->gdrive.use_local_sync )
                {
                    can_delete = gdrive_duplicate_safe_to_trash (
                        &remote_names,
                        &remote_sizes,
                        &remote_md5s,
                        &remote_sha256s,
                        first_idx,
                        r
                    );
                    if ( !can_delete )
                    {
                        SV_LOG_WARN (
                            "云同步",
                            "保留 Google Drive 同版本异构/不同校验归档 [%s/%s] (id=%s, keep_id=%s)",
                            game_id,
                            rname,
                            rid,
                            ( first_idx < remote_ids.count ) ? remote_ids.items[ first_idx ] : ""
                        );
                    }
                }
                else
                {
                    SV_LOG_WARN (
                        "云同步",
                        "保留远端同版本并存归档 [%s/%s] (keep=%s)",
                        game_id,
                        rname,
                        ( first_idx < remote_names.count ) ? remote_names.items[ first_idx ] : ""
                    );
                }
                if ( can_delete && !enqueue_delete_task ( ctx, slot_idx, game_id, rname, rid ) )
                {
                    record_slot_error ( ctx, slot_idx, SV_ERR_IO, "无法分配清理队列" );
                }
            }
            continue;
        }
        if ( !sv_strlist_push ( &seen_remote_vers, ver_id ) )
        {
            record_slot_error ( ctx, slot_idx, SV_ERR_IO, "无法记录远端版本列表" );
            break;
        }
        seen_first_idx[ seen_remote_vers.count - 1 ] = r;

        if ( max_keep > 0 && sv_is_timestamp_version_id ( ver_id ) && !sv_strlist_contains_ci ( &keep_vers, ver_id ) )
        {
            if ( mode != SV_SYNC_DOWNLOAD_ONLY && r < writable_count )
            {
                if ( !enqueue_delete_task ( ctx, slot_idx, game_id, rname, rid ) )
                {
                    record_slot_error ( ctx, slot_idx, SV_ERR_IO, "无法分配清理队列" );
                }
            }
            continue;
        }

        if ( mode != SV_SYNC_INCREMENTAL )
        {
            bool has_local = false;
            if ( local_grp )
            {
                for ( size_t i = 0; i < local_grp->version_count; ++i )
                {
                    if ( sv_strcasecmp ( local_grp->versions[ i ].version_id, ver_id ) == 0 )
                    {
                        has_local = true;
                        if ( mode == SV_SYNC_BIDIRECTIONAL
                             && ( r >= remote_sizes.count || strcmp ( remote_sizes.items[ r ], "0" ) != 0 ) )
                        {
                            // A prior download is still eligible when switching from download-only,
                            // or when the game was running during the previous sync.
                            AcquireSRWLockExclusive ( &ctx->stat_lock );
                            local_grp->versions[ i ].present_on_cloud = true;
                            ReleaseSRWLockExclusive ( &ctx->stat_lock );
                        }
                        break;
                    }
                }
            }
            if ( has_local )
                continue;
            if ( gprog_idx < 0 )
                gprog_idx = get_or_add_game_progress ( ctx, game_id, gtitle );
            if ( !enqueue_download_task ( ctx, slot_idx, gprog_idx, game_id, rname, rid, ver_id ) )
                record_slot_error ( ctx, slot_idx, SV_ERR_IO, "无法分配下载队列" );
        }
    }

    free ( seen_first_idx );
    sv_strlist_free ( &keep_vers );
    sv_strlist_free ( &candidates );
    sv_strlist_free ( &seen_remote_vers );
    sv_strlist_free ( &remote_names );
    sv_strlist_free ( &remote_ids );
    sv_strlist_free ( &remote_sizes );
    sv_strlist_free ( &remote_mtimes );
    sv_strlist_free ( &remote_md5s );
    sv_strlist_free ( &remote_sha256s );
}

static void run_worker_pool ( LPTHREAD_START_ROUTINE fn, LPVOID param, size_t task_count, int configured_conc )
{
    if ( task_count == 0 )
        return;
    int    conc = clamp_conc ( configured_conc );
    size_t nw   = task_count < (size_t) conc ? task_count : (size_t) conc;
    if ( nw <= 1 )
    {
        fn ( param );
        return;
    }
    HANDLE hs[ 32 ] = { 0 };
    for ( size_t i = 1; i < nw; ++i )
    {
        hs[ i ] = CreateThread ( nullptr, 0, fn, param, 0, nullptr );
    }
    fn ( param );
    for ( size_t i = 1; i < nw; ++i )
    {
        if ( hs[ i ] )
        {
            WaitForSingleObject ( hs[ i ], INFINITE );
            CloseHandle ( hs[ i ] );
        }
    }
}

static const SvBackupGameGroup* find_backup_group_ci (
    const SvBackupGameGroup* groups,
    size_t                   count,
    const char*              clean_gid
)
{
    if ( !groups || !clean_gid || !clean_gid[ 0 ] )
        return nullptr;
    for ( size_t i = 0; i < count; ++i )
    {
        if ( sv_strcasecmp ( groups[ i ].game_id, clean_gid ) == 0 )
            return &groups[ i ];
    }
    return nullptr;
}

typedef struct ScanSlotArgs
{
    CloudPoolCtx*            cp;
    SvConfig*                cfg;
    int                      s;
    int                      n_slots;
    const SvCloudProvider*   selected;
    SvSyncMode               mode;
    const char*              single_game_id;
    const SvBackupGameGroup* groups;
    size_t                   gcount;
    const SvBackupGameGroup* single_grp;
    int                      total_scan_games;
    SvProgressInfo           scan;
} ScanSlotArgs;

// Each scanner owns its counters. Serialize only publication, never the actual I/O.
static void emit_scan_progress ( ScanSlotArgs* a, const char* title, int done, int total, bool remote, bool finished )
{
    CloudPoolCtx* cp = a->cp;
    if ( !cp->prog_fn )
        return;
    SvProgressInfo* p = &a->scan;
    if ( !finished )
    {
        p->phase    = SV_PROG_CLOUD_SCAN;
        p->provider = a->selected[ a->s ];
        sv_strlcpy ( p->mode_label, cp->mode_label, sizeof ( p->mode_label ) );
        sv_strlcpy ( p->cur_provider, provider_display_name ( p->provider ), sizeof ( p->cur_provider ) );
        sv_strlcpy ( p->cur_game_title, title, sizeof ( p->cur_game_title ) );
        p->cur_done = p->provider_done = done;
        p->cur_total = p->provider_total = total;
        p->remote_scan                   = remote;
    }
    p->provider_active = !finished;
    AcquireSRWLockExclusive ( &cp->progress_lock );
    if ( finished )
    {
        cp->last_scan = p->provider;
        if ( cp->slots[ a->s ].st == SV_OK )
            ++cp->scans_done;
    }
    p->overall_items_done  = cp->scans_done;
    p->overall_items_total = a->n_slots;
    cp->prog_fn ( cp->prog_ctx, p );
    ReleaseSRWLockExclusive ( &cp->progress_lock );
}

// One provider's preflight + remote scan. Runs on its own thread so every enabled
// cloud (OneDrive / Google Drive / WebDAV) is inspected in parallel, never one after another.
static void cloud_scan_slot ( ScanSlotArgs* a )
{
    CloudPoolCtx*            cp             = a->cp;
    SvConfig*                cfg            = a->cfg;
    int                      s              = a->s;
    const SvCloudProvider*   selected       = a->selected;
    SvSyncMode               mode           = a->mode;
    const char*              single_game_id = a->single_game_id;
    const SvBackupGameGroup* groups         = a->groups;
    size_t                   gcount         = a->gcount;
    const SvBackupGameGroup* single_grp     = a->single_grp;
    ProviderSyncSlot*        slots          = cp->slots;
    slots[ s ].provider                     = selected[ s ];
    slots[ s ].st                           = SV_OK;

    // A desktop sync folder that resolves to the library would put a
    // second ZIP beside every version without making a separate backup.
    const SvOAuthCloudConfig* desktop = selected[ s ] == SV_CLOUD_ONEDRIVE ? &cfg->onedrive
                                      : selected[ s ] == SV_CLOUD_GDRIVE   ? &cfg->gdrive
                                                                           : nullptr;
    if ( mode != SV_SYNC_DOWNLOAD_ONLY && desktop && desktop->use_local_sync )
    {
        char sync_root[ SV_MAX_PATH ], library[ SV_MAX_PATH ];
        sv_local_cloud_root ( desktop, sync_root, sizeof ( sync_root ) );
        sv_strlcpy ( library, cfg->backup_dir, sizeof ( library ) );
        sv_path_normalize_win ( library );
        if ( sv_strcasecmp ( sync_root, library ) == 0 )
        {
            slots[ s ].st = SV_ERR_INVALID;
            sv_strlcpy (
                slots[ s ].err,
                sv_i18n_get_lang () == SV_LANG_EN
                    ? "The sync folder is your backup library. Use web authorization or a separate sync folder."
                    : "同步目录与本地备份库相同，请使用网页授权或选择独立的同步目录。",
                sizeof ( slots[ s ].err )
            );
            return;
        }
    }

    if ( selected[ s ] == SV_CLOUD_ONEDRIVE && !cfg->onedrive.use_local_sync )
    {
        SvStatus tst = onedrive_ensure_valid_token ( &cfg->onedrive, slots[ s ].err, sizeof ( slots[ s ].err ) );
        if ( tst != SV_OK )
        {
            slots[ s ].st = tst;
            return;
        }
    }
    else if ( selected[ s ] == SV_CLOUD_GDRIVE && !cfg->gdrive.use_local_sync )
    {
        SvStatus tst = gdrive_ensure_valid_token ( &cfg->gdrive, slots[ s ].err, sizeof ( slots[ s ].err ) );
        if ( tst != SV_OK )
        {
            slots[ s ].st = tst;
            return;
        }
        if ( mode == SV_SYNC_DOWNLOAD_ONLY )
        {
            if ( !gdrive_download_folders (
                     &cfg->gdrive,
                     &cp->gdrive_sub_names,
                     &cp->gdrive_sub_ids,
                     slots[ s ].err,
                     sizeof ( slots[ s ].err )
                 ) )
            {
                slots[ s ].st = SV_ERR_NET;
                return;
            }
        }
        else
        {
            bool need_create = ( single_grp && single_grp->version_count > 0 ) || ( !single_game_id && gcount > 0 );
            if ( !gdrive_resolve_remote_root (
                     &cfg->gdrive,
                     need_create,
                     cp->gdrive_root_id,
                     sizeof ( cp->gdrive_root_id ),
                     slots[ s ].err,
                     sizeof ( slots[ s ].err )
                 ) )
            {
                if ( slots[ s ].err[ 0 ] )
                {
                    slots[ s ].st = SV_ERR_NET;
                    return;
                }
            }
            if ( !single_game_id && cp->gdrive_root_id[ 0 ]
                 && !gdrive_load_root_subdirs (
                     &cfg->gdrive,
                     cp->gdrive_root_id,
                     &cp->gdrive_sub_names,
                     &cp->gdrive_sub_ids,
                     slots[ s ].err,
                     sizeof ( slots[ s ].err )
                 ) )
            {
                slots[ s ].st = SV_ERR_NET;
                return;
            }
        }
        if ( mode == SV_SYNC_DOWNLOAD_ONLY || ( !single_game_id && cp->gdrive_root_id[ 0 ] ) )
        {
            cp->gdrive_subs_loaded = true;
            if ( cp->gdrive_sub_ids.count > 1 )
            {
                cp->gdrive_archive_inventory = gdrive_load_archive_inventory (
                    &cfg->gdrive,
                    &cp->gdrive_sub_ids,
                    slots[ s ].err,
                    sizeof ( slots[ s ].err )
                );
                if ( !cp->gdrive_archive_inventory )
                {
                    slots[ s ].st = SV_ERR_NET;
                    return;
                }
            }
        }
    }

    if ( single_game_id )
    {
        const char* title = ( single_grp && single_grp->game_title[ 0 ] ) ? single_grp->game_title : single_game_id;
        emit_scan_progress ( a, title, 0, 1, false, false );
        inspect_game_for_provider ( cp, s, mode, single_game_id, single_grp );
        if ( slots[ s ].st == SV_OK )
            emit_scan_progress ( a, title, 1, 1, false, false );
    }
    else
    {
        int done = 0;
        for ( size_t g = 0; mode != SV_SYNC_DOWNLOAD_ONLY && g < gcount; ++g )
        {
            if ( sv_names_is_excluded_game_id ( groups[ g ].game_id ) )
                continue;
            const char* title = groups[ g ].game_title[ 0 ] ? groups[ g ].game_title : groups[ g ].game_id;
            emit_scan_progress ( a, title, done, a->total_scan_games, false, false );
            inspect_game_for_provider ( cp, s, mode, groups[ g ].game_id, &groups[ g ] );
            if ( slots[ s ].st == SV_OK && ++done == a->total_scan_games )
                emit_scan_progress ( a, title, done, a->total_scan_games, false, false );
        }
        if ( mode != SV_SYNC_INCREMENTAL || cfg->max_backups > 0 )
        {
            SvStrList rdirs;
            sv_strlist_init ( &rdirs );
            const SvStrList* rlist = &rdirs;
            if ( selected[ s ] == SV_CLOUD_WEBDAV )
            {
                SvStatus st = webdav_list_subdirs ( &cfg->webdav, &rdirs );
                if ( st != SV_OK )
                {
                    record_slot_error ( cp, s, st, "无法读取 WebDAV 备份目录" );
                    sv_strlist_free ( &rdirs );
                    return;
                }
            }
            else if ( selected[ s ] == SV_CLOUD_RCLONE )
            {
                SvStatus st = rclone_list_subdirs ( &cfg->rclone, &rdirs );
                if ( st != SV_OK )
                {
                    record_slot_error ( cp, s, st, "无法读取 rclone 备份目录" );
                    sv_strlist_free ( &rdirs );
                    return;
                }
            }
            else if ( selected[ s ] == SV_CLOUD_ONEDRIVE )
            {
                if ( cfg->onedrive.use_local_sync )
                {
                    local_cloud_list_subdirs ( &cfg->onedrive, &rdirs );
                }
                else
                {
                    char     err[ 256 ] = "";
                    SvStatus st = onedrive_list_children ( &cfg->onedrive, nullptr, &rdirs, err, sizeof ( err ) );
                    if ( st != SV_OK )
                    {
                        record_slot_error ( cp, s, st, err );
                        sv_strlist_free ( &rdirs );
                        return;
                    }
                }
            }
            else if ( selected[ s ] == SV_CLOUD_GDRIVE )
            {
                if ( cp->gdrive_subs_loaded && mode == SV_SYNC_DOWNLOAD_ONLY )
                {
                    for ( size_t i = 0; i < cp->gdrive_sub_names.count; ++i )
                        sv_strlist_push_unique_ci ( &rdirs, cp->gdrive_sub_names.items[ i ] );
                }
                else if ( cp->gdrive_subs_loaded )
                    rlist = &cp->gdrive_sub_names;
                else
                    gdrive_list_subdirs_with_root ( &cfg->gdrive, cp->gdrive_root_id, &rdirs );
            }
            // Count only folders that this pass will actually inspect.
            int remote_total = 0, remote_done = 0;
            if ( cp->prog_fn )
            {
                for ( size_t r = 0; r < rlist->count; ++r )
                {
                    const char* id = rlist->items[ r ];
                    if ( !sv_names_is_excluded_game_id ( id )
                         && ( mode == SV_SYNC_DOWNLOAD_ONLY || !find_backup_group_ci ( groups, gcount, id ) ) )
                        ++remote_total;
                }
            }
            for ( size_t r = 0; r < rlist->count; ++r )
            {
                const char* id = rlist->items[ r ];
                if ( sv_names_is_excluded_game_id ( id ) )
                    continue;
                const SvBackupGameGroup* local = find_backup_group_ci ( groups, gcount, id );
                if ( local && mode != SV_SYNC_DOWNLOAD_ONLY )
                    continue;
                emit_scan_progress ( a, id, remote_done, remote_total, true, false );
                inspect_game_for_provider ( cp, s, mode, id, local );
                if ( slots[ s ].st == SV_OK && ++remote_done == remote_total )
                    emit_scan_progress ( a, id, remote_done, remote_total, true, false );
            }
            sv_strlist_free ( &rdirs );
        }
    }
}

static void cloud_scan_slot_proc ( ScanSlotArgs* a )
{
    SvCloudProvider provider = a->selected[ a->s ];
    InterlockedIncrement ( &s_provider_workers[ provider ] );
    emit_scan_progress ( a, sv_i18n_get_lang () == SV_LANG_EN ? "Connecting" : "正在连接", 0, 0, false, false );
    cloud_scan_slot ( a );
    emit_scan_progress ( a, nullptr, 0, 0, false, true );
    InterlockedDecrement ( &s_provider_workers[ provider ] );
}

static DWORD WINAPI cloud_scan_slot_thread ( LPVOID p )
{
    cloud_scan_slot_proc ( (ScanSlotArgs*) p );
    return 0;
}

static SvStatus execute_cloud_sync_pool (
    SvConfig*                cfg,
    SvCloudProvider          provider_filter,
    SvSyncMode               mode,
    const char*              single_game_id,
    const SvBackupGameGroup* groups,
    size_t                   gcount,
    const SvBackupGameGroup* single_grp,
    const char*              scope_label,
    SvProgressFn             prog_fn,
    void*                    prog_ctx,
    int*                     out_uploaded,
    int*                     out_downloaded,
    char*                    err_buf,
    size_t                   err_cap
)
{
    SvCloudProvider selected[ 4 ] = { 0 };
    int             n_slots       = select_target_providers ( cfg, provider_filter, selected );
    if ( n_slots == 0 )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "未启用任何网盘，请先在「云端同步」开启至少一个网盘", err_cap );
        return SV_ERR_INVALID;
    }

    char appdata[ SV_MAX_PATH ], tmp_dir[ SV_MAX_PATH ];
    sv_get_appdata_dir ( appdata, sizeof ( appdata ) );
    sv_path_join ( tmp_dir, sizeof ( tmp_dir ), appdata, "SyncTemp" );
    sv_ensure_dir ( tmp_dir );

    uint64_t od_exp_before = cfg->onedrive.expires_at_unix;
    uint64_t gd_exp_before = cfg->gdrive.expires_at_unix;

    bool             en         = sv_i18n_get_lang () == SV_LANG_EN;
    const char*      mname      = mode == SV_SYNC_DOWNLOAD_ONLY ? ( en ? "Download only" : "仅下载" )
                                : mode == SV_SYNC_INCREMENTAL   ? ( en ? "Upload only" : "云端备份 (仅上传)" )
                                                                : ( en ? "Two-way sync" : "云端同步 (双向)" );
    ProviderSyncSlot slots[ 4 ] = { 0 };
    CloudPoolCtx     ctx        = {
        .cfg        = cfg,
        .tmp_dir    = tmp_dir,
        .mode_label = mname,
        .slots      = slots,
        .stat_lock  = SRWLOCK_INIT,
        .build_lock = SRWLOCK_INIT,
        .prog_fn    = prog_fn,
        .prog_ctx   = prog_ctx,
    };

    // 1. Preflight tokens & list files per enabled provider to build upload/download queues
    int total_scan_games = single_game_id ? 1 : 0;
    if ( prog_fn && !single_game_id && mode != SV_SYNC_DOWNLOAD_ONLY )
    {
        for ( size_t g = 0; g < gcount; ++g )
            if ( !sv_names_is_excluded_game_id ( groups[ g ].game_id ) )
                ++total_scan_games;
    }
    ScanSlotArgs sargs[ 4 ];
    HANDLE       sth[ 4 ] = { 0 };
    for ( int s = 0; s < n_slots; ++s )
    {
        sargs[ s ] = (ScanSlotArgs) {
            .cp               = &ctx,
            .cfg              = cfg,
            .s                = s,
            .n_slots          = n_slots,
            .selected         = selected,
            .mode             = mode,
            .single_game_id   = single_game_id,
            .groups           = groups,
            .gcount           = gcount,
            .single_grp       = single_grp,
            .total_scan_games = total_scan_games,
        };
        slots[ s ].provider = selected[ s ];
        slots[ s ].st       = SV_OK;
    }
    for ( int s = 1; s < n_slots; ++s )
    {
        sth[ s ] = CreateThread ( nullptr, 0, cloud_scan_slot_thread, &sargs[ s ], 0, nullptr );
        if ( !sth[ s ] )
            cloud_scan_slot_proc ( &sargs[ s ] );
    }
    cloud_scan_slot_proc ( &sargs[ 0 ] );
    for ( int s = 1; s < n_slots; ++s )
    {
        if ( sth[ s ] )
        {
            WaitForSingleObject ( sth[ s ], INFINITE );
            CloseHandle ( sth[ s ] );
        }
    }

    // Interleave queued uploads across providers so all clouds receive data at the same time.
    if ( n_slots > 1 && ctx.up_count > 1 )
    {
        CloudUploadTask* mixed    = (CloudUploadTask*) malloc ( ctx.up_count * sizeof ( CloudUploadTask ) );
        size_t           pos[ 4 ] = { 0, 0, 0, 0 }, out = 0;
        if ( mixed )
        {
            while ( out < ctx.up_count )
            {
                for ( int s = 0; s < n_slots; ++s )
                {
                    while ( pos[ s ] < ctx.up_count && ctx.up_tasks[ pos[ s ] ].slot_idx != s )
                        ++pos[ s ];
                    if ( pos[ s ] < ctx.up_count )
                        mixed[ out++ ] = ctx.up_tasks[ pos[ s ]++ ];
                }
            }
            memcpy ( ctx.up_tasks, mixed, ctx.up_count * sizeof ( CloudUploadTask ) );
            free ( mixed );
        }
    }
    ctx.total_games = (int) ctx.gitem_count;
    ctx.done_games  = 0;
    ctx.total_ops   = (int) ( ctx.up_count + ( mode != SV_SYNC_INCREMENTAL ? ctx.dl_count : 0 ) );
    ctx.done_ops    = 0;

    // 2. Concurrent Upload Pool (governed by cfg->cloud_upload_concurrency)
    if ( mode != SV_SYNC_DOWNLOAD_ONLY && ctx.up_count > 0 )
    {
        // Evict the oldest cached archives first so SyncTemp stays bounded.
        char pack_cache_dir[ SV_MAX_PATH ];
        sv_path_join ( pack_cache_dir, sizeof ( pack_cache_dir ), tmp_dir, "PackCache" );
        sv_pack_cache_trim ( pack_cache_dir, k_pack_cache_max_bytes );
        run_worker_pool ( cloud_upload_worker, &ctx, ctx.up_count, cfg->cloud_upload_concurrency );
    }

    // 3. Concurrent Download Pool (governed by cfg->cloud_download_concurrency)
    if ( mode != SV_SYNC_INCREMENTAL )
    {
        run_worker_pool ( cloud_download_worker, &ctx, ctx.dl_count, cfg->cloud_download_concurrency );
    }

    // 4. Prune old/excess remote backups only for slots whose upload/download succeeded
    if ( mode != SV_SYNC_DOWNLOAD_ONLY && ctx.del_count > 0 )
    {
        // Transfer workers have joined. Never mix retained-version cleanup with copy counts.
        memset ( ctx.provider_work, 0, sizeof ( ctx.provider_work ) );
        for ( size_t i = 0; i < ctx.del_count; ++i )
        {
            const ProviderSyncSlot* slot = &slots[ ctx.del_tasks[ i ].slot_idx ];
            if ( slot->st == SV_OK )
                ++ctx.provider_work[ slot->provider ].total;
        }
        run_worker_pool ( cloud_delete_worker, &ctx, ctx.del_count, cfg->cloud_upload_concurrency );
    }

    int total_down = 0;
    for ( int i = 0; i < n_slots; ++i )
        total_down += slots[ i ].down;
    bool all_slots_ok = true;
    for ( int i = 0; i < n_slots; ++i )
        all_slots_ok &= ( slots[ i ].st == SV_OK );
    if ( all_slots_ok && mode != SV_SYNC_DOWNLOAD_ONLY && total_down > 0 && cfg->max_backups > 0 )
    {
        if ( single_game_id )
            sv_prune_game_backups ( cfg, single_game_id );
        else
            sv_prune_all_backups ( cfg );
    }
    if ( prog_fn && ctx.total_ops == 0 && ctx.del_count == 0 && all_slots_ok )
    {
        SvProgressInfo pinfo = { 0 };
        pinfo.phase          = SV_PROG_CLOUD_SCAN;
        pinfo.up_to_date     = true;
        pinfo.provider       = ctx.last_scan;
        sv_strlcpy ( pinfo.mode_label, mname, sizeof ( pinfo.mode_label ) );
        sv_strlcpy (
            pinfo.cur_game_title,
            sv_i18n_get_lang () == SV_LANG_EN ? "Up to date" : "已是最新",
            sizeof ( pinfo.cur_game_title )
        );
        sv_strlcpy ( pinfo.cur_provider, provider_display_name ( pinfo.provider ), sizeof ( pinfo.cur_provider ) );
        pinfo.cur_done            = n_slots;
        pinfo.cur_total           = n_slots;
        pinfo.overall_games_done  = total_scan_games;
        pinfo.overall_games_total = total_scan_games;
        pinfo.overall_items_done = pinfo.overall_items_total = n_slots;
        prog_fn ( prog_ctx, &pinfo );
    }

    free ( ctx.up_tasks );
    free ( ctx.dl_tasks );
    free ( ctx.del_tasks );
    for ( size_t g = 0; g < ctx.gitem_count; ++g )
        free ( ctx.gitems[ g ].versions );
    free ( ctx.gitems );
    sv_strlist_free ( &ctx.gdrive_sub_names );
    sv_strlist_free ( &ctx.gdrive_sub_ids );
    cJSON_Delete ( ctx.gdrive_archive_inventory );
    if ( mode != SV_SYNC_DOWNLOAD_ONLY
         && ( cfg->onedrive.expires_at_unix != od_exp_before || cfg->gdrive.expires_at_unix != gd_exp_before ) )
    {
        sv_config_save ( cfg, nullptr );
    }

    int      ok_cnt = 0, fail_cnt = 0;
    SvStatus first_fail_st       = SV_OK;
    char     fail_summary[ 512 ] = "";
    for ( int i = 0; i < n_slots; ++i )
    {
        const char* pname = provider_display_name ( slots[ i ].provider );
        if ( out_uploaded )
            *out_uploaded += slots[ i ].up;
        if ( out_downloaded )
            *out_downloaded += slots[ i ].down;
        if ( slots[ i ].st == SV_OK )
        {
            ++ok_cnt;
            SV_LOG_INFO (
                "云同步",
                "%s [%s] (%s): 上传 %d, 下载 %d, 清理旧版 %d",
                scope_label,
                pname,
                mname,
                slots[ i ].up,
                slots[ i ].down,
                slots[ i ].deleted
            );
        }
        else
        {
            ++fail_cnt;
            if ( first_fail_st == SV_OK )
                first_fail_st = slots[ i ].st;
            SV_LOG_ERR (
                "云同步",
                "%s [%s] 失败: %s",
                scope_label,
                pname,
                slots[ i ].err[ 0 ] ? slots[ i ].err : "网络或鉴权异常"
            );
            char frag[ 160 ];
            snprintf (
                frag,
                sizeof ( frag ),
                "%s%s(%.80s)",
                fail_summary[ 0 ] ? "、" : "",
                pname,
                slots[ i ].err[ 0 ] ? slots[ i ].err : "异常"
            );
            if ( strlen ( fail_summary ) + strlen ( frag ) + 1 < sizeof ( fail_summary ) )
            {
                strcat ( fail_summary, frag );
            }
        }
    }
    if ( fail_cnt > 0 && err_buf && err_cap > 0 )
    {
        if ( n_slots == 1 )
        {
            sv_strlcpy ( err_buf, slots[ 0 ].err[ 0 ] ? slots[ 0 ].err : "云同步异常", err_cap );
        }
        else
        {
            snprintf ( err_buf, err_cap, "已成功同步 %d/%d 个网盘；失败: %s", ok_cnt, n_slots, fail_summary );
        }
    }
    return fail_cnt > 0 ? first_fail_st : SV_OK;
}

static void sanitize_sync_game_id ( const char* game_id, char* out, size_t cap )
{
    sv_strlcpy ( out, game_id ? game_id : "", cap );
    for ( char* p = out; *p; ++p )
    {
        if ( *p == ':' || *p == '/' || *p == '\\' || *p == '*' || *p == '?' || *p == '"' || *p == '<' || *p == '>'
             || *p == '|' )
        {
            *p = '_';
        }
    }
}

static void reconcile_bidir_live_saves (
    SvConfig*                cfg,
    const struct SvGameDb*   db,
    const SvLauncherInfo*    launcher,
    const SvGameEntry*       custom_games,
    size_t                   custom_count,
    SvCloudProvider          provider_filter,
    const char*              single_clean_gid,
    const SvBackupGameGroup* pre_groups,
    size_t                   pre_gcount,
    const char*              scope_label,
    SvProgressFn             prog_fn,
    void*                    prog_ctx,
    int*                     io_uploaded,
    int*                     io_downloaded,
    SvStatus*                io_final_st,
    char*                    err_buf,
    size_t                   err_cap
)
{
    bool has_live_ctx = ( db != nullptr || launcher != nullptr || custom_games != nullptr || custom_count > 0 );
    if ( !cfg || !has_live_ctx )
        return;

    SvGameDb        empty_db;
    const SvGameDb* use_db = db;
    if ( !use_db )
    {
        sv_gamedb_init ( &empty_db );
        use_db = &empty_db;
    }
    SvLauncherInfo        empty_li;
    const SvLauncherInfo* use_li = launcher;
    if ( !use_li )
    {
        sv_launcher_init ( &empty_li );
        use_li = &empty_li;
    }

    SvDetectedGame* det     = nullptr;
    size_t          det_cnt = 0;
    sv_scan_games ( use_db, use_li, cfg, custom_games, custom_count, false, &det, &det_cnt );
    if ( !det || det_cnt == 0 )
    {
        if ( !db )
            sv_gamedb_free ( &empty_db );
        if ( !launcher )
            sv_launcher_free ( &empty_li );
        return;
    }

    SvBackupGameGroup* post_groups = nullptr;
    size_t             post_gcount = 0;
    sv_list_backups ( cfg, &post_groups, &post_gcount );

    bool any_new_local_backup = false;
    for ( size_t i = 0; i < det_cnt; ++i )
    {
        const SvDetectedGame* dg = &det[ i ];
        char                  dg_clean_id[ SV_MAX_ID ];
        sanitize_sync_game_id ( dg->entry.id, dg_clean_id, sizeof ( dg_clean_id ) );
        if ( single_clean_gid && single_clean_gid[ 0 ] && sv_strcasecmp ( dg_clean_id, single_clean_gid ) != 0 )
            continue;

        const SvBackupGameGroup* post_grp        = find_backup_group_ci ( post_groups, post_gcount, dg_clean_id );
        const SvBackupGameGroup* pre_grp         = find_backup_group_ci ( pre_groups, pre_gcount, dg_clean_id );
        const SvBackupVersion*   newest_ver      = nullptr;
        uint64_t                 newest_ver_ms   = 0;
        bool                     newest_from_cld = false;
        if ( post_grp )
        {
            for ( size_t v = 0; v < post_grp->version_count; ++v )
            {
                const SvBackupVersion* cand = &post_grp->versions[ v ];
                // Older archives used the packaging date for ZIP entries. They remain manually restorable.
                if ( sv_progress_scoped ( dg_clean_id ) && cand->progress_schema != 1 )
                    continue;
                uint64_t cms = cand->latest_save_mtime_ms;
                if ( !cms || !cand->path_count )
                    continue;
                if ( !newest_ver || cms > newest_ver_ms
                     || ( cms == newest_ver_ms
                          && sv_compare_version_ids_asc ( cand->version_id, newest_ver->version_id ) > 0 ) )
                {
                    newest_ver    = cand;
                    newest_ver_ms = cms;
                }
            }
            if ( !newest_ver && !sv_progress_scoped ( dg_clean_id ) )
                continue;
            newest_from_cld = newest_ver != nullptr;
            if ( newest_ver && pre_grp )
            {
                for ( size_t pv = 0; pv < pre_grp->version_count; ++pv )
                {
                    if ( sv_strcasecmp ( pre_grp->versions[ pv ].version_id, newest_ver->version_id ) == 0 )
                    {
                        newest_from_cld = pre_grp->versions[ pv ].present_on_cloud;
                        break;
                    }
                }
            }
        }

        bool     mixed   = sv_game_has_mixed_progress ( dg ) || ( newest_ver && newest_ver->mixed_progress );
        uint64_t live_ms = dg->latest_mtime_ms;
        if ( newest_ver && !mixed
             && ( ( newest_ver_ms > live_ms ? newest_ver_ms - live_ms : live_ms - newest_ver_ms ) <= 2000ULL
                  || ( newest_ver_ms > live_ms && !newest_from_cld ) ) )
            continue;
        if ( sv_detected_game_running ( dg ) )
            continue;
        char live_fp[ 65 ] = "";
        char ver_fp[ 65 ]  = "";
        bool dg_has_saves  = ( dg->save_size > 0 && dg->path_count > 0 );
        bool has_live_fp   = dg_has_saves ? sv_compute_live_fingerprint ( dg, live_fp, sizeof ( live_fp ) ) : false;
        bool has_ver_fp =
            newest_ver ? sv_compute_backup_version_fingerprint ( newest_ver, ver_fp, sizeof ( ver_fp ) ) : false;
        bool fp_differs = !has_live_fp || !has_ver_fp || sv_strcasecmp ( live_fp, ver_fp ) != 0;

        SvStatus live_st         = SV_OK;
        char     live_err[ 256 ] = "";
        if ( !mixed && newest_ver && newest_from_cld && ( dg->entry.is_installed || dg_has_saves )
             && newest_ver_ms > live_ms && fp_differs )
        {
            live_st = sv_restore_synced_game ( cfg, use_li, newest_ver, dg, live_err, sizeof ( live_err ) );
            if ( live_st == SV_OK )
            {
                SV_LOG_INFO (
                    "云同步",
                    "双向同步自动应用更新的云端存档 [%s] 版本=%s",
                    dg_clean_id,
                    newest_ver->version_id
                );
            }
        }
        else if ( dg_has_saves && ( !newest_ver || ( ( mixed || live_ms > newest_ver_ms ) && fp_differs ) ) )
        {
            char new_vid[ 48 ] = "";
            bool created       = false;
            live_st            = sv_backup_game_ex2 (
                cfg,
                dg,
                new_vid,
                sizeof ( new_vid ),
                prog_fn,
                prog_ctx,
                0,
                1,
                &created,
                true,
                live_err,
                sizeof ( live_err )
            );
            if ( live_st == SV_OK && created )
                any_new_local_backup = true;
        }
        if ( live_st != SV_OK )
        {
            SV_LOG_ERR ( "云同步", "同步本机存档失败 [%s] %s", dg_clean_id, live_err );
            if ( io_final_st && *io_final_st == SV_OK )
            {
                *io_final_st = live_st;
                if ( err_buf && err_cap )
                    snprintf ( err_buf, err_cap, "[%s] %s", dg_clean_id, live_err );
            }
        }
    }

    sv_backup_groups_free ( post_groups, post_gcount );
    sv_detected_games_free ( det, det_cnt );
    if ( !db )
        sv_gamedb_free ( &empty_db );
    if ( !launcher )
        sv_launcher_free ( &empty_li );

    if ( any_new_local_backup )
    {
        SvBackupGameGroup* push_groups = nullptr;
        size_t             push_gcount = 0;
        sv_list_backups ( cfg, &push_groups, &push_gcount );
        const SvBackupGameGroup* push_target =
            single_clean_gid ? find_backup_group_ci ( push_groups, push_gcount, single_clean_gid ) : nullptr;
        int      up2 = 0, down2 = 0;
        char     push_err[ 512 ] = "";
        SvStatus push_st         = execute_cloud_sync_pool (
            cfg,
            provider_filter,
            SV_SYNC_INCREMENTAL,
            single_clean_gid,
            push_groups,
            push_gcount,
            push_target,
            scope_label,
            prog_fn,
            prog_ctx,
            &up2,
            &down2,
            push_err,
            sizeof ( push_err )
        );
        sv_backup_groups_free ( push_groups, push_gcount );
        if ( io_uploaded )
            *io_uploaded += up2;
        if ( io_downloaded )
            *io_downloaded += down2;
        if ( io_final_st && *io_final_st == SV_OK && push_st != SV_OK )
        {
            *io_final_st = push_st;
            if ( err_buf && err_cap )
                sv_strlcpy ( err_buf, push_err, err_cap );
        }
    }
}

SvStatus sv_cloud_sync_game_with_db (
    SvConfig*              cfg,
    const struct SvGameDb* db,
    const SvLauncherInfo*  launcher,
    const SvGameEntry*     custom_games,
    size_t                 custom_count,
    SvCloudProvider        provider_filter,
    SvSyncMode             mode,
    const char*            game_id,
    SvProgressFn           prog_fn,
    void*                  prog_ctx,
    int*                   out_uploaded,
    int*                   out_downloaded,
    char*                  err_buf,
    size_t                 err_cap
)
{
    int up_acc = 0, down_acc = 0;
    if ( err_buf && err_cap )
        err_buf[ 0 ] = 0;
    if ( out_uploaded )
        *out_uploaded = 0;
    if ( out_downloaded )
        *out_downloaded = 0;
    if ( !cfg || !game_id || !game_id[ 0 ] )
        return SV_ERR_INVALID;
    sv_cloud_auto_resolve_modes ( cfg );

    char clean_gid[ SV_MAX_ID ];
    sanitize_sync_game_id ( game_id, clean_gid, sizeof ( clean_gid ) );

    SvBackupGameGroup* groups = nullptr;
    size_t             gcount = 0;
    sv_list_backups ( cfg, &groups, &gcount );

    const SvBackupGameGroup* target = find_backup_group_ci ( groups, gcount, clean_gid );
    char                     scope[ 96 ];
    snprintf ( scope, sizeof ( scope ), "单游戏[%s]", clean_gid );
    SvStatus final_st = execute_cloud_sync_pool (
        cfg,
        provider_filter,
        mode,
        clean_gid,
        groups,
        gcount,
        target,
        scope,
        prog_fn,
        prog_ctx,
        &up_acc,
        &down_acc,
        err_buf,
        err_cap
    );
    if ( mode == SV_SYNC_BIDIRECTIONAL && final_st == SV_OK )
    {
        reconcile_bidir_live_saves (
            cfg,
            db,
            launcher,
            custom_games,
            custom_count,
            provider_filter,
            clean_gid,
            groups,
            gcount,
            scope,
            prog_fn,
            prog_ctx,
            &up_acc,
            &down_acc,
            &final_st,
            err_buf,
            err_cap
        );
    }
    sv_backup_groups_free ( groups, gcount );
    if ( out_uploaded )
        *out_uploaded = up_acc;
    if ( out_downloaded )
        *out_downloaded = down_acc;
    return final_st;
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
    return sv_cloud_sync_game_with_db (
        cfg,
        nullptr,
        nullptr,
        nullptr,
        0,
        provider_filter,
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

static SvStatus download_cloud_all (
    const SvConfig* cfg,
    SvCloudProvider provider,
    SvProgressFn    prog_fn,
    void*           prog_ctx,
    int*            out_downloaded,
    char*           err_buf,
    size_t          err_cap
)
{
    if ( out_downloaded )
        *out_downloaded = 0;
    if ( err_buf && err_cap )
        err_buf[ 0 ] = 0;
    if ( !cfg || !cfg->backup_dir[ 0 ] )
        return SV_ERR_INVALID;
    SvConfig            temp  = *cfg;
    SvOAuthCloudConfig* cloud = provider == SV_CLOUD_GDRIVE ? &temp.gdrive : &temp.onedrive;
    cloud->enabled            = true;
    if ( ( !cloud->use_local_sync || cloud->force_api_mode )
         && ( cloud->refresh_token[ 0 ] || cloud->access_token[ 0 ] ) )
    {
        cloud->use_local_sync = false;
        cloud->force_api_mode = true;
    }
    else if ( !cloud->use_local_sync || cloud->force_api_mode || !sv_dir_exists ( cloud->local_sync_dir ) )
    {
        if ( err_buf && err_cap )
            snprintf (
                err_buf,
                err_cap,
                sv_i18n_get_lang () == SV_LANG_EN ? "Connect %s or select a local sync folder first."
                                                  : "请先授权 %s 或选择可用的本地同步目录。",
                provider_display_name ( provider )
            );
        return SV_ERR_AUTH;
    }
    SvBackupGameGroup* groups = nullptr;
    size_t             count  = 0;
    sv_list_backups ( &temp, &groups, &count );
    SvStatus status = execute_cloud_sync_pool (
        &temp,
        provider,
        SV_SYNC_DOWNLOAD_ONLY,
        nullptr,
        groups,
        count,
        nullptr,
        "Download",
        prog_fn,
        prog_ctx,
        nullptr,
        out_downloaded,
        err_buf,
        err_cap
    );
    sv_backup_groups_free ( groups, count );
    return status;
}

SvStatus sv_onedrive_download_all (
    const SvConfig* cfg,
    SvProgressFn    prog_fn,
    void*           prog_ctx,
    int*            out_downloaded,
    char*           err_buf,
    size_t          err_cap
)
{
    return download_cloud_all ( cfg, SV_CLOUD_ONEDRIVE, prog_fn, prog_ctx, out_downloaded, err_buf, err_cap );
}

SvStatus sv_gdrive_download_all (
    const SvConfig* cfg,
    SvProgressFn    prog_fn,
    void*           prog_ctx,
    int*            out_downloaded,
    char*           err_buf,
    size_t          err_cap
)
{
    return download_cloud_all ( cfg, SV_CLOUD_GDRIVE, prog_fn, prog_ctx, out_downloaded, err_buf, err_cap );
}

SvStatus sv_cloud_sync_all_with_db (
    SvConfig*              cfg,
    const struct SvGameDb* db,
    const SvLauncherInfo*  launcher,
    const SvGameEntry*     custom_games,
    size_t                 custom_count,
    SvCloudProvider        provider_filter,
    SvSyncMode             mode,
    SvProgressFn           prog_fn,
    void*                  prog_ctx,
    int*                   out_uploaded,
    int*                   out_downloaded,
    char*                  err_buf,
    size_t                 err_cap
)
{
    int up_acc = 0, down_acc = 0;
    if ( err_buf && err_cap )
        err_buf[ 0 ] = 0;
    if ( out_uploaded )
        *out_uploaded = 0;
    if ( out_downloaded )
        *out_downloaded = 0;
    if ( !cfg )
        return SV_ERR_INVALID;
    if ( mode == SV_SYNC_DOWNLOAD_ONLY )
    {
        if ( provider_filter == SV_CLOUD_ONEDRIVE || provider_filter == SV_CLOUD_GDRIVE )
        {
            return download_cloud_all ( cfg, provider_filter, prog_fn, prog_ctx, out_downloaded, err_buf, err_cap );
        }
        if ( provider_filter == SV_CLOUD_WEBDAV )
        {
            if ( !cfg->backup_dir[ 0 ] || !cfg->webdav.url[ 0 ] )
            {
                if ( err_buf )
                    sv_strlcpy ( err_buf, "请先配置 WebDAV 地址", err_cap );
                return SV_ERR_INVALID;
            }
            SvConfig           temp   = *cfg;
            SvBackupGameGroup* groups = nullptr;
            size_t             gcount = 0;
            temp.webdav.enabled       = true;
            sv_list_backups ( &temp, &groups, &gcount );
            SvStatus dst = execute_cloud_sync_pool (
                &temp,
                SV_CLOUD_WEBDAV,
                SV_SYNC_DOWNLOAD_ONLY,
                nullptr,
                groups,
                gcount,
                nullptr,
                "WebDAV 仅下载",
                prog_fn,
                prog_ctx,
                nullptr,
                out_downloaded,
                err_buf,
                err_cap
            );
            sv_backup_groups_free ( groups, gcount );
            return dst;
        }
        if ( provider_filter == SV_CLOUD_RCLONE )
        {
            if ( !cfg->backup_dir[ 0 ] || !cfg->rclone.remote[ 0 ] )
            {
                if ( err_buf )
                    sv_strlcpy ( err_buf, "请先配置 rclone 远端目标", err_cap );
                return SV_ERR_INVALID;
            }
            SvConfig           temp   = *cfg;
            SvBackupGameGroup* groups = nullptr;
            size_t             gcount = 0;
            temp.rclone.enabled       = true;
            sv_list_backups ( &temp, &groups, &gcount );
            SvStatus dst = execute_cloud_sync_pool (
                &temp,
                SV_CLOUD_RCLONE,
                SV_SYNC_DOWNLOAD_ONLY,
                nullptr,
                groups,
                gcount,
                nullptr,
                "rclone 仅下载",
                prog_fn,
                prog_ctx,
                nullptr,
                out_downloaded,
                err_buf,
                err_cap
            );
            sv_backup_groups_free ( groups, gcount );
            return dst;
        }
        if ( provider_filter != SV_CLOUD_NONE )
            return SV_ERR_INVALID;

        sv_cloud_auto_resolve_modes ( cfg );
        SvBackupGameGroup* groups = nullptr;
        size_t             gcount = 0;
        sv_list_backups ( cfg, &groups, &gcount );
        SvStatus dst = execute_cloud_sync_pool (
            cfg,
            SV_CLOUD_NONE,
            SV_SYNC_DOWNLOAD_ONLY,
            nullptr,
            groups,
            gcount,
            nullptr,
            "全量仅下载",
            prog_fn,
            prog_ctx,
            out_uploaded,
            out_downloaded,
            err_buf,
            err_cap
        );
        sv_backup_groups_free ( groups, gcount );
        return dst;
    }
    sv_cloud_auto_resolve_modes ( cfg );

    if ( cfg->max_backups > 0 )
    {
        sv_prune_all_backups ( cfg );
    }

    SvBackupGameGroup* groups = nullptr;
    size_t             gcount = 0;
    sv_list_backups ( cfg, &groups, &gcount );

    SvStatus final_st = execute_cloud_sync_pool (
        cfg,
        provider_filter,
        mode,
        nullptr,
        groups,
        gcount,
        nullptr,
        "全量云同步",
        prog_fn,
        prog_ctx,
        &up_acc,
        &down_acc,
        err_buf,
        err_cap
    );
    if ( mode == SV_SYNC_BIDIRECTIONAL && final_st == SV_OK )
    {
        reconcile_bidir_live_saves (
            cfg,
            db,
            launcher,
            custom_games,
            custom_count,
            provider_filter,
            nullptr,
            groups,
            gcount,
            "全量云同步",
            prog_fn,
            prog_ctx,
            &up_acc,
            &down_acc,
            &final_st,
            err_buf,
            err_cap
        );
    }
    sv_backup_groups_free ( groups, gcount );
    if ( out_uploaded )
        *out_uploaded = up_acc;
    if ( out_downloaded )
        *out_downloaded = down_acc;
    return final_st;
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
    return sv_cloud_sync_all_with_db (
        cfg,
        nullptr,
        nullptr,
        nullptr,
        0,
        provider_filter,
        mode,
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

static bool sched_compute_today_target (
    const SvConfig* cfg,
    uint64_t        now_unix_sec,
    struct tm*      out_lt,
    uint64_t*       out_today_target
)
{
    if ( !cfg || !out_lt || !out_today_target )
        return false;
    int hr = cfg->scheduled_hour;
    int mn = cfg->scheduled_minute;
    if ( hr < 0 )
        hr = 0;
    if ( hr > 23 )
        hr = 23;
    if ( mn < 0 )
        mn = 0;
    if ( mn > 59 )
        mn = 59;

    time_t now_t = (time_t) now_unix_sec;
    if ( localtime_s ( out_lt, &now_t ) != 0 )
        return false;
    struct tm target_tm = *out_lt;
    target_tm.tm_hour   = hr;
    target_tm.tm_min    = mn;
    target_tm.tm_sec    = 0;
    target_tm.tm_isdst  = -1;
    time_t today_t      = mktime ( &target_tm );
    if ( today_t == (time_t) -1 )
        return false;
    *out_today_target = (uint64_t) today_t;
    return true;
}

bool sv_schedule_is_due ( const SvConfig* cfg, uint64_t now_unix_sec )
{
    if ( !cfg || !cfg->scheduled_sync_enabled )
        return false;
    if ( cfg->scheduled_type == SV_SCHED_TYPE_DAILY_AT )
    {
        if ( cfg->last_scheduled_run_unix > 0 && now_unix_sec < cfg->last_scheduled_run_unix )
            return false;
        if ( cfg->scheduled_anchor_unix > 0 && now_unix_sec < cfg->scheduled_anchor_unix )
            return false;
        struct tm lt           = { 0 };
        uint64_t  today_target = 0;
        if ( !sched_compute_today_target ( cfg, now_unix_sec, &lt, &today_target ) )
            return false;
        if ( now_unix_sec < today_target )
            return false;
        if ( cfg->last_scheduled_run_unix >= today_target )
            return false;
        if ( cfg->scheduled_anchor_unix >= today_target + 60ULL )
            return false;
        return true;
    }

    if ( cfg->scheduled_interval_min <= 0 )
        return false;
    uint64_t base = cfg->last_scheduled_run_unix > cfg->scheduled_anchor_unix ? cfg->last_scheduled_run_unix
                                                                              : cfg->scheduled_anchor_unix;
    if ( base == 0 )
        return true;
    if ( now_unix_sec < base )
        return false;
    uint64_t interval_sec = (uint64_t) cfg->scheduled_interval_min * 60ULL;
    return ( now_unix_sec - base ) >= interval_sec;
}

uint64_t sv_schedule_next_run_unix ( const SvConfig* cfg, uint64_t now_unix_sec )
{
    if ( !cfg || !cfg->scheduled_sync_enabled )
        return 0;
    if ( cfg->scheduled_type == SV_SCHED_TYPE_DAILY_AT )
    {
        struct tm lt           = { 0 };
        uint64_t  today_target = 0;
        if ( !sched_compute_today_target ( cfg, now_unix_sec, &lt, &today_target ) )
            return 0;
        if ( cfg->last_scheduled_run_unix < today_target && cfg->scheduled_anchor_unix < today_target + 60ULL )
        {
            return today_target;
        }
        int       hr     = cfg->scheduled_hour < 0 ? 0 : ( cfg->scheduled_hour > 23 ? 23 : cfg->scheduled_hour );
        int       mn     = cfg->scheduled_minute < 0 ? 0 : ( cfg->scheduled_minute > 59 ? 59 : cfg->scheduled_minute );
        struct tm tmr_tm = lt;
        tmr_tm.tm_mday += 1;
        tmr_tm.tm_hour  = hr;
        tmr_tm.tm_min   = mn;
        tmr_tm.tm_sec   = 0;
        tmr_tm.tm_isdst = -1;
        time_t tmr_t    = mktime ( &tmr_tm );
        return ( tmr_t != (time_t) -1 ) ? (uint64_t) tmr_t : ( today_target + 86400ULL );
    }

    if ( cfg->scheduled_interval_min <= 0 )
        return 0;
    uint64_t base = cfg->last_scheduled_run_unix > cfg->scheduled_anchor_unix ? cfg->last_scheduled_run_unix
                                                                              : cfg->scheduled_anchor_unix;
    if ( base == 0 )
        return now_unix_sec;
    return base + (uint64_t) cfg->scheduled_interval_min * 60ULL;
}

typedef struct SchedBackupPoolCtx
{
    const SvConfig*       cfg;
    const SvDetectedGame* games;
    size_t                count;
    SvProgressFn          prog_fn;
    void*                 prog_ctx;
    volatile LONG         next_idx;
    volatile LONG         ok_count;
    volatile LONG         created_count;
    volatile LONG         done_count;
    SRWLOCK               prog_lock;
    int                   max_reported_done;
} SchedBackupPoolCtx;

static void sched_emit_progress ( SchedBackupPoolCtx* ctx, const SvProgressInfo* info )
{
    if ( !ctx || !ctx->prog_fn || !info )
        return;
    AcquireSRWLockExclusive ( &ctx->prog_lock );
    SvProgressInfo adj       = *info;
    LONG           live_done = InterlockedCompareExchange ( &ctx->done_count, 0, 0 );
    if ( live_done > adj.overall_games_done )
        adj.overall_games_done = (int) live_done;
    if ( adj.overall_games_done < ctx->max_reported_done )
        adj.overall_games_done = ctx->max_reported_done;
    if ( adj.overall_games_done > (int) ctx->count )
        adj.overall_games_done = (int) ctx->count;
    ctx->max_reported_done  = adj.overall_games_done;
    adj.overall_games_total = (int) ctx->count;
    adj.overall_items_done  = adj.overall_games_done;
    adj.overall_items_total = (int) ctx->count;
    sv_strlcpy ( adj.mode_label, "定时本地备份", sizeof ( adj.mode_label ) );
    ctx->prog_fn ( ctx->prog_ctx, &adj );
    ReleaseSRWLockExclusive ( &ctx->prog_lock );
}

static void sched_backup_prog_adapter ( void* raw_ctx, const SvProgressInfo* info )
{
    sched_emit_progress ( (SchedBackupPoolCtx*) raw_ctx, info );
}

static DWORD WINAPI sched_backup_worker ( LPVOID param )
{
    SchedBackupPoolCtx* ctx = (SchedBackupPoolCtx*) param;
    for ( ;; )
    {
        LONG idx = InterlockedIncrement ( &ctx->next_idx ) - 1;
        if ( idx < 0 || (size_t) idx >= ctx->count )
            break;
        LONG prev_done = InterlockedCompareExchange ( &ctx->done_count, 0, 0 );
        char ver[ 32 ] = "", err[ 256 ] = "";
        bool created = false;
        if ( sv_backup_game_ex2 (
                 ctx->cfg,
                 &ctx->games[ idx ],
                 ver,
                 sizeof ( ver ),
                 ctx->prog_fn ? sched_backup_prog_adapter : nullptr,
                 ctx,
                 (int) prev_done,
                 (int) ctx->count,
                 &created,
                 true,
                 err,
                 sizeof ( err )
             )
             == SV_OK )
        {
            InterlockedIncrement ( &ctx->ok_count );
            if ( created )
                InterlockedIncrement ( &ctx->created_count );
        }
        LONG done = InterlockedIncrement ( &ctx->done_count );
        if ( ctx->prog_fn )
        {
            const SvGameEntry* e     = &ctx->games[ idx ].entry;
            SvProgressInfo     pinfo = { 0 };
            pinfo.phase              = SV_PROG_LOCAL_BACKUP;
            sv_strlcpy ( pinfo.mode_label, "定时本地备份", sizeof ( pinfo.mode_label ) );
            sv_strlcpy ( pinfo.cur_game_title, e->zh_cn[ 0 ] ? e->zh_cn : e->title, sizeof ( pinfo.cur_game_title ) );
            sv_strlcpy ( pinfo.cur_provider, "本地存储", sizeof ( pinfo.cur_provider ) );
            pinfo.cur_done            = (int) ctx->games[ idx ].path_count;
            pinfo.cur_total           = (int) ctx->games[ idx ].path_count;
            pinfo.overall_games_done  = (int) done;
            pinfo.overall_games_total = (int) ctx->count;
            pinfo.overall_items_done  = (int) done;
            pinfo.overall_items_total = (int) ctx->count;
            sched_emit_progress ( ctx, &pinfo );
        }
    }
    return 0;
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
    if ( out_res )
        memset ( out_res, 0, sizeof ( *out_res ) );
    if ( !cfg )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "配置无效", err_cap );
        return SV_ERR_INVALID;
    }

    char mtx_name[ 128 ];
    sv_agent_scoped_name ( "Local\\GameSaverScheduledRunMutex", mtx_name, sizeof ( mtx_name ) );
    HANDLE hMtx = CreateMutexA ( nullptr, FALSE, mtx_name );
    if ( hMtx )
    {
        DWORD w = WaitForSingleObject ( hMtx, 0 );
        if ( w != WAIT_OBJECT_0 && w != WAIT_ABANDONED )
        {
            CloseHandle ( hMtx );
            if ( err_buf )
                sv_strlcpy ( err_buf, "定时任务正在执行中，请勿重复触发", err_cap );
            return SV_ERR_CONFLICT;
        }
    }

    SvScheduleResult res       = { 0 };
    SvStatus         final_st  = SV_OK;
    bool             any_cloud = cfg->webdav.enabled || cfg->onedrive.enabled || cfg->gdrive.enabled;

    if ( cfg->scheduled_action == SV_SCHED_BACKUP_AND_UPLOAD )
    {
        SvGameDb        local_db;
        const SvGameDb* use_db = db;
        if ( !use_db )
        {
            sv_gamedb_init ( &local_db );
            sv_gamedb_load ( &local_db, cfg->db_path );
            use_db = &local_db;
        }
        SvLauncherInfo        local_li;
        const SvLauncherInfo* use_li = launcher;
        if ( !use_li )
        {
            sv_launcher_init ( &local_li );
            sv_launcher_detect ( &local_li );
            use_li = &local_li;
        }
        SvGameEntry*       local_custom     = nullptr;
        size_t             local_custom_cnt = 0;
        const SvGameEntry* use_custom       = custom_games;
        size_t             use_custom_cnt   = custom_count;
        if ( !use_custom && custom_count == 0 )
        {
            sv_custom_games_load ( nullptr, &local_custom, &local_custom_cnt );
            use_custom     = local_custom;
            use_custom_cnt = local_custom_cnt;
        }

        SvDetectedGame* det     = nullptr;
        size_t          det_cnt = 0;
        sv_scan_games ( use_db, use_li, cfg, use_custom, use_custom_cnt, false, &det, &det_cnt );
        if ( det_cnt > 0 )
        {
            char ( *missing )[ 32 ] = (char ( * )[ 32 ]) calloc ( det_cnt, 32 );
            if ( missing )
            {
                size_t mc = sv_names_missing ( det, det_cnt, missing, det_cnt );
                if ( mc > 0 )
                {
                    sv_names_fetch_exclude_batch ( missing, mc );
                    det_cnt = sv_names_prune_excluded ( det, det_cnt );
                    sv_names_apply ( det, det_cnt );
                }
                free ( missing );
            }
        }

        if ( det_cnt > 0 )
        {
            SchedBackupPoolCtx bctx = {
                .cfg      = cfg,
                .games    = det,
                .count    = det_cnt,
                .prog_fn  = prog_fn,
                .prog_ctx = prog_ctx,
            };
            int    conc = clamp_conc ( cfg->local_backup_concurrency );
            size_t nw   = det_cnt < (size_t) conc ? det_cnt : (size_t) conc;
            if ( nw <= 1 )
            {
                sched_backup_worker ( &bctx );
            }
            else
            {
                HANDLE hs[ 32 ] = { 0 };
                for ( size_t i = 0; i < nw; ++i )
                    hs[ i ] = CreateThread ( nullptr, 0, sched_backup_worker, &bctx, 0, nullptr );
                for ( size_t i = 0; i < nw; ++i )
                {
                    if ( hs[ i ] )
                    {
                        WaitForSingleObject ( hs[ i ], INFINITE );
                        CloseHandle ( hs[ i ] );
                    }
                }
            }
            res.games_backed_up = (int) bctx.ok_count;
            res.games_created   = (int) bctx.created_count;
        }
        sv_detected_games_free ( det, det_cnt );
        if ( local_custom )
            sv_game_entries_free ( local_custom, local_custom_cnt );
        if ( !launcher )
            sv_launcher_free ( &local_li );
        if ( !db )
            sv_gamedb_free ( &local_db );

        // Unchanged saves are skipped silently: only touch the cloud when something new was
        // written, or when every enabled cloud is a local sync folder (free, no API quota).
        bool cloud_cheap = ( !cfg->gdrive.enabled || cfg->gdrive.use_local_sync )
                        && ( !cfg->onedrive.enabled || cfg->onedrive.use_local_sync ) && !cfg->webdav.enabled;
        if ( any_cloud && ( res.games_created > 0 || cloud_cheap ) )
        {
            final_st = sv_cloud_sync_all_ex (
                cfg,
                SV_CLOUD_NONE,
                SV_SYNC_INCREMENTAL,
                prog_fn,
                prog_ctx,
                &res.uploaded,
                &res.downloaded,
                err_buf,
                err_cap
            );
        }
        else if ( !any_cloud )
        {
            res.cloud_skipped = true;
        }
        if ( res.games_created > 0 || res.uploaded > 0 || res.cloud_skipped )
        {
            SV_LOG_INFO (
                "定时任务",
                "定时备份并上传完成: 新备份 %d 款, 上传 %d 个%s",
                res.games_created,
                res.uploaded,
                res.cloud_skipped ? " (未启用网盘, 仅本地备份)" : ""
            );
        }
    }
    else if ( cfg->scheduled_action == SV_SCHED_CLOUD_UPLOAD_ONLY )
    {
        final_st = sv_cloud_sync_all_ex (
            cfg,
            SV_CLOUD_NONE,
            SV_SYNC_INCREMENTAL,
            prog_fn,
            prog_ctx,
            &res.uploaded,
            &res.downloaded,
            err_buf,
            err_cap
        );
        if ( final_st == SV_OK )
        {
            SV_LOG_INFO ( "定时任务", "定时仅上传备份完成: 上传 %d 个", res.uploaded );
        }
    }
    else if ( cfg->scheduled_action == SV_SCHED_CLOUD_DOWNLOAD_ONLY )
    {
        final_st = sv_cloud_sync_all_ex (
            cfg,
            SV_CLOUD_NONE,
            SV_SYNC_DOWNLOAD_ONLY,
            prog_fn,
            prog_ctx,
            &res.uploaded,
            &res.downloaded,
            err_buf,
            err_cap
        );
        if ( final_st == SV_OK )
        {
            SV_LOG_INFO ( "定时任务", "定时仅下载云端完成: 下载 %d 个", res.downloaded );
        }
    }
    else
    {
        SvGameDb        local_db;
        const SvGameDb* use_db = db;
        if ( !use_db )
        {
            sv_gamedb_init ( &local_db );
            sv_gamedb_load ( &local_db, cfg->db_path );
            use_db = &local_db;
        }
        SvLauncherInfo        local_li;
        const SvLauncherInfo* use_li = launcher;
        if ( !use_li )
        {
            sv_launcher_init ( &local_li );
            sv_launcher_detect ( &local_li );
            use_li = &local_li;
        }
        SvGameEntry*       local_custom     = nullptr;
        size_t             local_custom_cnt = 0;
        const SvGameEntry* use_custom       = custom_games;
        size_t             use_custom_cnt   = custom_count;
        if ( !use_custom && custom_count == 0 )
        {
            sv_custom_games_load ( nullptr, &local_custom, &local_custom_cnt );
            use_custom     = local_custom;
            use_custom_cnt = local_custom_cnt;
        }
        final_st = sv_cloud_sync_all_with_db (
            cfg,
            use_db,
            use_li,
            use_custom,
            use_custom_cnt,
            SV_CLOUD_NONE,
            SV_SYNC_BIDIRECTIONAL,
            prog_fn,
            prog_ctx,
            &res.uploaded,
            &res.downloaded,
            err_buf,
            err_cap
        );
        if ( local_custom )
            sv_game_entries_free ( local_custom, local_custom_cnt );
        if ( !launcher )
            sv_launcher_free ( &local_li );
        if ( !db )
            sv_gamedb_free ( &local_db );
        if ( final_st == SV_OK )
        {
            SV_LOG_INFO ( "定时任务", "定时双向同步完成: 上传 %d 个, 下载 %d 个", res.uploaded, res.downloaded );
        }
    }

    cfg->last_scheduled_run_unix = sv_now_unix_sec ();
    if ( out_res )
        *out_res = res;
    if ( hMtx )
    {
        ReleaseMutex ( hMtx );
        CloseHandle ( hMtx );
    }
    return final_st;
}
