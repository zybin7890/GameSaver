#include "sv_launcher.h"

#include "cJSON.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

void sv_launcher_init ( SvLauncherInfo* info )
{
    if ( !info )
        return;
    memset ( info, 0, sizeof ( *info ) );
    sv_strlist_init ( &info->steam_roots );
    sv_strlist_init ( &info->steam_lib_roots );
    sv_strlist_init ( &info->install_roots );
    sv_strlist_init ( &info->installed_folders );
    sv_strlist_init ( &info->installed_paths );
    sv_strlist_init ( &info->steam_app_ids );
    sv_strlist_init ( &info->steam_app_names );
    sv_strlist_init ( &info->steam_app_dirs );
    sv_strlist_init ( &info->steam_app_compat );
    sv_strlist_init ( &info->wine_prefixes );
    sv_strlist_init ( &info->wine_prefix_srcs );
    sv_strlist_init ( &info->ext_ids );
    sv_strlist_init ( &info->ext_names );
    sv_strlist_init ( &info->ext_dirs );
    sv_strlist_init ( &info->ext_prefixes );
    sv_strlist_init ( &info->ext_srcs );
}

void sv_launcher_free ( SvLauncherInfo* info )
{
    if ( !info )
        return;
    sv_strlist_free ( &info->steam_roots );
    sv_strlist_free ( &info->steam_lib_roots );
    sv_strlist_free ( &info->install_roots );
    sv_strlist_free ( &info->installed_folders );
    sv_strlist_free ( &info->installed_paths );
    sv_strlist_free ( &info->steam_app_ids );
    sv_strlist_free ( &info->steam_app_names );
    sv_strlist_free ( &info->steam_app_dirs );
    sv_strlist_free ( &info->steam_app_compat );
    sv_strlist_free ( &info->wine_prefixes );
    sv_strlist_free ( &info->wine_prefix_srcs );
    sv_strlist_free ( &info->ext_ids );
    sv_strlist_free ( &info->ext_names );
    sv_strlist_free ( &info->ext_dirs );
    sv_strlist_free ( &info->ext_prefixes );
    sv_strlist_free ( &info->ext_srcs );
}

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

static void parse_steam_loginusers ( SvLauncherInfo* info, const char* steam_root )
{
    if ( !steam_root || !steam_root[ 0 ] )
        return;
    char vdf_path[ SV_MAX_PATH ];
    sv_path_join ( vdf_path, sizeof ( vdf_path ), steam_root, "config/loginusers.vdf" );
    char* text = nullptr;
    if ( !sv_read_entire_file ( vdf_path, &text, nullptr ) )
        return;

    const char* p = text;
    char        tok[ 512 ];
    bool        quoted          = false;
    int         depth           = 0;
    char        curr_id64[ 32 ] = "", curr_acct[ 128 ] = "", curr_pers[ 128 ] = "";
    int         curr_auto       = 0;
    uint64_t    curr_ts         = 0;
    char        best_id64[ 32 ] = "", best_acct[ 128 ] = "", best_pers[ 128 ] = "";
    uint64_t    best_ts            = 0;
    bool        found_auto         = false;
    char        pending_key[ 256 ] = "";
    bool        have_key           = false;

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

static void add_install_root_and_enumerate ( SvLauncherInfo* info, const char* root )
{
    if ( !root || !root[ 0 ] || !sv_dir_exists ( root ) )
        return;
    if ( sv_strlist_contains_ci ( &info->install_roots, root ) )
        return;
    sv_strlist_push ( &info->install_roots, root );

    DIR* d = opendir ( root );
    if ( !d )
        return;
    struct dirent* ent;
    while ( ( ent = readdir ( d ) ) != nullptr )
    {
        if ( strcmp ( ent->d_name, "." ) == 0 || strcmp ( ent->d_name, ".." ) == 0 )
            continue;
        char full[ SV_MAX_PATH ];
        sv_path_join ( full, sizeof ( full ), root, ent->d_name );
        if ( !sv_dir_exists ( full ) )
            continue;
        sv_strlist_push ( &info->installed_folders, ent->d_name );
        sv_strlist_push ( &info->installed_paths, full );
    }
    closedir ( d );
}

static void scan_steam_manifests ( SvLauncherInfo* info, const char* steamapps_dir )
{
    DIR* d = opendir ( steamapps_dir );
    if ( !d )
        return;
    struct dirent* ent;
    while ( ( ent = readdir ( d ) ) != nullptr )
    {
        if ( strncmp ( ent->d_name, "appmanifest_", 12 ) != 0 )
            continue;
        size_t len = strlen ( ent->d_name );
        if ( len < 16 || strcmp ( ent->d_name + len - 4, ".acf" ) != 0 )
            continue;

        char acf_path[ SV_MAX_PATH ];
        sv_path_join ( acf_path, sizeof ( acf_path ), steamapps_dir, ent->d_name );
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
            char common_dir[ SV_MAX_PATH ], game_dir[ SV_MAX_PATH ], compat_pfx[ SV_MAX_PATH ] = "";
            sv_path_join ( common_dir, sizeof ( common_dir ), steamapps_dir, "common" );
            sv_path_join ( game_dir, sizeof ( game_dir ), common_dir, installdir );
            char compat_cand[ SV_MAX_PATH * 2 ];
            snprintf ( compat_cand, sizeof ( compat_cand ), "%s/compatdata/%s/pfx", steamapps_dir, appid );
            if ( sv_dir_exists ( compat_cand ) )
                sv_strlcpy ( compat_pfx, compat_cand, sizeof ( compat_pfx ) );

            if ( sv_dir_exists ( game_dir ) || compat_pfx[ 0 ] )
            {
                if ( !sv_strlist_contains_ci ( &info->steam_app_ids, appid ) )
                {
                    sv_strlist_push ( &info->steam_app_ids, appid );
                    sv_strlist_push ( &info->steam_app_names, name[ 0 ] ? name : installdir );
                    sv_strlist_push ( &info->steam_app_dirs, game_dir );
                    sv_strlist_push ( &info->steam_app_compat, compat_pfx );
                }
            }
        }
    }
    closedir ( d );
}

static void add_steam_library_root ( SvLauncherInfo* info, const char* lib_root )
{
    if ( !lib_root || !lib_root[ 0 ] || !sv_dir_exists ( lib_root ) )
        return;
    char norm[ SV_MAX_PATH ];
    sv_strlcpy ( norm, lib_root, sizeof ( norm ) );
    sv_path_normalize ( norm );
    if ( sv_strlist_contains_ci ( &info->steam_lib_roots, norm ) )
        return;

    char sa[ SV_MAX_PATH ], common[ SV_MAX_PATH ];
    sv_path_join ( sa, sizeof ( sa ), norm, "steamapps" );
    if ( !sv_dir_exists ( sa ) )
        return;

    sv_strlist_push ( &info->steam_lib_roots, norm );
    sv_path_join ( common, sizeof ( common ), sa, "common" );
    add_install_root_and_enumerate ( info, common );
    scan_steam_manifests ( info, sa );
}

static void parse_libraryfolders_vdf ( SvLauncherInfo* info, const char* vdf_path )
{
    char* text = nullptr;
    if ( !sv_read_entire_file ( vdf_path, &text, nullptr ) )
        return;
    const char* p = text;
    char        tok[ 512 ], key[ 256 ] = "";
    bool        quoted = false, have_key = false;
    while ( next_vdf_token ( &p, tok, sizeof ( tok ), &quoted ) )
    {
        if ( !quoted && ( strcmp ( tok, "{" ) == 0 || strcmp ( tok, "}" ) == 0 ) )
        {
            have_key = false;
            continue;
        }
        if ( !have_key )
        {
            sv_strlcpy ( key, tok, sizeof ( key ) );
            have_key = true;
        }
        else
        {
            if ( sv_strcasecmp ( key, "path" ) == 0 && tok[ 0 ] )
            {
                add_steam_library_root ( info, tok );
            }
            else if ( isdigit ( (unsigned char) key[ 0 ] ) && tok[ 0 ] == '/' )
            {
                add_steam_library_root ( info, tok );
            }
            have_key = false;
        }
    }
    free ( text );
}

static void add_steam_root ( SvLauncherInfo* info, const char* cand )
{
    if ( !cand || !cand[ 0 ] || !sv_dir_exists ( cand ) )
        return;
    char  resolved[ SV_MAX_PATH ];
    char* rp = realpath ( cand, nullptr );
    if ( rp )
    {
        sv_strlcpy ( resolved, rp, sizeof ( resolved ) );
        free ( rp );
    }
    else
    {
        sv_strlcpy ( resolved, cand, sizeof ( resolved ) );
    }
    sv_path_normalize ( resolved );
    if ( sv_strlist_contains_ci ( &info->steam_roots, resolved ) )
        return;
    sv_strlist_push ( &info->steam_roots, resolved );

    if ( !info->steam_path[ 0 ] )
        sv_strlcpy ( info->steam_path, resolved, sizeof ( info->steam_path ) );
    if ( !info->steam_account_id[ 0 ] )
        parse_steam_loginusers ( info, resolved );

    add_steam_library_root ( info, resolved );
    char lf1[ SV_MAX_PATH ], lf2[ SV_MAX_PATH ];
    sv_path_join ( lf1, sizeof ( lf1 ), resolved, "steamapps/libraryfolders.vdf" );
    sv_path_join ( lf2, sizeof ( lf2 ), resolved, "config/libraryfolders.vdf" );
    if ( sv_file_exists ( lf1 ) )
        parse_libraryfolders_vdf ( info, lf1 );
    if ( sv_file_exists ( lf2 ) )
        parse_libraryfolders_vdf ( info, lf2 );
}

static void detect_steam_uid_from_userdata ( SvLauncherInfo* info )
{
    if ( info->steam_account_id[ 0 ] || !info->steam_path[ 0 ] )
        return;
    char ud[ SV_MAX_PATH ];
    sv_path_join ( ud, sizeof ( ud ), info->steam_path, "userdata" );
    DIR* d = opendir ( ud );
    if ( !d )
        return;
    struct dirent* ent;
    while ( ( ent = readdir ( d ) ) != nullptr )
    {
        if ( ent->d_name[ 0 ] == '.' || strcmp ( ent->d_name, "0" ) == 0 )
            continue;
        bool digits = true;
        for ( const char* p = ent->d_name; *p; ++p )
        {
            if ( !isdigit ( (unsigned char) *p ) )
            {
                digits = false;
                break;
            }
        }
        if ( digits )
        {
            char sub[ SV_MAX_PATH ];
            sv_path_join ( sub, sizeof ( sub ), ud, ent->d_name );
            if ( sv_dir_exists ( sub ) )
            {
                sv_strlcpy ( info->steam_account_id, ent->d_name, sizeof ( info->steam_account_id ) );
                break;
            }
        }
    }
    closedir ( d );
}

// ---------------------------------------------------------------------------
// Non-Steam launchers: Heroic (GOG / Epic-Legendary / Amazon-Nile / sideload),
// Lutris, Bottles and the default Wine prefix.
// ---------------------------------------------------------------------------

bool sv_wine_prefix_user ( const char* pfx, char* out, size_t cap )
{
    if ( out && cap )
        sv_strlcpy ( out, "steamuser", cap );
    if ( !pfx || !pfx[ 0 ] || !out || cap == 0 )
        return false;
    char users[ SV_MAX_PATH ], cand[ SV_MAX_PATH ];
    sv_path_join ( users, sizeof ( users ), pfx, "drive_c/users" );
    if ( !sv_dir_exists ( users ) )
        return false;
    sv_path_join ( cand, sizeof ( cand ), users, "steamuser" );
    if ( sv_dir_exists ( cand ) )
        return true;
    const char* env_user = getenv ( "USER" );
    if ( env_user && env_user[ 0 ] )
    {
        sv_path_join ( cand, sizeof ( cand ), users, env_user );
        if ( sv_dir_exists ( cand ) )
        {
            sv_strlcpy ( out, env_user, cap );
            return true;
        }
    }
    DIR* d = opendir ( users );
    if ( !d )
        return false;
    bool           found = false;
    struct dirent* ent;
    while ( !found && ( ent = readdir ( d ) ) != nullptr )
    {
        const char* n = ent->d_name;
        if ( n[ 0 ] == '.' || sv_strcasecmp ( n, "Public" ) == 0 || sv_strcasecmp ( n, "All Users" ) == 0
             || sv_strcasecmp ( n, "Default" ) == 0 || sv_strcasecmp ( n, "Default User" ) == 0 )
            continue;
        sv_path_join ( cand, sizeof ( cand ), users, n );
        if ( sv_dir_exists ( cand ) )
        {
            sv_strlcpy ( out, n, cap );
            found = true;
        }
    }
    closedir ( d );
    return found;
}

// Accepts either a prefix root (contains drive_c) or a Proton compat dir (contains pfx/drive_c).
static bool normalize_wine_prefix ( const char* path, char* out, size_t cap )
{
    if ( !path || !path[ 0 ] )
        return false;
    char cand[ SV_MAX_PATH ], dc[ SV_MAX_PATH ];
    sv_strlcpy ( cand, path, sizeof ( cand ) );
    sv_path_normalize ( cand );
    sv_path_join ( dc, sizeof ( dc ), cand, "drive_c" );
    if ( sv_dir_exists ( dc ) )
    {
        sv_strlcpy ( out, cand, cap );
        return true;
    }
    char pfx[ SV_MAX_PATH ];
    sv_path_join ( pfx, sizeof ( pfx ), cand, "pfx" );
    sv_path_join ( dc, sizeof ( dc ), pfx, "drive_c" );
    if ( sv_dir_exists ( dc ) )
    {
        sv_strlcpy ( out, pfx, cap );
        return true;
    }
    return false;
}

static void add_wine_prefix ( SvLauncherInfo* info, const char* path, const char* src )
{
    char pfx[ SV_MAX_PATH ];
    if ( !normalize_wine_prefix ( path, pfx, sizeof ( pfx ) ) )
        return;
    if ( sv_strlist_contains_ci ( &info->wine_prefixes, pfx ) )
        return;
    sv_strlist_push ( &info->wine_prefixes, pfx );
    sv_strlist_push ( &info->wine_prefix_srcs, src );
}

static int find_ext_index ( const SvLauncherInfo* info, const char* src, const char* id )
{
    for ( size_t i = 0; i < info->ext_ids.count; ++i )
    {
        if ( strcmp ( info->ext_srcs.items[ i ], src ) == 0 && strcmp ( info->ext_ids.items[ i ], id ) == 0 )
            return (int) i;
    }
    return -1;
}

static void set_list_item ( SvStrList* l, size_t idx, const char* v )
{
    if ( idx >= l->count )
        return;
    char* dup = strdup ( v ? v : "" );
    if ( !dup )
        return;
    free ( l->items[ idx ] );
    l->items[ idx ] = dup;
}

static int add_ext_game (
    SvLauncherInfo* info,
    const char*     src,
    const char*     id,
    const char*     name,
    const char*     dir,
    const char*     prefix
)
{
    if ( !id || !id[ 0 ] )
        return -1;
    int  existing            = find_ext_index ( info, src, id );
    char ndir[ SV_MAX_PATH ] = "", npfx[ SV_MAX_PATH ] = "";
    if ( dir && dir[ 0 ] == '/' )
    {
        sv_strlcpy ( ndir, dir, sizeof ( ndir ) );
        sv_path_normalize ( ndir );
    }
    if ( prefix && prefix[ 0 ] && !normalize_wine_prefix ( prefix, npfx, sizeof ( npfx ) ) )
        npfx[ 0 ] = '\0';
    if ( npfx[ 0 ] )
        add_wine_prefix ( info, npfx, src );

    if ( existing >= 0 )
    {
        if ( ndir[ 0 ] && !info->ext_dirs.items[ existing ][ 0 ] )
            set_list_item ( &info->ext_dirs, (size_t) existing, ndir );
        if ( npfx[ 0 ] )
            set_list_item ( &info->ext_prefixes, (size_t) existing, npfx );
        if ( name && name[ 0 ] && strcmp ( info->ext_names.items[ existing ], info->ext_ids.items[ existing ] ) == 0 )
        {
            set_list_item ( &info->ext_names, (size_t) existing, name );
        }
        return existing;
    }
    sv_strlist_push ( &info->ext_ids, id );
    sv_strlist_push ( &info->ext_names, ( name && name[ 0 ] ) ? name : id );
    sv_strlist_push ( &info->ext_dirs, ndir );
    sv_strlist_push ( &info->ext_prefixes, npfx );
    sv_strlist_push ( &info->ext_srcs, src );

    if ( ndir[ 0 ] && sv_dir_exists ( ndir ) && !sv_strlist_contains_ci ( &info->installed_paths, ndir ) )
    {
        sv_strlist_push ( &info->installed_folders, sv_path_basename ( ndir ) );
        sv_strlist_push ( &info->installed_paths, ndir );
    }
    return (int) info->ext_ids.count - 1;
}

static cJSON* load_json_file ( const char* path )
{
    char* text = nullptr;
    if ( !sv_file_exists ( path ) || !sv_read_entire_file ( path, &text, nullptr ) )
        return nullptr;
    cJSON* j = sv_json_parse ( text, 0 );
    free ( text );
    return j;
}

static const char* json_str ( const cJSON* obj, const char* key )
{
    const cJSON* v = cJSON_IsObject ( obj ) ? cJSON_GetObjectItemCaseSensitive ( obj, key ) : nullptr;
    return ( cJSON_IsString ( v ) && v->valuestring ) ? v->valuestring : "";
}

static void heroic_load_titles ( const char* root, SvStrList* ids, SvStrList* titles )
{
    static const struct
    {
        const char* file;
        const char* array_key;
    } srcs[] = {
        { "store_cache/gog_library.json", "games" },
        { "store_cache/legendary_library.json", "library" },
        { "store_cache/nile_library.json", "library" },
    };
    for ( size_t k = 0; k < sizeof ( srcs ) / sizeof ( srcs[ 0 ] ); ++k )
    {
        char p[ SV_MAX_PATH ];
        sv_path_join ( p, sizeof ( p ), root, srcs[ k ].file );
        cJSON* j = load_json_file ( p );
        if ( !j )
            continue;
        const cJSON* arr = cJSON_GetObjectItemCaseSensitive ( j, srcs[ k ].array_key );
        const cJSON* g;
        cJSON_ArrayForEach ( g, arr )
        {
            const char* id    = json_str ( g, "app_name" );
            const char* title = json_str ( g, "title" );
            if ( id[ 0 ] && title[ 0 ] )
            {
                sv_strlist_push ( ids, id );
                sv_strlist_push ( titles, title );
            }
        }
        cJSON_Delete ( j );
    }
}

static const char* heroic_title_for ( const SvStrList* ids, const SvStrList* titles, const char* id )
{
    for ( size_t i = 0; i < ids->count; ++i )
    {
        if ( strcmp ( ids->items[ i ], id ) == 0 )
            return titles->items[ i ];
    }
    return nullptr;
}

static void heroic_add_installed (
    SvLauncherInfo*  info,
    const SvStrList* tid,
    const SvStrList* ttl,
    const char*      id,
    const char*      title,
    const char*      dir
)
{
    if ( !id[ 0 ] )
        return;
    const char* t                       = ( title && title[ 0 ] ) ? title : heroic_title_for ( tid, ttl, id );
    char        fallback[ SV_MAX_NAME ] = "";
    if ( !t && dir && dir[ 0 ] )
    {
        sv_strlcpy ( fallback, sv_path_basename ( dir ), sizeof ( fallback ) );
        t = fallback;
    }
    add_ext_game ( info, "Heroic", id, t ? t : id, dir, nullptr );
}

static void scan_heroic_root ( SvLauncherInfo* info, const char* root )
{
    if ( !sv_dir_exists ( root ) )
        return;
    SvStrList tid, ttl;
    sv_strlist_init ( &tid );
    sv_strlist_init ( &ttl );
    heroic_load_titles ( root, &tid, &ttl );

    char         p[ SV_MAX_PATH ];
    cJSON*       j;
    const cJSON* g;

    // GOG
    sv_path_join ( p, sizeof ( p ), root, "gog_store/installed.json" );
    if ( ( j = load_json_file ( p ) ) != nullptr )
    {
        const cJSON* arr = cJSON_GetObjectItemCaseSensitive ( j, "installed" );
        cJSON_ArrayForEach ( g, arr )
        {
            heroic_add_installed (
                info,
                &tid,
                &ttl,
                json_str ( g, "appName" ),
                json_str ( g, "title" ),
                json_str ( g, "install_path" )
            );
        }
        cJSON_Delete ( j );
    }
    // Epic (Legendary): object keyed by app name
    sv_path_join ( p, sizeof ( p ), root, "legendaryConfig/legendary/installed.json" );
    if ( ( j = load_json_file ( p ) ) != nullptr )
    {
        cJSON_ArrayForEach ( g, j )
        {
            const char* id = json_str ( g, "app_name" );
            heroic_add_installed (
                info,
                &tid,
                &ttl,
                id[ 0 ] ? id : ( g->string ? g->string : "" ),
                json_str ( g, "title" ),
                json_str ( g, "install_path" )
            );
        }
        cJSON_Delete ( j );
    }
    // Amazon (Nile)
    sv_path_join ( p, sizeof ( p ), root, "nile_config/nile/installed.json" );
    if ( ( j = load_json_file ( p ) ) != nullptr )
    {
        cJSON_ArrayForEach ( g, j )
        {
            heroic_add_installed ( info, &tid, &ttl, json_str ( g, "id" ), "", json_str ( g, "path" ) );
        }
        cJSON_Delete ( j );
    }
    // Sideloaded apps
    sv_path_join ( p, sizeof ( p ), root, "sideload_apps/library.json" );
    if ( ( j = load_json_file ( p ) ) != nullptr )
    {
        const cJSON* arr = cJSON_GetObjectItemCaseSensitive ( j, "games" );
        cJSON_ArrayForEach ( g, arr )
        {
            const cJSON* inst = cJSON_GetObjectItemCaseSensitive ( g, "install" );
            const char*  dir  = json_str ( inst, "install_path" );
            if ( !dir[ 0 ] )
                dir = json_str ( g, "folder_name" );
            heroic_add_installed ( info, &tid, &ttl, json_str ( g, "app_name" ), json_str ( g, "title" ), dir );
        }
        cJSON_Delete ( j );
    }

    // Default Wine prefix from Heroic config.json (if present)
    sv_path_join ( p, sizeof ( p ), root, "config.json" );
    if ( ( j = load_json_file ( p ) ) != nullptr )
    {
        const cJSON* def_s  = cJSON_GetObjectItemCaseSensitive ( j, "defaultSettings" );
        const char*  def_wp = json_str ( def_s, "defaultWinePrefix" );
        if ( def_wp[ 0 ] )
            add_wine_prefix ( info, def_wp, "Heroic" );
        cJSON_Delete ( j );
    }

    // Per-game configs: Wine / Proton prefixes.
    char cfg_dir[ SV_MAX_PATH ];
    sv_path_join ( cfg_dir, sizeof ( cfg_dir ), root, "GamesConfig" );
    DIR* d = opendir ( cfg_dir );
    if ( d )
    {
        struct dirent* ent;
        while ( ( ent = readdir ( d ) ) != nullptr )
        {
            size_t len = strlen ( ent->d_name );
            if ( len < 6 || strcmp ( ent->d_name + len - 5, ".json" ) != 0 )
                continue;
            char app[ SV_MAX_NAME ];
            sv_strlcpy ( app, ent->d_name, sizeof ( app ) );
            app[ strlen ( app ) - 5 ] = '\0';
            char cp[ SV_MAX_PATH ];
            sv_path_join ( cp, sizeof ( cp ), cfg_dir, ent->d_name );
            cJSON* cj = load_json_file ( cp );
            if ( !cj )
                continue;
            const cJSON* game = cJSON_GetObjectItemCaseSensitive ( cj, app );
            const char*  wp   = json_str ( game, "winePrefix" );
            if ( !wp[ 0 ] )
                wp = json_str ( cj, "winePrefix" );
            if ( wp[ 0 ] )
            {
                const char* t = heroic_title_for ( &tid, &ttl, app );
                add_ext_game ( info, "Heroic", app, t ? t : app, nullptr, wp );
            }
            cJSON_Delete ( cj );
        }
        closedir ( d );
    }
    sv_strlist_free ( &tid );
    sv_strlist_free ( &ttl );
}

// Minimal "key: value" YAML line reader (enough for Lutris game configs and Bottles bottle.yml).
static bool yml_line ( const char* line, int* indent, char* key, size_t kcap, char* val, size_t vcap )
{
    const char* p   = line;
    int         ind = 0;
    while ( *p == ' ' )
    {
        ++ind;
        ++p;
    }
    if ( *p == '\0' || *p == '#' || *p == '\r' || *p == '\n' )
        return false;
    if ( *p == '-' )
    {
        ++p;
        ind += 2;
        while ( *p == ' ' )
            ++p;
    }
    const char* colon = strchr ( p, ':' );
    if ( !colon )
        return false;
    size_t kl = (size_t) ( colon - p );
    while ( kl > 0 && ( p[ kl - 1 ] == ' ' || p[ kl - 1 ] == '\t' ) )
        --kl;
    if ( kl == 0 || kl >= kcap )
        return false;
    memcpy ( key, p, kl );
    key[ kl ] = '\0';
    if ( key[ 0 ] == '"' || key[ 0 ] == '\'' )
    {
        size_t n = strlen ( key );
        if ( n >= 2 && key[ n - 1 ] == key[ 0 ] )
        {
            memmove ( key, key + 1, n - 2 );
            key[ n - 2 ] = '\0';
        }
    }
    const char* v = colon + 1;
    while ( *v == ' ' || *v == '\t' )
        ++v;
    size_t vl = strlen ( v );
    while ( vl > 0 && ( v[ vl - 1 ] == '\r' || v[ vl - 1 ] == '\n' || v[ vl - 1 ] == ' ' || v[ vl - 1 ] == '\t' ) )
        --vl;
    if ( vl >= 2 && ( v[ 0 ] == '"' || v[ 0 ] == '\'' ) && v[ vl - 1 ] == v[ 0 ] )
    {
        ++v;
        vl -= 2;
    }
    if ( vl >= vcap )
        vl = vcap - 1;
    memcpy ( val, v, vl );
    val[ vl ] = '\0';
    *indent   = ind;
    return true;
}

static void expand_home ( const char* home, const char* in, char* out, size_t cap )
{
    if ( in[ 0 ] == '~' && ( in[ 1 ] == '/' || in[ 1 ] == '\0' ) )
        sv_path_join ( out, cap, home, in + 1 );
    else
        sv_strlcpy ( out, in, cap );
}

static void scan_lutris_game_yml ( SvLauncherInfo* info, const char* home, const char* path, const char* base )
{
    char* text = nullptr;
    if ( !sv_read_entire_file ( path, &text, nullptr ) )
        return;
    char  name[ SV_MAX_NAME ] = "", slug[ 128 ] = "", runner[ 64 ] = "";
    char  exe[ SV_MAX_PATH ] = "", prefix[ SV_MAX_PATH ] = "", workdir[ SV_MAX_PATH ] = "",
                           directory[ SV_MAX_PATH ] = "";
    char  section[ 64 ]                             = "";
    char* save                                      = nullptr;
    for ( char* line = strtok_r ( text, "\n", &save ); line; line = strtok_r ( nullptr, "\n", &save ) )
    {
        int  ind = 0;
        char key[ 128 ], val[ SV_MAX_PATH ];
        if ( !yml_line ( line, &ind, key, sizeof ( key ), val, sizeof ( val ) ) )
            continue;
        if ( ind == 0 )
        {
            sv_strlcpy ( section, key, sizeof ( section ) );
            if ( strcmp ( key, "name" ) == 0 )
                sv_strlcpy ( name, val, sizeof ( name ) );
            else if ( strcmp ( key, "slug" ) == 0 )
                sv_strlcpy ( slug, val, sizeof ( slug ) );
            else if ( strcmp ( key, "runner" ) == 0 )
                sv_strlcpy ( runner, val, sizeof ( runner ) );
            else if ( strcmp ( key, "directory" ) == 0 )
                sv_strlcpy ( directory, val, sizeof ( directory ) );
        }
        else if ( strcmp ( section, "game" ) == 0 )
        {
            if ( strcmp ( key, "exe" ) == 0 )
                sv_strlcpy ( exe, val, sizeof ( exe ) );
            else if ( strcmp ( key, "prefix" ) == 0 )
                sv_strlcpy ( prefix, val, sizeof ( prefix ) );
            else if ( strcmp ( key, "working_dir" ) == 0 )
                sv_strlcpy ( workdir, val, sizeof ( workdir ) );
        }
        else if ( strcmp ( section, "wine" ) == 0 )
        {
            if ( strcmp ( key, "prefix" ) == 0 && !prefix[ 0 ] )
                sv_strlcpy ( prefix, val, sizeof ( prefix ) );
        }
    }
    free ( text );

    char dir[ SV_MAX_PATH ] = "", tmp[ SV_MAX_PATH ];
    if ( workdir[ 0 ] )
    {
        expand_home ( home, workdir, tmp, sizeof ( tmp ) );
        if ( sv_dir_exists ( tmp ) )
            sv_strlcpy ( dir, tmp, sizeof ( dir ) );
    }
    if ( !dir[ 0 ] && exe[ 0 ] )
    {
        expand_home ( home, exe, tmp, sizeof ( tmp ) );
        char parent[ SV_MAX_PATH ];
        sv_path_dirname ( parent, sizeof ( parent ), tmp );
        if ( sv_dir_exists ( parent ) )
            sv_strlcpy ( dir, parent, sizeof ( dir ) );
    }
    if ( !dir[ 0 ] && directory[ 0 ] )
    {
        expand_home ( home, directory, tmp, sizeof ( tmp ) );
        if ( sv_dir_exists ( tmp ) )
            sv_strlcpy ( dir, tmp, sizeof ( dir ) );
    }
    char pfx[ SV_MAX_PATH ] = "";
    if ( prefix[ 0 ] )
        expand_home ( home, prefix, pfx, sizeof ( pfx ) );
    (void) runner;

    char id[ 160 ];
    sv_strlcpy ( id, slug[ 0 ] ? slug : base, sizeof ( id ) );
    add_ext_game ( info, "Lutris", id, name[ 0 ] ? name : id, dir, pfx );
}

static void scan_lutris ( SvLauncherInfo* info, const char* home, const char* cfg_root, const char* data_root )
{
    char games[ SV_MAX_PATH ];
    sv_path_join ( games, sizeof ( games ), cfg_root, "games" );
    DIR* d = opendir ( games );
    if ( d )
    {
        struct dirent* ent;
        while ( ( ent = readdir ( d ) ) != nullptr )
        {
            size_t len = strlen ( ent->d_name );
            if ( len < 5 || strcmp ( ent->d_name + len - 4, ".yml" ) != 0 )
                continue;
            char full[ SV_MAX_PATH ], base[ 160 ];
            sv_path_join ( full, sizeof ( full ), games, ent->d_name );
            sv_strlcpy ( base, ent->d_name, sizeof ( base ) );
            base[ strlen ( base ) - 4 ] = '\0';
            scan_lutris_game_yml ( info, home, full, base );
        }
        closedir ( d );
    }
    if ( !data_root )
        return;
    char prefixes[ SV_MAX_PATH ];
    sv_path_join ( prefixes, sizeof ( prefixes ), data_root, "prefixes" );
    d = opendir ( prefixes );
    if ( d )
    {
        struct dirent* ent;
        while ( ( ent = readdir ( d ) ) != nullptr )
        {
            if ( ent->d_name[ 0 ] == '.' )
                continue;
            char full[ SV_MAX_PATH ];
            sv_path_join ( full, sizeof ( full ), prefixes, ent->d_name );
            add_wine_prefix ( info, full, "Lutris" );
        }
        closedir ( d );
    }
}

static void scan_bottle ( SvLauncherInfo* info, const char* bottle_dir, const char* dir_name )
{
    char yml[ SV_MAX_PATH ];
    sv_path_join ( yml, sizeof ( yml ), bottle_dir, "bottle.yml" );
    char* text = nullptr;
    if ( !sv_read_entire_file ( yml, &text, nullptr ) )
        return;

    char bname[ SV_MAX_NAME ] = "", bpath[ SV_MAX_PATH ] = "";
    bool custom         = false;
    char section[ 64 ]  = "";
    char prog_id[ 128 ] = "", prog_name[ SV_MAX_NAME ] = "", prog_path[ SV_MAX_PATH ] = "",
                      prog_folder[ SV_MAX_PATH ] = "";

    struct
    {
        char id[ 128 ];
        char name[ SV_MAX_NAME ];
        char path[ SV_MAX_PATH ];
        char folder[ SV_MAX_PATH ];
    } progs[ 64 ];
    size_t pc = 0;

#define FLUSH_PROG()                                                                                                   \
    do                                                                                                                 \
    {                                                                                                                  \
        if ( prog_id[ 0 ] && pc < 64 )                                                                                 \
        {                                                                                                              \
            sv_strlcpy ( progs[ pc ].id, prog_id, sizeof ( progs[ pc ].id ) );                                         \
            sv_strlcpy ( progs[ pc ].name, prog_name, sizeof ( progs[ pc ].name ) );                                   \
            sv_strlcpy ( progs[ pc ].path, prog_path, sizeof ( progs[ pc ].path ) );                                   \
            sv_strlcpy ( progs[ pc ].folder, prog_folder, sizeof ( progs[ pc ].folder ) );                             \
            ++pc;                                                                                                      \
        }                                                                                                              \
        prog_id[ 0 ] = prog_name[ 0 ] = prog_path[ 0 ] = prog_folder[ 0 ] = '\0';                                      \
    }                                                                                                                  \
    while ( 0 )

    char* save = nullptr;
    for ( char* line = strtok_r ( text, "\n", &save ); line; line = strtok_r ( nullptr, "\n", &save ) )
    {
        int  ind = 0;
        char key[ 128 ], val[ SV_MAX_PATH ];
        if ( !yml_line ( line, &ind, key, sizeof ( key ), val, sizeof ( val ) ) )
            continue;
        if ( ind == 0 )
        {
            if ( strcmp ( section, "External_Programs" ) == 0 )
                FLUSH_PROG ();
            sv_strlcpy ( section, key, sizeof ( section ) );
            if ( strcmp ( key, "Name" ) == 0 )
                sv_strlcpy ( bname, val, sizeof ( bname ) );
            else if ( strcmp ( key, "Path" ) == 0 )
                sv_strlcpy ( bpath, val, sizeof ( bpath ) );
            else if ( strcmp ( key, "Custom_Path" ) == 0 )
                custom = ( sv_strcasecmp ( val, "true" ) == 0 );
        }
        else if ( strcmp ( section, "External_Programs" ) == 0 )
        {
            if ( ind <= 2 && !val[ 0 ] )
            {
                FLUSH_PROG ();
                sv_strlcpy ( prog_id, key, sizeof ( prog_id ) );
            }
            else if ( strcmp ( key, "name" ) == 0 )
                sv_strlcpy ( prog_name, val, sizeof ( prog_name ) );
            else if ( strcmp ( key, "path" ) == 0 )
                sv_strlcpy ( prog_path, val, sizeof ( prog_path ) );
            else if ( strcmp ( key, "folder" ) == 0 )
                sv_strlcpy ( prog_folder, val, sizeof ( prog_folder ) );
        }
    }
    if ( strcmp ( section, "External_Programs" ) == 0 )
        FLUSH_PROG ();
#undef FLUSH_PROG
    free ( text );

    char pfx[ SV_MAX_PATH ];
    if ( custom && bpath[ 0 ] == '/' )
        sv_strlcpy ( pfx, bpath, sizeof ( pfx ) );
    else
        sv_strlcpy ( pfx, bottle_dir, sizeof ( pfx ) );
    add_wine_prefix ( info, pfx, "Bottles" );

    for ( size_t i = 0; i < pc; ++i )
    {
        char dir[ SV_MAX_PATH ] = "", id[ 256 ];
        char path[ SV_MAX_PATH ];
        sv_strlcpy ( path, progs[ i ].folder[ 0 ] ? progs[ i ].folder : progs[ i ].path, sizeof ( path ) );
        sv_path_normalize ( path );
        if ( sv_strncasecmp ( path, "C:/", 3 ) == 0 )
        {
            char drive[ SV_MAX_PATH ];
            sv_path_join ( drive, sizeof ( drive ), pfx, "drive_c" );
            sv_path_join ( dir, sizeof ( dir ), drive, path + 3 );
        }
        else
        {
            sv_strlcpy ( dir, path, sizeof ( dir ) );
        }
        if ( !progs[ i ].folder[ 0 ] && dir[ 0 ] )
        {
            sv_strlcpy ( path, dir, sizeof ( path ) );
            sv_path_dirname ( dir, sizeof ( dir ), path );
        }
        snprintf ( id, sizeof ( id ), "%.60s:%.120s", bname[ 0 ] ? bname : dir_name, progs[ i ].id );
        add_ext_game ( info, "Bottles", id, progs[ i ].name[ 0 ] ? progs[ i ].name : progs[ i ].id, dir, pfx );
    }
}

static void scan_bottles ( SvLauncherInfo* info, const char* root )
{
    DIR* d = opendir ( root );
    if ( !d )
        return;
    struct dirent* ent;
    while ( ( ent = readdir ( d ) ) != nullptr )
    {
        if ( ent->d_name[ 0 ] == '.' )
            continue;
        char full[ SV_MAX_PATH ];
        sv_path_join ( full, sizeof ( full ), root, ent->d_name );
        if ( sv_dir_exists ( full ) )
            scan_bottle ( info, full, ent->d_name );
    }
    closedir ( d );
}

static void detect_other_launchers ( SvLauncherInfo* info, const char* home )
{
    char a[ SV_MAX_PATH ], b[ SV_MAX_PATH ];

    // Default Wine prefix (and $WINEPREFIX)
    sv_path_join ( a, sizeof ( a ), home, ".wine" );
    add_wine_prefix ( info, a, "Wine" );
    const char* wp = getenv ( "WINEPREFIX" );
    if ( wp && wp[ 0 ] )
        add_wine_prefix ( info, wp, "Wine" );

    // Heroic (native + Flatpak + XDG_CONFIG_HOME)
    const char* xdg_cfg = getenv ( "XDG_CONFIG_HOME" );
    if ( xdg_cfg && xdg_cfg[ 0 ] )
    {
        sv_path_join ( a, sizeof ( a ), xdg_cfg, "heroic" );
        scan_heroic_root ( info, a );
    }
    sv_path_join ( a, sizeof ( a ), home, ".config/heroic" );
    scan_heroic_root ( info, a );
    sv_path_join ( a, sizeof ( a ), home, ".var/app/com.heroicgameslauncher.hgl/config/heroic" );
    scan_heroic_root ( info, a );
    sv_path_join ( a, sizeof ( a ), home, "Games/Heroic/Prefixes/default" );
    DIR* d = opendir ( a );
    if ( d )
    {
        struct dirent* ent;
        while ( ( ent = readdir ( d ) ) != nullptr )
        {
            if ( ent->d_name[ 0 ] == '.' )
                continue;
            sv_path_join ( b, sizeof ( b ), a, ent->d_name );
            add_wine_prefix ( info, b, "Heroic" );
        }
        closedir ( d );
    }

    // Lutris uses both config/games and data/games depending on the release.
    sv_path_join ( a, sizeof ( a ), home, ".config/lutris" );
    sv_path_join ( b, sizeof ( b ), home, ".local/share/lutris" );
    scan_lutris ( info, home, a, b );
    scan_lutris ( info, home, b, nullptr );
    sv_path_join ( a, sizeof ( a ), home, ".var/app/net.lutris.Lutris/config/lutris" );
    sv_path_join ( b, sizeof ( b ), home, ".var/app/net.lutris.Lutris/data/lutris" );
    scan_lutris ( info, home, a, b );
    scan_lutris ( info, home, b, nullptr );

    // Bottles (native + Flatpak)
    sv_path_join ( a, sizeof ( a ), home, ".local/share/bottles/bottles" );
    scan_bottles ( info, a );
    sv_path_join ( a, sizeof ( a ), home, ".var/app/com.usebottles.bottles/data/bottles/bottles" );
    scan_bottles ( info, a );
}

static bool norm_title_eq ( const char* a, const char* b )
{
    while ( *a || *b )
    {
        while ( *a && (unsigned char) *a < 128 && !isalnum ( (unsigned char) *a ) )
            ++a;
        while ( *b && (unsigned char) *b < 128 && !isalnum ( (unsigned char) *b ) )
            ++b;
        if ( tolower ( (unsigned char) *a ) != tolower ( (unsigned char) *b ) )
            return false;
        if ( *a )
            ++a;
        if ( *b )
            ++b;
    }
    return true;
}

int sv_launcher_match_external (
    const SvLauncherInfo* info,
    const char*           title,
    const char*           install_folder,
    const char*           gog_id,
    const char*           install_path
)
{
    if ( !info )
        return -1;
    size_t n = info->ext_ids.count;
    if ( install_path && install_path[ 0 ] )
    {
        for ( size_t i = 0; i < n; ++i )
        {
            if ( info->ext_dirs.items[ i ][ 0 ] && sv_strcasecmp ( info->ext_dirs.items[ i ], install_path ) == 0 )
                return (int) i;
        }
    }
    if ( gog_id && gog_id[ 0 ] )
    {
        for ( size_t i = 0; i < n; ++i )
        {
            if ( strcmp ( info->ext_srcs.items[ i ], "Heroic" ) == 0
                 && strcmp ( info->ext_ids.items[ i ], gog_id ) == 0 )
                return (int) i;
        }
    }
    if ( title && title[ 0 ] )
    {
        for ( size_t i = 0; i < n; ++i )
        {
            if ( norm_title_eq ( info->ext_names.items[ i ], title ) )
                return (int) i;
        }
    }
    if ( install_folder && install_folder[ 0 ] )
    {
        for ( size_t i = 0; i < n; ++i )
        {
            if ( info->ext_dirs.items[ i ][ 0 ]
                 && sv_strcasecmp ( sv_path_basename ( info->ext_dirs.items[ i ] ), install_folder ) == 0 )
                return (int) i;
        }
    }
    return -1;
}

void sv_launcher_detect ( SvLauncherInfo* info )
{
    if ( !info )
        return;
    sv_launcher_free ( info );
    sv_launcher_init ( info );

    const char* env_steam = getenv ( "GAMESAVER_STEAM_ROOT" );
    if ( env_steam && env_steam[ 0 ] )
    {
        add_steam_root ( info, env_steam );
    }

    char home[ SV_MAX_PATH ];
    sv_get_home_dir ( home, sizeof ( home ) );

    static const char* const rel_cands[] = {
        ".steam/steam",
        ".steam/root",
        ".local/share/Steam",
        ".var/app/com.valvesoftware.Steam/.local/share/Steam",
        ".var/app/com.valvesoftware.Steam/.steam/steam",
        "snap/steam/common/.local/share/Steam",
    };
    for ( size_t i = 0; i < sizeof ( rel_cands ) / sizeof ( rel_cands[ 0 ] ); ++i )
    {
        char cand[ SV_MAX_PATH ];
        sv_path_join ( cand, sizeof ( cand ), home, rel_cands[ i ] );
        add_steam_root ( info, cand );
    }

    detect_steam_uid_from_userdata ( info );
    detect_other_launchers ( info, home );
}

bool sv_launcher_find_install (
    const SvLauncherInfo* info,
    const char*           install_folder,
    const char*           steam_id,
    char*                 out_path,
    size_t                out_cap
)
{
    if ( out_path && out_cap > 0 )
        out_path[ 0 ] = '\0';
    if ( !info )
        return false;

    if ( steam_id && steam_id[ 0 ] )
    {
        for ( size_t i = 0; i < info->steam_app_ids.count; ++i )
        {
            if ( strcmp ( info->steam_app_ids.items[ i ], steam_id ) == 0 && i < info->steam_app_dirs.count )
            {
                if ( sv_dir_exists ( info->steam_app_dirs.items[ i ] ) )
                {
                    if ( out_path )
                        sv_strlcpy ( out_path, info->steam_app_dirs.items[ i ], out_cap );
                    return true;
                }
            }
        }
    }

    if ( install_folder && install_folder[ 0 ] )
    {
        for ( size_t i = 0; i < info->installed_folders.count; ++i )
        {
            if ( sv_strcasecmp ( info->installed_folders.items[ i ], install_folder ) == 0
                 && i < info->installed_paths.count && sv_dir_exists ( info->installed_paths.items[ i ] ) )
            {
                if ( out_path )
                    sv_strlcpy ( out_path, info->installed_paths.items[ i ], out_cap );
                return true;
            }
        }
        for ( size_t i = 0; i < info->install_roots.count; ++i )
        {
            char cand[ SV_MAX_PATH ];
            sv_path_join ( cand, sizeof ( cand ), info->install_roots.items[ i ], install_folder );
            if ( sv_dir_exists ( cand ) )
            {
                if ( out_path )
                    sv_strlcpy ( out_path, cand, out_cap );
                return true;
            }
        }
    }
    return false;
}

bool sv_launcher_find_compat_pfx ( const SvLauncherInfo* info, const char* steam_id, char* out_pfx, size_t out_cap )
{
    if ( out_pfx && out_cap > 0 )
        out_pfx[ 0 ] = '\0';
    if ( !info || !steam_id || !steam_id[ 0 ] )
        return false;

    for ( size_t i = 0; i < info->steam_app_ids.count; ++i )
    {
        if ( strcmp ( info->steam_app_ids.items[ i ], steam_id ) == 0 && i < info->steam_app_compat.count
             && info->steam_app_compat.items[ i ][ 0 ] && sv_dir_exists ( info->steam_app_compat.items[ i ] ) )
        {
            if ( out_pfx )
                sv_strlcpy ( out_pfx, info->steam_app_compat.items[ i ], out_cap );
            return true;
        }
    }

    for ( size_t i = 0; i < info->steam_lib_roots.count; ++i )
    {
        char cand[ SV_MAX_PATH ];
        snprintf (
            cand,
            sizeof ( cand ),
            "%s/steamapps/compatdata/%s/pfx",
            info->steam_lib_roots.items[ i ],
            steam_id
        );
        if ( sv_dir_exists ( cand ) )
        {
            if ( out_pfx )
                sv_strlcpy ( out_pfx, cand, out_cap );
            return true;
        }
    }
    return false;
}

bool sv_is_ignored_helper_exe ( const char* name )
{
    static const char* const bad[] = {
        "unins",
        "crash",
        "redist",
        "vcredist",
        "dxsetup",
        "ue4prereq",
        "easyanticheat",
        "battleye",
        "unitycrashhandler",
        "cleanup",
        "touchup",
        "dotnet",
        "installer",
        "launcher_helper",
        "python.exe",
        "pythonw.exe",
        "crs-handler",
        "node.exe",
        nullptr
    };
    for ( size_t i = 0; bad[ i ]; ++i )
    {
        if ( sv_strcasestr ( name, bad[ i ] ) != nullptr )
            return true;
    }
    return false;
}

static void discover_exes_rec ( const char* dir, SvStrList* out_exes, int depth )
{
    if ( depth > 2 || out_exes->count >= 16 )
        return;
    DIR* d = opendir ( dir );
    if ( !d )
        return;
    struct dirent* ent;
    while ( ( ent = readdir ( d ) ) != nullptr && out_exes->count < 16 )
    {
        if ( strcmp ( ent->d_name, "." ) == 0 || strcmp ( ent->d_name, ".." ) == 0 )
            continue;
        char full[ SV_MAX_PATH ];
        sv_path_join ( full, sizeof ( full ), dir, ent->d_name );
        struct stat st;
        if ( lstat ( full, &st ) != 0 || S_ISLNK ( st.st_mode ) )
            continue;
        if ( S_ISDIR ( st.st_mode ) )
        {
            if ( sv_strcasecmp ( ent->d_name, "redist" ) == 0 || sv_strcasecmp ( ent->d_name, "_commonredist" ) == 0 )
                continue;
            discover_exes_rec ( full, out_exes, depth + 1 );
        }
        else if ( S_ISREG ( st.st_mode ) )
        {
            size_t len        = strlen ( ent->d_name );
            bool   is_win_exe = ( len > 4 && sv_strcasecmp ( ent->d_name + len - 4, ".exe" ) == 0 );
            bool is_elf_exec  = ( !strchr ( ent->d_name, '.' ) && ( st.st_mode & S_IXUSR ) != 0 && st.st_size > 65536 );
            if ( ( is_win_exe || is_elf_exec ) && !sv_is_ignored_helper_exe ( ent->d_name ) )
            {
                sv_strlist_push_unique_ci ( out_exes, ent->d_name );
            }
        }
    }
    closedir ( d );
}

void sv_discover_game_exes ( const char* install_dir, SvStrList* out_exes )
{
    if ( !install_dir || !install_dir[ 0 ] || !out_exes || !sv_dir_exists ( install_dir ) )
        return;
    discover_exes_rec ( install_dir, out_exes, 0 );
}

const char* sv_launcher_detect_platform (
    const SvLauncherInfo* info,
    const char*           install_path,
    const SvResolvedPath* paths,
    size_t                path_count,
    const char*           fallback_platform
)
{
    if ( paths )
    {
        for ( size_t i = 0; i < path_count; ++i )
        {
            if ( sv_strcasestr ( paths[ i ].resolved, "/compatdata/" ) != nullptr
                 || sv_strcasestr ( paths[ i ].resolved, "/userdata/" ) != nullptr )
            {
                return "Steam";
            }
        }
    }
    if ( info && install_path && install_path[ 0 ] )
    {
        for ( size_t i = 0; i < info->steam_app_dirs.count; ++i )
        {
            if ( sv_strcasecmp ( install_path, info->steam_app_dirs.items[ i ] ) == 0 )
                return "Steam";
        }
        if ( sv_strcasestr ( install_path, "/steamapps/common/" ) != nullptr )
            return "Steam";
    }
    if ( info )
    {
        if ( install_path && install_path[ 0 ] )
        {
            for ( size_t i = 0; i < info->ext_dirs.count; ++i )
            {
                if ( info->ext_dirs.items[ i ][ 0 ] && sv_strcasecmp ( install_path, info->ext_dirs.items[ i ] ) == 0 )
                {
                    return info->ext_srcs.items[ i ];
                }
            }
        }
        if ( paths )
        {
            for ( size_t i = 0; i < path_count; ++i )
            {
                for ( size_t k = 0; k < info->wine_prefixes.count; ++k )
                {
                    size_t pl = strlen ( info->wine_prefixes.items[ k ] );
                    if ( sv_strncasecmp ( paths[ i ].resolved, info->wine_prefixes.items[ k ], pl ) == 0
                         && paths[ i ].resolved[ pl ] == '/' )
                    {
                        return info->wine_prefix_srcs.items[ k ];
                    }
                }
            }
        }
    }
    if ( fallback_platform && fallback_platform[ 0 ] )
        return fallback_platform;
    return "Linux";
}

void sv_wine_prefix_key ( const char* prefix, char out[ 65 ] )
{
    if ( !out )
        return;
    out[ 0 ] = '\0';
    if ( !prefix || !prefix[ 0 ] )
        return;
    char home[ SV_MAX_PATH ];
    sv_get_home_dir ( home, sizeof ( home ) );
    size_t n = strlen ( home );
    if ( n && !strncmp ( prefix, home, n ) && prefix[ n ] == '/' )
        prefix += n;
    uint8_t hash[ 32 ];
    if ( sv_sha256_bytes ( prefix, strlen ( prefix ), hash ) )
        sv_bytes_to_hex ( hash, 32, out );
}
