#include "sv_launcher.h"

#include "cJSON.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void sv_launcher_init ( SvLauncherInfo* info )
{
    if ( !info )
        return;
    memset ( info, 0, sizeof ( *info ) );
    sv_strlist_init ( &info->install_roots );
    sv_strlist_init ( &info->installed_folders );
    sv_strlist_init ( &info->installed_paths );
    sv_strlist_init ( &info->install_subdirs );
    sv_strlist_init ( &info->steam_app_ids );
    sv_strlist_init ( &info->steam_app_names );
    sv_strlist_init ( &info->steam_app_dirs );
    sv_strlist_init ( &info->epic_app_names );
    sv_strlist_init ( &info->epic_app_titles );
    sv_strlist_init ( &info->epic_app_dirs );
    sv_strlist_init ( &info->ea_app_dirs );
    sv_strlist_init ( &info->ubisoft_app_dirs );
    sv_strlist_init ( &info->rockstar_app_dirs );
    sv_strlist_init ( &info->xbox_app_dirs );
    sv_strlist_init ( &info->xbox_packages );
    sv_strlist_init ( &info->gog_app_dirs );
}

void sv_launcher_free ( SvLauncherInfo* info )
{
    if ( !info )
        return;
    sv_strlist_free ( &info->install_roots );
    sv_strlist_free ( &info->installed_folders );
    sv_strlist_free ( &info->installed_paths );
    sv_strlist_free ( &info->install_subdirs );
    sv_strlist_free ( &info->steam_app_ids );
    sv_strlist_free ( &info->steam_app_names );
    sv_strlist_free ( &info->steam_app_dirs );
    sv_strlist_free ( &info->epic_app_names );
    sv_strlist_free ( &info->epic_app_titles );
    sv_strlist_free ( &info->epic_app_dirs );
    sv_strlist_free ( &info->ea_app_dirs );
    sv_strlist_free ( &info->ubisoft_app_dirs );
    sv_strlist_free ( &info->rockstar_app_dirs );
    sv_strlist_free ( &info->xbox_app_dirs );
    sv_strlist_free ( &info->xbox_packages );
    sv_strlist_free ( &info->gog_app_dirs );
}

static void get_env_fallback ( const char* env_name, const char* user_subpath, char* out, size_t cap )
{
    const char* v = getenv ( env_name );
    if ( v && v[ 0 ] )
    {
        sv_strlcpy ( out, v, cap );
        sv_path_normalize_win ( out );
        return;
    }
    const char* up = getenv ( "USERPROFILE" );
    if ( up && up[ 0 ] && user_subpath )
    {
        sv_path_join ( out, cap, up, user_subpath );
    }
    else
    {
        out[ 0 ] = '\0';
    }
}

static void unescape_vdf ( char* s )
{
    char *r = s, *w = s;
    while ( *r )
    {
        if ( r[ 0 ] == '\\' && r[ 1 ] == '\\' )
        {
            *w++ = '\\';
            r += 2;
        }
        else
        {
            *w++ = *r++;
        }
    }
    *w = '\0';
}

// Reads quoted key-value pairs from VDF/ACF files into callback.
static bool next_vdf_token ( const char** p, char* tok, size_t cap, bool* is_quoted )
{
    const char* s = *p;
    while ( *s )
    {
        if ( isspace ( (unsigned char) *s ) )
        {
            ++s;
            continue;
        }
        if ( s[ 0 ] == '/' && s[ 1 ] == '/' )
        {
            while ( *s && *s != '\n' )
                ++s;
            continue;
        }
        break;
    }
    if ( !*s )
    {
        *p = s;
        return false;
    }
    if ( *s == '{' || *s == '}' )
    {
        tok[ 0 ]   = *s++;
        tok[ 1 ]   = '\0';
        *is_quoted = false;
        *p         = s;
        return true;
    }
    if ( *s == '"' )
    {
        ++s;
        size_t w = 0;
        while ( *s && *s != '"' )
        {
            if ( s[ 0 ] == '\\' && s[ 1 ] != '\0' )
            {
                if ( w + 1 < cap )
                    tok[ w++ ] = ( s[ 1 ] == '\\' ) ? '\\' : s[ 1 ];
                s += 2;
            }
            else
            {
                if ( w + 1 < cap )
                    tok[ w++ ] = *s;
                ++s;
            }
        }
        tok[ w ] = '\0';
        if ( *s == '"' )
            ++s;
        *is_quoted = true;
        *p         = s;
        return true;
    }
    size_t w = 0;
    while ( *s && !isspace ( (unsigned char) *s ) && *s != '{' && *s != '}' )
    {
        if ( w + 1 < cap )
            tok[ w++ ] = *s;
        ++s;
    }
    tok[ w ]   = '\0';
    *is_quoted = false;
    *p         = s;
    return true;
}

static void parse_steam_loginusers ( SvLauncherInfo* info )
{
    if ( !info->steam_path[ 0 ] )
        return;
    char vdf_path[ SV_MAX_PATH ];
    sv_path_join ( vdf_path, sizeof ( vdf_path ), info->steam_path, "config\\loginusers.vdf" );
    char* text = nullptr;
    if ( !sv_read_entire_file ( vdf_path, &text, nullptr ) )
        return;

    // Depth 0: "users", Depth 1: "<steamid64>", Depth 2: key/value pairs
    const char* p = text;
    char        tok[ 512 ];
    bool        quoted           = false;
    int         depth            = 0;
    char        curr_id64[ 32 ]  = "";
    char        curr_acct[ 128 ] = "";
    char        curr_pers[ 128 ] = "";
    int         curr_auto        = 0;
    uint64_t    curr_ts          = 0;

    char     best_id64[ 32 ]  = "";
    char     best_acct[ 128 ] = "";
    char     best_pers[ 128 ] = "";
    uint64_t best_ts          = 0;
    bool     found_auto       = false;

    char pending_key[ 256 ] = "";
    bool have_key           = false;

    while ( next_vdf_token ( &p, tok, sizeof ( tok ), &quoted ) )
    {
        if ( !quoted && strcmp ( tok, "{" ) == 0 )
        {
            if ( depth == 1 && have_key )
            {
                sv_strlcpy ( curr_id64, pending_key, sizeof ( curr_id64 ) );
                curr_acct[ 0 ] = '\0';
                curr_pers[ 0 ] = '\0';
                curr_auto      = 0;
                curr_ts        = 0;
            }
            have_key = false;
            ++depth;
            continue;
        }
        if ( !quoted && strcmp ( tok, "}" ) == 0 )
        {
            if ( depth == 2 && curr_id64[ 0 ] )
            {
                if ( curr_auto == 1 )
                {
                    sv_strlcpy ( best_id64, curr_id64, sizeof ( best_id64 ) );
                    sv_strlcpy ( best_acct, curr_acct, sizeof ( best_acct ) );
                    sv_strlcpy ( best_pers, curr_pers, sizeof ( best_pers ) );
                    found_auto = true;
                }
                else if ( !found_auto && curr_ts >= best_ts )
                {
                    best_ts = curr_ts;
                    sv_strlcpy ( best_id64, curr_id64, sizeof ( best_id64 ) );
                    sv_strlcpy ( best_acct, curr_acct, sizeof ( best_acct ) );
                    sv_strlcpy ( best_pers, curr_pers, sizeof ( best_pers ) );
                }
            }
            have_key = false;
            --depth;
            continue;
        }
        if ( !have_key )
        {
            sv_strlcpy ( pending_key, tok, sizeof ( pending_key ) );
            have_key = true;
        }
        else
        {
            if ( depth == 2 )
            {
                if ( sv_strcasecmp ( pending_key, "AccountName" ) == 0 )
                    sv_strlcpy ( curr_acct, tok, sizeof ( curr_acct ) );
                else if ( sv_strcasecmp ( pending_key, "PersonaName" ) == 0 )
                    sv_strlcpy ( curr_pers, tok, sizeof ( curr_pers ) );
                else if ( sv_strcasecmp ( pending_key, "AutoLogin" ) == 0 )
                    curr_auto = atoi ( tok );
                else if ( sv_strcasecmp ( pending_key, "MostRecent" ) == 0 && atoi ( tok ) == 1 && curr_auto == 0 )
                    curr_auto = 1;
                else if ( sv_strcasecmp ( pending_key, "Timestamp" ) == 0 )
                    curr_ts = strtoull ( tok, nullptr, 10 );
            }
            have_key = false;
        }
    }
    free ( text );

    if ( best_id64[ 0 ] )
    {
        uint64_t id64 = strtoull ( best_id64, nullptr, 10 );
        uint32_t id32 = (uint32_t) ( id64 & 0xFFFFFFFFULL );
        sv_strlcpy ( info->steam_id64, best_id64, sizeof ( info->steam_id64 ) );
        snprintf ( info->steam_account_id, sizeof ( info->steam_account_id ), "%u", id32 );
        sv_strlcpy ( info->steam_account_name, best_acct, sizeof ( info->steam_account_name ) );
        sv_strlcpy ( info->steam_persona_name, best_pers, sizeof ( info->steam_persona_name ) );
    }
}

static void scan_steam_manifests ( SvLauncherInfo* info, const char* steamapps_dir )
{
    char pattern[ SV_MAX_PATH ];
    sv_path_join ( pattern, sizeof ( pattern ), steamapps_dir, "appmanifest_*.acf" );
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
        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
            continue;
        char fname[ SV_MAX_NAME ];
        sv_wide_to_utf8_buf ( fd.cFileName, fname, sizeof ( fname ) );
        char acf_path[ SV_MAX_PATH ];
        sv_path_join ( acf_path, sizeof ( acf_path ), steamapps_dir, fname );
        char* text = nullptr;
        if ( !sv_read_entire_file ( acf_path, &text, nullptr ) )
            continue;

        char        appid[ 32 ] = "", name[ SV_MAX_NAME ] = "", installdir[ SV_MAX_NAME ] = "";
        const char* p = text;
        char        tok[ 512 ], key[ 256 ] = "";
        bool        quoted = false, have_key = false;
        int         depth = 0;
        while ( next_vdf_token ( &p, tok, sizeof ( tok ), &quoted ) )
        {
            if ( !quoted && strcmp ( tok, "{" ) == 0 )
            {
                have_key = false;
                ++depth;
                continue;
            }
            if ( !quoted && strcmp ( tok, "}" ) == 0 )
            {
                have_key = false;
                --depth;
                continue;
            }
            if ( !have_key )
            {
                sv_strlcpy ( key, tok, sizeof ( key ) );
                have_key = true;
            }
            else
            {
                if ( depth == 1 )
                {
                    if ( sv_strcasecmp ( key, "appid" ) == 0 )
                        sv_strlcpy ( appid, tok, sizeof ( appid ) );
                    else if ( sv_strcasecmp ( key, "name" ) == 0 )
                        sv_strlcpy ( name, tok, sizeof ( name ) );
                    else if ( sv_strcasecmp ( key, "installdir" ) == 0 )
                        sv_strlcpy ( installdir, tok, sizeof ( installdir ) );
                }
                have_key = false;
            }
        }
        free ( text );

        if ( appid[ 0 ] && installdir[ 0 ] )
        {
            char full_dir[ SV_MAX_PATH ];
            char common_dir[ SV_MAX_PATH ];
            sv_path_join ( common_dir, sizeof ( common_dir ), steamapps_dir, "common" );
            sv_path_join ( full_dir, sizeof ( full_dir ), common_dir, installdir );
            if ( sv_dir_exists ( full_dir ) )
            {
                sv_strlist_push ( &info->steam_app_ids, appid );
                sv_strlist_push ( &info->steam_app_names, name[ 0 ] ? name : installdir );
                sv_strlist_push ( &info->steam_app_dirs, full_dir );
            }
        }
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );
}

static void parse_steam_libraries ( SvLauncherInfo* info )
{
    if ( !info->steam_path[ 0 ] )
        return;
    char vdf_path[ SV_MAX_PATH ];
    sv_path_join ( vdf_path, sizeof ( vdf_path ), info->steam_path, "config\\libraryfolders.vdf" );
    char* text = nullptr;
    if ( !sv_read_entire_file ( vdf_path, &text, nullptr ) )
    {
        // Fallback to default steamapps
        char sa[ SV_MAX_PATH ], common[ SV_MAX_PATH ];
        sv_path_join ( sa, sizeof ( sa ), info->steam_path, "steamapps" );
        sv_path_join ( common, sizeof ( common ), sa, "common" );
        if ( sv_dir_exists ( common ) )
            sv_strlist_push_unique_ci ( &info->install_roots, common );
        if ( sv_dir_exists ( sa ) )
            scan_steam_manifests ( info, sa );
        return;
    }

    const char* p = text;
    char        tok[ 512 ], key[ 256 ] = "";
    bool        quoted = false, have_key = false;
    int         depth = 0;
    while ( next_vdf_token ( &p, tok, sizeof ( tok ), &quoted ) )
    {
        if ( !quoted && strcmp ( tok, "{" ) == 0 )
        {
            have_key = false;
            ++depth;
            continue;
        }
        if ( !quoted && strcmp ( tok, "}" ) == 0 )
        {
            have_key = false;
            --depth;
            continue;
        }
        if ( !have_key )
        {
            sv_strlcpy ( key, tok, sizeof ( key ) );
            have_key = true;
        }
        else
        {
            if ( depth == 2 && sv_strcasecmp ( key, "path" ) == 0 )
            {
                char lib[ SV_MAX_PATH ];
                sv_strlcpy ( lib, tok, sizeof ( lib ) );
                unescape_vdf ( lib );
                sv_path_normalize_win ( lib );
                char sa[ SV_MAX_PATH ], common[ SV_MAX_PATH ];
                sv_path_join ( sa, sizeof ( sa ), lib, "steamapps" );
                sv_path_join ( common, sizeof ( common ), sa, "common" );
                if ( sv_dir_exists ( common ) )
                {
                    sv_strlist_push_unique_ci ( &info->install_roots, common );
                }
                if ( sv_dir_exists ( sa ) )
                {
                    scan_steam_manifests ( info, sa );
                }
            }
            else if ( depth == 3 )
            {
                // Inside "apps" block: key is appid
                bool digits = key[ 0 ] != '\0';
                for ( const char* c = key; *c; ++c )
                {
                    if ( !isdigit ( (unsigned char) *c ) )
                    {
                        digits = false;
                        break;
                    }
                }
                if ( digits )
                    sv_strlist_push_unique_ci ( &info->steam_app_ids, key );
            }
            have_key = false;
        }
    }
    free ( text );
}

static bool find_latest_subdir_name ( const char* dir, char* out_name, size_t cap )
{
    if ( !sv_dir_exists ( dir ) )
        return false;
    char pattern[ SV_MAX_PATH ];
    sv_path_join ( pattern, sizeof ( pattern ), dir, "*" );
    wchar_t* wp = sv_utf8_to_wide ( pattern );
    if ( !wp )
        return false;
    WIN32_FIND_DATAW fd;
    HANDLE           h = FindFirstFileW ( wp, &fd );
    free ( wp );
    if ( h == INVALID_HANDLE_VALUE )
        return false;

    uint64_t best_mt = 0;
    bool     found   = false;
    do
    {
        if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
            continue;
        if ( !( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) )
            continue;
        char name[ SV_MAX_NAME ], sub[ SV_MAX_PATH ];
        sv_wide_to_utf8_buf ( fd.cFileName, name, sizeof ( name ) );
        sv_path_join ( sub, sizeof ( sub ), dir, name );
        uint64_t mt = 0;
        sv_walk_stats ( sub, false, nullptr, &mt, nullptr );
        if ( !found || mt > best_mt )
        {
            best_mt = mt;
            sv_strlcpy ( out_name, name, cap );
            found = true;
        }
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );
    return found;
}

static void add_platform_app_dir (
    SvLauncherInfo* info,
    SvStrList*      plat_dirs,
    const char*     dir_in,
    bool            add_parent_root
)
{
    if ( !info || !plat_dirs || !dir_in || !dir_in[ 0 ] )
        return;
    char norm[ SV_MAX_PATH ];
    sv_strlcpy ( norm, dir_in, sizeof ( norm ) );
    sv_path_normalize_win ( norm );
    size_t nl = strlen ( norm );
    while ( nl > 3 && norm[ nl - 1 ] == '\\' )
        norm[ --nl ] = '\0';
    if ( !sv_dir_exists ( norm ) )
        return;
    sv_strlist_push_unique_ci ( plat_dirs, norm );
    if ( add_parent_root )
    {
        char parent[ SV_MAX_PATH ];
        sv_path_dirname ( parent, sizeof ( parent ), norm );
        if ( parent[ 0 ] && sv_dir_exists ( parent ) )
        {
            sv_strlist_push_unique_ci ( &info->install_roots, parent );
        }
    }
}

static void enum_subfolders_into (
    SvLauncherInfo* info,
    const char*     root_dir,
    SvStrList*      plat_dirs,
    bool            check_content_sub
)
{
    if ( !sv_dir_exists ( root_dir ) )
        return;
    sv_strlist_push_unique_ci ( &info->install_roots, root_dir );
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
        char name[ SV_MAX_NAME ], full[ SV_MAX_PATH ];
        sv_wide_to_utf8_buf ( fd.cFileName, name, sizeof ( name ) );
        sv_path_join ( full, sizeof ( full ), root_dir, name );
        sv_strlist_push_unique_ci ( plat_dirs, full );
        if ( check_content_sub )
        {
            char content[ SV_MAX_PATH ];
            sv_path_join ( content, sizeof ( content ), full, "Content" );
            if ( sv_dir_exists ( content ) )
                sv_strlist_push_unique_ci ( plat_dirs, content );
        }
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );
}

static void enum_fixed_drive_roots (
    SvLauncherInfo* info,
    const char*     rel1,
    const char*     rel2,
    SvStrList*      plat_dirs,
    bool            check_content_sub
)
{
    DWORD drives = GetLogicalDrives ();
    for ( int d = 2; d < 26; ++d )
    {
        if ( !( drives & ( 1u << d ) ) )
            continue;
        char root[ 8 ];
        snprintf ( root, sizeof ( root ), "%c:\\", 'A' + d );
        if ( GetDriveTypeA ( root ) != DRIVE_FIXED )
            continue;
        const char* rels[ 2 ] = { rel1, rel2 };
        for ( int r = 0; r < 2; ++r )
        {
            if ( !rels[ r ] || !rels[ r ][ 0 ] )
                continue;
            char cand[ SV_MAX_PATH ];
            sv_path_join ( cand, sizeof ( cand ), root, rels[ r ] );
            enum_subfolders_into ( info, cand, plat_dirs, check_content_sub );
        }
    }
}

static void detect_ubisoft ( SvLauncherInfo* info, const char* localappdata )
{
    sv_reg_read_str_wow64 (
        "HKEY_LOCAL_MACHINE\\SOFTWARE\\Ubisoft\\Launcher",
        "InstallDir",
        true,
        info->ubisoft_path,
        sizeof ( info->ubisoft_path )
    );
    if ( info->ubisoft_path[ 0 ] )
    {
        sv_path_normalize_win ( info->ubisoft_path );
        char saves[ SV_MAX_PATH ], games[ SV_MAX_PATH ];
        sv_path_join ( saves, sizeof ( saves ), info->ubisoft_path, "savegames" );
        find_latest_subdir_name ( saves, info->ubisoft_uid, sizeof ( info->ubisoft_uid ) );
        sv_path_join ( games, sizeof ( games ), info->ubisoft_path, "games" );
        enum_subfolders_into ( info, games, &info->ubisoft_app_dirs, false );
    }

    static const char* const ubi_keys[] = {
        "HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Ubisoft\\Launcher\\Installs",
        "HKEY_LOCAL_MACHINE\\SOFTWARE\\Ubisoft\\Launcher\\Installs",
    };
    for ( size_t k = 0; k < 2; ++k )
    {
        SvStrList subs;
        sv_strlist_init ( &subs );
        sv_reg_enum_subkeys ( ubi_keys[ k ], &subs );
        for ( size_t i = 0; i < subs.count; ++i )
        {
            char sk[ SV_MAX_PATH ], idir[ SV_MAX_PATH ] = "";
            snprintf ( sk, sizeof ( sk ), "%s\\%s", ubi_keys[ k ], subs.items[ i ] );
            if ( ( sv_reg_read_str_wow64 ( sk, "InstallDir", k == 0, idir, sizeof ( idir ) )
                     || sv_reg_read_str ( sk, "InstallDir", idir, sizeof ( idir ) ) )
                 && idir[ 0 ] )
            {
                add_platform_app_dir ( info, &info->ubisoft_app_dirs, idir, true );
            }
        }
        sv_strlist_free ( &subs );
    }

    if ( localappdata[ 0 ] )
    {
        char yaml_path[ SV_MAX_PATH ];
        sv_path_join ( yaml_path, sizeof ( yaml_path ), localappdata, "Ubisoft Game Launcher\\settings.yaml" );
        char* text = nullptr;
        if ( sv_read_entire_file ( yaml_path, &text, nullptr ) )
        {
            char* line = strtok ( text, "\r\n" );
            while ( line )
            {
                char* pos = strstr ( line, "game_installation_path:" );
                if ( pos )
                {
                    pos += strlen ( "game_installation_path:" );
                    while ( *pos == ' ' || *pos == '\t' || *pos == '"' || *pos == '\'' )
                        ++pos;
                    char pbuf[ SV_MAX_PATH ];
                    sv_strlcpy ( pbuf, pos, sizeof ( pbuf ) );
                    size_t n = strlen ( pbuf );
                    while (
                        n > 0
                        && ( pbuf[ n - 1 ] == '"' || pbuf[ n - 1 ] == '\''
                             || isspace ( (unsigned char) pbuf[ n - 1 ] ) )
                    )
                    {
                        pbuf[ --n ] = '\0';
                    }
                    sv_path_normalize_win ( pbuf );
                    if ( sv_dir_exists ( pbuf ) )
                    {
                        enum_subfolders_into ( info, pbuf, &info->ubisoft_app_dirs, false );
                    }
                    break;
                }
                line = strtok ( nullptr, "\r\n" );
            }
            free ( text );
        }
    }
}

static void detect_epic ( SvLauncherInfo* info, const char* localappdata, const char* programdata )
{
    if ( localappdata[ 0 ] )
    {
        char epic_data[ SV_MAX_PATH ];
        sv_path_join ( epic_data, sizeof ( epic_data ), localappdata, "EpicGamesLauncher\\Saved\\Data" );
        char pat[ SV_MAX_PATH ];
        sv_path_join ( pat, sizeof ( pat ), epic_data, "*.dat" );
        wchar_t* wp = sv_utf8_to_wide ( pat );
        if ( wp )
        {
            WIN32_FIND_DATAW fd;
            HANDLE           h = FindFirstFileW ( wp, &fd );
            free ( wp );
            if ( h != INVALID_HANDLE_VALUE )
            {
                uint64_t best_ft = 0;
                do
                {
                    if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
                        continue;
                    char fname[ SV_MAX_NAME ];
                    sv_wide_to_utf8_buf ( fd.cFileName, fname, sizeof ( fname ) );
                    const char* base = fname;
                    if ( sv_strncasecmp ( base, "OC_", 3 ) == 0 )
                        base += 3;
                    const char* dot = strrchr ( base, '.' );
                    if ( !dot || dot == base )
                        continue;
                    size_t idlen  = (size_t) ( dot - base );
                    bool   hex_ok = idlen >= 16 && idlen < sizeof ( info->epic_uid );
                    for ( size_t i = 0; i < idlen && hex_ok; ++i )
                    {
                        if ( !isxdigit ( (unsigned char) base[ i ] ) )
                            hex_ok = false;
                    }
                    if ( !hex_ok )
                        continue;
                    ULARGE_INTEGER uli = {
                        .LowPart  = fd.ftLastWriteTime.dwLowDateTime,
                        .HighPart = fd.ftLastWriteTime.dwHighDateTime
                    };
                    if ( uli.QuadPart >= best_ft )
                    {
                        best_ft = uli.QuadPart;
                        memcpy ( info->epic_uid, base, idlen );
                        info->epic_uid[ idlen ] = '\0';
                    }
                }
                while ( FindNextFileW ( h, &fd ) );
                FindClose ( h );
            }
        }
    }

    if ( programdata[ 0 ] )
    {
        char man_path[ SV_MAX_PATH ];
        sv_path_join (
            man_path,
            sizeof ( man_path ),
            programdata,
            "Epic\\UnrealEngineLauncher\\LauncherInstalled.dat"
        );
        char* text = nullptr;
        if ( sv_read_entire_file ( man_path, &text, nullptr ) )
        {
            cJSON* root = cJSON_Parse ( text );
            free ( text );
            if ( root )
            {
                const cJSON* list = cJSON_GetObjectItemCaseSensitive ( root, "InstallationList" );
                const cJSON* item = nullptr;
                cJSON_ArrayForEach ( item, list )
                {
                    const cJSON* loc = cJSON_GetObjectItemCaseSensitive ( item, "InstallLocation" );
                    const cJSON* app = cJSON_GetObjectItemCaseSensitive ( item, "AppName" );
                    if ( cJSON_IsString ( loc ) && loc->valuestring && sv_dir_exists ( loc->valuestring ) )
                    {
                        add_platform_app_dir ( info, &info->epic_app_dirs, loc->valuestring, true );
                        sv_strlist_push_unique_ci (
                            &info->epic_app_names,
                            ( cJSON_IsString ( app ) && app->valuestring ) ? app->valuestring
                                                                           : sv_path_basename ( loc->valuestring )
                        );
                    }
                }
                cJSON_Delete ( root );
            }
        }

        // Also scan Epic Manifests\*.item for DisplayName & InstallLocation
        char items_dir[ SV_MAX_PATH ], pat[ SV_MAX_PATH ];
        sv_path_join ( items_dir, sizeof ( items_dir ), programdata, "Epic\\EpicGamesLauncher\\Data\\Manifests" );
        sv_path_join ( pat, sizeof ( pat ), items_dir, "*.item" );
        wchar_t* wp = sv_utf8_to_wide ( pat );
        if ( wp )
        {
            WIN32_FIND_DATAW fd;
            HANDLE           h = FindFirstFileW ( wp, &fd );
            free ( wp );
            if ( h != INVALID_HANDLE_VALUE )
            {
                do
                {
                    if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
                        continue;
                    char fn[ SV_MAX_NAME ], fp_item[ SV_MAX_PATH ];
                    sv_wide_to_utf8_buf ( fd.cFileName, fn, sizeof ( fn ) );
                    sv_path_join ( fp_item, sizeof ( fp_item ), items_dir, fn );
                    char* itxt = nullptr;
                    if ( sv_read_entire_file ( fp_item, &itxt, nullptr ) )
                    {
                        cJSON* j = cJSON_Parse ( itxt );
                        free ( itxt );
                        if ( j )
                        {
                            const cJSON* loc = cJSON_GetObjectItemCaseSensitive ( j, "InstallLocation" );
                            const cJSON* dn  = cJSON_GetObjectItemCaseSensitive ( j, "DisplayName" );
                            const cJSON* app = cJSON_GetObjectItemCaseSensitive ( j, "AppName" );
                            if ( cJSON_IsString ( loc ) && loc->valuestring && sv_dir_exists ( loc->valuestring ) )
                            {
                                add_platform_app_dir ( info, &info->epic_app_dirs, loc->valuestring, true );
                                if ( cJSON_IsString ( dn ) && dn->valuestring && dn->valuestring[ 0 ] )
                                {
                                    sv_strlist_push_unique_ci ( &info->epic_app_titles, dn->valuestring );
                                }
                                if ( cJSON_IsString ( app ) && app->valuestring && app->valuestring[ 0 ] )
                                {
                                    sv_strlist_push_unique_ci ( &info->epic_app_names, app->valuestring );
                                }
                            }
                            cJSON_Delete ( j );
                        }
                    }
                }
                while ( FindNextFileW ( h, &fd ) );
                FindClose ( h );
            }
        }
    }

    enum_fixed_drive_roots ( info, "Program Files\\Epic Games", "Epic Games", &info->epic_app_dirs, false );
}

static void detect_ea_gog_bnet_xbox_rstar (
    SvLauncherInfo* info,
    const char*     localappdata,
    const char*     appdata,
    const char*     programdata,
    const char*     userprofile
)
{
    // 1. EA App / Origin
    sv_reg_read_str_wow64 (
        "HKEY_LOCAL_MACHINE\\SOFTWARE\\Electronic Arts\\EA Desktop",
        "InstallLocation",
        true,
        info->ea_path,
        sizeof ( info->ea_path )
    );
    if ( localappdata[ 0 ] )
    {
        char ea_dir[ SV_MAX_PATH ], pat[ SV_MAX_PATH ];
        sv_path_join ( ea_dir, sizeof ( ea_dir ), localappdata, "Electronic Arts\\EA Desktop" );
        sv_path_join ( pat, sizeof ( pat ), ea_dir, "user_*.ini" );
        wchar_t* wp = sv_utf8_to_wide ( pat );
        if ( wp )
        {
            WIN32_FIND_DATAW fd;
            HANDLE           h = FindFirstFileW ( wp, &fd );
            free ( wp );
            if ( h != INVALID_HANDLE_VALUE )
            {
                do
                {
                    char fname[ SV_MAX_NAME ];
                    sv_wide_to_utf8_buf ( fd.cFileName, fname, sizeof ( fname ) );
                    if ( !info->ea_uid[ 0 ] && sv_strncasecmp ( fname, "user_", 5 ) == 0 )
                    {
                        const char* dot = strrchr ( fname + 5, '.' );
                        if ( dot && (size_t) ( dot - ( fname + 5 ) ) < sizeof ( info->ea_uid ) )
                        {
                            size_t len = (size_t) ( dot - ( fname + 5 ) );
                            memcpy ( info->ea_uid, fname + 5, len );
                            info->ea_uid[ len ] = '\0';
                        }
                    }
                    char ini_path[ SV_MAX_PATH ];
                    sv_path_join ( ini_path, sizeof ( ini_path ), ea_dir, fname );
                    char* text = nullptr;
                    if ( sv_read_entire_file ( ini_path, &text, nullptr ) )
                    {
                        char* line = strtok ( text, "\r\n" );
                        while ( line )
                        {
                            if ( sv_strncasecmp ( line, "user.downloadinplacedir=", 24 ) == 0 )
                            {
                                char dpath[ SV_MAX_PATH ];
                                sv_strlcpy ( dpath, line + 24, sizeof ( dpath ) );
                                sv_path_normalize_win ( dpath );
                                enum_subfolders_into ( info, dpath, &info->ea_app_dirs, false );
                            }
                            line = strtok ( nullptr, "\r\n" );
                        }
                        free ( text );
                    }
                }
                while ( FindNextFileW ( h, &fd ) );
                FindClose ( h );
            }
        }
    }
    static const char* const ea_keys[] = {
        "HKEY_LOCAL_MACHINE\\SOFTWARE\\EA Games",
        "HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\EA Games",
        "HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Origin Games",
    };
    for ( size_t k = 0; k < 3; ++k )
    {
        SvStrList subs;
        sv_strlist_init ( &subs );
        sv_reg_enum_subkeys ( ea_keys[ k ], &subs );
        for ( size_t i = 0; i < subs.count; ++i )
        {
            char sk[ SV_MAX_PATH ], idir[ SV_MAX_PATH ] = "";
            snprintf ( sk, sizeof ( sk ), "%s\\%s", ea_keys[ k ], subs.items[ i ] );
            if ( ( sv_reg_read_str_wow64 ( sk, "Install Dir", k > 0, idir, sizeof ( idir ) )
                     || sv_reg_read_str ( sk, "Install Dir", idir, sizeof ( idir ) ) )
                 && idir[ 0 ] )
            {
                add_platform_app_dir ( info, &info->ea_app_dirs, idir, true );
            }
        }
        sv_strlist_free ( &subs );
    }
    enum_fixed_drive_roots ( info, "Program Files\\EA Games", "EA Games", &info->ea_app_dirs, false );

    // 2. GOG Galaxy
    sv_reg_read_str (
        "HKEY_CURRENT_USER\\Software\\GOG.com\\Galaxy\\settings",
        "userId",
        info->gog_uid,
        sizeof ( info->gog_uid )
    );
    if ( programdata[ 0 ] )
    {
        char gog_cfg[ SV_MAX_PATH ];
        sv_path_join ( gog_cfg, sizeof ( gog_cfg ), programdata, "GOG.com\\Galaxy\\config.json" );
        char* text = nullptr;
        if ( sv_read_entire_file ( gog_cfg, &text, nullptr ) )
        {
            cJSON* root = cJSON_Parse ( text );
            free ( text );
            if ( root )
            {
                const cJSON* lp = cJSON_GetObjectItemCaseSensitive ( root, "libraryPath" );
                if ( cJSON_IsString ( lp ) && lp->valuestring )
                {
                    char pbuf[ SV_MAX_PATH ];
                    sv_strlcpy ( pbuf, lp->valuestring, sizeof ( pbuf ) );
                    sv_path_normalize_win ( pbuf );
                    enum_subfolders_into ( info, pbuf, &info->gog_app_dirs, false );
                }
                cJSON_Delete ( root );
            }
        }
    }
    {
        SvStrList gsubs;
        sv_strlist_init ( &gsubs );
        sv_reg_enum_subkeys ( "HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\GOG.com\\Games", &gsubs );
        for ( size_t i = 0; i < gsubs.count; ++i )
        {
            char sk[ SV_MAX_PATH ], idir[ SV_MAX_PATH ] = "";
            snprintf (
                sk,
                sizeof ( sk ),
                "HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\GOG.com\\Games\\%s",
                gsubs.items[ i ]
            );
            if ( sv_reg_read_str_wow64 ( sk, "path", true, idir, sizeof ( idir ) ) && idir[ 0 ] )
            {
                add_platform_app_dir ( info, &info->gog_app_dirs, idir, true );
            }
        }
        sv_strlist_free ( &gsubs );
    }

    // 3. Battle.net
    sv_reg_read_str_wow64 (
        "HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Battle.net",
        "InstallLocation",
        true,
        info->battlenet_path,
        sizeof ( info->battlenet_path )
    );
    if ( appdata[ 0 ] )
    {
        char bn_cfg[ SV_MAX_PATH ];
        sv_path_join ( bn_cfg, sizeof ( bn_cfg ), appdata, "Battle.net\\Battle.net.config" );
        char* text = nullptr;
        if ( sv_read_entire_file ( bn_cfg, &text, nullptr ) )
        {
            cJSON* root = cJSON_Parse ( text );
            free ( text );
            if ( root )
            {
                const cJSON* cl  = cJSON_GetObjectItemCaseSensitive ( root, "Client" );
                const cJSON* ins = cJSON_GetObjectItemCaseSensitive ( cl, "Install" );
                const cJSON* dp  = cJSON_GetObjectItemCaseSensitive ( ins, "DefaultInstallPath" );
                if ( cJSON_IsString ( dp ) && dp->valuestring )
                {
                    char pbuf[ SV_MAX_PATH ];
                    sv_strlcpy ( pbuf, dp->valuestring, sizeof ( pbuf ) );
                    sv_path_normalize_win ( pbuf );
                    if ( sv_dir_exists ( pbuf ) )
                        sv_strlist_push_unique_ci ( &info->install_roots, pbuf );
                }
                cJSON_Delete ( root );
            }
        }
    }

    // 4. Xbox / PC Game Pass / Microsoft Store
    if ( !sv_reg_read_str (
             "HKEY_CURRENT_USER\\Software\\Microsoft\\XboxLive",
             "Xuid",
             info->xbox_uid,
             sizeof ( info->xbox_uid )
         ) )
    {
        sv_reg_read_str (
            "HKEY_CURRENT_USER\\Software\\Microsoft\\XboxLive",
            "Gamertag",
            info->xbox_uid,
            sizeof ( info->xbox_uid )
        );
    }
    enum_fixed_drive_roots ( info, "XboxGames", "Program Files\\ModifiableWindowsApps", &info->xbox_app_dirs, true );
    {
        DWORD drives = GetLogicalDrives ();
        for ( int d = 2; d < 26; ++d )
        {
            if ( !( drives & ( 1u << d ) ) )
                continue;
            char root[ 8 ], groot[ SV_MAX_PATH ];
            snprintf ( root, sizeof ( root ), "%c:\\", 'A' + d );
            if ( GetDriveTypeA ( root ) != DRIVE_FIXED )
                continue;
            sv_path_join ( groot, sizeof ( groot ), root, ".GamingRoot" );
            char*  raw  = nullptr;
            size_t rlen = 0;
            if ( sv_read_entire_file ( groot, &raw, &rlen ) )
            {
                if ( rlen > 8 && memcmp ( raw, "RGBX", 4 ) == 0 )
                {
                    wchar_t wrel[ 260 ] = { 0 };
                    size_t  wchars      = ( rlen - 8 ) / 2;
                    if ( wchars > 259 )
                        wchars = 259;
                    memcpy ( wrel, raw + 8, wchars * sizeof ( wchar_t ) );
                    char rel[ SV_MAX_PATH ] = "";
                    sv_wide_to_utf8_buf ( wrel, rel, sizeof ( rel ) );
                    sv_path_normalize_win ( rel );
                    if ( rel[ 0 ] )
                    {
                        char full_xb[ SV_MAX_PATH ];
                        sv_path_join ( full_xb, sizeof ( full_xb ), root, rel );
                        enum_subfolders_into ( info, full_xb, &info->xbox_app_dirs, true );
                    }
                }
                free ( raw );
            }
        }
    }
    if ( localappdata[ 0 ] )
    {
        char pkgs[ SV_MAX_PATH ], pat[ SV_MAX_PATH ];
        sv_path_join ( pkgs, sizeof ( pkgs ), localappdata, "Packages" );
        sv_path_join ( pat, sizeof ( pat ), pkgs, "*" );
        wchar_t* wp = sv_utf8_to_wide ( pat );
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
                    char pkg[ SV_MAX_NAME ];
                    sv_wide_to_utf8_buf ( fd.cFileName, pkg, sizeof ( pkg ) );
                    if ( sv_strncasecmp ( pkg, "Microsoft.Windows.", 18 ) == 0
                         || sv_strncasecmp ( pkg, "Windows.", 8 ) == 0 )
                        continue;
                    char wgs[ SV_MAX_PATH ];
                    sv_path_join ( wgs, sizeof ( wgs ), pkgs, pkg );
                    size_t pl = strlen ( wgs );
                    snprintf ( wgs + pl, sizeof ( wgs ) - pl, "\\SystemAppData\\wgs" );
                    if ( sv_dir_exists ( wgs ) )
                    {
                        sv_strlist_push_unique_ci ( &info->xbox_packages, pkg );
                    }
                }
                while ( FindNextFileW ( h, &fd ) );
                FindClose ( h );
            }
        }
    }

    // 5. Rockstar Games Launcher / Social Club
    if ( userprofile[ 0 ] )
    {
        char rstar[ SV_MAX_PATH ];
        sv_path_join ( rstar, sizeof ( rstar ), userprofile, "Documents\\Rockstar Games\\Social Club\\Profiles" );
        find_latest_subdir_name ( rstar, info->rockstar_uid, sizeof ( info->rockstar_uid ) );
    }
    if ( !info->rockstar_uid[ 0 ] && localappdata[ 0 ] )
    {
        char rstar2[ SV_MAX_PATH ];
        sv_path_join ( rstar2, sizeof ( rstar2 ), localappdata, "Rockstar Games\\Launcher\\Profiles" );
        find_latest_subdir_name ( rstar2, info->rockstar_uid, sizeof ( info->rockstar_uid ) );
    }
    static const char* const rs_keys[] = {
        "HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Rockstar Games",
        "HKEY_LOCAL_MACHINE\\SOFTWARE\\Rockstar Games",
    };
    for ( size_t k = 0; k < 2; ++k )
    {
        SvStrList rsubs;
        sv_strlist_init ( &rsubs );
        sv_reg_enum_subkeys ( rs_keys[ k ], &rsubs );
        for ( size_t i = 0; i < rsubs.count; ++i )
        {
            if ( sv_strcasecmp ( rsubs.items[ i ], "Launcher" ) == 0
                 || sv_strcasecmp ( rsubs.items[ i ], "Social Club" ) == 0 )
                continue;
            char sk[ SV_MAX_PATH ], idir[ SV_MAX_PATH ] = "";
            snprintf ( sk, sizeof ( sk ), "%s\\%s", rs_keys[ k ], rsubs.items[ i ] );
            if ( ( sv_reg_read_str_wow64 ( sk, "InstallFolder", k == 0, idir, sizeof ( idir ) )
                     || sv_reg_read_str ( sk, "InstallFolder", idir, sizeof ( idir ) ) )
                 && idir[ 0 ] )
            {
                add_platform_app_dir ( info, &info->rockstar_app_dirs, idir, true );
            }
        }
        sv_strlist_free ( &rsubs );
    }
    enum_fixed_drive_roots ( info, "Program Files\\Rockstar Games", "Rockstar Games", &info->rockstar_app_dirs, false );
}

static void index_registered_installs ( SvLauncherInfo* info )
{
    const char* const roots[] = {
        "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
        "HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
        "HKEY_LOCAL_MACHINE\\Software\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall"
    };
    for ( size_t i = 0; i < sizeof ( roots ) / sizeof ( roots[ 0 ] ); ++i )
    {
        SvStrList keys;
        sv_strlist_init ( &keys );
        sv_reg_enum_subkeys ( roots[ i ], &keys );
        for ( size_t j = 0; j < keys.count; ++j )
        {
            char key[ SV_MAX_PATH ], path[ SV_MAX_PATH ], title[ SV_MAX_NAME ];
            sv_path_join ( key, sizeof ( key ), roots[ i ], keys.items[ j ] );
            if ( !sv_reg_read_str ( key, "InstallLocation", path, sizeof ( path ) )
                 || !sv_reg_read_str ( key, "DisplayName", title, sizeof ( title ) ) )
                continue;
            sv_path_normalize_win ( path );
            const char* name = strrchr ( path, '\\' );
            if ( !name || !name[ 1 ] || sv_strcasecmp ( name + 1, title )
                 || sv_strlist_contains_ci ( &info->installed_folders, title ) || !sv_dir_exists ( path ) )
                continue;
            sv_strlist_push ( &info->installed_folders, title );
            sv_strlist_push ( &info->installed_paths, path );
        }
        sv_strlist_free ( &keys );
    }
}

static bool is_skipped_library_container ( const char* name )
{
    if ( !name || !name[ 0 ] )
        return true;
    static const char* const containers[] = {
        "SteamLibrary",
        "EpicLibrary",
        "EaLibrary",
        "UplayLibrary",
        "RstarLibrary",
        "XboxLibrary",
        "saved",
    };
    for ( size_t i = 0; i < sizeof ( containers ) / sizeof ( containers[ 0 ] ); ++i )
    {
        if ( sv_strcasecmp ( name, containers[ i ] ) == 0 )
            return true;
    }
    return false;
}

static void add_install_root_clean ( SvLauncherInfo* info, const char* dir_in )
{
    if ( !info || !dir_in || !dir_in[ 0 ] )
        return;
    char norm[ SV_MAX_PATH ];
    sv_strlcpy ( norm, dir_in, sizeof ( norm ) );
    sv_path_normalize_win ( norm );
    size_t nl = strlen ( norm );
    while ( nl > 3 && norm[ nl - 1 ] == '\\' )
        norm[ --nl ] = '\0';
    if ( sv_dir_exists ( norm ) )
    {
        sv_strlist_push_unique_ci ( &info->install_roots, norm );
    }
}

static void detect_custom_games_library_roots ( SvLauncherInfo* info )
{
    // 1. Scan fixed drives for <Drive>:\GamesLibrary, <Drive>:\Games, <Drive>:\PC Games
    DWORD drives = GetLogicalDrives ();
    for ( int d = 2; d < 26; ++d )
    {
        if ( !( drives & ( 1u << d ) ) )
            continue;
        char root[ 8 ];
        snprintf ( root, sizeof ( root ), "%c:\\", 'A' + d );
        if ( GetDriveTypeA ( root ) != DRIVE_FIXED )
            continue;
        static const char* const custom_roots[] = { "GamesLibrary", "Games", "PC Games" };
        for ( size_t r = 0; r < sizeof ( custom_roots ) / sizeof ( custom_roots[ 0 ] ); ++r )
        {
            char cand[ SV_MAX_PATH ];
            sv_path_join ( cand, sizeof ( cand ), root, custom_roots[ r ] );
            add_install_root_clean ( info, cand );
        }
    }

    // 2. Whenever a detected library root's parent/ancestor folder is named GamesLibrary or Games
    // (e.g. E:\GamesLibrary\SteamLibrary\steamapps\common -> E:\GamesLibrary), add that ancestor too.
    size_t orig_count = info->install_roots.count;
    for ( size_t i = 0; i < orig_count; ++i )
    {
        char cur[ SV_MAX_PATH ];
        sv_strlcpy ( cur, info->install_roots.items[ i ], sizeof ( cur ) );
        for ( int step = 0; step < 6; ++step )
        {
            char parent[ SV_MAX_PATH ];
            sv_path_dirname ( parent, sizeof ( parent ), cur );
            if ( !parent[ 0 ] || strcmp ( parent, cur ) == 0 || strlen ( parent ) <= 3 )
                break;
            const char* bn = sv_path_basename ( parent );
            if ( sv_strcasecmp ( bn, "GamesLibrary" ) == 0 || sv_strcasecmp ( bn, "Games" ) == 0
                 || sv_strcasecmp ( bn, "PC Games" ) == 0 )
            {
                add_install_root_clean ( info, parent );
            }
            sv_strlcpy ( cur, parent, sizeof ( cur ) );
        }
    }
}

void sv_launcher_detect ( SvLauncherInfo* info )
{
    if ( !info )
        return;
    sv_launcher_free ( info );
    sv_launcher_init ( info );
    char skip[ 8 ] = "";
    if ( GetEnvironmentVariableA ( "GAMESAVER_SKIP_LAUNCHERS", skip, sizeof ( skip ) ) > 0 && skip[ 0 ] == '1' )
    {
        return;
    }

    char localappdata[ SV_MAX_PATH ], appdata[ SV_MAX_PATH ], programdata[ SV_MAX_PATH ], userprofile[ SV_MAX_PATH ];
    get_env_fallback ( "LOCALAPPDATA", "AppData\\Local", localappdata, sizeof ( localappdata ) );
    get_env_fallback ( "APPDATA", "AppData\\Roaming", appdata, sizeof ( appdata ) );
    get_env_fallback ( "PROGRAMDATA", nullptr, programdata, sizeof ( programdata ) );
    if ( !programdata[ 0 ] )
        sv_strlcpy ( programdata, "C:\\ProgramData", sizeof ( programdata ) );
    get_env_fallback ( "USERPROFILE", nullptr, userprofile, sizeof ( userprofile ) );

    if ( !sv_reg_read_str_wow64 (
             "HKEY_LOCAL_MACHINE\\SOFTWARE\\Valve\\Steam",
             "InstallPath",
             true,
             info->steam_path,
             sizeof ( info->steam_path )
         ) )
    {
        sv_reg_read_str (
            "HKEY_CURRENT_USER\\Software\\Valve\\Steam",
            "SteamPath",
            info->steam_path,
            sizeof ( info->steam_path )
        );
    }
    sv_path_normalize_win ( info->steam_path );
    parse_steam_loginusers ( info );
    parse_steam_libraries ( info );

    detect_ubisoft ( info, localappdata );
    detect_epic ( info, localappdata, programdata );
    detect_ea_gog_bnet_xbox_rstar ( info, localappdata, appdata, programdata, userprofile );
    detect_custom_games_library_roots ( info );

    // Pre-enumerate subdirectories of install_roots once (O(1) per game lookup later)
    for ( size_t i = 0; i < info->install_roots.count; ++i )
    {
        char pat[ SV_MAX_PATH ];
        sv_path_join ( pat, sizeof ( pat ), info->install_roots.items[ i ], "*" );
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
            if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
                continue;
            if ( !( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) )
                continue;
            char fname[ SV_MAX_NAME ], full[ SV_MAX_PATH ];
            sv_wide_to_utf8_buf ( fd.cFileName, fname, sizeof ( fname ) );
            if ( is_skipped_library_container ( fname ) )
                continue;
            sv_path_join ( full, sizeof ( full ), info->install_roots.items[ i ], fname );
            if ( !sv_strlist_contains_ci ( &info->installed_paths, full ) )
            {
                sv_strlist_push ( &info->installed_folders, fname );
                sv_strlist_push ( &info->installed_paths, full );
            }
        }
        while ( FindNextFileW ( h, &fd ) );
        FindClose ( h );
    }
    const SvStrList* plat_lists[ 6 ] = {
        &info->epic_app_dirs,
        &info->ea_app_dirs,
        &info->ubisoft_app_dirs,
        &info->rockstar_app_dirs,
        &info->xbox_app_dirs,
        &info->gog_app_dirs
    };
    for ( size_t pl = 0; pl < 6; ++pl )
    {
        const SvStrList* lst = plat_lists[ pl ];
        for ( size_t i = 0; i < lst->count; ++i )
        {
            const char* dir = lst->items[ i ];
            const char* bn  = sv_path_basename ( dir );
            char        parent[ SV_MAX_PATH ];
            if ( sv_strcasecmp ( bn, "Content" ) == 0 )
            {
                sv_path_dirname ( parent, sizeof ( parent ), dir );
                bn = sv_path_basename ( parent );
            }
            if ( bn[ 0 ] && !is_skipped_library_container ( bn )
                 && !sv_strlist_contains_ci ( &info->installed_paths, dir ) )
            {
                sv_strlist_push ( &info->installed_folders, bn );
                sv_strlist_push ( &info->installed_paths, dir );
            }
        }
    }
    index_registered_installs ( info );

    // Index each install once. A bulk scan can have thousands of game-relative templates.
    for ( size_t i = 0; i < info->installed_paths.count; ++i )
    {
        const char* dir = info->installed_paths.items[ i ];
        char        pattern[ SV_MAX_PATH ];
        sv_path_join ( pattern, sizeof ( pattern ), dir, "*" );
        wchar_t* wp = sv_utf8_to_wide ( pattern );
        if ( !wp )
            continue;
        WIN32_FIND_DATAW fd;
        HANDLE           h = FindFirstFileExW ( wp, FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, 0 );
        free ( wp );
        if ( h == INVALID_HANDLE_VALUE )
            continue;
        do
        {
            if ( !( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) || !wcscmp ( fd.cFileName, L"." )
                 || !wcscmp ( fd.cFileName, L".." ) )
                continue;
            char name[ SV_MAX_NAME ], full[ SV_MAX_PATH ];
            sv_wide_to_utf8_buf ( fd.cFileName, name, sizeof ( name ) );
            sv_path_join ( full, sizeof ( full ), dir, name );
            sv_strlist_push ( &info->install_subdirs, full );
        }
        while ( FindNextFileW ( h, &fd ) );
        FindClose ( h );
    }
}

static bool path_matches_list ( const SvStrList* list, const char* install_path )
{
    if ( !list || !install_path || !install_path[ 0 ] )
        return false;
    return sv_strlist_contains_ci ( list, install_path );
}

const char* sv_launcher_detect_platform (
    const SvLauncherInfo* info,
    const char*           install_path,
    const SvResolvedPath* paths,
    size_t                path_count,
    const char*           fallback_platform
)
{
    if ( fallback_platform && sv_strcasecmp ( fallback_platform, "Custom" ) == 0 )
        return "Custom";

    // 1. Authoritative save-store signatures
    for ( size_t i = 0; i < path_count && paths; ++i )
    {
        const char* rp = paths[ i ].resolved;
        if ( sv_strcasestr ( rp, "\\Packages\\" ) && sv_strcasestr ( rp, "\\SystemAppData\\wgs" ) )
            return "Xbox";
        if ( sv_strcasestr ( rp, "\\Ubisoft Game Launcher\\savegames\\" ) )
            return "Ubisoft";
    }

    // 2. Authoritative install-location signatures
    if ( install_path && install_path[ 0 ] )
    {
        if ( path_matches_list ( info ? &info->xbox_app_dirs : nullptr, install_path )
             || sv_strcasestr ( install_path, "\\XboxGames\\" )
             || sv_strcasestr ( install_path, "\\ModifiableWindowsApps\\" ) )
        {
            return "Xbox";
        }
        if ( path_matches_list ( info ? &info->epic_app_dirs : nullptr, install_path )
             || sv_strcasestr ( install_path, "\\Epic Games\\" ) )
        {
            return "Epic";
        }
        {
            char eg[ SV_MAX_PATH ];
            sv_path_join ( eg, sizeof ( eg ), install_path, ".egstore" );
            if ( sv_dir_exists ( eg ) )
                return "Epic";
        }
        if ( path_matches_list ( info ? &info->ubisoft_app_dirs : nullptr, install_path )
             || sv_strcasestr ( install_path, "\\Ubisoft Game Launcher\\games\\" ) )
        {
            return "Ubisoft";
        }
        {
            char up[ SV_MAX_PATH ];
            sv_path_join ( up, sizeof ( up ), install_path, "uplay_install.state" );
            if ( sv_file_exists ( up ) )
                return "Ubisoft";
        }
        if ( path_matches_list ( info ? &info->ea_app_dirs : nullptr, install_path )
             || sv_strcasestr ( install_path, "\\EA Games\\" ) || sv_strcasestr ( install_path, "\\Origin Games\\" ) )
        {
            return "EA";
        }
        if ( path_matches_list ( info ? &info->rockstar_app_dirs : nullptr, install_path )
             || sv_strcasestr ( install_path, "\\Rockstar Games\\" ) )
        {
            return "Rockstar";
        }
        if ( path_matches_list ( info ? &info->gog_app_dirs : nullptr, install_path )
             || sv_strcasestr ( install_path, "\\GOG Galaxy\\Games\\" ) )
        {
            return "GOG";
        }
        if ( path_matches_list ( info ? &info->steam_app_dirs : nullptr, install_path )
             || sv_strcasestr ( install_path, "\\steamapps\\common\\" ) )
        {
            return "Steam";
        }
    }

    // 3. Fallback to save path clues for launchers whose saves live cleanly in platform folders
    for ( size_t i = 0; i < path_count && paths; ++i )
    {
        const char* rp = paths[ i ].resolved;
        if ( sv_strcasestr ( rp, "\\Steam\\userdata\\" ) )
            return "Steam";
        if ( sv_strcasestr ( rp, "\\Rockstar Games\\" ) )
            return "Rockstar";
        if ( sv_strcasestr ( rp, "\\Electronic Arts\\" ) || sv_strcasestr ( rp, "\\EA Games\\" ) )
            return "EA";
        if ( sv_strcasestr ( rp, "\\Ubisoft" ) )
            return "Ubisoft";
        if ( info && info->epic_uid[ 0 ] && sv_strcasestr ( rp, info->epic_uid ) )
            return "Epic";
        if ( sv_strcasestr ( rp, "\\EpicGamesLauncher\\" ) )
            return "Epic";
    }

    return ( fallback_platform && fallback_platform[ 0 ] ) ? fallback_platform : "PC";
}

bool sv_launcher_find_install (
    const SvLauncherInfo* info,
    const char*           install_folder,
    const char*           steam_id,
    char*                 out_path,
    size_t                out_cap
)
{
    if ( !info || !out_path || out_cap == 0 )
        return false;
    out_path[ 0 ] = '\0';

    if ( steam_id && steam_id[ 0 ] )
    {
        for ( size_t i = 0; i < info->steam_app_ids.count && i < info->steam_app_dirs.count; ++i )
        {
            if ( strcmp ( info->steam_app_ids.items[ i ], steam_id ) == 0 )
            {
                sv_strlcpy ( out_path, info->steam_app_dirs.items[ i ], out_cap );
                return true;
            }
        }
    }

    if ( install_folder && install_folder[ 0 ] )
    {
        for ( size_t i = 0; i < info->installed_folders.count && i < info->installed_paths.count; ++i )
        {
            if ( sv_strcasecmp ( info->installed_folders.items[ i ], install_folder ) == 0 )
            {
                sv_strlcpy ( out_path, info->installed_paths.items[ i ], out_cap );
                return true;
            }
        }
        if ( info->installed_folders.count == 0 )
        {
            for ( size_t i = 0; i < info->install_roots.count; ++i )
            {
                char cand[ SV_MAX_PATH ];
                sv_path_join ( cand, sizeof ( cand ), info->install_roots.items[ i ], install_folder );
                if ( sv_dir_exists ( cand ) )
                {
                    sv_strlcpy ( out_path, cand, out_cap );
                    return true;
                }
            }
        }
    }
    return false;
}

static bool is_generic_game_subpath_seg1 ( const char* seg )
{
    static const char* const generic[] = {
        "save",
        "saves",
        "saved",
        "savedata",
        "data",
        "userdata",
        "profiles",
        "profile",
        "config",
        "settings",
        "binaries",
        "engine",
        "renpy",
        "game",
        "common",
        "steam",
        "win64",
        "x64",
        "bin",
        "mods",
        "logs",
        "cache",
        "dlc",
        "content",
        "user",
        "users",
        "local",
        "remote",
        "preferences",
    };
    for ( size_t i = 0; i < sizeof ( generic ) / sizeof ( generic[ 0 ] ); ++i )
    {
        if ( sv_strcasecmp ( seg, generic[ i ] ) == 0 )
            return true;
    }
    return false;
}

static bool extract_probe_seg1 ( const char* tpl, char* out_seg1, size_t cap )
{
    if ( !tpl || !out_seg1 || cap == 0 )
        return false;
    out_seg1[ 0 ] = '\0';
    const char* p = nullptr;
    if ( sv_strncasecmp ( tpl, "{{p|game}}", 10 ) == 0 )
        p = tpl + 10;
    else if ( sv_strncasecmp ( tpl, "<base>", 6 ) == 0 )
        p = tpl + 6;
    else if ( sv_strncasecmp ( tpl, "<game>", 6 ) == 0 )
        p = tpl + 6;
    else
        return false;

    if ( *p != '\\' && *p != '/' )
        return false;
    while ( *p == '\\' || *p == '/' )
        ++p;
    const char* slash = p;
    while ( *slash && *slash != '\\' && *slash != '/' )
        ++slash;
    // Require {{p|game}}\<seg1>\... so <seg1> is a subdirectory rather than a root filename
    if ( *slash != '\\' && *slash != '/' )
        return false;
    size_t len = (size_t) ( slash - p );
    if ( len < 3 || len >= cap )
        return false;
    for ( size_t i = 0; i < len; ++i )
    {
        char c = p[ i ];
        if ( c == '*' || c == '?' || c == '<' || c == '>' || c == '{' || c == '}' || c == ':' )
            return false;
    }
    memcpy ( out_seg1, p, len );
    out_seg1[ len ] = '\0';
    if ( is_generic_game_subpath_seg1 ( out_seg1 ) )
    {
        out_seg1[ 0 ] = '\0';
        return false;
    }
    return true;
}

bool sv_launcher_find_install_for_entry (
    const SvLauncherInfo* info,
    const char*           install_folder,
    const char*           steam_id,
    const SvStrList*      win_templates,
    char*                 out_path,
    size_t                out_cap
)
{
    if ( !info || !out_path || out_cap == 0 )
        return false;
    if ( sv_launcher_find_install ( info, install_folder, steam_id, out_path, out_cap ) )
        return true;
    if ( !win_templates || win_templates->count == 0 )
        return false;

    for ( size_t t = 0; t < win_templates->count; ++t )
    {
        char seg1[ SV_MAX_NAME ];
        if ( !extract_probe_seg1 ( win_templates->items[ t ], seg1, sizeof ( seg1 ) ) )
            continue;

        if ( info->install_subdirs.count )
        {
            for ( size_t i = 0; i < info->install_subdirs.count; ++i )
            {
                const char* subdir = info->install_subdirs.items[ i ];
                if ( !sv_strcasecmp ( sv_path_basename ( subdir ), seg1 ) && sv_dir_exists ( subdir ) )
                {
                    sv_path_dirname ( out_path, out_cap, subdir );
                    return true;
                }
            }
            continue;
        }

        for ( size_t i = 0; i < info->installed_paths.count; ++i )
        {
            const char* cand_dir = info->installed_paths.items[ i ];
            if ( !cand_dir || !cand_dir[ 0 ] )
                continue;
            char probe[ SV_MAX_PATH ];
            sv_path_join ( probe, sizeof ( probe ), cand_dir, seg1 );
            if ( sv_dir_exists ( probe ) && sv_dir_exists ( cand_dir ) )
            {
                sv_strlcpy ( out_path, cand_dir, out_cap );
                return true;
            }
        }

        // Fallback when install_roots was populated manually (e.g. unit tests) without pre-enumerating installed_paths
        for ( size_t r = 0; r < info->install_roots.count; ++r )
        {
            const char* root_dir = info->install_roots.items[ r ];
            if ( !root_dir || !sv_dir_exists ( root_dir ) )
                continue;
            char pat[ SV_MAX_PATH ];
            sv_path_join ( pat, sizeof ( pat ), root_dir, "*" );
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
                if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
                    continue;
                if ( !( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) )
                    continue;
                char fname[ SV_MAX_NAME ], full[ SV_MAX_PATH ], probe[ SV_MAX_PATH ];
                sv_wide_to_utf8_buf ( fd.cFileName, fname, sizeof ( fname ) );
                if ( is_skipped_library_container ( fname ) )
                    continue;
                sv_path_join ( full, sizeof ( full ), root_dir, fname );
                sv_path_join ( probe, sizeof ( probe ), full, seg1 );
                if ( sv_dir_exists ( probe ) )
                {
                    sv_strlcpy ( out_path, full, out_cap );
                    found = true;
                    break;
                }
            }
            while ( FindNextFileW ( h, &fd ) );
            FindClose ( h );
            if ( found )
                return true;
        }
    }
    return false;
}

bool sv_is_ignored_helper_exe ( const char* exe_name )
{
    if ( !exe_name || !exe_name[ 0 ] )
        return false;
    const char* bn = sv_path_basename ( exe_name );
    if ( sv_strcasecmp ( bn, "BugSplatt.exe" ) == 0 )
        return false; // Bug Splatt is a game. The BugSplat crash reporter has only one trailing t.
    static const char* const ignored[] = {
        "unins000.exe",
        "uninstall.exe",
        "unitycrashhandler",
        "crashpad_handler",
        "crashreport",
        "crs-handler",
        "crs-uploader",
        "crashhandler",
        "crashsender",
        "bugsplat",
        "ueprereqsetup",
        "vc_redist",
        "dxsetup",
        "dotnetfx",
        "easyanticheat",
        "eaanticheat",
        "battleye",
        "bedaisy",
        "gamelaunchhelper.exe",
        "start_protected_game.exe",
        "dowser.exe",
        "launcher.exe",
        // Generic runtime binaries: many games bundle or launch a stock interpreter
        // (Ren'Py ships/launches python.exe), and other programs on the machine run
        // the same filename. Matching them by basename creates false "game started"
        // detections and bogus install-directory learning.
        "python.exe",
        "pythonw.exe",
        "node.exe",
    };
    for ( size_t i = 0; i < sizeof ( ignored ) / sizeof ( ignored[ 0 ] ); ++i )
    {
        if ( sv_strcasestr ( bn, ignored[ i ] ) != nullptr )
            return true;
    }
    return false;
}

static bool is_skipped_exe_scan_subdir ( const char* name )
{
    static const char* const skip[] = {
        "Engine",
        "_CommonRedist",
        "DirectX",
        "Redist",
        "Installers",
        "CrashReportClient",
        "EasyAntiCheat",
        "BattlEye",
    };
    for ( size_t i = 0; i < sizeof ( skip ) / sizeof ( skip[ 0 ] ); ++i )
    {
        if ( sv_strcasecmp ( name, skip[ i ] ) == 0 )
            return true;
    }
    return false;
}

static void scan_exes_depth ( const char* dir, int depth, SvStrList* out_exes )
{
    if ( depth > 3 || out_exes->count >= 24 )
        return;
    char pat[ SV_MAX_PATH ];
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
        if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
            continue;
        char name[ SV_MAX_NAME ];
        sv_wide_to_utf8_buf ( fd.cFileName, name, sizeof ( name ) );
        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
        {
            if ( depth < 3 && !is_skipped_exe_scan_subdir ( name ) )
            {
                char sub[ SV_MAX_PATH ];
                sv_path_join ( sub, sizeof ( sub ), dir, name );
                scan_exes_depth ( sub, depth + 1, out_exes );
            }
        }
        else
        {
            size_t len = strlen ( name );
            if ( len > 4 && sv_strcasecmp ( name + len - 4, ".exe" ) == 0 && !sv_is_ignored_helper_exe ( name ) )
            {
                sv_strlist_push_unique_ci ( out_exes, name );
            }
        }
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );
}

void sv_discover_game_exes ( const char* install_dir, SvStrList* out_exes )
{
    if ( !install_dir || !install_dir[ 0 ] || !out_exes || !sv_dir_exists ( install_dir ) )
        return;
    scan_exes_depth ( install_dir, 0, out_exes );
}
