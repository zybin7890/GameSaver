#include "sv_gamedb.h"

#include "sv_config.h"
#include "sv_launcher.h"
#include "sv_names.h"
#include "sv_poster.h"

#include <ctype.h>
#include <dirent.h>
#include <pthread.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int sv_compare_detected_games ( const SvDetectedGame* a, const SvDetectedGame* b, SvSortMode mode )
{
    int cmp = 0;
    switch ( mode )
    {
    case SV_SORT_SAVE_TIME:
    case SV_SORT_SAVE_TIME_ASC:
        cmp = ( a->latest_mtime_ms > b->latest_mtime_ms ) - ( a->latest_mtime_ms < b->latest_mtime_ms );
        if ( mode == SV_SORT_SAVE_TIME )
            cmp = -cmp;
        break;
    case SV_SORT_BACKUP_TIME:
    case SV_SORT_BACKUP_TIME_ASC:
        if ( ( a->latest_backup_str[ 0 ] == '\0' ) != ( b->latest_backup_str[ 0 ] == '\0' ) )
            return a->latest_backup_str[ 0 ] ? -1 : 1;
        cmp = mode == SV_SORT_BACKUP_TIME ? strcmp ( b->latest_backup_str, a->latest_backup_str )
                                          : strcmp ( a->latest_backup_str, b->latest_backup_str );
        break;
    case SV_SORT_SIZE_DESC:
    case SV_SORT_SIZE_ASC:
        cmp = ( a->save_size > b->save_size ) - ( a->save_size < b->save_size );
        if ( mode == SV_SORT_SIZE_DESC )
            cmp = -cmp;
        break;
    default:
        break;
    }
    if ( cmp )
        return cmp;

    const char* an = sv_game_display_name ( &a->entry );
    const char* bn = sv_game_display_name ( &b->entry );
    cmp            = sv_strcasecmp ( an, bn );
    if ( cmp )
        return mode == SV_SORT_NAME_DESC ? -cmp : cmp;
    return strcmp ( a->entry.id, b->entry.id );
}

void sv_gamedb_init ( SvGameDb* db )
{
    if ( !db )
        return;
    db->entries = nullptr;
    db->count   = 0;
}

void sv_gamedb_free ( SvGameDb* db )
{
    if ( !db )
        return;
    sv_game_entries_free ( db->entries, db->count );
    db->entries = nullptr;
    db->count   = 0;
}

typedef struct BuiltinGameDef
{
    const char* id;
    const char* title;
    const char* zh_cn;
    const char* install_folder;
    const char* steam_id;
    const char* platform;
    const char* win_tpl1;
    const char* win_tpl2;
    const char* exe1;
    const char* exe2;
} BuiltinGameDef;

static const BuiltinGameDef BUILTIN_GAMES[] = {
    { "steam_1245620",
        "ELDEN RING",
        "艾尔登法环",
        "ELDEN RING",
        "1245620",
        "Steam",
        "{{p|appdata}}/EldenRing/{{p|uid}}",
        nullptr,
        "eldenring.exe",
        "start_protected_game.exe" },
    { "steam_2358720",
        "Black Myth: Wukong",
        "黑神话：悟空",
        "BlackMythWukong",
        "2358720",
        "Steam",
        "{{p|localappdata}}/b1/Saved/SaveGames/{{p|uid}}",
        "{{p|game}}/b1/Saved/SaveGames",
        "b1-Win64-Shipping.exe",
        "b1.exe" },
    { "steam_1091500",
        "Cyberpunk 2077",
        "赛博朋克 2077",
        "Cyberpunk 2077",
        "1091500",
        "Steam",
        "{{p|userprofile}}/Saved Games/CD Projekt Red/Cyberpunk 2077",
        nullptr,
        "Cyberpunk2077.exe",
        nullptr },
    { "steam_1086940",
        "Baldur's Gate 3",
        "博德之门 3",
        "Baldurs Gate 3",
        "1086940",
        "Steam",
        "{{p|localappdata}}/Larian Studios/Baldur's Gate 3/PlayerProfiles",
        nullptr,
        "bg3.exe",
        "bg3_dx11.exe" },
    { "steam_292030",
        "The Witcher 3: Wild Hunt",
        "巫师 3：狂猎",
        "The Witcher 3",
        "292030",
        "Steam",
        "{{p|userprofile/documents}}/The Witcher 3/gamesaves",
        nullptr,
        "witcher3.exe",
        nullptr },
    { "steam_814380",
        "Sekiro: Shadows Die Twice",
        "只狼：影逝二度",
        "Sekiro",
        "814380",
        "Steam",
        "{{p|appdata}}/Sekiro/{{p|uid}}",
        nullptr,
        "sekiro.exe",
        nullptr },
    { "steam_374320",
        "DARK SOULS III",
        "黑暗之魂 3",
        "DARK SOULS III",
        "374320",
        "Steam",
        "{{p|appdata}}/DarkSoulsIII/{{p|uid}}",
        nullptr,
        "DarkSoulsIII.exe",
        nullptr },
    { "steam_367520",
        "Hollow Knight",
        "空洞骑士",
        "Hollow Knight",
        "367520",
        "Steam",
        "{{p|userprofile/appdata/locallow}}/Team Cherry/Hollow Knight",
        "{{p|appdata}}/unity3d/Team Cherry/Hollow Knight",
        "hollow_knight.exe",
        "hollow_knight.x86_64" },
    { "steam_1145360",
        "Hades",
        "黑帝斯",
        "Hades",
        "1145360",
        "Steam",
        "{{p|userprofile/documents}}/Saved Games/Hades",
        nullptr,
        "Hades.exe",
        nullptr },
    { "steam_413150",
        "Stardew Valley",
        "星露谷物语",
        "Stardew Valley",
        "413150",
        "Steam",
        "{{p|appdata}}/StardewValley/Saves",
        nullptr,
        "Stardew Valley.exe",
        "StardewValley" },
    { "steam_427520",
        "Factorio",
        "异星工厂",
        "Factorio",
        "427520",
        "Steam",
        "{{p|appdata}}/Factorio/saves",
        nullptr,
        "factorio",
        "factorio.exe" },
    { "steam_646570",
        "Slay the Spire",
        "杀戮尖塔",
        "SlayTheSpire",
        "646570",
        "Steam",
        "{{p|game}}/saves",
        "{{p|game}}/preferences",
        "SlayTheSpire.exe",
        nullptr },
    { "steam_504230",
        "Celeste",
        "蔚蓝",
        "Celeste",
        "504230",
        "Steam",
        "{{p|game}}/Saves",
        "{{p|localappdata}}/Celeste/Saves",
        "Celeste.bin.x86_64",
        "Celeste.exe" },
};

static void load_builtin_games ( SvGameDb* db )
{
    sv_gamedb_free ( db );
    size_t n    = sizeof ( BUILTIN_GAMES ) / sizeof ( BUILTIN_GAMES[ 0 ] );
    db->entries = (SvGameEntry*) calloc ( n, sizeof ( SvGameEntry ) );
    if ( !db->entries )
        return;
    db->count = n;
    for ( size_t i = 0; i < n; ++i )
    {
        const BuiltinGameDef* b = &BUILTIN_GAMES[ i ];
        SvGameEntry*          e = &db->entries[ i ];
        sv_strlist_init ( &e->win_templates );
        sv_strlist_init ( &e->reg_templates );
        sv_strlist_init ( &e->exe_names );
        sv_strlcpy ( e->id, b->id, sizeof ( e->id ) );
        sv_strlcpy ( e->title, b->title, sizeof ( e->title ) );
        sv_strlcpy ( e->zh_cn, b->zh_cn, sizeof ( e->zh_cn ) );
        sv_strlcpy ( e->install_folder, b->install_folder, sizeof ( e->install_folder ) );
        sv_strlcpy ( e->steam_id, b->steam_id, sizeof ( e->steam_id ) );
        sv_strlcpy ( e->platform, b->platform, sizeof ( e->platform ) );
        e->auto_monitor = true;
        if ( b->win_tpl1 )
            sv_strlist_push ( &e->win_templates, b->win_tpl1 );
        if ( b->win_tpl2 )
            sv_strlist_push ( &e->win_templates, b->win_tpl2 );
        if ( b->exe1 )
            sv_strlist_push ( &e->exe_names, b->exe1 );
        if ( b->exe2 )
            sv_strlist_push ( &e->exe_names, b->exe2 );
    }
}

static bool write_u32 ( FILE* fp, uint32_t v )
{
    return fwrite ( &v, sizeof ( v ), 1, fp ) == 1;
}
static bool write_u16 ( FILE* fp, uint16_t v )
{
    return fwrite ( &v, sizeof ( v ), 1, fp ) == 1;
}
static bool write_str16 ( FILE* fp, const char* s )
{
    uint16_t len = s ? (uint16_t) strlen ( s ) : 0;
    if ( !write_u16 ( fp, len ) )
        return false;
    if ( len > 0 && fwrite ( s, 1, len, fp ) != len )
        return false;
    return true;
}
static bool write_strlist ( FILE* fp, const SvStrList* list )
{
    uint16_t cnt = (uint16_t) ( list->count > 65535 ? 65535 : list->count );
    if ( !write_u16 ( fp, cnt ) )
        return false;
    for ( uint16_t i = 0; i < cnt; ++i )
    {
        if ( !write_str16 ( fp, list->items[ i ] ) )
            return false;
    }
    return true;
}

static bool read_u32 ( FILE* fp, uint32_t* v )
{
    return fread ( v, sizeof ( *v ), 1, fp ) == 1;
}
static bool read_u16 ( FILE* fp, uint16_t* v )
{
    return fread ( v, sizeof ( *v ), 1, fp ) == 1;
}
static bool read_str16 ( FILE* fp, char* out, size_t cap )
{
    uint16_t len = 0;
    if ( !read_u16 ( fp, &len ) )
        return false;
    if ( len == 0 )
    {
        if ( cap > 0 )
            out[ 0 ] = '\0';
        return true;
    }
    char* tmp = (char*) malloc ( (size_t) len + 1 );
    if ( !tmp )
        return false;
    if ( fread ( tmp, 1, len, fp ) != len )
    {
        free ( tmp );
        return false;
    }
    tmp[ len ] = '\0';
    sv_strlcpy ( out, tmp, cap );
    free ( tmp );
    return true;
}
static bool read_strlist ( FILE* fp, SvStrList* list )
{
    sv_strlist_init ( list );
    uint16_t cnt = 0;
    if ( !read_u16 ( fp, &cnt ) )
        return false;
    for ( uint16_t i = 0; i < cnt; ++i )
    {
        char buf[ SV_MAX_PATH ];
        if ( !read_str16 ( fp, buf, sizeof ( buf ) ) )
            return false;
        if ( buf[ 0 ] )
            sv_strlist_push ( list, buf );
    }
    return true;
}

bool sv_gamedb_save ( const SvGameDb* db, const char* svdb_path )
{
    if ( !db || !svdb_path )
        return false;
    char parent[ SV_MAX_PATH ];
    sv_path_dirname ( parent, sizeof ( parent ), svdb_path );
    if ( parent[ 0 ] )
        sv_ensure_dir ( parent );
    FILE* fp = fopen ( svdb_path, "wb" );
    if ( !fp )
        return false;

    const char magic[ 4 ] = { 'S', 'V', 'D', 'B' };
    fwrite ( magic, 1, 4, fp );
    write_u32 ( fp, 1 );
    write_u32 ( fp, (uint32_t) db->count );
    for ( size_t i = 0; i < db->count; ++i )
    {
        const SvGameEntry* e = &db->entries[ i ];
        write_str16 ( fp, e->id );
        write_str16 ( fp, e->title );
        write_str16 ( fp, e->zh_cn );
        write_str16 ( fp, e->install_folder );
        write_str16 ( fp, e->steam_id );
        write_str16 ( fp, e->gog_id );
        write_str16 ( fp, e->platform );
        write_strlist ( fp, &e->win_templates );
        write_strlist ( fp, &e->reg_templates );
        write_strlist ( fp, &e->exe_names );
    }
    fclose ( fp );
    return true;
}

static bool find_seed_svdb ( char* out, size_t cap )
{
    char exe_dir[ SV_MAX_PATH ];
    sv_get_exe_dir ( exe_dir, sizeof ( exe_dir ) );

    const char* env_db = getenv ( "GAMESAVER_DB_PATH" );
    if ( env_db && env_db[ 0 ] && sv_file_exists ( env_db ) )
    {
        sv_strlcpy ( out, env_db, cap );
        return true;
    }

    char cand[ SV_MAX_PATH ];
    sv_path_join ( cand, sizeof ( cand ), exe_dir, "data/games_db.svdb" );
    if ( sv_file_exists ( cand ) )
    {
        sv_strlcpy ( out, cand, cap );
        return true;
    }

    char parent[ SV_MAX_PATH ];
    sv_path_dirname ( parent, sizeof ( parent ), exe_dir );
    sv_path_join ( cand, sizeof ( cand ), parent, "data/games_db.svdb" );
    if ( sv_file_exists ( cand ) )
    {
        sv_strlcpy ( out, cand, cap );
        return true;
    }

    sv_path_join ( cand, sizeof ( cand ), parent, "share/gamesaver/data/games_db.svdb" );
    if ( sv_file_exists ( cand ) )
    {
        sv_strlcpy ( out, cand, cap );
        return true;
    }

    sv_path_join ( cand, sizeof ( cand ), SV_DATADIR, "data/games_db.svdb" );
    if ( sv_file_exists ( cand ) )
    {
        sv_strlcpy ( out, cand, cap );
        return true;
    }

    if ( sv_file_exists ( "data/games_db.svdb" ) )
    {
        sv_strlcpy ( out, "data/games_db.svdb", cap );
        return true;
    }
    return false;
}

bool sv_gamedb_load ( SvGameDb* db, const char* svdb_path )
{
    sv_gamedb_free ( db );
    char seed_path[ SV_MAX_PATH ] = "";
    find_seed_svdb ( seed_path, sizeof ( seed_path ) );

    if ( svdb_path && svdb_path[ 0 ] && seed_path[ 0 ] && strcmp ( svdb_path, seed_path ) != 0 )
    {
        if ( !sv_file_exists ( svdb_path ) || sv_file_mtime_ms ( seed_path ) > sv_file_mtime_ms ( svdb_path ) )
        {
            sv_copy_file ( seed_path, svdb_path );
        }
    }

    const char* load_path = ( svdb_path && svdb_path[ 0 ] && sv_file_exists ( svdb_path ) )
                              ? svdb_path
                              : ( seed_path[ 0 ] ? seed_path : nullptr );
    if ( load_path )
    {
        FILE* fp = fopen ( load_path, "rb" );
        if ( fp )
        {
            char     magic[ 4 ] = { 0 };
            uint32_t ver = 0, cnt = 0;
            if ( fread ( magic, 1, 4, fp ) == 4 && memcmp ( magic, "SVDB", 4 ) == 0 && read_u32 ( fp, &ver ) && ver == 1
                 && read_u32 ( fp, &cnt ) && cnt < 200000 )
            {
                db->entries = (SvGameEntry*) calloc ( cnt ? cnt : 1, sizeof ( SvGameEntry ) );
                if ( db->entries )
                {
                    bool ok = true;
                    for ( uint32_t i = 0; i < cnt && ok; ++i )
                    {
                        SvGameEntry* e  = &db->entries[ i ];
                        ok              = read_str16 ( fp, e->id, sizeof ( e->id ) )
                                       && read_str16 ( fp, e->title, sizeof ( e->title ) )
                                       && read_str16 ( fp, e->zh_cn, sizeof ( e->zh_cn ) )
                                       && read_str16 ( fp, e->install_folder, sizeof ( e->install_folder ) )
                                       && read_str16 ( fp, e->steam_id, sizeof ( e->steam_id ) )
                                       && read_str16 ( fp, e->gog_id, sizeof ( e->gog_id ) )
                                       && read_str16 ( fp, e->platform, sizeof ( e->platform ) )
                                       && read_strlist ( fp, &e->win_templates ) && read_strlist ( fp, &e->reg_templates )
                                       && read_strlist ( fp, &e->exe_names );
                        e->auto_monitor = true;
                    }
                    if ( ok )
                    {
                        db->count = cnt;
                        fclose ( fp );
                        return true;
                    }
                    sv_gamedb_free ( db );
                }
            }
            fclose ( fp );
        }
    }
    load_builtin_games ( db );
    return db->count > 0;
}

static void normalize_template_tokens ( const char* src, char* out, size_t cap )
{
    char buf[ SV_MAX_PATH ];
    sv_strlcpy ( buf, src, sizeof ( buf ) );
    static const struct
    {
        const char* tok;
        const char* gsm;
    } map[] = {
        { "%USERPROFILE%/Documents", "{{p|userprofile/documents}}" },
        { "%USERPROFILE%\\Documents", "{{p|userprofile/documents}}" },
        { "%USERPROFILE%/AppData/LocalLow", "{{p|userprofile/appdata/locallow}}" },
        { "%USERPROFILE%\\AppData\\LocalLow", "{{p|userprofile/appdata/locallow}}" },
        { "%USERPROFILE%", "{{p|userprofile}}" },
        { "%APPDATA%", "{{p|appdata}}" },
        { "%LOCALAPPDATA%", "{{p|localappdata}}" },
        { "%PROGRAMDATA%", "{{p|programdata}}" },
        { "%PUBLIC%", "{{p|public}}" },
        { "<Steam-folder>", "{{p|steam}}" },
        { "<winDocuments>", "{{p|userprofile/documents}}" },
        { "<winAppData>", "{{p|appdata}}" },
        { "<winLocalAppData>", "{{p|localappdata}}" },
        { "<winLocalAppDataLow>", "{{p|userprofile/appdata/locallow}}" },
        { "<winProgramData>", "{{p|programdata}}" },
        { "<winPublic>", "{{p|public}}" },
        { "<winDir>", "{{p|windir}}" },
        { "<home>", "{{p|userprofile}}" },
        { "<xdgData>", "{{p|localappdata}}" },
        { "<xdgConfig>", "{{p|appdata}}" },
        { "<base>", "{{p|game}}" },
        { "<root>/<game>", "{{p|game}}" },
        { "<game>", "{{p|game}}" },
        { "<storeUserId>", "{{p|uid}}" },
        { "<osUserName>", "{{p|username}}" },
    };
    char tmp[ SV_MAX_PATH ];
    for ( size_t m = 0; m < sizeof ( map ) / sizeof ( map[ 0 ] ); ++m )
    {
        const char* hit = nullptr;
        while ( ( hit = sv_strcasestr ( buf, map[ m ].tok ) ) != nullptr )
        {
            size_t pre  = (size_t) ( hit - buf );
            size_t tlen = strlen ( map[ m ].tok );
            snprintf ( tmp, sizeof ( tmp ), "%.*s%s%s", (int) pre, buf, map[ m ].gsm, hit + tlen );
            sv_strlcpy ( buf, tmp, sizeof ( buf ) );
        }
    }
    sv_strlcpy ( out, buf, cap );
    sv_path_normalize ( out );
}

static void pfx_user_path ( char* buf, size_t cap, const char* pfx, const char* user, const char* sub )
{
    char rel[ SV_MAX_PATH ];
    snprintf ( rel, sizeof ( rel ), "drive_c/users/%s%s%s", user, sub[ 0 ] ? "/" : "", sub );
    sv_path_join ( buf, cap, pfx, rel );
}

static const char* lookup_placeholder (
    const char*           ph_lower,
    const char*           install_path,
    const char*           compat_pfx,
    bool                  use_proton,
    const SvLauncherInfo* launcher,
    char*                 buf,
    size_t                cap
)
{
    buf[ 0 ] = '\0';
    if ( strcmp ( ph_lower, "{{p|game}}" ) == 0 )
    {
        if ( install_path && install_path[ 0 ] )
        {
            sv_strlcpy ( buf, install_path, cap );
            sv_path_normalize ( buf );
            return buf;
        }
        return nullptr;
    }
    if ( strcmp ( ph_lower, "{{p|steam}}" ) == 0 )
    {
        if ( launcher && launcher->steam_path[ 0 ] )
        {
            sv_strlcpy ( buf, launcher->steam_path, cap );
            sv_path_normalize ( buf );
            return buf;
        }
        return nullptr;
    }
    if ( strcmp ( ph_lower, "{{p|username}}" ) == 0 )
    {
        if ( use_proton )
        {
            sv_wine_prefix_user ( compat_pfx, buf, cap );
            return buf;
        }
        const char* u = getenv ( "USER" );
        if ( !u || !u[ 0 ] )
        {
            struct passwd* pw = getpwuid ( getuid () );
            u                 = pw ? pw->pw_name : "user";
        }
        sv_strlcpy ( buf, u, cap );
        return buf;
    }

    if ( use_proton && compat_pfx && compat_pfx[ 0 ] )
    {
        char wuser[ 128 ];
        sv_wine_prefix_user ( compat_pfx, wuser, sizeof ( wuser ) );
        if ( strcmp ( ph_lower, "{{p|userprofile}}" ) == 0 )
        {
            pfx_user_path ( buf, cap, compat_pfx, wuser, "" );
            return buf;
        }
        if ( strcmp ( ph_lower, "{{p|userprofile/documents}}" ) == 0 )
        {
            pfx_user_path ( buf, cap, compat_pfx, wuser, "Documents" );
            return buf;
        }
        if ( strcmp ( ph_lower, "{{p|userprofile/appdata/locallow}}" ) == 0 )
        {
            pfx_user_path ( buf, cap, compat_pfx, wuser, "AppData/LocalLow" );
            return buf;
        }
        if ( strcmp ( ph_lower, "{{p|appdata}}" ) == 0 )
        {
            pfx_user_path ( buf, cap, compat_pfx, wuser, "AppData/Roaming" );
            return buf;
        }
        if ( strcmp ( ph_lower, "{{p|localappdata}}" ) == 0 )
        {
            pfx_user_path ( buf, cap, compat_pfx, wuser, "AppData/Local" );
            return buf;
        }
        if ( strcmp ( ph_lower, "{{p|programdata}}" ) == 0 )
        {
            sv_path_join ( buf, cap, compat_pfx, "drive_c/ProgramData" );
            return buf;
        }
        if ( strcmp ( ph_lower, "{{p|public}}" ) == 0 )
        {
            sv_path_join ( buf, cap, compat_pfx, "drive_c/users/Public" );
            return buf;
        }
        if ( strcmp ( ph_lower, "{{p|programfiles}}" ) == 0 )
        {
            sv_path_join ( buf, cap, compat_pfx, "drive_c/Program Files" );
            return buf;
        }
        if ( strcmp ( ph_lower, "{{p|programfilesx86}}" ) == 0 )
        {
            sv_path_join ( buf, cap, compat_pfx, "drive_c/Program Files (x86)" );
            return buf;
        }
        if ( strcmp ( ph_lower, "{{p|windir}}" ) == 0 )
        {
            sv_path_join ( buf, cap, compat_pfx, "drive_c/windows" );
            return buf;
        }
        return nullptr;
    }

    // Native Linux XDG / Home mapping
    char home[ SV_MAX_PATH ];
    sv_get_home_dir ( home, sizeof ( home ) );
    if ( strcmp ( ph_lower, "{{p|userprofile}}" ) == 0 )
    {
        sv_strlcpy ( buf, home, cap );
        return buf;
    }
    if ( strcmp ( ph_lower, "{{p|userprofile/documents}}" ) == 0 )
    {
        sv_path_join ( buf, cap, home, "Documents" );
        return buf;
    }
    if ( strcmp ( ph_lower, "{{p|appdata}}" ) == 0 )
    {
        const char* xdg = getenv ( "XDG_CONFIG_HOME" );
        if ( xdg && xdg[ 0 ] )
            sv_strlcpy ( buf, xdg, cap );
        else
            sv_path_join ( buf, cap, home, ".config" );
        return buf;
    }
    if ( strcmp ( ph_lower, "{{p|localappdata}}" ) == 0
         || strcmp ( ph_lower, "{{p|userprofile/appdata/locallow}}" ) == 0 )
    {
        const char* xdg = getenv ( "XDG_DATA_HOME" );
        if ( xdg && xdg[ 0 ] )
            sv_strlcpy ( buf, xdg, cap );
        else
            sv_path_join ( buf, cap, home, ".local/share" );
        return buf;
    }
    return nullptr;
}

static bool expand_non_uid_placeholders (
    const char*           templated_path,
    const char*           install_path,
    const char*           compat_pfx,
    bool                  use_proton,
    const SvLauncherInfo* launcher,
    char*                 out_base,
    size_t                out_cap
)
{
    char conv[ SV_MAX_PATH ];
    normalize_template_tokens ( templated_path, conv, sizeof ( conv ) );

    size_t      w = 0;
    const char* p = conv;
    while ( *p && w + 1 < out_cap )
    {
        if ( p[ 0 ] == '{' && p[ 1 ] == '{' && ( p[ 2 ] == 'p' || p[ 2 ] == 'P' ) && p[ 3 ] == '|' )
        {
            const char* end = strstr ( p, "}}" );
            if ( !end )
                return false;
            size_t plen = (size_t) ( end + 2 - p );
            if ( plen >= 128 )
                return false;
            char ph[ 128 ];
            for ( size_t i = 0; i < plen; ++i )
            {
                char c  = (char) tolower ( (unsigned char) p[ i ] );
                ph[ i ] = ( c == '\\' ) ? '/' : c;
            }
            ph[ plen ] = '\0';

            if ( strcmp ( ph, "{{p|uid}}" ) == 0 )
            {
                if ( w + 9 >= out_cap )
                    return false;
                memcpy ( out_base + w, "{{p|uid}}", 9 );
                w += 9;
            }
            else
            {
                char        val_buf[ SV_MAX_PATH ] = "";
                const char* rep                    = lookup_placeholder (
                    ph,
                    install_path,
                    compat_pfx,
                    use_proton,
                    launcher,
                    val_buf,
                    sizeof ( val_buf )
                );
                if ( !rep || !rep[ 0 ] )
                    return false;
                size_t rlen = strlen ( rep );
                if ( w + rlen >= out_cap )
                    return false;
                memcpy ( out_base + w, rep, rlen );
                w += rlen;
            }
            p = end + 2;
        }
        else
        {
            out_base[ w++ ] = *p++;
        }
    }
    out_base[ w ] = '\0';
    sv_path_normalize ( out_base );
    return true;
}

static void replace_uid_token ( const char* src, const char* uid_val, char* out, size_t cap )
{
    char tmp[ SV_MAX_PATH ];
    sv_strlcpy ( tmp, src, sizeof ( tmp ) );
    const char* hit = nullptr;
    while ( ( hit = sv_strcasestr ( tmp, "{{p|uid}}" ) ) != nullptr )
    {
        char   buf[ SV_MAX_PATH ];
        size_t pre = (size_t) ( hit - tmp );
        snprintf ( buf, sizeof ( buf ), "%.*s%s%s", (int) pre, tmp, uid_val, hit + 9 );
        sv_strlcpy ( tmp, buf, sizeof ( tmp ) );
    }
    sv_strlcpy ( out, tmp, cap );
}

static void build_final_template (
    const char*           resolved_path,
    const char*           install_path,
    const char*           compat_pfx,
    bool                  use_proton,
    const SvLauncherInfo* launcher,
    char*                 out,
    size_t                cap
)
{
    char norm[ SV_MAX_PATH ];
    sv_strlcpy ( norm, resolved_path, sizeof ( norm ) );
    sv_path_normalize ( norm );

    struct
    {
        const char* ph;
        char        val[ SV_MAX_PATH ];
    } reps[ 16 ];
    int         rc    = 0;
    const char* phs[] = {
        "{{p|game}}",
        "{{p|steam}}",
        "{{p|userprofile/documents}}",
        "{{p|userprofile/appdata/locallow}}",
        "{{p|appdata}}",
        "{{p|localappdata}}",
        "{{p|programdata}}",
        "{{p|programfilesx86}}",
        "{{p|programfiles}}",
        "{{p|public}}",
        "{{p|windir}}",
        "{{p|userprofile}}"
    };
    for ( size_t i = 0; i < sizeof ( phs ) / sizeof ( phs[ 0 ] ); ++i )
    {
        char        vbuf[ SV_MAX_PATH ] = "";
        const char* v =
            lookup_placeholder ( phs[ i ], install_path, compat_pfx, use_proton, launcher, vbuf, sizeof ( vbuf ) );
        if ( v && v[ 0 ] )
        {
            reps[ rc ].ph = phs[ i ];
            sv_strlcpy ( reps[ rc ].val, v, sizeof ( reps[ rc ].val ) );
            sv_path_normalize ( reps[ rc ].val );
            ++rc;
        }
    }
    int    best     = -1;
    size_t best_len = 0;
    for ( int i = 0; i < rc; ++i )
    {
        size_t vlen = strlen ( reps[ i ].val );
        if ( vlen > best_len && sv_strncasecmp ( norm, reps[ i ].val, vlen ) == 0
             && ( norm[ vlen ] == '\0' || norm[ vlen ] == '/' ) )
        {
            best     = i;
            best_len = vlen;
        }
    }
    if ( best >= 0 )
    {
        snprintf ( out, cap, "%s%s", reps[ best ].ph, norm + best_len );
    }
    else
    {
        sv_strlcpy ( out, norm, cap );
    }
}

static void resolve_mode (
    const char*           templated_path,
    const char*           install_path,
    const char*           compat_pfx,
    bool                  use_proton,
    const SvLauncherInfo* launcher,
    bool                  backup_all_accounts,
    SvStrList*            resolved_list,
    bool*                 used_proton_flags
)
{
    char base[ SV_MAX_PATH ];
    if ( !expand_non_uid_placeholders (
             templated_path,
             install_path,
             compat_pfx,
             use_proton,
             launcher,
             base,
             sizeof ( base )
         ) )
        return;

    SvStrList local_res;
    sv_strlist_init ( &local_res );
    bool has_uid = sv_strcasestr ( base, "{{p|uid}}" ) != nullptr;

    if ( !has_uid )
    {
        sv_glob_expand ( base, &local_res );
    }
    else if ( backup_all_accounts )
    {
        char wc[ SV_MAX_PATH ];
        replace_uid_token ( base, "*", wc, sizeof ( wc ) );
        sv_glob_expand ( wc, &local_res );
    }
    else
    {
        if ( launcher && launcher->steam_account_id[ 0 ] )
        {
            char cand[ SV_MAX_PATH ];
            replace_uid_token ( base, launcher->steam_account_id, cand, sizeof ( cand ) );
            sv_glob_expand ( cand, &local_res );
        }
        if ( local_res.count == 0 && launcher && launcher->steam_id64[ 0 ] )
        {
            char cand[ SV_MAX_PATH ];
            replace_uid_token ( base, launcher->steam_id64, cand, sizeof ( cand ) );
            sv_glob_expand ( cand, &local_res );
        }
        if ( local_res.count == 0 )
        {
            char wc[ SV_MAX_PATH ];
            replace_uid_token ( base, "*", wc, sizeof ( wc ) );
            SvStrList all;
            sv_strlist_init ( &all );
            sv_glob_expand ( wc, &all );
            if ( all.count > 0 )
            {
                size_t   best_i  = 0;
                uint64_t best_mt = 0;
                for ( size_t i = 0; i < all.count; ++i )
                {
                    uint64_t mt = 0;
                    sv_walk_stats ( all.items[ i ], true, nullptr, &mt, nullptr );
                    if ( mt >= best_mt )
                    {
                        best_mt = mt;
                        best_i  = i;
                    }
                }
                sv_strlist_push_unique_ci ( &local_res, all.items[ best_i ] );
            }
            sv_strlist_free ( &all );
        }
    }

    for ( size_t i = 0; i < local_res.count; ++i )
    {
        if ( !sv_strlist_contains_ci ( resolved_list, local_res.items[ i ] ) )
        {
            size_t idx = resolved_list->count;
            if ( sv_strlist_push ( resolved_list, local_res.items[ i ] ) && used_proton_flags && idx < 256 )
            {
                used_proton_flags[ idx ] = use_proton;
            }
        }
    }
    sv_strlist_free ( &local_res );
}

void sv_resolve_template_paths_ex (
    const char*           templated_path,
    bool                  is_registry,
    const char*           install_path,
    const char*           compat_pfx,
    const SvLauncherInfo* launcher,
    bool                  backup_all_accounts,
    SvResolvedPath**      out_paths,
    size_t*               out_count
)
{
    *out_paths = nullptr;
    *out_count = 0;
    if ( is_registry || !templated_path || !templated_path[ 0 ] )
        return;

    SvStrList resolved_list;
    sv_strlist_init ( &resolved_list );
    bool proton_flags[ 256 ] = { false };

    if ( compat_pfx && compat_pfx[ 0 ] )
    {
        resolve_mode (
            templated_path,
            install_path,
            compat_pfx,
            true,
            launcher,
            backup_all_accounts,
            &resolved_list,
            proton_flags
        );
    }
    resolve_mode (
        templated_path,
        install_path,
        compat_pfx,
        false,
        launcher,
        backup_all_accounts,
        &resolved_list,
        proton_flags
    );

    if ( resolved_list.count > 0 )
    {
        SvResolvedPath* arr = (SvResolvedPath*) calloc ( resolved_list.count, sizeof ( SvResolvedPath ) );
        if ( arr )
        {
            size_t valid = 0;
            for ( size_t i = 0; i < resolved_list.count; ++i )
            {
                uint64_t sz = 0, mt = 0, files = 0;
                sv_walk_stats ( resolved_list.items[ i ], true, &sz, &mt, &files );
                if ( sz == 0 && files == 0 )
                    continue;
                sv_strlcpy ( arr[ valid ].template_str, templated_path, sizeof ( arr[ valid ].template_str ) );
                bool up = ( i < 256 ) ? proton_flags[ i ] : false;
                if ( !up )
                {
                    sv_strlcpy ( arr[ valid ].prefix_key, "native", sizeof ( arr[ valid ].prefix_key ) );
                }
                else if ( launcher && sv_strlist_contains_ci ( &launcher->wine_prefixes, compat_pfx ) )
                {
                    sv_wine_prefix_key ( compat_pfx, arr[ valid ].prefix_key );
                }
                build_final_template (
                    resolved_list.items[ i ],
                    install_path,
                    compat_pfx,
                    up,
                    launcher,
                    arr[ valid ].final_template,
                    sizeof ( arr[ valid ].final_template )
                );
                sv_strlcpy ( arr[ valid ].resolved, resolved_list.items[ i ], sizeof ( arr[ valid ].resolved ) );
                arr[ valid ].type       = sv_dir_exists ( resolved_list.items[ i ] ) ? SV_PATH_DIR : SV_PATH_FILE;
                arr[ valid ].size_bytes = sz;
                arr[ valid ].mtime_ms   = mt;
                ++valid;
            }
            if ( valid > 0 )
            {
                *out_paths = arr;
                *out_count = valid;
            }
            else
            {
                free ( arr );
            }
        }
    }
    sv_strlist_free ( &resolved_list );
}

void sv_resolve_template_paths (
    const char*           templated_path,
    bool                  is_registry,
    const char*           install_path,
    const SvLauncherInfo* launcher,
    bool                  backup_all_accounts,
    SvResolvedPath**      out_paths,
    size_t*               out_count
)
{
    sv_resolve_template_paths_ex (
        templated_path,
        is_registry,
        install_path,
        nullptr,
        launcher,
        backup_all_accounts,
        out_paths,
        out_count
    );
}

bool sv_resolve_restore_path_ex (
    const char*           templated_path,
    const char*           install_folder,
    const char*           compat_pfx,
    const SvLauncherInfo* launcher,
    char*                 out_path,
    size_t                out_cap
)
{
    if ( !templated_path || !out_path || out_cap == 0 )
        return false;
    char install_path[ SV_MAX_PATH ] = "";
    if ( install_folder && install_folder[ 0 ] && launcher )
    {
        sv_launcher_find_install ( launcher, install_folder, nullptr, install_path, sizeof ( install_path ) );
    }
    char base[ SV_MAX_PATH ] = "";
    bool use_proton          = ( compat_pfx && compat_pfx[ 0 ] );
    if ( !expand_non_uid_placeholders (
             templated_path,
             install_path,
             compat_pfx,
             use_proton,
             launcher,
             base,
             sizeof ( base )
         ) )
    {
        if ( use_proton )
        {
            if ( !expand_non_uid_placeholders (
                     templated_path,
                     install_path,
                     nullptr,
                     false,
                     launcher,
                     base,
                     sizeof ( base )
                 ) )
                return false;
        }
        else
        {
            return false;
        }
    }
    if ( sv_strcasestr ( base, "{{p|uid}}" ) != nullptr )
    {
        const char* uid = ( launcher && launcher->steam_account_id[ 0 ] ) ? launcher->steam_account_id : "0";
        replace_uid_token ( base, uid, out_path, out_cap );
    }
    else
    {
        sv_strlcpy ( out_path, base, out_cap );
    }
    return true;
}

bool sv_resolve_restore_path (
    const char*           templated_path,
    const char*           install_folder,
    const SvLauncherInfo* launcher,
    char*                 out_path,
    size_t                out_cap
)
{
    return sv_resolve_restore_path_ex ( templated_path, install_folder, nullptr, launcher, out_path, out_cap );
}

static bool resolved_path_nested ( const SvResolvedPath* child, const SvResolvedPath* parent )
{
    if ( child->type == SV_PATH_REG || parent->type == SV_PATH_REG )
        return false;
    size_t plen = strlen ( parent->resolved );
    size_t clen = strlen ( child->resolved );
    if ( plen == 0 || plen > clen )
        return false;
    if ( sv_strncasecmp ( child->resolved, parent->resolved, plen ) != 0 )
        return false;
    return clen == plen || child->resolved[ plen ] == '/';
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

static void populate_latest_backup_str ( const SvConfig* cfg, const char* game_id, char* out, size_t cap )
{
    if ( !cfg || !game_id || !out || cap == 0 )
        return;
    out[ 0 ] = '\0';
    char safe_id[ SV_MAX_ID ], gdir[ SV_MAX_PATH ];
    sanitize_folder_id ( game_id, safe_id, sizeof ( safe_id ) );
    sv_path_join ( gdir, sizeof ( gdir ), cfg->backup_dir, safe_id );
    DIR* d = opendir ( gdir );
    if ( !d )
        return;
    char           latest[ 32 ] = "";
    struct dirent* ent;
    while ( ( ent = readdir ( d ) ) != nullptr )
    {
        if ( ent->d_name[ 0 ] == '.' )
            continue;
        char full[ SV_MAX_PATH ];
        sv_path_join ( full, sizeof ( full ), gdir, ent->d_name );
        if ( !sv_dir_exists ( full ) )
            continue;
        if ( strcmp ( ent->d_name, latest ) > 0 )
            sv_strlcpy ( latest, ent->d_name, sizeof ( latest ) );
    }
    closedir ( d );
    sv_strlcpy ( out, latest, cap );
}

static bool clone_entry_and_resolve (
    const SvGameEntry*    src,
    const SvLauncherInfo* launcher,
    const SvConfig*       cfg,
    const SvStrList*      mon_en,
    const SvStrList*      mon_dis,
    SvDetectedGame*       out
)
{
    memset ( out, 0, sizeof ( *out ) );
    out->entry = *src;
    sv_strlist_init ( &out->entry.win_templates );
    sv_strlist_init ( &out->entry.reg_templates );
    sv_strlist_init ( &out->entry.exe_names );
    for ( size_t i = 0; i < src->win_templates.count; ++i )
        sv_strlist_push ( &out->entry.win_templates, src->win_templates.items[ i ] );
    for ( size_t i = 0; i < src->reg_templates.count; ++i )
        sv_strlist_push ( &out->entry.reg_templates, src->reg_templates.items[ i ] );
    for ( size_t i = 0; i < src->exe_names.count; ++i )
        sv_strlist_push ( &out->entry.exe_names, src->exe_names.items[ i ] );

    if ( cfg && cfg->install_override_ids.count == cfg->install_override_paths.count )
    {
        for ( size_t oi = 0; oi < cfg->install_override_ids.count; ++oi )
        {
            if ( sv_strcasecmp ( cfg->install_override_ids.items[ oi ], out->entry.id ) == 0 )
            {
                char norm[ SV_MAX_PATH ];
                sv_strlcpy ( norm, cfg->install_override_paths.items[ oi ], sizeof ( norm ) );
                sv_path_normalize ( norm );
                if ( sv_dir_exists ( norm ) )
                {
                    sv_strlcpy ( out->entry.install_path, norm, sizeof ( out->entry.install_path ) );
                    out->entry.is_installed = true;
                }
                break;
            }
        }
    }

    if ( !out->entry.install_path[ 0 ] && launcher )
    {
        out->entry.is_installed = sv_launcher_find_install (
            launcher,
            out->entry.install_folder,
            out->entry.steam_id,
            out->entry.install_path,
            sizeof ( out->entry.install_path )
        );
        if ( !out->entry.is_installed && !out->entry.is_custom
             && sv_launcher_find_install (
                 launcher,
                 out->entry.title,
                 nullptr,
                 out->entry.install_path,
                 sizeof ( out->entry.install_path )
             ) )
        {
            out->entry.is_installed = true;
            sv_strlcpy ( out->entry.install_folder, out->entry.title, sizeof ( out->entry.install_folder ) );
        }
    }
    else if ( out->entry.install_path[ 0 ] )
    {
        out->entry.is_installed = sv_dir_exists ( out->entry.install_path );
    }

    if ( !out->entry.steam_id[ 0 ] && launcher )
    {
        for ( size_t k = 0; k < launcher->steam_app_ids.count; ++k )
        {
            bool match = false;
            if ( out->entry.install_path[ 0 ] && k < launcher->steam_app_dirs.count
                 && sv_strcasecmp ( out->entry.install_path, launcher->steam_app_dirs.items[ k ] ) == 0 )
            {
                match = true;
            }
            else if (
                k < launcher->steam_app_names.count
                && ( sv_strcasecmp ( out->entry.title, launcher->steam_app_names.items[ k ] ) == 0
                     || ( out->entry.install_folder[ 0 ]
                          && sv_strcasecmp ( out->entry.install_folder, launcher->steam_app_names.items[ k ] ) == 0 ) )
            )
            {
                match = true;
            }
            if ( match )
            {
                sv_strlcpy ( out->entry.steam_id, launcher->steam_app_ids.items[ k ], sizeof ( out->entry.steam_id ) );
                if ( !out->entry.install_path[ 0 ] && k < launcher->steam_app_dirs.count )
                {
                    sv_strlcpy (
                        out->entry.install_path,
                        launcher->steam_app_dirs.items[ k ],
                        sizeof ( out->entry.install_path )
                    );
                    out->entry.is_installed = sv_dir_exists ( out->entry.install_path );
                }
                break;
            }
        }
    }

    // Wine/Proton prefix candidates: Steam compatdata, then Heroic/Lutris/Bottles match,
    // then (when nothing matched) every known prefix incl. default ~/.wine.
    const char*        matched[ 2 ];
    const char* const* pfx_list                  = matched;
    size_t             pfx_n                     = 0;
    char               compat_pfx[ SV_MAX_PATH ] = "";
    if ( launcher && out->entry.steam_id[ 0 ] )
    {
        sv_launcher_find_compat_pfx ( launcher, out->entry.steam_id, compat_pfx, sizeof ( compat_pfx ) );
        if ( compat_pfx[ 0 ] )
        {
            if ( !out->entry.is_installed )
                out->entry.is_installed = true;
            matched[ pfx_n++ ] = compat_pfx;
        }
    }
    if ( launcher && launcher->ext_ids.count > 0 )
    {
        int xi = sv_launcher_match_external (
            launcher,
            out->entry.title,
            out->entry.install_folder,
            out->entry.gog_id,
            out->entry.install_path
        );
        if ( xi < 0 && out->entry.zh_cn[ 0 ] )
        {
            xi = sv_launcher_match_external ( launcher, out->entry.zh_cn, nullptr, nullptr, nullptr );
        }
        if ( xi >= 0 )
        {
            const char* xdir = launcher->ext_dirs.items[ xi ];
            const char* xpfx = launcher->ext_prefixes.items[ xi ];
            if ( !out->entry.install_path[ 0 ] && xdir[ 0 ] && sv_dir_exists ( xdir ) )
            {
                sv_strlcpy ( out->entry.install_path, xdir, sizeof ( out->entry.install_path ) );
                out->entry.is_installed = true;
                if ( !out->entry.install_folder[ 0 ] )
                {
                    sv_strlcpy (
                        out->entry.install_folder,
                        sv_path_basename ( xdir ),
                        sizeof ( out->entry.install_folder )
                    );
                }
            }
            if ( xpfx[ 0 ] && strcmp ( xpfx, compat_pfx ) )
                matched[ pfx_n++ ] = xpfx;
        }
    }
    if ( pfx_n == 0 && launcher )
    {
        pfx_n    = launcher->wine_prefixes.count;
        pfx_list = (const char* const*) launcher->wine_prefixes.items;
    }

    if ( out->entry.is_installed && out->entry.exe_names.count == 0 )
    {
        sv_discover_game_exes ( out->entry.install_path, &out->entry.exe_names );
    }

    if ( mon_dis && sv_strlist_contains_ci ( mon_dis, out->entry.id ) )
        out->entry.auto_monitor = false;
    else if ( mon_en && sv_strlist_contains_ci ( mon_en, out->entry.id ) )
        out->entry.auto_monitor = true;

    SvResolvedPath* all     = nullptr;
    size_t          all_cnt = 0;
    for ( size_t i = 0; i < out->entry.win_templates.count; ++i )
    {
        size_t rounds = pfx_n ? pfx_n : 1;
        for ( size_t pi = 0; pi < rounds; ++pi )
        {
            SvResolvedPath* sub     = nullptr;
            size_t          sub_cnt = 0;
            sv_resolve_template_paths_ex (
                out->entry.win_templates.items[ i ],
                false,
                out->entry.install_path,
                pfx_n ? pfx_list[ pi ] : "",
                launcher,
                cfg->backup_all_accounts,
                &sub,
                &sub_cnt
            );
            if ( sub_cnt > 0 )
            {
                SvResolvedPath* next =
                    (SvResolvedPath*) realloc ( all, ( all_cnt + sub_cnt ) * sizeof ( SvResolvedPath ) );
                if ( next )
                {
                    all = next;
                    memcpy ( all + all_cnt, sub, sub_cnt * sizeof ( SvResolvedPath ) );
                    all_cnt += sub_cnt;
                }
                free ( sub );
            }
        }
    }

    if ( all_cnt > 1 )
    {
        size_t kept = 0;
        for ( size_t i = 0; i < all_cnt; ++i )
        {
            bool drop = false;
            for ( size_t j = 0; j < all_cnt && !drop; ++j )
            {
                if ( i == j )
                    continue;
                if ( strcmp ( all[ i ].resolved, all[ j ].resolved ) == 0 )
                    drop = j < i;
                else
                    drop = resolved_path_nested ( &all[ i ], &all[ j ] );
            }
            if ( !drop )
            {
                if ( kept != i )
                    all[ kept ] = all[ i ];
                ++kept;
            }
        }
        all_cnt = kept;
    }

    if ( all_cnt == 0 )
    {
        free ( all );
        sv_game_entry_free ( &out->entry );
        return false;
    }

    for ( size_t i = 0; i < all_cnt; ++i )
    {
        out->save_size += all[ i ].size_bytes;
        if ( all[ i ].mtime_ms > out->latest_mtime_ms )
            out->latest_mtime_ms = all[ i ].mtime_ms;
    }
    out->paths      = all;
    out->path_count = all_cnt;

    const char* detected_plat = sv_launcher_detect_platform (
        launcher,
        out->entry.install_path,
        out->paths,
        out->path_count,
        out->entry.platform
    );
    sv_strlcpy ( out->entry.platform, detected_plat, sizeof ( out->entry.platform ) );
    populate_latest_backup_str ( cfg, out->entry.id, out->latest_backup_str, sizeof ( out->latest_backup_str ) );
    return true;
}

static bool push_detected_game ( SvDetectedGame** res, size_t* cnt, size_t* cap, const SvDetectedGame* d )
{
    if ( *cnt == *cap )
    {
        size_t          next_cap = ( *cap ) * 2;
        SvDetectedGame* next     = (SvDetectedGame*) realloc ( *res, next_cap * sizeof ( SvDetectedGame ) );
        if ( !next )
            return false;
        *res = next;
        *cap = next_cap;
    }
    ( *res )[ ( *cnt )++ ] = *d;
    return true;
}

typedef struct ScanWorkerCtx
{
    const SvGameDb*       db;
    const SvLauncherInfo* launcher;
    const SvConfig*       cfg;
    const SvStrList*      mon_en;
    const SvStrList*      mon_dis;
    size_t                start_idx;
    size_t                end_idx;
    SvDetectedGame*       out;
    size_t                out_cnt;
    size_t                out_cap;
} ScanWorkerCtx;

static void* deep_scan_worker ( void* param )
{
    ScanWorkerCtx* ctx = (ScanWorkerCtx*) param;
    ctx->out_cap       = 32;
    ctx->out           = (SvDetectedGame*) calloc ( ctx->out_cap, sizeof ( SvDetectedGame ) );
    if ( !ctx->out )
        return nullptr;
    for ( size_t i = ctx->start_idx; i < ctx->end_idx; ++i )
    {
        SvDetectedGame det;
        if ( clone_entry_and_resolve (
                 &ctx->db->entries[ i ],
                 ctx->launcher,
                 ctx->cfg,
                 ctx->mon_en,
                 ctx->mon_dis,
                 &det
             ) )
        {
            push_detected_game ( &ctx->out, &ctx->out_cnt, &ctx->out_cap, &det );
        }
    }
    return nullptr;
}

static bool steam_userdata_app_skipped ( const char* appid )
{
    static const char* const skip[] = { "0", "7", "241100", "760", "228980", "431960", "config", nullptr };
    for ( size_t i = 0; skip[ i ]; ++i )
        if ( strcmp ( appid, skip[ i ] ) == 0 )
            return true;
    for ( const char* p = appid; *p; ++p )
        if ( *p < '0' || *p > '9' )
            return true;
    return false;
}

static bool is_numeric_uid_dir ( const char* name )
{
    if ( !name || !name[ 0 ] || strcmp ( name, "0" ) == 0 )
        return false;
    for ( const char* p = name; *p; ++p )
    {
        if ( *p < '0' || *p > '9' )
            return false;
    }
    return true;
}

static void scan_one_steam_userdata_uid (
    const SvGameDb*       db,
    const SvLauncherInfo* launcher,
    const SvConfig*       cfg,
    const SvStrList*      mon_en,
    const SvStrList*      mon_dis,
    const char*           ud_root,
    const char*           uid,
    SvDetectedGame**      res,
    size_t*               cnt,
    size_t*               cap
)
{
    char ud[ SV_MAX_PATH ];
    sv_path_join ( ud, sizeof ( ud ), ud_root, uid );
    DIR* d = opendir ( ud );
    if ( !d )
        return;
    struct dirent* ent;
    while ( ( ent = readdir ( d ) ) != nullptr )
    {
        if ( ent->d_name[ 0 ] == '.' || steam_userdata_app_skipped ( ent->d_name ) )
            continue;
        char app_dir[ SV_MAX_PATH ], remote[ SV_MAX_PATH ];
        sv_path_join ( app_dir, sizeof ( app_dir ), ud, ent->d_name );
        sv_path_join ( remote, sizeof ( remote ), app_dir, "remote" );
        if ( !sv_dir_exists ( remote ) )
            continue;

        uint64_t sz = 0, mt = 0, files = 0;
        sv_walk_stats ( remote, true, &sz, &mt, &files );
        if ( sz == 0 || files == 0 )
            continue;

        char appid[ 32 ] = "";
        sv_strlcpy ( appid, ent->d_name, sizeof ( appid ) );
        char gid[ SV_MAX_ID ];
        snprintf ( gid, sizeof ( gid ), "steam_%s", appid );
        SvDetectedGame* existing = nullptr;
        for ( size_t i = 0; i < *cnt && !existing; ++i )
        {
            const SvGameEntry* e = &( *res )[ i ].entry;
            if ( strcmp ( e->id, gid ) == 0 || strcmp ( e->steam_id, appid ) == 0 )
                existing = &( *res )[ i ];
        }

        SvResolvedPath rp = { 0 };
        snprintf ( rp.template_str, sizeof ( rp.template_str ), "{{p|steam}}/userdata/%s/%s/remote", uid, appid );
        sv_strlcpy ( rp.final_template, rp.template_str, sizeof ( rp.final_template ) );
        sv_strlcpy ( rp.resolved, remote, sizeof ( rp.resolved ) );
        rp.type       = SV_PATH_DIR;
        rp.size_bytes = sz;
        rp.mtime_ms   = mt;

        if ( existing )
        {
            bool covered = false;
            for ( size_t i = 0; i < existing->path_count && !covered; ++i )
            {
                covered = resolved_path_nested ( &rp, &existing->paths[ i ] )
                       || resolved_path_nested ( &existing->paths[ i ], &rp );
            }
            if ( covered )
                continue;
            SvResolvedPath* np =
                (SvResolvedPath*) realloc ( existing->paths, ( existing->path_count + 1 ) * sizeof ( SvResolvedPath ) );
            if ( !np )
                continue;
            existing->paths                           = np;
            existing->paths[ existing->path_count++ ] = rp;
            existing->save_size += sz;
            if ( mt > existing->latest_mtime_ms )
                existing->latest_mtime_ms = mt;
            continue;
        }

        SvDetectedGame det = { 0 };
        sv_strlist_init ( &det.entry.win_templates );
        sv_strlist_init ( &det.entry.reg_templates );
        sv_strlist_init ( &det.entry.exe_names );
        sv_strlcpy ( det.entry.id, gid, sizeof ( det.entry.id ) );
        sv_strlcpy ( det.entry.steam_id, appid, sizeof ( det.entry.steam_id ) );
        sv_strlcpy ( det.entry.platform, "Steam", sizeof ( det.entry.platform ) );
        snprintf ( det.entry.title, sizeof ( det.entry.title ), "Steam App %.32s", appid );
        if ( db )
        {
            for ( size_t k = 0; k < db->count; ++k )
            {
                const SvGameEntry* de = &db->entries[ k ];
                if ( strcmp ( de->steam_id, appid ) != 0 && strcmp ( de->id, gid ) != 0 )
                    continue;
                if ( de->title[ 0 ] )
                    sv_strlcpy ( det.entry.title, de->title, sizeof ( det.entry.title ) );
                sv_strlcpy ( det.entry.zh_cn, de->zh_cn, sizeof ( det.entry.zh_cn ) );
                sv_strlcpy ( det.entry.install_folder, de->install_folder, sizeof ( det.entry.install_folder ) );
                if ( de->gog_id[ 0 ] )
                    sv_strlcpy ( det.entry.gog_id, de->gog_id, sizeof ( det.entry.gog_id ) );
                for ( size_t x = 0; x < de->exe_names.count; ++x )
                    sv_strlist_push ( &det.entry.exe_names, de->exe_names.items[ x ] );
                break;
            }
        }
        if ( launcher )
        {
            for ( size_t k = 0; k < launcher->steam_app_ids.count; ++k )
            {
                if ( strcmp ( launcher->steam_app_ids.items[ k ], appid ) != 0 )
                    continue;
                if ( k < launcher->steam_app_names.count )
                    sv_strlcpy ( det.entry.title, launcher->steam_app_names.items[ k ], sizeof ( det.entry.title ) );
                if ( k < launcher->steam_app_dirs.count )
                {
                    sv_strlcpy (
                        det.entry.install_path,
                        launcher->steam_app_dirs.items[ k ],
                        sizeof ( det.entry.install_path )
                    );
                    det.entry.is_installed = sv_dir_exists ( det.entry.install_path );
                }
                break;
            }
            if ( !det.entry.is_installed )
            {
                det.entry.is_installed = sv_launcher_find_install (
                    launcher,
                    det.entry.install_folder,
                    appid,
                    det.entry.install_path,
                    sizeof ( det.entry.install_path )
                );
            }
        }
        if ( det.entry.is_installed && det.entry.exe_names.count == 0 )
        {
            sv_discover_game_exes ( det.entry.install_path, &det.entry.exe_names );
        }
        det.entry.auto_monitor = !( mon_dis && sv_strlist_contains_ci ( mon_dis, gid ) );
        if ( mon_en && sv_strlist_contains_ci ( mon_en, gid ) )
            det.entry.auto_monitor = true;
        sv_strlist_push ( &det.entry.win_templates, rp.template_str );
        det.paths = (SvResolvedPath*) calloc ( 1, sizeof ( SvResolvedPath ) );
        if ( !det.paths )
        {
            sv_game_entry_free ( &det.entry );
            continue;
        }
        det.paths[ 0 ]      = rp;
        det.path_count      = 1;
        det.save_size       = sz;
        det.latest_mtime_ms = mt;
        populate_latest_backup_str ( cfg, gid, det.latest_backup_str, sizeof ( det.latest_backup_str ) );
        if ( !push_detected_game ( res, cnt, cap, &det ) )
        {
            free ( det.paths );
            sv_game_entry_free ( &det.entry );
        }
    }
    closedir ( d );
}

static void scan_steam_userdata_remote (
    const SvGameDb*       db,
    const SvLauncherInfo* launcher,
    const SvConfig*       cfg,
    const SvStrList*      mon_en,
    const SvStrList*      mon_dis,
    SvDetectedGame**      res,
    size_t*               cnt,
    size_t*               cap
)
{
    if ( !launcher || !launcher->steam_path[ 0 ] )
        return;
    char ud_root[ SV_MAX_PATH ];
    sv_path_join ( ud_root, sizeof ( ud_root ), launcher->steam_path, "userdata" );
    if ( !sv_dir_exists ( ud_root ) )
        return;

    if ( !cfg->backup_all_accounts && launcher->steam_account_id[ 0 ] )
    {
        char primary[ SV_MAX_PATH ];
        sv_path_join ( primary, sizeof ( primary ), ud_root, launcher->steam_account_id );
        if ( sv_dir_exists ( primary ) )
        {
            scan_one_steam_userdata_uid (
                db,
                launcher,
                cfg,
                mon_en,
                mon_dis,
                ud_root,
                launcher->steam_account_id,
                res,
                cnt,
                cap
            );
            return;
        }
    }

    DIR* d = opendir ( ud_root );
    if ( !d )
        return;
    struct dirent* ent;
    while ( ( ent = readdir ( d ) ) != nullptr )
    {
        if ( !is_numeric_uid_dir ( ent->d_name ) )
            continue;
        char sub[ SV_MAX_PATH ];
        sv_path_join ( sub, sizeof ( sub ), ud_root, ent->d_name );
        if ( sv_dir_exists ( sub ) )
        {
            scan_one_steam_userdata_uid ( db, launcher, cfg, mon_en, mon_dis, ud_root, ent->d_name, res, cnt, cap );
        }
    }
    closedir ( d );
}

void sv_scan_games (
    const SvGameDb*       db,
    const SvLauncherInfo* launcher,
    const SvConfig*       cfg,
    const SvGameEntry*    custom_games,
    size_t                custom_count,
    bool                  deep_scan,
    SvDetectedGame**      out_games,
    size_t*               out_count
)
{
    (void) deep_scan;
    *out_games = nullptr;
    *out_count = 0;
    if ( !cfg )
        return;

    SvStrList mon_en, mon_dis;
    sv_monitor_prefs_load ( nullptr, &mon_en, &mon_dis );

    size_t          cap = 64;
    SvDetectedGame* res = (SvDetectedGame*) calloc ( cap, sizeof ( SvDetectedGame ) );
    if ( !res )
    {
        sv_strlist_free ( &mon_en );
        sv_strlist_free ( &mon_dis );
        return;
    }
    size_t cnt = 0;

    if ( db )
    {
        if ( db->count >= 512 )
        {
            enum
            {
                N_THREADS = 8
            };
            ScanWorkerCtx ctxs[ N_THREADS ]    = { 0 };
            pthread_t     ths[ N_THREADS ]     = { 0 };
            bool          created[ N_THREADS ] = { false };
            size_t        chunk                = ( db->count + N_THREADS - 1 ) / N_THREADS;
            for ( int t = 0; t < N_THREADS; ++t )
            {
                size_t s = (size_t) t * chunk;
                size_t e = s + chunk;
                if ( s > db->count )
                    s = db->count;
                if ( e > db->count )
                    e = db->count;
                ctxs[ t ].db        = db;
                ctxs[ t ].launcher  = launcher;
                ctxs[ t ].cfg       = cfg;
                ctxs[ t ].mon_en    = &mon_en;
                ctxs[ t ].mon_dis   = &mon_dis;
                ctxs[ t ].start_idx = s;
                ctxs[ t ].end_idx   = e;
                if ( pthread_create ( &ths[ t ], nullptr, deep_scan_worker, &ctxs[ t ] ) == 0 )
                {
                    created[ t ] = true;
                }
                else
                {
                    deep_scan_worker ( &ctxs[ t ] );
                }
            }
            for ( int t = 0; t < N_THREADS; ++t )
            {
                if ( created[ t ] )
                    pthread_join ( ths[ t ], nullptr );
                for ( size_t k = 0; k < ctxs[ t ].out_cnt; ++k )
                {
                    push_detected_game ( &res, &cnt, &cap, &ctxs[ t ].out[ k ] );
                }
                free ( ctxs[ t ].out );
            }
        }
        else
        {
            for ( size_t i = 0; i < db->count; ++i )
            {
                SvDetectedGame det;
                if ( clone_entry_and_resolve ( &db->entries[ i ], launcher, cfg, &mon_en, &mon_dis, &det ) )
                {
                    push_detected_game ( &res, &cnt, &cap, &det );
                }
            }
        }
    }

    scan_steam_userdata_remote ( db, launcher, cfg, &mon_en, &mon_dis, &res, &cnt, &cap );

    if ( custom_games )
    {
        for ( size_t i = 0; i < custom_count; ++i )
        {
            SvDetectedGame det;
            if ( clone_entry_and_resolve ( &custom_games[ i ], launcher, cfg, &mon_en, &mon_dis, &det ) )
            {
                push_detected_game ( &res, &cnt, &cap, &det );
            }
        }
    }

    sv_strlist_free ( &mon_en );
    sv_strlist_free ( &mon_dis );

    cnt = sv_names_prune_excluded ( res, cnt );
    sv_names_apply ( res, cnt );
    for ( size_t i = 0; i < cnt; ++i )
    {
        SvGameEntry* e = &res[ i ].entry;
        if ( !sv_file_exists ( e->poster_path ) )
        {
            sv_poster_find_local ( e, launcher, cfg, e->poster_path, sizeof ( e->poster_path ) );
        }
    }
    *out_games = res;
    *out_count = cnt;
}

void sv_detected_games_free ( SvDetectedGame* games, size_t count )
{
    if ( !games )
        return;
    for ( size_t i = 0; i < count; ++i )
    {
        sv_game_entry_free ( &games[ i ].entry );
        free ( games[ i ].paths );
    }
    free ( games );
}
