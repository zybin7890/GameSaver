#include "sv_gamedb.h"

#include "sv_config.h"
#include "sv_launcher.h"
#include "sv_names.h"

#include <ctype.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
    wchar_t     aw[ SV_MAX_NAME ], bw[ SV_MAX_NAME ];
    sv_utf8_to_wide_buf ( an, aw, SV_MAX_NAME );
    sv_utf8_to_wide_buf ( bn, bw, SV_MAX_NAME );
    int collation =
        CompareStringEx ( L"zh-CN", NORM_IGNORECASE | SORT_DIGITSASNUMBERS, aw, -1, bw, -1, nullptr, nullptr, 0 );
    cmp = collation ? collation - CSTR_EQUAL : sv_strcasecmp ( an, bn );
    if ( cmp )
        return mode == SV_SORT_NAME_DESC ? ( cmp < 0 ? 1 : -1 ) : cmp;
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
    const char* reg_tpl;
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
        "{{p|appdata}}\\EldenRing\\{{p|uid}}",
        nullptr,
        nullptr,
        "eldenring.exe",
        nullptr },
    { "steam_2358720",
        "Black Myth: Wukong",
        "黑神话：悟空",
        "BlackMythWukong",
        "2358720",
        "Steam",
        "{{p|localappdata}}\\b1\\Saved\\SaveGames\\{{p|uid}}",
        "{{p|game}}\\b1\\Saved\\SaveGames",
        nullptr,
        "b1-Win64-Shipping.exe",
        "b1.exe" },
    { "steam_1091500",
        "Cyberpunk 2077",
        "赛博朋克 2077",
        "Cyberpunk 2077",
        "1091500",
        "Steam",
        "{{p|userprofile}}\\Saved Games\\CD Projekt Red\\Cyberpunk 2077",
        nullptr,
        nullptr,
        "Cyberpunk2077.exe",
        nullptr },
    { "steam_1086940",
        "Baldur's Gate 3",
        "博德之门 3",
        "Baldurs Gate 3",
        "1086940",
        "Steam",
        "{{p|localappdata}}\\Larian Studios\\Baldur's Gate 3\\PlayerProfiles",
        nullptr,
        nullptr,
        "bg3.exe",
        "bg3_dx11.exe" },
    { "steam_292030",
        "The Witcher 3: Wild Hunt",
        "巫师 3：狂猎",
        "The Witcher 3",
        "292030",
        "Steam",
        "{{p|userprofile/documents}}\\The Witcher 3\\gamesaves",
        nullptr,
        nullptr,
        "witcher3.exe",
        nullptr },
    { "steam_814380",
        "Sekiro: Shadows Die Twice",
        "只狼：影逝二度",
        "Sekiro",
        "814380",
        "Steam",
        "{{p|appdata}}\\Sekiro\\{{p|uid}}",
        nullptr,
        nullptr,
        "sekiro.exe",
        nullptr },
    { "steam_374320",
        "DARK SOULS III",
        "黑暗之魂 3",
        "DARK SOULS III",
        "374320",
        "Steam",
        "{{p|appdata}}\\DarkSoulsIII\\{{p|uid}}",
        nullptr,
        nullptr,
        "DarkSoulsIII.exe",
        nullptr },
    { "steam_1174180",
        "Red Dead Redemption 2",
        "荒野大镖客：救赎 2",
        "Red Dead Redemption 2",
        "1174180",
        "Steam",
        "{{p|userprofile/documents}}\\Rockstar Games\\Red Dead Redemption 2\\Profiles",
        nullptr,
        nullptr,
        "RDR2.exe",
        nullptr },
    { "steam_271590",
        "Grand Theft Auto V",
        "侠盗猎车手 V",
        "Grand Theft Auto V",
        "271590",
        "Steam",
        "{{p|userprofile/documents}}\\Rockstar Games\\GTA V\\Profiles",
        nullptr,
        nullptr,
        "GTA5.exe",
        nullptr },
    { "steam_367520",
        "Hollow Knight",
        "空洞骑士",
        "Hollow Knight",
        "367520",
        "Steam",
        "{{p|userprofile/appdata/locallow}}\\Team Cherry\\Hollow Knight",
        nullptr,
        nullptr,
        "hollow_knight.exe",
        nullptr },
    { "steam_1145360",
        "Hades",
        "黑帝斯",
        "Hades",
        "1145360",
        "Steam",
        "{{p|userprofile/documents}}\\Saved Games\\Hades",
        nullptr,
        nullptr,
        "Hades.exe",
        nullptr },
    { "steam_1145350",
        "Hades II",
        "黑帝斯 II",
        "Hades II",
        "1145350",
        "Steam",
        "{{p|userprofile/documents}}\\Saved Games\\Hades II",
        nullptr,
        nullptr,
        "Hades2.exe",
        nullptr },
    { "steam_413150",
        "Stardew Valley",
        "星露谷物语",
        "Stardew Valley",
        "413150",
        "Steam",
        "{{p|appdata}}\\StardewValley\\Saves",
        nullptr,
        nullptr,
        "Stardew Valley.exe",
        nullptr },
    { "steam_105600",
        "Terraria",
        "泰拉瑞亚",
        "Terraria",
        "105600",
        "Steam",
        "{{p|userprofile/documents}}\\My Games\\Terraria",
        nullptr,
        nullptr,
        "Terraria.exe",
        nullptr },
    { "steam_582010",
        "Monster Hunter: World",
        "怪物猎人：世界",
        "Monster Hunter World",
        "582010",
        "Steam",
        "{{p|steam}}\\userdata\\{{p|uid}}\\582010\\remote",
        nullptr,
        nullptr,
        "MonsterHunterWorld.exe",
        nullptr },
    { "steam_1446780",
        "MONSTER HUNTER RISE",
        "怪物猎人：崛起",
        "MonsterHunterRise",
        "1446780",
        "Steam",
        "{{p|steam}}\\userdata\\{{p|uid}}\\1446780\\remote",
        nullptr,
        nullptr,
        "MonsterHunterRise.exe",
        nullptr },
    { "steam_1623730",
        "Palworld",
        "幻兽帕鲁",
        "Palworld",
        "1623730",
        "Steam",
        "{{p|localappdata}}\\Pal\\Saved\\SaveGames",
        nullptr,
        nullptr,
        "Palworld-Win64-Shipping.exe",
        nullptr },
    { "steam_489830",
        "The Elder Scrolls V: Skyrim Special Edition",
        "上古卷轴 V：天际 特别版",
        "Skyrim Special Edition",
        "489830",
        "Steam",
        "{{p|userprofile/documents}}\\My Games\\Skyrim Special Edition\\Saves",
        nullptr,
        nullptr,
        "SkyrimSE.exe",
        nullptr },
    { "steam_377160",
        "Fallout 4",
        "辐射 4",
        "Fallout 4",
        "377160",
        "Steam",
        "{{p|userprofile/documents}}\\My Games\\Fallout4\\Saves",
        nullptr,
        nullptr,
        "Fallout4.exe",
        nullptr },
    { "steam_289070",
        "Sid Meier's Civilization VI",
        "文明 VI",
        "Sid Meier's Civilization VI",
        "289070",
        "Steam",
        "{{p|userprofile/documents}}\\My Games\\Sid Meier's Civilization VI\\Saves",
        nullptr,
        nullptr,
        "CivilizationVI.exe",
        "CivilizationVI_DX12.exe" },
    { "steam_427520",
        "Factorio",
        "异星工厂",
        "Factorio",
        "427520",
        "Steam",
        "{{p|appdata}}\\Factorio\\saves",
        nullptr,
        nullptr,
        "factorio.exe",
        nullptr },
    { "steam_264710",
        "Subnautica",
        "深海迷航",
        "Subnautica",
        "264710",
        "Steam",
        "{{p|userprofile/appdata/locallow}}\\Unknown Worlds\\Subnautica\\Subnautica\\SavedGames",
        nullptr,
        nullptr,
        "Subnautica.exe",
        nullptr },
    { "steam_524220",
        "NieR:Automata",
        "尼尔：机械纪元",
        "NieRAutomata",
        "524220",
        "Steam",
        "{{p|userprofile/documents}}\\My Games\\NieR_Automata",
        nullptr,
        nullptr,
        "NieRAutomata.exe",
        nullptr },
    { "steam_1593500",
        "God of War",
        "战神",
        "GodOfWar",
        "1593500",
        "Steam",
        "{{p|userprofile}}\\Saved Games\\God of War",
        nullptr,
        nullptr,
        "GoW.exe",
        nullptr },
    { "steam_1817070",
        "Marvel's Spider-Man Remastered",
        "漫威蜘蛛侠 重制版",
        "Marvel's Spider-Man Remastered",
        "1817070",
        "Steam",
        "{{p|userprofile/documents}}\\Marvel's Spider-Man Remastered",
        nullptr,
        nullptr,
        "Spider-Man.exe",
        nullptr },
    { "steam_1888930",
        "The Last of Us Part I",
        "最后生还者 第一部",
        "The Last of Us Part I",
        "1888930",
        "Steam",
        "{{p|userprofile}}\\Saved Games\\The Last of Us Part I\\users",
        nullptr,
        nullptr,
        "tlou-i.exe",
        nullptr },
    { "steam_2050650",
        "Resident Evil 4",
        "生化危机 4 重制版",
        "RESIDENT EVIL 4  BIOHAZARD RE4",
        "2050650",
        "Steam",
        "{{p|steam}}\\userdata\\{{p|uid}}\\2050650\\remote\\win64_save",
        nullptr,
        nullptr,
        "re4.exe",
        nullptr },
    { "steam_1196590",
        "Resident Evil Village",
        "生化危机 8：村庄",
        "Resident Evil Village BIOHAZARD VILLAGE",
        "1196590",
        "Steam",
        "{{p|steam}}\\userdata\\{{p|uid}}\\1196590\\remote\\win64_save",
        nullptr,
        nullptr,
        "re8.exe",
        nullptr },
    { "steam_1794680",
        "Vampire Survivors",
        "吸血鬼幸存者",
        "Vampire Survivors",
        "1794680",
        "Steam",
        "{{p|appdata}}\\Vampire_Survivors\\saves",
        "{{p|steam}}\\userdata\\{{p|uid}}\\1794680\\remote",
        nullptr,
        "VampireSurvivors.exe",
        nullptr },
    { "steam_646570",
        "Slay the Spire",
        "杀戮尖塔",
        "SlayTheSpire",
        "646570",
        "Steam",
        "{{p|game}}\\saves",
        nullptr,
        nullptr,
        "SlayTheSpire.exe",
        nullptr },
    { "steam_504230",
        "Celeste",
        "蔚蓝",
        "Celeste",
        "504230",
        "Steam",
        "{{p|game}}\\Saves",
        nullptr,
        nullptr,
        "Celeste.exe",
        nullptr },
    { "steam_632360",
        "Risk of Rain 2",
        "雨中冒险 2",
        "Risk of Rain 2",
        "632360",
        "Steam",
        "{{p|steam}}\\userdata\\{{p|uid}}\\632360\\remote\\UserProfiles",
        nullptr,
        nullptr,
        "Risk of Rain 2.exe",
        nullptr },
    { "steam_892970",
        "Valheim",
        "英灵神殿",
        "Valheim",
        "892970",
        "Steam",
        "{{p|userprofile/appdata/locallow}}\\IronGate\\Valheim",
        nullptr,
        nullptr,
        "valheim.exe",
        nullptr },
    { "steam_548430",
        "Deep Rock Galactic",
        "深岩银河",
        "Deep Rock Galactic",
        "548430",
        "Steam",
        "{{p|game}}\\FSD\\Saved\\SaveGames",
        nullptr,
        nullptr,
        "FSD.exe",
        "FSD-Win64-Shipping.exe" },
    { "steam_1938090",
        "Call of Duty",
        "使命召唤",
        "Call of Duty HQ",
        "1938090",
        "Steam",
        "{{p|userprofile/documents}}\\Call of Duty\\players",
        nullptr,
        nullptr,
        "cod.exe",
        nullptr },

    { "steam_227300",
        "Euro Truck Simulator 2",
        "欧洲卡车模拟 2",
        "Euro Truck Simulator 2",
        "227300",
        "Steam",
        "{{p|userprofile/documents}}\\Euro Truck Simulator 2\\profiles",
        nullptr,
        nullptr,
        "eurotrucks2.exe",
        nullptr },
    { "steam_1364780",
        "Street Fighter 6",
        "街头霸王 6",
        "Street Fighter 6",
        "1364780",
        "Steam",
        "{{p|steam}}\\userdata\\{{p|uid}}\\1364780\\remote\\win64_save",
        nullptr,
        nullptr,
        "StreetFighter6.exe",
        nullptr },
    { "steam_990080",
        "Hogwarts Legacy",
        "霍格沃茨之遗",
        "Hogwarts Legacy",
        "990080",
        "Steam",
        "{{p|localappdata}}\\Hogwarts Legacy\\Saved\\SaveGames",
        nullptr,
        nullptr,
        "HogwartsLegacy.exe",
        nullptr },
};

static void restore_placeholder_slashes ( char* path )
{
    if ( !path )
        return;
    for ( char* p = path; *p; ++p )
    {
        if ( p[ 0 ] == '{' && p[ 1 ] == '{' )
        {
            char* end = strstr ( p + 2, "}}" );
            if ( !end )
                break;
            for ( char* q = p + 2; q < end; ++q )
            {
                if ( *q == '\\' )
                    *q = '/';
            }
            p = end + 1;
        }
    }
}

bool sv_is_non_save_filename ( const char* filename )
{
    if ( !filename || !filename[ 0 ] )
        return false;
    const char* bn = sv_path_basename ( filename );
    if ( !bn || !bn[ 0 ] )
        return false;

    static const char* const exact_names[] = {
        "steam_autocloud.vdf",
        "remotecache.vdf",
        "desktop.ini",
        "thumbs.db",
        ".ds_store",
        "LOCK",
        "GameUserSettings.ini",
        "Engine.ini",
        "Input.ini",
        "Game.ini",
        "Scalability.ini",
        "Hardware.ini",
        "DeviceProfiles.ini",
        "RuntimeOptions.ini",
        "UserSettings.ini",
        "CrashReportClient.ini",
        "Graphic.ini",
        "Graphics.ini",
        "GameSetting.ini",
        "Configuration.ini",
        "Environment.ini",
        "ACO.ini",
        "config.ini",
        "settings.ini",
        "options.ini",
        "ControlMappings.xml",
        "hardware_settings_config.xml",
        "gamerprofile.xml",
        "options.xml",
        "options.dso",
        "options.dsv",
        "settings.jkr",
        "settings.menu_state",
        "Settings.coc",
        "Benchmark.coc",
        "FallbackSettings.coc",
        "Editor.coc",
        "EnhancedInputUserSettings.sav",
        "SharedGameUserSettings.sav",
        "StellarBladeSetting.sav",
        "PBZLocalSetting.sav",
        "PBZSharedSetting.sav",
        "rtsSettings.sav",
        "CloudSettings.sav",
        "GameConfig.sav",
        "GameConfig.sav.bk",
        "GameConfig.sav.bkA",
        ".UserPurchasesTelemetry",
    };
    for ( size_t i = 0; i < sizeof ( exact_names ) / sizeof ( exact_names[ 0 ] ); ++i )
    {
        if ( sv_strcasecmp ( bn, exact_names[ i ] ) == 0 )
            return true;
    }

    size_t                   blen   = strlen ( bn );
    static const char* const exts[] = {
        ".log",
        ".dmp",
        ".mdmp",
        ".upipelinecache",
        ".tmp",
        ".temp",
        ".lock",
        ".lck",
    };
    for ( size_t i = 0; i < sizeof ( exts ) / sizeof ( exts[ 0 ] ); ++i )
    {
        size_t el = strlen ( exts[ i ] );
        if ( blen >= el && sv_strcasecmp ( bn + blen - el, exts[ i ] ) == 0 )
            return true;
    }
    return false;
}

static bool is_non_save_segment_ci ( const char* seg, size_t len )
{
    if ( !seg || len == 0 )
        return false;
    static const char* const bad_segs[] = {
        "Config",
        "Logs",
        "Crashes",
        "PBZCrashes",
        "CrashReportClient",
        ".cache",
        "cache",
        "shadercache",
        ".pdxsdk",
        ".packages",
        "hardwaresettings",
        "telemetry",
    };
    for ( size_t i = 0; i < sizeof ( bad_segs ) / sizeof ( bad_segs[ 0 ] ); ++i )
    {
        if ( strlen ( bad_segs[ i ] ) == len && sv_strncasecmp ( seg, bad_segs[ i ], len ) == 0 )
            return true;
    }
    return false;
}

bool sv_is_non_save_child ( const char* rel_path )
{
    if ( !rel_path || !rel_path[ 0 ] )
        return false;
    const char* p = rel_path;
    while ( *p )
    {
        while ( *p == '\\' || *p == '/' )
            ++p;
        if ( !*p )
            break;
        const char* end = p;
        while ( *end && *end != '\\' && *end != '/' )
            ++end;
        size_t slen = (size_t) ( end - p );
        if ( is_non_save_segment_ci ( p, slen ) )
            return true;
        p = end;
    }
    return sv_is_non_save_filename ( sv_path_basename ( rel_path ) );
}

static bool str_ends_with_ci ( const char* s, const char* suffix )
{
    size_t sl = strlen ( s );
    size_t fl = strlen ( suffix );
    return sl >= fl && sv_strcasecmp ( s + sl - fl, suffix ) == 0;
}

bool sv_is_pure_config_template ( const char* tpl_or_path )
{
    if ( !tpl_or_path || !tpl_or_path[ 0 ] )
        return false;
    char norm[ SV_MAX_PATH ];
    sv_strlcpy ( norm, tpl_or_path, sizeof ( norm ) );
    for ( char* p = norm; *p; ++p )
    {
        if ( *p == '/' )
            *p = '\\';
    }
    size_t len = strlen ( norm );
    while ( len > 0 && norm[ len - 1 ] == '\\' )
        norm[ --len ] = '\0';
    if ( len == 0 )
        return false;

    static const char* const substrs[] = {
        "\\Saved\\Config",
        "\\Config\\Windows",
        "\\Config\\WinGDK",
        "\\CrashReportClient",
        "\\Crashes",
        "\\PBZCrashes",
        "\\Logs\\",
        "\\.cache\\",
        "\\shadercache",
        "\\hardwaresettings",
    };
    for ( size_t i = 0; i < sizeof ( substrs ) / sizeof ( substrs[ 0 ] ); ++i )
    {
        if ( sv_strcasestr ( norm, substrs[ i ] ) != nullptr )
            return true;
    }

    static const char* const suffixes[] = {
        "\\Config",
        "\\GameConfig",
        "\\settings",
        "\\preferences",
        "\\Logs",
        "\\.cache",
    };
    for ( size_t i = 0; i < sizeof ( suffixes ) / sizeof ( suffixes[ 0 ] ); ++i )
    {
        if ( str_ends_with_ci ( norm, suffixes[ i ] ) )
            return true;
    }

    return sv_is_non_save_filename ( sv_path_basename ( norm ) );
}

static uint64_t gamedb_filetime_to_unix_ms ( FILETIME ft )
{
    ULARGE_INTEGER uli        = { .LowPart = ft.dwLowDateTime, .HighPart = ft.dwHighDateTime };
    const uint64_t epoch_diff = 116444736000000000ULL;
    if ( uli.QuadPart < epoch_diff )
        return 0;
    return ( uli.QuadPart - epoch_diff ) / 10000ULL;
}

static void walk_stats_gameplay_dir (
    const char* cur_dir,
    size_t      root_len,
    uint64_t*   size,
    uint64_t*   mtime_ms,
    uint64_t*   files
)
{
    char pat[ SV_MAX_PATH ];
    sv_path_join ( pat, sizeof ( pat ), cur_dir, "*" );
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
        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT )
            continue;
        if ( _wcsicmp ( fd.cFileName, L"backup_info.json" ) == 0 )
            continue;
        char name[ SV_MAX_NAME ], child[ SV_MAX_PATH ];
        sv_wide_to_utf8_buf ( fd.cFileName, name, sizeof ( name ) );
        sv_path_join ( child, sizeof ( child ), cur_dir, name );
        const char* rel = child + root_len;
        while ( *rel == '\\' || *rel == '/' )
            ++rel;
        if ( sv_is_non_save_child ( rel ) )
            continue;
        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
        {
            walk_stats_gameplay_dir ( child, root_len, size, mtime_ms, files );
        }
        else
        {
            uint64_t fsz = ( (uint64_t) fd.nFileSizeHigh << 32 ) | fd.nFileSizeLow;
            uint64_t fmt = gamedb_filetime_to_unix_ms ( fd.ftLastWriteTime );
            *size += fsz;
            if ( fmt > *mtime_ms )
                *mtime_ms = fmt;
            *files += 1;
        }
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );
}

void sv_walk_stats_gameplay ( const char* path, uint64_t* out_size, uint64_t* out_mtime_ms, uint64_t* out_files )
{
    uint64_t sz = 0, mt = 0, fl = 0;
    if ( path && path[ 0 ] )
    {
        char norm[ SV_MAX_PATH ];
        sv_strlcpy ( norm, path, sizeof ( norm ) );
        sv_path_normalize_win ( norm );
        wchar_t* w = sv_utf8_to_wide ( norm );
        if ( w )
        {
            WIN32_FILE_ATTRIBUTE_DATA fad;
            if ( GetFileAttributesExW ( w, GetFileExInfoStandard, &fad ) )
            {
                if ( fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
                {
                    size_t rlen = strlen ( norm );
                    while ( rlen > 0 && ( norm[ rlen - 1 ] == '\\' || norm[ rlen - 1 ] == '/' ) )
                        norm[ --rlen ] = '\0';
                    walk_stats_gameplay_dir ( norm, rlen, &sz, &mt, &fl );
                }
                else if ( !sv_is_non_save_filename ( sv_path_basename ( norm ) ) )
                {
                    sz = ( (uint64_t) fad.nFileSizeHigh << 32 ) | fad.nFileSizeLow;
                    mt = gamedb_filetime_to_unix_ms ( fad.ftLastWriteTime );
                    fl = 1;
                }
            }
            free ( w );
        }
    }
    if ( out_size )
        *out_size = sz;
    if ( out_mtime_ms )
        *out_mtime_ms = mt;
    if ( out_files )
        *out_files = fl;
}

static bool copy_tree_gameplay_rec (
    const char* cur_src,
    size_t      root_len,
    const char* dst_root,
    uint64_t*   copied_files
)
{
    char pat[ SV_MAX_PATH ];
    sv_path_join ( pat, sizeof ( pat ), cur_src, "*" );
    wchar_t* wp = sv_utf8_to_wide ( pat );
    if ( !wp )
        return false;
    WIN32_FIND_DATAW fd;
    HANDLE           h = FindFirstFileW ( wp, &fd );
    free ( wp );
    if ( h == INVALID_HANDLE_VALUE )
        return GetLastError () == ERROR_FILE_NOT_FOUND;

    bool ok = true;
    do
    {
        if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
            continue;
        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT )
            continue;
        if ( _wcsicmp ( fd.cFileName, L"backup_info.json" ) == 0 )
            continue;
        char name[ SV_MAX_NAME ], src_child[ SV_MAX_PATH ];
        sv_wide_to_utf8_buf ( fd.cFileName, name, sizeof ( name ) );
        sv_path_join ( src_child, sizeof ( src_child ), cur_src, name );
        const char* rel = src_child + root_len;
        while ( *rel == '\\' || *rel == '/' )
            ++rel;
        if ( sv_is_non_save_child ( rel ) )
            continue;
        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
        {
            if ( !copy_tree_gameplay_rec ( src_child, root_len, dst_root, copied_files ) )
            {
                ok = false;
                break;
            }
        }
        else
        {
            char dst_child[ SV_MAX_PATH ];
            sv_path_join ( dst_child, sizeof ( dst_child ), dst_root, rel );
            if ( !sv_copy_file ( src_child, dst_child ) )
            {
                const char* dot = strrchr ( name, '.' );
                if ( !( ( dot && sv_strcasecmp ( dot, ".lock" ) == 0 ) || sv_strcasecmp ( name, "LOCK" ) == 0 ) )
                {
                    ok = false;
                    break;
                }
            }
            else
            {
                *copied_files += 1;
            }
        }
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );
    return ok;
}

bool sv_copy_tree_gameplay ( const char* src_dir, const char* dst_dir, uint64_t* out_copied_files )
{
    if ( out_copied_files )
        *out_copied_files = 0;
    if ( !src_dir || !dst_dir || !sv_dir_exists ( src_dir ) )
        return false;
    char norm[ SV_MAX_PATH ];
    sv_strlcpy ( norm, src_dir, sizeof ( norm ) );
    sv_path_normalize_win ( norm );
    size_t rlen = strlen ( norm );
    while ( rlen > 0 && ( norm[ rlen - 1 ] == '\\' || norm[ rlen - 1 ] == '/' ) )
        norm[ --rlen ] = '\0';
    sv_ensure_dir ( dst_dir );
    uint64_t cnt = 0;
    bool     ok  = copy_tree_gameplay_rec ( norm, rlen, dst_dir, &cnt );
    if ( out_copied_files )
        *out_copied_files = cnt;
    return ok;
}

bool sv_validate_game_install_dir ( const char* dir, const SvStrList* win_templates, const SvStrList* exe_names )
{
    if ( !dir || !dir[ 0 ] || !sv_dir_exists ( dir ) )
        return false;

    bool has_game_tpl = false;
    if ( win_templates )
    {
        for ( size_t i = 0; i < win_templates->count; ++i )
        {
            const char* tpl = win_templates->items[ i ];
            const char* p   = nullptr;
            if ( sv_strncasecmp ( tpl, "{{p|game}}", 10 ) == 0 )
                p = tpl + 10;
            else if ( sv_strncasecmp ( tpl, "<base>", 6 ) == 0 )
                p = tpl + 6;
            else if ( sv_strncasecmp ( tpl, "<game>", 6 ) == 0 )
                p = tpl + 6;
            if ( !p )
                continue;
            has_game_tpl = true;
            while ( *p == '\\' || *p == '/' )
                ++p;
            if ( !*p )
                return true;
            const char* slash = p;
            while ( *slash && *slash != '\\' && *slash != '/' )
                ++slash;
            size_t len = (size_t) ( slash - p );
            if ( len == 0 || len >= SV_MAX_NAME )
                continue;
            char seg1[ SV_MAX_NAME ];
            memcpy ( seg1, p, len );
            seg1[ len ] = '\0';
            if ( strchr ( seg1, '{' ) || strchr ( seg1, '<' ) )
                continue;
            char probe[ SV_MAX_PATH ];
            sv_path_join ( probe, sizeof ( probe ), dir, seg1 );
            if ( strchr ( seg1, '*' ) || strchr ( seg1, '?' ) )
            {
                SvStrList matches;
                sv_strlist_init ( &matches );
                sv_glob_expand ( probe, &matches );
                bool hit = matches.count > 0;
                sv_strlist_free ( &matches );
                if ( hit )
                    return true;
            }
            else if ( sv_path_exists ( probe ) )
            {
                return true;
            }
        }
    }

    if ( !has_game_tpl )
        return true;

    if ( exe_names && exe_names->count > 0 )
    {
        SvStrList found_exes;
        sv_strlist_init ( &found_exes );
        sv_discover_game_exes ( dir, &found_exes );
        bool matched = false;
        for ( size_t i = 0; i < exe_names->count && !matched; ++i )
        {
            if ( sv_strlist_contains_ci ( &found_exes, exe_names->items[ i ] ) )
                matched = true;
        }
        sv_strlist_free ( &found_exes );
        if ( matched )
            return true;
    }
    return false;
}

static bool is_cities_skylines2_entry ( const SvGameEntry* e )
{
    return e
        && ( strcmp ( e->id, "steam_949230" ) == 0 || strcmp ( e->steam_id, "949230" ) == 0
             || sv_strcasecmp ( e->title, "Cities: Skylines II" ) == 0 );
}

static void sanitize_non_custom_entry_templates ( SvGameEntry* e )
{
    if ( !e || e->is_custom || sv_strncasecmp ( e->id, "custom_", 7 ) == 0
         || sv_strncasecmp ( e->id, "custom:", 7 ) == 0 )
        return;

    bool cs2 = is_cities_skylines2_entry ( e );
    for ( size_t i = 0; i < e->win_templates.count; )
    {
        restore_placeholder_slashes ( e->win_templates.items[ i ] );
        const char* tpl  = e->win_templates.items[ i ];
        bool        drop = sv_is_pure_config_template ( tpl );
        if ( !drop && cs2 && str_ends_with_ci ( tpl, "\\Colossal Order\\Cities Skylines II" ) )
            drop = true;
        if ( drop )
        {
            free ( e->win_templates.items[ i ] );
            memmove (
                e->win_templates.items + i,
                e->win_templates.items + i + 1,
                ( e->win_templates.count - i - 1 ) * sizeof ( char* )
            );
            --e->win_templates.count;
        }
        else
        {
            ++i;
        }
    }
    if ( cs2 )
    {
        sv_strlist_push_unique_ci (
            &e->win_templates,
            "{{p|userprofile}}\\AppData\\LocalLow\\Colossal Order\\Cities Skylines II\\Saves"
        );
        sv_strlist_push_unique_ci (
            &e->win_templates,
            "{{p|userprofile}}\\AppData\\LocalLow\\Colossal Order\\Cities Skylines II\\Maps"
        );
    }

    for ( size_t i = 0; i < e->exe_names.count; )
    {
        if ( sv_is_ignored_helper_exe ( e->exe_names.items[ i ] ) )
        {
            free ( e->exe_names.items[ i ] );
            memmove (
                e->exe_names.items + i,
                e->exe_names.items + i + 1,
                ( e->exe_names.count - i - 1 ) * sizeof ( char* )
            );
            --e->exe_names.count;
        }
        else
        {
            ++i;
        }
    }
}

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
        if ( b->reg_tpl )
            sv_strlist_push ( &e->reg_templates, b->reg_tpl );
        if ( b->exe1 )
            sv_strlist_push ( &e->exe_names, b->exe1 );
        if ( b->exe2 )
            sv_strlist_push ( &e->exe_names, b->exe2 );
    }
}

// Binary SVDB format helpers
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
    wchar_t* wp = sv_utf8_to_wide ( svdb_path );
    if ( !wp )
        return false;
    FILE* fp = _wfopen ( wp, L"wb" );
    free ( wp );
    if ( !fp )
        return false;

    const char magic[ 4 ] = { 'S', 'V', 'D', 'B' };
    fwrite ( magic, 1, 4, fp );
    write_u32 ( fp, 1 ); // version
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

static uint64_t svdb_file_mtime ( const char* path )
{
    if ( !path || !path[ 0 ] )
        return 0;
    wchar_t* wp = sv_utf8_to_wide ( path );
    if ( !wp )
        return 0;
    WIN32_FILE_ATTRIBUTE_DATA fad;
    bool                      ok = GetFileAttributesExW ( wp, GetFileExInfoStandard, &fad ) != 0;
    free ( wp );
    if ( !ok )
        return 0;
    ULARGE_INTEGER ui = {
        .LowPart  = fad.ftLastWriteTime.dwLowDateTime,
        .HighPart = fad.ftLastWriteTime.dwHighDateTime
    };
    return ui.QuadPart;
}

bool sv_gamedb_load ( SvGameDb* db, const char* svdb_path )
{
    sv_gamedb_free ( db );
    char seed_path[ SV_MAX_PATH ] = "";
    if ( svdb_path )
    {
        char exe_dir[ SV_MAX_PATH ];
        sv_get_exe_dir ( exe_dir, sizeof ( exe_dir ) );
        sv_path_join ( seed_path, sizeof ( seed_path ), exe_dir, "data\\games_db.svdb" );
        if ( !sv_file_exists ( seed_path ) )
        {
            char parent_dir[ SV_MAX_PATH ];
            sv_path_dirname ( parent_dir, sizeof ( parent_dir ), exe_dir );
            sv_path_join ( seed_path, sizeof ( seed_path ), parent_dir, "data\\games_db.svdb" );
        }
        if ( sv_file_exists ( seed_path )
             && ( !sv_file_exists ( svdb_path ) || svdb_file_mtime ( seed_path ) > svdb_file_mtime ( svdb_path ) ) )
        {
            sv_copy_file ( seed_path, svdb_path );
        }
    }
    const char* load_path = ( svdb_path && sv_file_exists ( svdb_path ) )
                              ? svdb_path
                              : ( sv_file_exists ( seed_path ) ? seed_path : nullptr );
    if ( load_path )
    {
        wchar_t* wp = sv_utf8_to_wide ( load_path );
        FILE*    fp = wp ? _wfopen ( wp, L"rb" ) : nullptr;
        free ( wp );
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
                        if ( ok )
                            sanitize_non_custom_entry_templates ( e );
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

// ======================================================================
// Streaming Ludusavi/PCGamingWiki manifest.yaml parser
// ======================================================================
static void unquote_yaml_key ( const char* src, size_t len, char* out, size_t cap )
{
    if ( !src || !out || cap == 0 )
        return;
    while ( len > 0 && isspace ( (unsigned char) src[ len - 1 ] ) )
        --len;
    if ( len >= 2 && src[ 0 ] == '"' && src[ len - 1 ] == '"' )
    {
        ++src;
        len -= 2;
        size_t w = 0;
        for ( size_t i = 0; i < len && w + 1 < cap; ++i )
        {
            if ( src[ i ] == '\\' && i + 1 < len )
            {
                ++i;
                if ( src[ i ] == 'n' )
                    out[ w++ ] = '\n';
                else
                    out[ w++ ] = src[ i ];
            }
            else
            {
                out[ w++ ] = src[ i ];
            }
        }
        out[ w ] = '\0';
        return;
    }
    if ( len >= 2 && src[ 0 ] == '\'' && src[ len - 1 ] == '\'' )
    {
        ++src;
        len -= 2;
        size_t w = 0;
        for ( size_t i = 0; i < len && w + 1 < cap; ++i )
        {
            if ( src[ i ] == '\'' && i + 1 < len && src[ i + 1 ] == '\'' )
                ++i;
            out[ w++ ] = src[ i ];
        }
        out[ w ] = '\0';
        return;
    }
    if ( len >= cap )
        len = cap - 1;
    memcpy ( out, src, len );
    out[ len ] = '\0';
}

static void convert_ludusavi_tpl_to_sv ( const char* src, char* out, size_t cap )
{
    // Converts <winAppData> -> {{p|appdata}}, etc., keeping wildcards intact
    char buf[ SV_MAX_PATH ];
    sv_strlcpy ( buf, src, sizeof ( buf ) );
    static const struct
    {
        const char* ludu;
        const char* gsm;
    } map[] = {
        { "<winAppData>", "{{p|appdata}}" },
        { "<winLocalAppData>", "{{p|localappdata}}" },
        { "<winLocalAppDataLow>", "{{p|userprofile/appdata/locallow}}" },
        { "<winDocuments>", "{{p|userprofile/documents}}" },
        { "<winProgramData>", "{{p|programdata}}" },
        { "<winPublic>", "{{p|public}}" },
        { "<winDir>", "{{p|windir}}" },
        { "<home>", "{{p|userprofile}}" },
        { "<base>", "{{p|game}}" },
        { "<root>/savegames/", "{{p|uplay}}/savegames/" },
        { "<root>\\savegames\\", "{{p|uplay}}\\savegames\\" },
        { "<root>/userdata/", "{{p|steam}}/userdata/" },
        { "<root>\\userdata\\", "{{p|steam}}\\userdata\\" },
        { "<root>/steamapps/", "{{p|steam}}/steamapps/" },
        { "<root>\\steamapps\\", "{{p|steam}}\\steamapps\\" },
        { "<root>/<game>", "{{p|game}}" },
        { "<game>", "{{p|game}}" },
        { "<storeUserId>", "{{p|uid}}" },
        { "<osUserName>", "{{p|username}}" },
    };
    char tmp[ SV_MAX_PATH ];
    for ( size_t m = 0; m < sizeof ( map ) / sizeof ( map[ 0 ] ); ++m )
    {
        const char* hit = nullptr;
        while ( ( hit = sv_strcasestr ( buf, map[ m ].ludu ) ) != nullptr )
        {
            size_t pre   = (size_t) ( hit - buf );
            size_t l_len = strlen ( map[ m ].ludu );
            snprintf ( tmp, sizeof ( tmp ), "%.*s%s%s", (int) pre, buf, map[ m ].gsm, hit + l_len );
            sv_strlcpy ( buf, tmp, sizeof ( buf ) );
        }
    }
    sv_strlcpy ( out, buf, cap );
    sv_path_normalize_win ( out );
    restore_placeholder_slashes ( out );
}

static uint32_t fnv1a_32 ( const char* s )
{
    uint32_t h = 2166136261u;
    for ( ; *s; ++s )
    {
        h ^= (uint8_t) *s;
        h *= 16777619u;
    }
    return h;
}

typedef struct YamlParseCtx
{
    SvGameEntry* arr;
    size_t       count;
    size_t       cap;
    SvGameEntry  curr;
    bool         in_game;
    int          sec;
    char         pending_path[ SV_MAX_PATH ];
    bool         pending_is_reg;
    bool         pending_is_launch;
    bool         pending_in_tags;
    bool         pending_saw_tags;
    bool         pending_has_save_tag;
    bool         pending_has_config_tag;
    bool         pending_has_os_when;
    bool         pending_win_ok;
} YamlParseCtx;

enum
{
    YSEC_NONE = 0,
    YSEC_FILES,
    YSEC_REGISTRY,
    YSEC_INSTALLDIR,
    YSEC_LAUNCH,
    YSEC_STEAM,
    YSEC_GOG,
};

static void yaml_flush_pending ( YamlParseCtx* ctx )
{
    if ( !ctx->pending_path[ 0 ] )
        return;
    bool include = !ctx->pending_has_os_when || ctx->pending_win_ok;
    if ( !ctx->pending_is_launch && ctx->pending_saw_tags && !ctx->pending_has_save_tag )
    {
        include = false;
    }
    if ( include )
    {
        if ( ctx->pending_is_launch )
        {
            const char* bn = sv_path_basename ( ctx->pending_path );
            size_t      bl = strlen ( bn );
            if ( bl > 4 && sv_strcasecmp ( bn + bl - 4, ".exe" ) == 0 && !sv_is_ignored_helper_exe ( bn ) )
            {
                sv_strlist_push_unique_ci ( &ctx->curr.exe_names, bn );
            }
        }
        else if ( ctx->pending_is_reg )
        {
            char norm[ SV_MAX_PATH ];
            sv_strlcpy ( norm, ctx->pending_path, sizeof ( norm ) );
            sv_path_normalize_win ( norm );
            sv_strlist_push_unique_ci ( &ctx->curr.reg_templates, norm );
        }
        else
        {
            if ( sv_strcasestr ( ctx->pending_path, "<xdg" ) == nullptr
                 && sv_strcasestr ( ctx->pending_path, "/Library/" ) == nullptr
                 && ( sv_strcasestr ( ctx->pending_path, "<win" ) != nullptr
                      || sv_strcasestr ( ctx->pending_path, "<base>" ) != nullptr
                      || sv_strcasestr ( ctx->pending_path, "<game>" ) != nullptr
                      || sv_strcasestr ( ctx->pending_path, "<home>" ) != nullptr
                      || sv_strcasestr ( ctx->pending_path, "<root>" ) != nullptr ) )
            {
                char conv[ SV_MAX_PATH ];
                convert_ludusavi_tpl_to_sv ( ctx->pending_path, conv, sizeof ( conv ) );
                if ( !sv_is_pure_config_template ( conv ) )
                {
                    sv_strlist_push_unique_ci ( &ctx->curr.win_templates, conv );
                }
            }
        }
    }
    ctx->pending_path[ 0 ]      = '\0';
    ctx->pending_is_reg         = false;
    ctx->pending_is_launch      = false;
    ctx->pending_in_tags        = false;
    ctx->pending_saw_tags       = false;
    ctx->pending_has_save_tag   = false;
    ctx->pending_has_config_tag = false;
    ctx->pending_has_os_when    = false;
    ctx->pending_win_ok         = false;
}

static void yaml_flush_game ( YamlParseCtx* ctx )
{
    yaml_flush_pending ( ctx );
    if ( ctx->in_game && ctx->curr.title[ 0 ] )
    {
        sanitize_non_custom_entry_templates ( &ctx->curr );
    }
    if ( !ctx->in_game || !ctx->curr.title[ 0 ]
         || ( ctx->curr.win_templates.count == 0 && ctx->curr.reg_templates.count == 0 ) )
    {
        sv_game_entry_free ( &ctx->curr );
        memset ( &ctx->curr, 0, sizeof ( ctx->curr ) );
        sv_strlist_init ( &ctx->curr.win_templates );
        sv_strlist_init ( &ctx->curr.reg_templates );
        sv_strlist_init ( &ctx->curr.exe_names );
        return;
    }
    if ( ctx->curr.steam_id[ 0 ] )
    {
        snprintf ( ctx->curr.id, sizeof ( ctx->curr.id ), "steam_%s", ctx->curr.steam_id );
        sv_strlcpy ( ctx->curr.platform, "Steam", sizeof ( ctx->curr.platform ) );
    }
    else if ( ctx->curr.gog_id[ 0 ] )
    {
        snprintf ( ctx->curr.id, sizeof ( ctx->curr.id ), "gog_%s", ctx->curr.gog_id );
        sv_strlcpy ( ctx->curr.platform, "GOG", sizeof ( ctx->curr.platform ) );
    }
    else
    {
        snprintf ( ctx->curr.id, sizeof ( ctx->curr.id ), "pcgw_%08x", fnv1a_32 ( ctx->curr.title ) );
        sv_strlcpy ( ctx->curr.platform, "PC", sizeof ( ctx->curr.platform ) );
    }
    if ( !ctx->curr.install_folder[ 0 ] )
    {
        sv_strlcpy ( ctx->curr.install_folder, ctx->curr.title, sizeof ( ctx->curr.install_folder ) );
    }
    ctx->curr.auto_monitor = true;
    if ( ctx->count == ctx->cap )
    {
        size_t       next_cap = ctx->cap * 2;
        SvGameEntry* next     = (SvGameEntry*) realloc ( ctx->arr, next_cap * sizeof ( SvGameEntry ) );
        if ( !next )
        {
            sv_game_entry_free ( &ctx->curr );
            return;
        }
        ctx->arr = next;
        ctx->cap = next_cap;
    }
    ctx->arr[ ctx->count++ ] = ctx->curr;
    memset ( &ctx->curr, 0, sizeof ( ctx->curr ) );
    sv_strlist_init ( &ctx->curr.win_templates );
    sv_strlist_init ( &ctx->curr.reg_templates );
    sv_strlist_init ( &ctx->curr.exe_names );
}

bool sv_gamedb_import_manifest_yaml ( SvGameDb* db, const char* yaml_path, const char* out_svdb_path )
{
    if ( !db || !yaml_path )
        return false;
    wchar_t* wp = sv_utf8_to_wide ( yaml_path );
    FILE*    fp = wp ? _wfopen ( wp, L"rb" ) : nullptr;
    free ( wp );
    if ( !fp )
        return false;

    YamlParseCtx ctx = { 0 };
    ctx.cap          = 4096;
    ctx.arr          = (SvGameEntry*) calloc ( ctx.cap, sizeof ( SvGameEntry ) );
    if ( !ctx.arr )
    {
        fclose ( fp );
        return false;
    }
    sv_strlist_init ( &ctx.curr.win_templates );
    sv_strlist_init ( &ctx.curr.reg_templates );
    sv_strlist_init ( &ctx.curr.exe_names );

    char line[ 4096 ];
    while ( fgets ( line, sizeof ( line ), fp ) )
    {
        size_t len = strlen ( line );
        while ( len > 0 && ( line[ len - 1 ] == '\n' || line[ len - 1 ] == '\r' ) )
            line[ --len ] = '\0';
        if ( len == 0 || strcmp ( line, "---" ) == 0 )
            continue;

        int indent = 0;
        while ( line[ indent ] == ' ' )
            ++indent;
        const char* s = line + indent;
        if ( *s == '#' )
            continue;

        if ( indent == 0 )
        {
            yaml_flush_game ( &ctx );
            ctx.in_game = true;
            ctx.sec     = YSEC_NONE;
            size_t klen = len;
            if ( klen > 0 && line[ klen - 1 ] == ':' )
                --klen;
            unquote_yaml_key ( line, klen, ctx.curr.title, sizeof ( ctx.curr.title ) );
        }
        else if ( indent == 2 && ctx.in_game )
        {
            yaml_flush_pending ( &ctx );
            if ( strcmp ( s, "files:" ) == 0 )
                ctx.sec = YSEC_FILES;
            else if ( strcmp ( s, "registry:" ) == 0 )
                ctx.sec = YSEC_REGISTRY;
            else if ( strcmp ( s, "installDir:" ) == 0 )
                ctx.sec = YSEC_INSTALLDIR;
            else if ( strcmp ( s, "launch:" ) == 0 )
                ctx.sec = YSEC_LAUNCH;
            else if ( strcmp ( s, "steam:" ) == 0 )
                ctx.sec = YSEC_STEAM;
            else if ( strcmp ( s, "gog:" ) == 0 )
                ctx.sec = YSEC_GOG;
            else
                ctx.sec = YSEC_NONE;
        }
        else if ( indent == 4 && ctx.in_game )
        {
            size_t slen = strlen ( s );
            if ( ctx.sec == YSEC_STEAM && strncmp ( s, "id:", 3 ) == 0 )
            {
                const char* v = s + 3;
                while ( *v == ' ' )
                    ++v;
                sv_strlcpy ( ctx.curr.steam_id, v, sizeof ( ctx.curr.steam_id ) );
            }
            else if ( ctx.sec == YSEC_GOG && strncmp ( s, "id:", 3 ) == 0 )
            {
                const char* v = s + 3;
                while ( *v == ' ' )
                    ++v;
                sv_strlcpy ( ctx.curr.gog_id, v, sizeof ( ctx.curr.gog_id ) );
            }
            else if ( ctx.sec == YSEC_INSTALLDIR )
            {
                char*  colon = strrchr ( (char*) s, ':' );
                size_t klen  = colon ? (size_t) ( colon - s ) : slen;
                if ( !ctx.curr.install_folder[ 0 ] )
                {
                    unquote_yaml_key ( s, klen, ctx.curr.install_folder, sizeof ( ctx.curr.install_folder ) );
                }
            }
            else if ( ctx.sec == YSEC_FILES || ctx.sec == YSEC_REGISTRY || ctx.sec == YSEC_LAUNCH )
            {
                yaml_flush_pending ( &ctx );
                size_t klen = slen;
                if ( klen > 0 && s[ klen - 1 ] == ':' )
                    --klen;
                unquote_yaml_key ( s, klen, ctx.pending_path, sizeof ( ctx.pending_path ) );
                ctx.pending_is_reg         = ( ctx.sec == YSEC_REGISTRY );
                ctx.pending_is_launch      = ( ctx.sec == YSEC_LAUNCH );
                ctx.pending_in_tags        = false;
                ctx.pending_saw_tags       = false;
                ctx.pending_has_save_tag   = false;
                ctx.pending_has_config_tag = false;
                ctx.pending_has_os_when    = false;
                ctx.pending_win_ok         = false;
            }
        }
        else if ( indent >= 6 && ctx.in_game && ctx.pending_path[ 0 ] )
        {
            if ( indent == 6 )
            {
                if ( ( ctx.sec == YSEC_FILES || ctx.sec == YSEC_REGISTRY ) && strcmp ( s, "tags:" ) == 0 )
                {
                    ctx.pending_in_tags  = true;
                    ctx.pending_saw_tags = true;
                    continue;
                }
                ctx.pending_in_tags = false;
            }
            if ( indent >= 8 && ctx.pending_in_tags )
            {
                if ( strcmp ( s, "- save" ) == 0 )
                    ctx.pending_has_save_tag = true;
                else if ( strcmp ( s, "- config" ) == 0 )
                    ctx.pending_has_config_tag = true;
                continue;
            }
            if ( strncmp ( s, "os:", 3 ) == 0 || strncmp ( s, "- os:", 5 ) == 0 || strstr ( s, " os:" ) != nullptr )
            {
                ctx.pending_has_os_when = true;
                if ( strstr ( s, "os: windows" ) != nullptr )
                {
                    ctx.pending_win_ok = true;
                }
            }
        }
    }
    yaml_flush_game ( &ctx );
    fclose ( fp );

    for ( size_t i = 0; i < ctx.count; ++i )
    {
        for ( size_t b = 0; b < sizeof ( BUILTIN_GAMES ) / sizeof ( BUILTIN_GAMES[ 0 ] ); ++b )
        {
            if ( ( ctx.arr[ i ].steam_id[ 0 ] && strcmp ( ctx.arr[ i ].steam_id, BUILTIN_GAMES[ b ].steam_id ) == 0 )
                 || sv_strcasecmp ( ctx.arr[ i ].title, BUILTIN_GAMES[ b ].title ) == 0 )
            {
                sv_strlcpy ( ctx.arr[ i ].zh_cn, BUILTIN_GAMES[ b ].zh_cn, sizeof ( ctx.arr[ i ].zh_cn ) );
                break;
            }
        }
    }

    sv_gamedb_free ( db );
    db->entries = ctx.arr;
    db->count   = ctx.count;
    if ( out_svdb_path && out_svdb_path[ 0 ] )
    {
        sv_gamedb_save ( db, out_svdb_path );
    }
    return ctx.count > 0;
}

// ======================================================================
// Placeholder & Save Path Resolution (Game-Save-Manager compatible)
// ======================================================================
static void get_env_dir ( const char* env_name, const char* fallback_rel, char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    out[ 0 ] = '\0';
    if ( env_name && env_name[ 0 ] )
    {
        wchar_t* wname               = sv_utf8_to_wide ( env_name );
        wchar_t  wval[ SV_MAX_PATH ] = { 0 };
        DWORD    n                   = wname ? GetEnvironmentVariableW ( wname, wval, SV_MAX_PATH ) : 0;
        free ( wname );
        if ( n > 0 && n < SV_MAX_PATH )
        {
            sv_wide_to_utf8_buf ( wval, out, cap );
            sv_path_normalize_win ( out );
            return;
        }
    }
    wchar_t wup[ SV_MAX_PATH ] = { 0 };
    DWORD   upn                = GetEnvironmentVariableW ( L"USERPROFILE", wup, SV_MAX_PATH );
    if ( upn > 0 && upn < SV_MAX_PATH && fallback_rel )
    {
        char up[ SV_MAX_PATH ];
        sv_wide_to_utf8_buf ( wup, up, sizeof ( up ) );
        sv_path_join ( out, cap, up, fallback_rel );
    }
}

static const char* lookup_placeholder (
    const char*           ph_lower,
    const char*           install_path,
    const SvLauncherInfo* launcher,
    char*                 buf,
    size_t                cap
)
{
    if ( strcmp ( ph_lower, "{{p|game}}" ) == 0 )
        return ( install_path && install_path[ 0 ] ) ? install_path : nullptr;
    if ( strcmp ( ph_lower, "{{p|steam}}" ) == 0 )
        return ( launcher && launcher->steam_path[ 0 ] ) ? launcher->steam_path : nullptr;
    if ( strcmp ( ph_lower, "{{p|uplay}}" ) == 0 || strcmp ( ph_lower, "{{p|ubisoftconnect}}" ) == 0 )
    {
        return ( launcher && launcher->ubisoft_path[ 0 ] ) ? launcher->ubisoft_path : nullptr;
    }
    if ( strcmp ( ph_lower, "{{p|username}}" ) == 0 )
    {
        DWORD sz = (DWORD) cap;
        return GetUserNameA ( buf, &sz ) ? buf : nullptr;
    }
    if ( strcmp ( ph_lower, "{{p|userprofile}}" ) == 0 )
    {
        get_env_dir ( "USERPROFILE", nullptr, buf, cap );
        return buf[ 0 ] ? buf : nullptr;
    }
    if ( strcmp ( ph_lower, "{{p|userprofile/documents}}" ) == 0 )
    {
        wchar_t wdoc[ MAX_PATH ] = { 0 };
        if ( SUCCEEDED ( SHGetFolderPathW ( nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, wdoc ) ) )
        {
            sv_wide_to_utf8_buf ( wdoc, buf, cap );
            return buf[ 0 ] ? buf : nullptr;
        }
        get_env_dir ( "USERPROFILE", "Documents", buf, cap );
        return buf[ 0 ] ? buf : nullptr;
    }
    if ( strcmp ( ph_lower, "{{p|userprofile/appdata/locallow}}" ) == 0 )
    {
        get_env_dir ( "USERPROFILE", "AppData\\LocalLow", buf, cap );
        return buf[ 0 ] ? buf : nullptr;
    }
    if ( strcmp ( ph_lower, "{{p|appdata}}" ) == 0 )
    {
        get_env_dir ( "APPDATA", "AppData\\Roaming", buf, cap );
        return buf[ 0 ] ? buf : nullptr;
    }
    if ( strcmp ( ph_lower, "{{p|localappdata}}" ) == 0 )
    {
        get_env_dir ( "LOCALAPPDATA", "AppData\\Local", buf, cap );
        return buf[ 0 ] ? buf : nullptr;
    }
    if ( strcmp ( ph_lower, "{{p|programfiles}}" ) == 0 )
    {
        get_env_dir ( "PROGRAMFILES", nullptr, buf, cap );
        return buf[ 0 ] ? buf : "C:\\Program Files";
    }
    if ( strcmp ( ph_lower, "{{p|programfilesx86}}" ) == 0 )
    {
        get_env_dir ( "PROGRAMFILES(X86)", nullptr, buf, cap );
        return buf[ 0 ] ? buf : "C:\\Program Files (x86)";
    }
    if ( strcmp ( ph_lower, "{{p|programdata}}" ) == 0 )
    {
        get_env_dir ( "PROGRAMDATA", nullptr, buf, cap );
        return buf[ 0 ] ? buf : "C:\\ProgramData";
    }
    if ( strcmp ( ph_lower, "{{p|public}}" ) == 0 )
    {
        get_env_dir ( "PUBLIC", nullptr, buf, cap );
        return buf[ 0 ] ? buf : "C:\\Users\\Public";
    }
    if ( strcmp ( ph_lower, "{{p|windir}}" ) == 0 )
    {
        get_env_dir ( "WINDIR", nullptr, buf, cap );
        return buf[ 0 ] ? buf : "C:\\Windows";
    }
    if ( strcmp ( ph_lower, "{{p|hkcu}}" ) == 0 )
        return "HKEY_CURRENT_USER";
    if ( strcmp ( ph_lower, "{{p|hklm}}" ) == 0 )
        return "HKEY_LOCAL_MACHINE";
    if ( strcmp ( ph_lower, "{{p|wow64}}" ) == 0 )
        return "HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node";
    return nullptr;
}

static bool expand_non_uid_placeholders (
    const char*           templated_path,
    const char*           install_path,
    const SvLauncherInfo* launcher,
    char*                 out_base,
    size_t                out_cap
)
{
    char conv[ SV_MAX_PATH ];
    convert_ludusavi_tpl_to_sv ( templated_path, conv, sizeof ( conv ) );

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
                const char* rep = lookup_placeholder ( ph, install_path, launcher, val_buf, sizeof ( val_buf ) );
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
    sv_path_normalize_win ( out_base );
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
    const SvLauncherInfo* launcher,
    char*                 out,
    size_t                cap
)
{
    char norm[ SV_MAX_PATH ];
    sv_strlcpy ( norm, resolved_path, sizeof ( norm ) );
    sv_path_normalize_win ( norm );

    struct
    {
        const char* ph;
        char        val[ SV_MAX_PATH ];
    } reps[ 16 ];
    int         rc    = 0;
    const char* phs[] = {
        "{{p|game}}",
        "{{p|steam}}",
        "{{p|uplay}}",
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
        const char* v = lookup_placeholder ( phs[ i ], install_path, launcher, vbuf, sizeof ( vbuf ) );
        if ( v && v[ 0 ] )
        {
            reps[ rc ].ph = phs[ i ];
            sv_strlcpy ( reps[ rc ].val, v, sizeof ( reps[ rc ].val ) );
            sv_path_normalize_win ( reps[ rc ].val );
            ++rc;
        }
    }
    // Pick longest matching prefix
    int    best     = -1;
    size_t best_len = 0;
    for ( int i = 0; i < rc; ++i )
    {
        size_t vlen = strlen ( reps[ i ].val );
        if ( vlen > best_len && sv_strncasecmp ( norm, reps[ i ].val, vlen ) == 0
             && ( norm[ vlen ] == '\0' || norm[ vlen ] == '\\' ) )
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

static void resolve_template_paths_internal (
    const char*           templated_path,
    bool                  is_registry,
    bool                  gameplay_only,
    const char*           install_path,
    const SvLauncherInfo* launcher,
    bool                  backup_all_accounts,
    SvResolvedPath**      out_paths,
    size_t*               out_count
)
{
    *out_paths = nullptr;
    *out_count = 0;
    if ( !templated_path || !templated_path[ 0 ] )
        return;
    if ( gameplay_only && !is_registry && sv_is_pure_config_template ( templated_path ) )
        return;

    char base[ SV_MAX_PATH ];
    if ( !expand_non_uid_placeholders ( templated_path, install_path, launcher, base, sizeof ( base ) ) )
        return;

    SvStrList resolved_list;
    sv_strlist_init ( &resolved_list );

    bool has_uid = sv_strcasestr ( base, "{{p|uid}}" ) != nullptr;
    if ( is_registry )
    {
        if ( !has_uid )
        {
            if ( sv_reg_key_exists ( base ) )
                sv_strlist_push_unique_ci ( &resolved_list, base );
        }
        else
        {
            const char* uids[ 8 ] = {
                launcher ? launcher->steam_account_id : "",
                launcher ? launcher->steam_id64 : "",
                launcher ? launcher->ubisoft_uid : "",
                launcher ? launcher->epic_uid : "",
                launcher ? launcher->xbox_uid : "",
                launcher ? launcher->rockstar_uid : "",
                launcher ? launcher->gog_uid : "",
                launcher ? launcher->ea_uid : ""
            };
            for ( size_t i = 0; i < 8; ++i )
            {
                if ( !uids[ i ][ 0 ] )
                    continue;
                char cand[ SV_MAX_PATH ];
                replace_uid_token ( base, uids[ i ], cand, sizeof ( cand ) );
                if ( sv_reg_key_exists ( cand ) )
                {
                    sv_strlist_push_unique_ci ( &resolved_list, cand );
                    if ( !backup_all_accounts )
                        break;
                }
            }
        }
        if ( resolved_list.count > 0 )
        {
            SvResolvedPath* arr = (SvResolvedPath*) calloc ( resolved_list.count, sizeof ( SvResolvedPath ) );
            if ( arr )
            {
                for ( size_t i = 0; i < resolved_list.count; ++i )
                {
                    sv_strlcpy ( arr[ i ].template_str, templated_path, sizeof ( arr[ i ].template_str ) );
                    sv_strlcpy ( arr[ i ].final_template, templated_path, sizeof ( arr[ i ].final_template ) );
                    sv_strlcpy ( arr[ i ].resolved, resolved_list.items[ i ], sizeof ( arr[ i ].resolved ) );
                    arr[ i ].type       = SV_PATH_REG;
                    arr[ i ].size_bytes = sv_reg_export_size ( arr[ i ].resolved );
                }
                *out_paths = arr;
                *out_count = resolved_list.count;
            }
        }
        sv_strlist_free ( &resolved_list );
        return;
    }

    // Filesystem paths
    if ( !has_uid )
    {
        sv_glob_expand ( base, &resolved_list );
    }
    else if ( backup_all_accounts )
    {
        char wc[ SV_MAX_PATH ];
        replace_uid_token ( base, "*", wc, sizeof ( wc ) );
        sv_glob_expand ( wc, &resolved_list );
    }
    else
    {
        // Context-aware matching first: Steam userdata/<uid>, Ubisoft savegames/<uid>
        bool tried_context = false;
        if ( launcher && launcher->steam_path[ 0 ] && launcher->steam_account_id[ 0 ] )
        {
            char pat[ SV_MAX_PATH ];
            sv_path_join ( pat, sizeof ( pat ), launcher->steam_path, "userdata\\{{p|uid}}" );
            if ( sv_strcasestr ( base, pat ) != nullptr )
            {
                char cand[ SV_MAX_PATH ];
                replace_uid_token ( base, launcher->steam_account_id, cand, sizeof ( cand ) );
                sv_glob_expand ( cand, &resolved_list );
                tried_context = true;
            }
        }
        if ( !tried_context && launcher && launcher->ubisoft_path[ 0 ] && launcher->ubisoft_uid[ 0 ] )
        {
            char pat[ SV_MAX_PATH ];
            sv_path_join ( pat, sizeof ( pat ), launcher->ubisoft_path, "savegames\\{{p|uid}}" );
            if ( sv_strcasestr ( base, pat ) != nullptr )
            {
                char cand[ SV_MAX_PATH ];
                replace_uid_token ( base, launcher->ubisoft_uid, cand, sizeof ( cand ) );
                sv_glob_expand ( cand, &resolved_list );
                tried_context = true;
            }
        }
        if ( resolved_list.count == 0 )
        {
            const char* uids[ 8 ] = {
                launcher ? launcher->steam_account_id : "",
                launcher ? launcher->steam_id64 : "",
                launcher ? launcher->ubisoft_uid : "",
                launcher ? launcher->epic_uid : "",
                launcher ? launcher->xbox_uid : "",
                launcher ? launcher->rockstar_uid : "",
                launcher ? launcher->gog_uid : "",
                launcher ? launcher->ea_uid : ""
            };
            for ( size_t i = 0; i < 8; ++i )
            {
                if ( !uids[ i ][ 0 ] )
                    continue;
                char cand[ SV_MAX_PATH ];
                replace_uid_token ( base, uids[ i ], cand, sizeof ( cand ) );
                sv_glob_expand ( cand, &resolved_list );
                if ( resolved_list.count > 0 )
                    break;
            }
        }
        if ( resolved_list.count == 0 )
        {
            // Fallback: wildcard {{p|uid}} -> * and pick newest modified match
            char wc[ SV_MAX_PATH ];
            replace_uid_token ( base, "*", wc, sizeof ( wc ) );
            SvStrList all;
            sv_strlist_init ( &all );
            sv_glob_expand ( wc, &all );
            if ( all.count > 0 )
            {
                size_t   best_i   = 0;
                uint64_t best_mt  = 0;
                bool     have_any = false;
                for ( size_t i = 0; i < all.count; ++i )
                {
                    uint64_t mt = 0, fl = 0;
                    if ( gameplay_only )
                        sv_walk_stats_gameplay ( all.items[ i ], nullptr, &mt, &fl );
                    else
                        sv_walk_stats ( all.items[ i ], true, nullptr, &mt, &fl );
                    if ( gameplay_only && fl == 0 )
                        continue;
                    if ( !have_any || mt >= best_mt )
                    {
                        best_mt  = mt;
                        best_i   = i;
                        have_any = true;
                    }
                }
                if ( have_any )
                    sv_strlist_push_unique_ci ( &resolved_list, all.items[ best_i ] );
            }
            sv_strlist_free ( &all );
        }
    }

    if ( resolved_list.count > 0 )
    {
        SvResolvedPath* arr = (SvResolvedPath*) calloc ( resolved_list.count, sizeof ( SvResolvedPath ) );
        if ( arr )
        {
            size_t valid = 0;
            for ( size_t i = 0; i < resolved_list.count; ++i )
            {
                uint64_t sz = 0, mt = 0, files = 0;
                if ( gameplay_only )
                    sv_walk_stats_gameplay ( resolved_list.items[ i ], &sz, &mt, &files );
                else
                    sv_walk_stats ( resolved_list.items[ i ], true, &sz, &mt, &files );
                if ( files == 0 )
                    continue;
                sv_strlcpy ( arr[ valid ].template_str, templated_path, sizeof ( arr[ valid ].template_str ) );
                build_final_template (
                    resolved_list.items[ i ],
                    install_path,
                    launcher,
                    arr[ valid ].final_template,
                    sizeof ( arr[ valid ].final_template )
                );
                restore_placeholder_slashes ( arr[ valid ].final_template );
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
    resolve_template_paths_internal (
        templated_path,
        is_registry,
        true,
        install_path,
        launcher,
        backup_all_accounts,
        out_paths,
        out_count
    );
}

bool sv_resolve_restore_path_with_install (
    const char*           templated_path,
    const char*           install_path,
    const SvLauncherInfo* launcher,
    char*                 out_path,
    size_t                out_cap
)
{
    if ( !templated_path || !out_path || out_cap == 0 )
        return false;
    char base[ SV_MAX_PATH ];
    if ( !expand_non_uid_placeholders ( templated_path, install_path, launcher, base, sizeof ( base ) ) )
        return false;
    if ( sv_strcasestr ( base, "{{p|uid}}" ) != nullptr )
    {
        const char* uids[ 8 ] = {
            launcher ? launcher->steam_account_id : "",
            launcher ? launcher->steam_id64 : "",
            launcher ? launcher->ubisoft_uid : "",
            launcher ? launcher->epic_uid : "",
            launcher ? launcher->xbox_uid : "",
            launcher ? launcher->rockstar_uid : "",
            launcher ? launcher->gog_uid : "",
            launcher ? launcher->ea_uid : ""
        };
        for ( size_t i = 0; i < 8; ++i )
        {
            if ( !uids[ i ][ 0 ] )
                continue;
            char cand[ SV_MAX_PATH ];
            replace_uid_token ( base, uids[ i ], cand, sizeof ( cand ) );
            if ( sv_path_exists ( cand ) )
            {
                sv_strlcpy ( out_path, cand, out_cap );
                return true;
            }
        }
        // Check if an existing UID folder already exists on disk (e.g. Steam64 UID when launcher has Steam32)
        char      wc[ SV_MAX_PATH ];
        SvStrList existing;
        sv_strlist_init ( &existing );
        replace_uid_token ( base, "*", wc, sizeof ( wc ) );
        sv_glob_expand ( wc, &existing );
        if ( existing.count > 0 )
        {
            size_t   best_i  = 0;
            uint64_t best_mt = 0;
            for ( size_t i = 0; i < existing.count; ++i )
            {
                uint64_t mt = 0;
                sv_walk_stats ( existing.items[ i ], true, nullptr, &mt, nullptr );
                if ( mt >= best_mt )
                {
                    best_mt = mt;
                    best_i  = i;
                }
            }
            sv_strlcpy ( out_path, existing.items[ best_i ], out_cap );
            sv_strlist_free ( &existing );
            return true;
        }
        sv_strlist_free ( &existing );

        const char* uid = "0";
        if ( launcher )
        {
            if ( launcher->steam_path[ 0 ] && sv_strcasestr ( base, launcher->steam_path )
                 && launcher->steam_account_id[ 0 ] )
            {
                uid = launcher->steam_account_id;
            }
            else if (
                launcher->ubisoft_path[ 0 ] && sv_strcasestr ( base, launcher->ubisoft_path )
                && launcher->ubisoft_uid[ 0 ]
            )
            {
                uid = launcher->ubisoft_uid;
            }
            else if ( launcher->steam_account_id[ 0 ] )
                uid = launcher->steam_account_id;
            else if ( launcher->steam_id64[ 0 ] )
                uid = launcher->steam_id64;
            else if ( launcher->epic_uid[ 0 ] )
                uid = launcher->epic_uid;
            else if ( launcher->ubisoft_uid[ 0 ] )
                uid = launcher->ubisoft_uid;
        }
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
    if ( !templated_path || !out_path || out_cap == 0 )
        return false;
    char install_path[ SV_MAX_PATH ] = "";
    if ( install_folder && install_folder[ 0 ] && launcher )
    {
        sv_launcher_find_install ( launcher, install_folder, nullptr, install_path, sizeof ( install_path ) );
    }
    return sv_resolve_restore_path_with_install ( templated_path, install_path, launcher, out_path, out_cap );
}

static void correct_horizon6_templates ( SvGameEntry* entry )
{
    if ( strcmp ( entry->id, "steam_2483190" ) != 0 )
        return;
    SvStrList* paths = &entry->win_templates;
    // This shared root exists even before an account has any local progress.
    for ( size_t i = 0; i < paths->count; ++i )
    {
        if ( sv_strcasecmp ( paths->items[ i ], "{{p|localappdata}}\\ForzaHorizon6\\LocalStorage_Shared" ) == 0 )
        {
            free ( paths->items[ i ] );
            memmove ( paths->items + i, paths->items + i + 1, ( paths->count - i - 1 ) * sizeof ( *paths->items ) );
            --paths->count;
            break;
        }
    }
    sv_strlist_push_unique_ci ( paths, "{{p|steam}}\\userdata\\{{p|uid}}\\2483190\\remote" );
    sv_strlist_push_unique_ci ( paths, "{{p|localappdata}}\\Microsoft\\GameSaves\\pgs\\u_{{p|uid}}_16D460" );
    char  drive[ 8 ], pattern[ 128 ];
    DWORD n = GetEnvironmentVariableA ( "SystemDrive", drive, sizeof ( drive ) );
    if ( n > 0 && n < sizeof ( drive ) )
    {
        snprintf ( pattern, sizeof ( pattern ), "%s\\XboxGames\\GameSave\\pgs\\u_{{p|uid}}_16D460", drive );
        sv_strlist_push_unique_ci ( paths, pattern );
    }
}

// True when child resolves into the same filesystem tree as parent: backing up
// the parent already captures it, and keeping both inflates the archive
// (e.g. Cities: Skylines II stored its Saves folder twice, 448 MB each).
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
    return clen == plen || child->resolved[ plen ] == '\\' || child->resolved[ plen ] == '/';
}

static bool clone_entry_and_resolve (
    const SvGameEntry*    src,
    const SvLauncherInfo* launcher,
    const SvConfig*       cfg,
    const SvStrList*      mon_enabled,
    const SvStrList*      mon_disabled,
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
    if ( !src->is_custom && strcmp ( src->id, "steam_2488620" ) == 0 )
    {
        sv_strlist_push_unique_ci ( &out->entry.win_templates, "{{p|steam}}\\userdata\\{{p|uid}}\\2488620\\remote" );
    }
    if ( !src->is_custom && strcmp ( src->id, "steam_2440510" ) == 0 )
    {
        sv_strlcpy ( out->entry.zh_cn, "极限竞速", sizeof ( out->entry.zh_cn ) );
    }
    for ( size_t i = 0; i < src->reg_templates.count; ++i )
        sv_strlist_push ( &out->entry.reg_templates, src->reg_templates.items[ i ] );
    for ( size_t i = 0; i < src->exe_names.count; ++i )
        sv_strlist_push ( &out->entry.exe_names, src->exe_names.items[ i ] );
    correct_horizon6_templates ( &out->entry );
    if ( !strcmp ( src->id, "steam_2369390" ) )
    {
        sv_strlist_push_unique_ci ( &out->entry.win_templates, "{{p|uplay}}\\savegames\\{{p|uid}}\\5266\\*.save" );
    }
    bool is_custom_entry = out->entry.is_custom || sv_strncasecmp ( out->entry.id, "custom_", 7 ) == 0
                        || sv_strncasecmp ( out->entry.id, "custom:", 7 ) == 0;
    if ( !is_custom_entry )
    {
        sanitize_non_custom_entry_templates ( &out->entry );
    }

    // User-specified install path overrides (config.json install_path_overrides): highest priority,
    // validated against {{p|game}} subpaths/exes for non-custom games so stale/renamed paths fall back cleanly.
    if ( cfg && cfg->install_override_ids.count == cfg->install_override_paths.count )
    {
        for ( size_t oi = 0; oi < cfg->install_override_ids.count; ++oi )
        {
            if ( sv_strcasecmp ( cfg->install_override_ids.items[ oi ], out->entry.id ) == 0 )
            {
                sv_path_normalize_win ( cfg->install_override_paths.items[ oi ] );
                const char* ovr = cfg->install_override_paths.items[ oi ];
                bool ok = is_custom_entry
                            ? sv_dir_exists ( ovr )
                            : sv_validate_game_install_dir ( ovr, &out->entry.win_templates, &out->entry.exe_names );
                if ( ok )
                {
                    sv_strlcpy ( out->entry.install_path, ovr, sizeof ( out->entry.install_path ) );
                    out->entry.is_installed = true;
                }
                break;
            }
        }
    }

    if ( !out->entry.install_path[ 0 ] && launcher )
    {
        out->entry.is_installed = sv_launcher_find_install_for_entry (
            launcher,
            out->entry.install_folder,
            out->entry.steam_id,
            &out->entry.win_templates,
            out->entry.install_path,
            sizeof ( out->entry.install_path )
        );
        if ( !out->entry.is_installed && !is_custom_entry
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
    else
    {
        out->entry.is_installed = sv_dir_exists ( out->entry.install_path );
    }

    // Cross-reference installed Steam games to recover missing steam_id for poster & exe matching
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

    if ( out->entry.is_installed )
    {
        sv_discover_game_exes ( out->entry.install_path, &out->entry.exe_names );
    }

    if ( mon_disabled && sv_strlist_contains_ci ( mon_disabled, out->entry.id ) )
    {
        out->entry.auto_monitor = false;
    }
    else if ( mon_enabled && sv_strlist_contains_ci ( mon_enabled, out->entry.id ) )
    {
        out->entry.auto_monitor = true;
    }

    SvResolvedPath* all     = nullptr;
    size_t          all_cnt = 0;
    for ( size_t i = 0; i < out->entry.win_templates.count; ++i )
    {
        SvResolvedPath* sub     = nullptr;
        size_t          sub_cnt = 0;
        resolve_template_paths_internal (
            out->entry.win_templates.items[ i ],
            false,
            !is_custom_entry,
            out->entry.install_path,
            launcher,
            cfg->backup_all_accounts,
            &sub,
            &sub_cnt
        );
        if ( sub_cnt > 0 )
        {
            SvResolvedPath* next = (SvResolvedPath*) realloc ( all, ( all_cnt + sub_cnt ) * sizeof ( SvResolvedPath ) );
            if ( next )
            {
                all = next;
                memcpy ( all + all_cnt, sub, sub_cnt * sizeof ( SvResolvedPath ) );
                all_cnt += sub_cnt;
            }
            free ( sub );
        }
    }
    for ( size_t i = 0; i < out->entry.reg_templates.count; ++i )
    {
        SvResolvedPath* sub     = nullptr;
        size_t          sub_cnt = 0;
        resolve_template_paths_internal (
            out->entry.reg_templates.items[ i ],
            true,
            !is_custom_entry,
            out->entry.install_path,
            launcher,
            cfg->backup_all_accounts,
            &sub,
            &sub_cnt
        );
        if ( sub_cnt > 0 )
        {
            SvResolvedPath* next = (SvResolvedPath*) realloc ( all, ( all_cnt + sub_cnt ) * sizeof ( SvResolvedPath ) );
            if ( next )
            {
                all = next;
                memcpy ( all + all_cnt, sub, sub_cnt * sizeof ( SvResolvedPath ) );
                all_cnt += sub_cnt;
            }
            free ( sub );
        }
    }

    // Drop resolved paths nested inside another resolved path (or exact duplicates):
    // the parent path already backs them up. Keeps the earliest template order.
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

    // Check latest backup folder time under <backup_dir>/<game_id>
    char gdir[ SV_MAX_PATH ];
    sv_path_join ( gdir, sizeof ( gdir ), cfg->backup_dir, out->entry.id );
    // Replace ':' in id with '_' for Windows folder safety
    for ( char* c = gdir + strlen ( cfg->backup_dir ); *c; ++c )
    {
        if ( *c == ':' )
            *c = '_';
    }
    if ( sv_dir_exists ( gdir ) )
    {
        char pat[ SV_MAX_PATH ];
        sv_path_join ( pat, sizeof ( pat ), gdir, "*" );
        wchar_t* wp = sv_utf8_to_wide ( pat );
        if ( wp )
        {
            WIN32_FIND_DATAW fd;
            HANDLE           h = FindFirstFileW ( wp, &fd );
            free ( wp );
            if ( h != INVALID_HANDLE_VALUE )
            {
                char latest[ 32 ] = "";
                do
                {
                    if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
                        continue;
                    if ( !( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) )
                        continue;
                    char name[ 32 ];
                    sv_wide_to_utf8_buf ( fd.cFileName, name, sizeof ( name ) );
                    if ( strcmp ( name, latest ) > 0 )
                        sv_strlcpy ( latest, name, sizeof ( latest ) );
                }
                while ( FindNextFileW ( h, &fd ) );
                FindClose ( h );
                sv_strlcpy ( out->latest_backup_str, latest, sizeof ( out->latest_backup_str ) );
            }
        }
    }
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

static DWORD WINAPI deep_scan_worker ( LPVOID param )
{
    ScanWorkerCtx* ctx = (ScanWorkerCtx*) param;
    ctx->out_cap       = 32;
    ctx->out           = (SvDetectedGame*) calloc ( ctx->out_cap, sizeof ( SvDetectedGame ) );
    if ( !ctx->out )
        return 0;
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
    return 0;
}

// Steam stores each game's cloud-synced save under userdata\<uid>\<appid>\remote.
// Back that folder up directly for every app that has real files there, even when the
// game DB has no entry (or an entry that points elsewhere).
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

static void populate_latest_backup_str ( const SvConfig* cfg, const char* game_id, char* out, size_t cap )
{
    if ( !cfg || !game_id || !out || cap == 0 )
        return;
    out[ 0 ] = '\0';
    char gdir[ SV_MAX_PATH ];
    sv_path_join ( gdir, sizeof ( gdir ), cfg->backup_dir, game_id );
    for ( char* c = gdir + strlen ( cfg->backup_dir ); *c; ++c )
    {
        if ( *c == ':' )
            *c = '_';
    }
    if ( !sv_dir_exists ( gdir ) )
        return;
    char pat[ SV_MAX_PATH ];
    sv_path_join ( pat, sizeof ( pat ), gdir, "*" );
    wchar_t* wp = sv_utf8_to_wide ( pat );
    if ( !wp )
        return;
    WIN32_FIND_DATAW fd;
    HANDLE           h = FindFirstFileW ( wp, &fd );
    free ( wp );
    if ( h == INVALID_HANDLE_VALUE )
        return;
    char latest[ 32 ] = "";
    do
    {
        if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
            continue;
        if ( !( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) )
            continue;
        char name[ 32 ];
        sv_wide_to_utf8_buf ( fd.cFileName, name, sizeof ( name ) );
        if ( strcmp ( name, latest ) > 0 )
            sv_strlcpy ( latest, name, sizeof ( latest ) );
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );
    sv_strlcpy ( out, latest, cap );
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
    char ud[ SV_MAX_PATH ], pat[ SV_MAX_PATH ];
    sv_path_join ( ud, sizeof ( ud ), ud_root, uid );
    sv_path_normalize_win ( ud );
    if ( !sv_dir_exists ( ud ) )
        return;
    sv_path_join ( pat, sizeof ( pat ), ud, "*" );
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
        if ( !( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) )
            continue;
        char appid[ 32 ];
        sv_wide_to_utf8_buf ( fd.cFileName, appid, sizeof ( appid ) );
        if ( appid[ 0 ] == '.' || steam_userdata_app_skipped ( appid ) )
            continue;

        char remote[ SV_MAX_PATH ], app_dir[ SV_MAX_PATH ];
        sv_path_join ( app_dir, sizeof ( app_dir ), ud, appid );
        sv_path_join ( remote, sizeof ( remote ), app_dir, "remote" );
        uint64_t sz = 0, mt = 0, files = 0;
        if ( !sv_dir_exists ( remote ) )
            continue;
        sv_walk_stats_gameplay ( remote, &sz, &mt, &files );
        if ( sz == 0 || files == 0 )
            continue;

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
        snprintf ( rp.template_str, sizeof ( rp.template_str ), "{{p|steam}}\\userdata\\%s\\%s\\remote", uid, appid );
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

        SvDetectedGame d = { 0 };
        sv_strlist_init ( &d.entry.win_templates );
        sv_strlist_init ( &d.entry.reg_templates );
        sv_strlist_init ( &d.entry.exe_names );
        sv_strlcpy ( d.entry.id, gid, sizeof ( d.entry.id ) );
        sv_strlcpy ( d.entry.steam_id, appid, sizeof ( d.entry.steam_id ) );
        sv_strlcpy ( d.entry.platform, "Steam", sizeof ( d.entry.platform ) );
        snprintf ( d.entry.title, sizeof ( d.entry.title ), "Steam App %s", appid );
        if ( db )
        {
            for ( size_t k = 0; k < db->count; ++k )
            {
                const SvGameEntry* de = &db->entries[ k ];
                if ( strcmp ( de->steam_id, appid ) != 0 && strcmp ( de->id, gid ) != 0 )
                    continue;
                if ( de->title[ 0 ] )
                    sv_strlcpy ( d.entry.title, de->title, sizeof ( d.entry.title ) );
                sv_strlcpy ( d.entry.zh_cn, de->zh_cn, sizeof ( d.entry.zh_cn ) );
                sv_strlcpy ( d.entry.install_folder, de->install_folder, sizeof ( d.entry.install_folder ) );
                if ( de->gog_id[ 0 ] )
                    sv_strlcpy ( d.entry.gog_id, de->gog_id, sizeof ( d.entry.gog_id ) );
                for ( size_t x = 0; x < de->exe_names.count; ++x )
                {
                    if ( !sv_is_ignored_helper_exe ( de->exe_names.items[ x ] ) )
                        sv_strlist_push_unique_ci ( &d.entry.exe_names, de->exe_names.items[ x ] );
                }
                break;
            }
        }
        for ( size_t k = 0; k < launcher->steam_app_ids.count; ++k )
        {
            if ( strcmp ( launcher->steam_app_ids.items[ k ], appid ) != 0 )
                continue;
            if ( k < launcher->steam_app_names.count )
                sv_strlcpy ( d.entry.title, launcher->steam_app_names.items[ k ], sizeof ( d.entry.title ) );
            if ( k < launcher->steam_app_dirs.count )
            {
                sv_strlcpy (
                    d.entry.install_path,
                    launcher->steam_app_dirs.items[ k ],
                    sizeof ( d.entry.install_path )
                );
                d.entry.is_installed = sv_dir_exists ( d.entry.install_path );
            }
            break;
        }
        if ( !d.entry.is_installed )
        {
            d.entry.is_installed = sv_launcher_find_install (
                launcher,
                d.entry.install_folder,
                appid,
                d.entry.install_path,
                sizeof ( d.entry.install_path )
            );
        }
        if ( d.entry.is_installed )
        {
            sv_discover_game_exes ( d.entry.install_path, &d.entry.exe_names );
        }
        d.entry.auto_monitor = !( mon_dis && sv_strlist_contains_ci ( mon_dis, gid ) );
        if ( mon_en && sv_strlist_contains_ci ( mon_en, gid ) )
            d.entry.auto_monitor = true;
        sv_strlist_push ( &d.entry.win_templates, rp.template_str );
        d.paths = (SvResolvedPath*) calloc ( 1, sizeof ( SvResolvedPath ) );
        if ( !d.paths )
        {
            sv_game_entry_free ( &d.entry );
            continue;
        }
        d.paths[ 0 ]      = rp;
        d.path_count      = 1;
        d.save_size       = sz;
        d.latest_mtime_ms = mt;
        populate_latest_backup_str ( cfg, gid, d.latest_backup_str, sizeof ( d.latest_backup_str ) );
        if ( !push_detected_game ( res, cnt, cap, &d ) )
        {
            free ( d.paths );
            sv_game_entry_free ( &d.entry );
        }
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );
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
    sv_path_normalize_win ( ud_root );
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

    char pat[ SV_MAX_PATH ];
    sv_path_join ( pat, sizeof ( pat ), ud_root, "*" );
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
        if ( !( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) )
            continue;
        char uid[ 64 ];
        sv_wide_to_utf8_buf ( fd.cFileName, uid, sizeof ( uid ) );
        if ( !is_numeric_uid_dir ( uid ) )
            continue;
        scan_one_steam_userdata_uid ( db, launcher, cfg, mon_en, mon_dis, ud_root, uid, res, cnt, cap );
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );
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
            ScanWorkerCtx ctxs[ N_THREADS ] = { 0 };
            HANDLE        hs[ N_THREADS ]   = { 0 };
            size_t        chunk             = ( db->count + N_THREADS - 1 ) / N_THREADS;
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
                hs[ t ]             = CreateThread ( nullptr, 0, deep_scan_worker, &ctxs[ t ], 0, nullptr );
            }
            for ( int t = 0; t < N_THREADS; ++t )
            {
                if ( hs[ t ] )
                {
                    WaitForSingleObject ( hs[ t ], INFINITE );
                    CloseHandle ( hs[ t ] );
                }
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
