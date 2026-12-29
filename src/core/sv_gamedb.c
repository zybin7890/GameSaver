#include "sv_gamedb.h"

#include "cJSON.h"
#include "miniz.h"
#include "sv_config.h"
#include "sv_http.h"
#include "sv_launcher.h"
#include "sv_names.h"
#include "sv_progress.h"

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
    // ACE also stores controls, telemetry and replays alongside these save locations.
    { "steam_3058630",
        "Assetto Corsa EVO",
        "神力科莎EVO",
        "Assetto Corsa EVO",
        "3058630",
        "Steam",
        "{{p|userprofile}}\\Saved Games\\ACE\\ProfileData\\{{p|uid}}\\OpenData",
        "{{p|userprofile}}\\Saved Games\\ACE\\GameModes\\*save",
        nullptr,
        "AssettoCorsaEVO.exe",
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

    if ( svp_config_file ( bn ) )
        return true;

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
        "ServerManager_V2.sav",
        "voice_ban.dt",
        "voice_volume.dt",
        "user_convars.vcfg",
        "user_keys.vcfg",
        "cs2_user_convars.vcfg",
        "cs2_user_keys.vcfg",
        "socache.dt",
        "config.py",
        "local_config.txt",
        "local_config.ini",
        "local_config.cfg",
        "local.cfg",
        "GraphicsConfig.xml",
        "SetupTool.ini",
        "info.displayconfig",
        "twitchconfig.txt",
        "settings.sav",
        "options.sav",
        "generalsettings.sav",
        "networksettings.sav",
        "specialinputsettings.sav",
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
        ".save.upload",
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
        "GameOptions",
        "GameConfig",
        "Settings",
        "Preferences",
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
        "\\GameOptions",
        "\\settings",
        "\\preferences",
        "\\betaPreferences",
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

static void count_save_file (
    const char*      game_id,
    const char*      rel,
    uint64_t         size,
    FILETIME         written,
    SvGameplayStats* stats
)
{
    SvProgressRole role = sv_progress_role ( game_id, rel );
    if ( role == SV_PROGRESS_IGNORE || ( game_id && !size && role == SV_PROGRESS_MAIN ) )
        return;
    stats->size_bytes += size;
    stats->files++;
    if ( role == SV_PROGRESS_MAIN )
    {
        stats->main_files++;
        const uint64_t mt = gamedb_filetime_to_unix_ms ( written );
        if ( mt > stats->mtime_ms )
            stats->mtime_ms = mt;
    }
}

static void walk_stats_gameplay_dir (
    const char*      game_id,
    const char*      cur_dir,
    size_t           root_len,
    SvGameplayStats* stats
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
            walk_stats_gameplay_dir ( game_id, child, root_len, stats );
        }
        else
        {
            uint64_t fsz = ( (uint64_t) fd.nFileSizeHigh << 32 ) | fd.nFileSizeLow;
            count_save_file ( game_id, rel, fsz, fd.ftLastWriteTime, stats );
        }
    }
    while ( FindNextFileW ( h, &fd ) );
    FindClose ( h );
}

SvGameplayStats sv_gameplay_stats ( const char* game_id, const char* path )
{
    SvGameplayStats stats = { 0 };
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
                    walk_stats_gameplay_dir ( game_id, norm, rlen, &stats );
                }
                else if ( !sv_is_non_save_filename ( sv_path_basename ( norm ) ) )
                {
                    count_save_file (
                        game_id,
                        sv_path_basename ( norm ),
                        ( (uint64_t) fad.nFileSizeHigh << 32 ) | fad.nFileSizeLow,
                        fad.ftLastWriteTime,
                        &stats
                    );
                }
            }
            free ( w );
        }
    }
    return stats;
}

void sv_walk_stats_gameplay ( const char* path, uint64_t* out_size, uint64_t* out_mtime_ms, uint64_t* out_files )
{
    SvGameplayStats stats = sv_gameplay_stats ( nullptr, path );
    if ( out_size )
        *out_size = stats.size_bytes;
    if ( out_mtime_ms )
        *out_mtime_ms = stats.mtime_ms;
    if ( out_files )
        *out_files = stats.files;
}

static bool copy_tree_gameplay_rec (
    const char* game_id,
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
            if ( !copy_tree_gameplay_rec ( game_id, src_child, root_len, dst_root, copied_files ) )
            {
                ok = false;
                break;
            }
        }
        else
        {
            SvProgressRole role = sv_progress_role ( game_id, rel );
            if ( role == SV_PROGRESS_IGNORE
                 || ( game_id && role == SV_PROGRESS_MAIN && !fd.nFileSizeHigh && !fd.nFileSizeLow ) )
                continue;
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
    return sv_copy_progress_tree ( nullptr, src_dir, dst_dir, out_copied_files );
}

bool sv_copy_progress_tree ( const char* game_id, const char* src_dir, const char* dst_dir, uint64_t* out_copied_files )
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
    bool     ok  = copy_tree_gameplay_rec ( game_id, norm, rlen, dst_dir, &cnt );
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

static bool tpl_can_subsume_children ( const char* tpl, bool is_reg )
{
    if ( !tpl || !tpl[ 0 ] || strchr ( tpl, '*' ) != nullptr || strchr ( tpl, '?' ) != nullptr )
        return false;
    if ( tpl[ 0 ] == '{' && tpl[ 1 ] == '{' )
    {
        const char* end = strstr ( tpl + 2, "}}" );
        if ( !end )
            return false;
        const char* rest = end + 2;
        while ( *rest == '\\' || *rest == '/' )
            ++rest;
        if ( !*rest || sv_strcasecmp ( rest, "{{p|uid}}" ) == 0 )
            return false;
        return true;
    }
    size_t      segs = 0;
    const char* p    = tpl;
    while ( *p )
    {
        while ( *p == '\\' || *p == '/' )
            ++p;
        if ( !*p )
            break;
        ++segs;
        while ( *p && *p != '\\' && *p != '/' )
            ++p;
    }
    return segs >= ( is_reg ? 3u : 2u );
}

static void prune_redundant_child_templates ( SvStrList* list, bool is_reg )
{
    if ( !list || list->count <= 1 )
        return;
    // 1. Deduplicate exact case-insensitive matches preserving order
    for ( size_t i = 0; i < list->count; ++i )
    {
        for ( size_t j = i + 1; j < list->count; )
        {
            if ( sv_strcasecmp ( list->items[ i ], list->items[ j ] ) == 0 )
            {
                free ( list->items[ j ] );
                memmove ( list->items + j, list->items + j + 1, ( list->count - j - 1 ) * sizeof ( char* ) );
                --list->count;
            }
            else
            {
                ++j;
            }
        }
    }
    // 2. Drop strict child templates already covered by a non-wildcard parent directory template
    for ( size_t i = 0; i < list->count; )
    {
        const char* cand     = list->items[ i ];
        size_t      clen     = strlen ( cand );
        bool        subsumed = false;
        for ( size_t j = 0; j < list->count; ++j )
        {
            if ( i == j )
                continue;
            const char* parent = list->items[ j ];
            if ( !tpl_can_subsume_children ( parent, is_reg ) )
                continue;
            size_t plen = strlen ( parent );
            if ( clen > plen && sv_strncasecmp ( cand, parent, plen ) == 0
                 && ( cand[ plen ] == '\\' || cand[ plen ] == '/' ) )
            {
                subsumed = true;
                break;
            }
        }
        if ( subsumed )
        {
            free ( list->items[ i ] );
            memmove ( list->items + i, list->items + i + 1, ( list->count - i - 1 ) * sizeof ( char* ) );
            --list->count;
        }
        else
        {
            ++i;
        }
    }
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
            "{{p|userprofile/appdata/locallow}}\\Colossal Order\\Cities Skylines II\\Saves"
        );
        sv_strlist_push_unique_ci (
            &e->win_templates,
            "{{p|userprofile/appdata/locallow}}\\Colossal Order\\Cities Skylines II\\Maps"
        );
    }
    prune_redundant_child_templates ( &e->win_templates, false );
    prune_redundant_child_templates ( &e->reg_templates, true );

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
    if ( s && strlen ( s ) > UINT16_MAX )
        return false;
    uint16_t len = s ? (uint16_t) strlen ( s ) : 0;
    if ( !write_u16 ( fp, len ) )
        return false;
    if ( len > 0 && fwrite ( s, 1, len, fp ) != len )
        return false;
    return true;
}
static bool write_strlist ( FILE* fp, const SvStrList* list )
{
    if ( list->count > UINT16_MAX )
        return false;
    uint16_t cnt = (uint16_t) list->count;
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
        if ( buf[ 0 ] && !sv_strlist_push ( list, buf ) )
            return false;
    }
    return true;
}

bool sv_gamedb_save ( const SvGameDb* db, const char* svdb_path )
{
    if ( !db || !svdb_path || !svdb_path[ 0 ] || db->count >= 200000 || ( db->count && !db->entries ) )
        return false;
    char parent[ SV_MAX_PATH ], tmp[ SV_MAX_PATH ];
    sv_path_dirname ( parent, sizeof ( parent ), svdb_path );
    if ( parent[ 0 ] && !sv_ensure_dir ( parent ) )
        return false;

    // Save next to the destination, so a failed write or a locked file keeps the previous catalog intact.
    int n = snprintf (
        tmp,
        sizeof ( tmp ),
        "%s.%lu.%lu.tmp",
        svdb_path,
        (unsigned long) GetCurrentProcessId (),
        (unsigned long) GetCurrentThreadId ()
    );
    if ( n < 0 || (size_t) n >= sizeof ( tmp ) )
        return false;
    wchar_t* wp = sv_utf8_to_wide ( svdb_path );
    wchar_t* wt = sv_utf8_to_wide ( tmp );
    FILE*    fp = wp && wt ? _wfopen ( wt, L"wbx" ) : nullptr;
    if ( !fp )
    {
        free ( wp );
        free ( wt );
        return false;
    }

    bool ok = fwrite ( "SVDB", 1, 4, fp ) == 4 && write_u32 ( fp, 1 ) && write_u32 ( fp, (uint32_t) db->count );
    for ( size_t i = 0; ok && i < db->count; ++i )
    {
        const SvGameEntry* e = &db->entries[ i ];
        ok                   = write_str16 ( fp, e->id ) && write_str16 ( fp, e->title ) && write_str16 ( fp, e->zh_cn )
                            && write_str16 ( fp, e->install_folder ) && write_str16 ( fp, e->steam_id ) && write_str16 ( fp, e->gog_id )
                            && write_str16 ( fp, e->platform ) && write_strlist ( fp, &e->win_templates )
                            && write_strlist ( fp, &e->reg_templates ) && write_strlist ( fp, &e->exe_names );
    }
    if ( fclose ( fp ) != 0 )
        ok = false;
    if ( ok )
        ok = MoveFileExW ( wt, wp, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH ) != 0;
    if ( !ok )
        DeleteFileW ( wt );
    free ( wp );
    free ( wt );
    return ok;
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

static bool read_svdb ( SvGameDb* db, const char* path )
{
    if ( !path || !path[ 0 ] )
        return false;
    wchar_t* wp = sv_utf8_to_wide ( path );
    FILE*    fp = wp ? _wfopen ( wp, L"rb" ) : nullptr;
    free ( wp );
    if ( !fp )
        return false;
    char     magic[ 4 ];
    uint32_t version = 0, count = 0;
    bool     ok = fread ( magic, 1, 4, fp ) == 4 && memcmp ( magic, "SVDB", 4 ) == 0 && read_u32 ( fp, &version )
               && version == 1 && read_u32 ( fp, &count ) && count < 200000;
    if ( ok )
    {
        db->entries = (SvGameEntry*) calloc ( count ? count : 1, sizeof ( SvGameEntry ) );
        ok          = db->entries != nullptr;
        if ( ok )
            db->count = count;
    }
    for ( uint32_t i = 0; ok && i < count; ++i )
    {
        SvGameEntry* e  = &db->entries[ i ];
        ok              = read_str16 ( fp, e->id, sizeof ( e->id ) ) && read_str16 ( fp, e->title, sizeof ( e->title ) )
                       && read_str16 ( fp, e->zh_cn, sizeof ( e->zh_cn ) )
                       && read_str16 ( fp, e->install_folder, sizeof ( e->install_folder ) )
                       && read_str16 ( fp, e->steam_id, sizeof ( e->steam_id ) )
                       && read_str16 ( fp, e->gog_id, sizeof ( e->gog_id ) )
                       && read_str16 ( fp, e->platform, sizeof ( e->platform ) ) && read_strlist ( fp, &e->win_templates )
                       && read_strlist ( fp, &e->reg_templates ) && read_strlist ( fp, &e->exe_names );
        e->auto_monitor = true;
    }
    fclose ( fp );
    if ( !ok )
        sv_gamedb_free ( db );
    return ok;
}

bool sv_gamedb_load ( SvGameDb* db, const char* svdb_path )
{
    if ( !db )
        return false;
    sv_gamedb_free ( db );
    if ( svdb_path && svdb_path[ 0 ] )
    {
        char exe_dir[ SV_MAX_PATH ], seed_path[ SV_MAX_PATH ];
        sv_get_exe_dir ( exe_dir, sizeof ( exe_dir ) );
        sv_path_join ( seed_path, sizeof ( seed_path ), exe_dir, "data\\games_db.svdb" );
        if ( !sv_file_exists ( seed_path ) )
        {
            char parent_dir[ SV_MAX_PATH ];
            sv_path_dirname ( parent_dir, sizeof ( parent_dir ), exe_dir );
            sv_path_join ( seed_path, sizeof ( seed_path ), parent_dir, "data\\games_db.svdb" );
        }
        bool newer_seed = svdb_file_mtime ( seed_path ) > svdb_file_mtime ( svdb_path );
        if ( newer_seed && read_svdb ( db, seed_path ) )
        {
            if ( db->count )
            {
                sv_gamedb_save ( db, svdb_path );
                return true;
            }
            sv_gamedb_free ( db );
        }
        if ( read_svdb ( db, svdb_path ) || ( !newer_seed && read_svdb ( db, seed_path ) ) )
            return true;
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
        { "<root>/Steam/userdata/", "{{p|steam}}/userdata/" },
        { "<root>\\Steam\\userdata\\", "{{p|steam}}\\userdata\\" },
        { "<root>)/userdata/", "{{p|steam}}/userdata/" },
        { "<root>)\\userdata\\", "{{p|steam}}\\userdata\\" },
        { "{64bitSteamID}", "{{p|uid}}" },
        { "{random number sequence}", "*" },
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
    bool         failed;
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

static bool convert_gsm_tpl_to_sv ( const char* raw, bool is_reg, char* out, size_t cap );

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
            if ( bl > 4 && sv_strcasecmp ( bn + bl - 4, ".exe" ) == 0 && !sv_is_ignored_helper_exe ( bn )
                 && !sv_strcasestr ( bn, "setup" ) && !sv_strcasestr ( bn, "config" )
                 && !sv_strcasestr ( bn, "installer" ) && !sv_strcasestr ( bn, "benchmark" )
                 && !sv_strcasestr ( bn, "updater" ) && !sv_strcasestr ( bn, "_report.exe" )
                 && !sv_strcasestr ( bn, "reporter.exe" ) && sv_strcasecmp ( bn, "javaw.exe" ) != 0 )
            {
                if ( !sv_strlist_push_unique_ci ( &ctx->curr.exe_names, bn ) )
                    ctx->failed = true;
            }
        }
        else
        {
            char conv[ SV_MAX_PATH ];
            if ( convert_gsm_tpl_to_sv ( ctx->pending_path, ctx->pending_is_reg, conv, sizeof ( conv ) )
                 && !sv_strlist_push_unique_ci (
                     ctx->pending_is_reg ? &ctx->curr.reg_templates : &ctx->curr.win_templates,
                     conv
                 ) )
                ctx->failed = true;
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
            ctx->failed = true;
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
                const char* colon = strrchr ( s, ':' );
                if ( !colon )
                    continue;
                size_t klen = (size_t) ( colon - s );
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
    bool parsed = !ctx.failed && !ferror ( fp ) && ctx.count > 0;
    fclose ( fp );
    if ( !parsed )
    {
        sv_game_entries_free ( ctx.arr, ctx.count );
        return false;
    }

    for ( size_t i = 0; i < ctx.count; ++i )
    {
        for ( size_t b = 0; b < sizeof ( BUILTIN_GAMES ) / sizeof ( BUILTIN_GAMES[ 0 ] ); ++b )
        {
            if ( ctx.arr[ i ].steam_id[ 0 ] && strcmp ( ctx.arr[ i ].steam_id, BUILTIN_GAMES[ b ].steam_id ) == 0 )
            {
                sv_strlcpy ( ctx.arr[ i ].zh_cn, BUILTIN_GAMES[ b ].zh_cn, sizeof ( ctx.arr[ i ].zh_cn ) );
                break;
            }
        }
    }

    SvGameDb parsed_db = { .entries = ctx.arr, .count = ctx.count };
    if ( sv_gamedb_deduplicate ( &parsed_db ) == SIZE_MAX || !parsed_db.count
         || ( out_svdb_path && out_svdb_path[ 0 ] && !sv_gamedb_save ( &parsed_db, out_svdb_path ) ) )
    {
        sv_gamedb_free ( &parsed_db );
        return false;
    }
    sv_gamedb_free ( db );
    *db = parsed_db;
    return true;
}

// ======================================================================
// Multi-source Canonical Deduplication & Upstream Aggregation
// ======================================================================
static void normalize_title_for_dedup ( const char* src, char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    out[ 0 ] = '\0';
    if ( !src )
        return;

    size_t               w = 0;
    const unsigned char* p = (const unsigned char*) src;
    while ( *p && w + 4 < cap )
    {
        if ( *p == '<' )
        {
            const unsigned char* gt = (const unsigned char*) strchr ( (const char*) p, '>' );
            if ( gt )
            {
                p = gt + 1;
                continue;
            }
        }
        if ( *p < 0x80 )
        {
            if ( isalnum ( *p ) || *p == '+' )
                out[ w++ ] = (char) tolower ( *p );
            ++p;
            continue;
        }
        // 2-byte UTF-8: skip Latin-1 punctuation/symbols (® = C2 AE, © = C2 A9, · = C2 B7, etc.)
        if ( ( p[ 0 ] & 0xE0 ) == 0xC0 && p[ 1 ] )
        {
            if ( p[ 0 ] == 0xC2 || ( p[ 0 ] == 0xC3 && ( p[ 1 ] == 0x97 || p[ 1 ] == 0xB7 ) ) )
            {
                p += 2;
                continue;
            }
            out[ w++ ] = (char) p[ 0 ];
            out[ w++ ] = (char) p[ 1 ];
            p += 2;
            continue;
        }
        // 3-byte UTF-8: skip ™ (E2 84 A2), General Punctuation (E2 80 xx / E2 81 xx),
        // CJK Symbols & Punctuation (E3 80 xx), and normalize/skip Fullwidth forms (EF BC xx / EF BD xx)
        if ( ( p[ 0 ] & 0xF0 ) == 0xE0 && p[ 1 ] && p[ 2 ] )
        {
            if ( ( p[ 0 ] == 0xE2 && p[ 1 ] == 0x84 && p[ 2 ] == 0xA2 )
                 || ( p[ 0 ] == 0xE2 && ( p[ 1 ] == 0x80 || p[ 1 ] == 0x81 ) ) || ( p[ 0 ] == 0xE3 && p[ 1 ] == 0x80 ) )
            {
                p += 3;
                continue;
            }
            if ( p[ 0 ] == 0xEF && p[ 1 ] == 0xBC )
            {
                if ( p[ 2 ] >= 0x90 && p[ 2 ] <= 0x99 )
                    out[ w++ ] = (char) ( '0' + ( p[ 2 ] - 0x90 ) );
                else if ( p[ 2 ] >= 0xA1 && p[ 2 ] <= 0xBA )
                    out[ w++ ] = (char) ( 'a' + ( p[ 2 ] - 0xA1 ) );
                p += 3;
                continue;
            }
            if ( p[ 0 ] == 0xEF && p[ 1 ] == 0xBD )
            {
                if ( p[ 2 ] >= 0x81 && p[ 2 ] <= 0x9A )
                    out[ w++ ] = (char) ( 'a' + ( p[ 2 ] - 0x81 ) );
                p += 3;
                continue;
            }
            out[ w++ ] = (char) p[ 0 ];
            out[ w++ ] = (char) p[ 1 ];
            out[ w++ ] = (char) p[ 2 ];
            p += 3;
            continue;
        }
        if ( ( p[ 0 ] & 0xF8 ) == 0xF0 && p[ 1 ] && p[ 2 ] && p[ 3 ] )
        {
            out[ w++ ] = (char) p[ 0 ];
            out[ w++ ] = (char) p[ 1 ];
            out[ w++ ] = (char) p[ 2 ];
            out[ w++ ] = (char) p[ 3 ];
            p += 4;
            continue;
        }
        ++p;
    }
    out[ w ] = '\0';
}

static bool dedup_entries_conflict ( const SvGameEntry* a, const SvGameEntry* b )
{
    if ( a->is_custom || b->is_custom )
        return sv_strcasecmp ( a->id, b->id ) != 0;
    if ( a->steam_id[ 0 ] && b->steam_id[ 0 ] && strcmp ( a->steam_id, b->steam_id ) != 0 )
        return true;
    if ( a->gog_id[ 0 ] && b->gog_id[ 0 ] && strcmp ( a->gog_id, b->gog_id ) != 0 )
    {
        if ( !( a->steam_id[ 0 ] && strcmp ( a->steam_id, b->steam_id ) == 0 ) )
            return true;
    }
    return false;
}

// A GOG product may be a bundle. A product ID alone cannot identify a member game.
static bool same_gog_game ( const SvGameEntry* a, const SvGameEntry* b )
{
    if ( dedup_entries_conflict ( a, b ) )
        return false;
    char keys[ 2 ][ SV_MAX_NAME ];
    normalize_title_for_dedup ( a->title, keys[ 0 ], sizeof ( keys[ 0 ] ) );
    normalize_title_for_dedup ( b->title, keys[ 1 ], sizeof ( keys[ 1 ] ) );
    for ( size_t i = 0; i < 2; ++i )
    {
        size_t len = strlen ( keys[ i ] );
        if ( len > 6 && str_ends_with_ci ( keys[ i ], "gogcom" ) )
            keys[ i ][ len - 6 ] = '\0';
        else if ( len > 3 && str_ends_with_ci ( keys[ i ], "gog" ) )
            keys[ i ][ len - 3 ] = '\0';
    }
    return keys[ 0 ][ 0 ] && strcmp ( keys[ 0 ], keys[ 1 ] ) == 0;
}

static void canonicalize_entry_identity ( SvGameEntry* e )
{
    if ( e->is_custom || sv_strncasecmp ( e->id, "custom_", 7 ) == 0 || sv_strncasecmp ( e->id, "custom:", 7 ) == 0 )
        return;
    if ( e->steam_id[ 0 ] )
    {
        snprintf ( e->id, sizeof ( e->id ), "steam_%s", e->steam_id );
        if ( !e->platform[ 0 ] || strcmp ( e->platform, "PC" ) == 0 || strcmp ( e->platform, "GOG" ) == 0 )
            sv_strlcpy ( e->platform, "Steam", sizeof ( e->platform ) );
    }
    else if ( e->gog_id[ 0 ] )
    {
        snprintf ( e->id, sizeof ( e->id ), "gog_%s", e->gog_id );
        if ( !e->platform[ 0 ] || strcmp ( e->platform, "PC" ) == 0 )
            sv_strlcpy ( e->platform, "GOG", sizeof ( e->platform ) );
    }
    else
    {
        if ( !e->id[ 0 ] && e->title[ 0 ] )
            snprintf ( e->id, sizeof ( e->id ), "pcgw_%08x", fnv1a_32 ( e->title ) );
        if ( !e->platform[ 0 ] )
            sv_strlcpy ( e->platform, "PC", sizeof ( e->platform ) );
    }
    if ( !e->install_folder[ 0 ] && e->title[ 0 ] )
        sv_strlcpy ( e->install_folder, e->title, sizeof ( e->install_folder ) );
}

static bool merge_templates ( SvStrList* dst, const SvStrList* src, bool supplemental )
{
    for ( size_t i = 0; i < src->count; ++i )
    {
        const char* cand   = src->items[ i ];
        size_t      len    = strlen ( cand );
        bool        widens = false;
        // A supplemental directory must not replace a more specific, tagged save rule.
        for ( size_t k = 0; supplemental && k < dst->count; ++k )
        {
            if ( sv_strncasecmp ( dst->items[ k ], cand, len ) == 0 && dst->items[ k ][ len ] == '\\' )
            {
                widens = true;
                break;
            }
        }
        if ( !widens && !sv_strlist_push_unique_ci ( dst, cand ) )
            return false;
    }
    return true;
}

static bool merge_game_entry_into ( SvGameEntry* dst, const SvGameEntry* src, bool supplemental )
{
    if ( !dst->steam_id[ 0 ] && src->steam_id[ 0 ] )
        sv_strlcpy ( dst->steam_id, src->steam_id, sizeof ( dst->steam_id ) );
    if ( !dst->gog_id[ 0 ] && src->gog_id[ 0 ] )
        sv_strlcpy ( dst->gog_id, src->gog_id, sizeof ( dst->gog_id ) );
    if ( !dst->title[ 0 ] && src->title[ 0 ] )
        sv_strlcpy ( dst->title, src->title, sizeof ( dst->title ) );
    if ( !dst->zh_cn[ 0 ] && src->zh_cn[ 0 ] && strcmp ( dst->steam_id, "304430" ) != 0 )
        sv_strlcpy ( dst->zh_cn, src->zh_cn, sizeof ( dst->zh_cn ) );
    if ( src->install_folder[ 0 ]
         && ( !dst->install_folder[ 0 ]
              || ( sv_strcasecmp ( dst->install_folder, dst->title ) == 0
                   && sv_strcasecmp ( src->install_folder, src->title ) != 0 ) ) )
    {
        sv_strlcpy ( dst->install_folder, src->install_folder, sizeof ( dst->install_folder ) );
    }
    if ( !merge_templates ( &dst->win_templates, &src->win_templates, supplemental )
         || !merge_templates ( &dst->reg_templates, &src->reg_templates, supplemental )
         || !merge_templates ( &dst->exe_names, &src->exe_names, false ) )
        return false;

    canonicalize_entry_identity ( dst );
    sanitize_non_custom_entry_templates ( dst );
    return true;
}

typedef struct DedupHashBucket
{
    uint32_t hash;
    int32_t  head;
} DedupHashBucket;

static int32_t dedup_ht_find_str (
    const DedupHashBucket* ht,
    size_t                 mask,
    const char*            key,
    const SvGameEntry*     entries,
    bool                   is_steam
)
{
    if ( !key || !key[ 0 ] )
        return -1;
    uint32_t h = fnv1a_32 ( key );
    if ( h == 0 )
        h = 1;
    size_t slot = (size_t) h & mask;
    while ( ht[ slot ].head >= 0 )
    {
        if ( ht[ slot ].hash == h )
        {
            int32_t     idx   = ht[ slot ].head;
            const char* field = is_steam ? entries[ idx ].steam_id : entries[ idx ].gog_id;
            if ( strcmp ( field, key ) == 0 )
                return idx;
        }
        slot = ( slot + 1 ) & mask;
    }
    return -1;
}

static void dedup_ht_put_str (
    DedupHashBucket*   ht,
    size_t             mask,
    const char*        key,
    int32_t            idx,
    const SvGameEntry* entries,
    bool               is_steam
)
{
    if ( !key || !key[ 0 ] )
        return;
    uint32_t h = fnv1a_32 ( key );
    if ( h == 0 )
        h = 1;
    size_t slot = (size_t) h & mask;
    while ( ht[ slot ].head >= 0 )
    {
        if ( ht[ slot ].hash == h )
        {
            int32_t     cur   = ht[ slot ].head;
            const char* field = is_steam ? entries[ cur ].steam_id : entries[ cur ].gog_id;
            if ( strcmp ( field, key ) == 0 )
                return;
        }
        slot = ( slot + 1 ) & mask;
    }
    ht[ slot ].hash = h;
    ht[ slot ].head = idx;
}

static int32_t dedup_ht_find_title (
    const DedupHashBucket* ht,
    size_t                 mask,
    const char*            norm_key,
    const int32_t*         next_chain,
    const SvGameEntry*     entries,
    const SvGameEntry*     probe
)
{
    if ( !norm_key || !norm_key[ 0 ] )
        return -1;
    uint32_t h = fnv1a_32 ( norm_key );
    if ( h == 0 )
        h = 1;
    size_t slot = (size_t) h & mask;
    while ( ht[ slot ].head >= 0 )
    {
        if ( ht[ slot ].hash == h )
        {
            int32_t     first = ht[ slot ].head;
            char        cand_norm[ SV_MAX_NAME ];
            const char* raw = entries[ first ].title;
            normalize_title_for_dedup ( raw, cand_norm, sizeof ( cand_norm ) );
            if ( strcmp ( cand_norm, norm_key ) == 0 )
            {
                for ( int32_t cur = first; cur >= 0; cur = next_chain[ cur ] )
                {
                    if ( !dedup_entries_conflict ( &entries[ cur ], probe ) )
                        return cur;
                }
                return -1;
            }
        }
        slot = ( slot + 1 ) & mask;
    }
    return -1;
}

static void dedup_ht_put_title (
    DedupHashBucket*   ht,
    size_t             mask,
    const char*        norm_key,
    int32_t            idx,
    const SvGameEntry* entries,
    int32_t*           next_chain
)
{
    if ( !norm_key || !norm_key[ 0 ] )
        return;
    uint32_t h = fnv1a_32 ( norm_key );
    if ( h == 0 )
        h = 1;
    size_t slot = (size_t) h & mask;
    while ( ht[ slot ].head >= 0 )
    {
        if ( ht[ slot ].hash == h )
        {
            int32_t     first = ht[ slot ].head;
            char        cand_norm[ SV_MAX_NAME ];
            const char* raw = entries[ first ].title;
            normalize_title_for_dedup ( raw, cand_norm, sizeof ( cand_norm ) );
            if ( strcmp ( cand_norm, norm_key ) == 0 )
            {
                for ( int32_t cur = first; cur >= 0; cur = next_chain[ cur ] )
                {
                    if ( cur == idx )
                        return;
                }
                next_chain[ idx ] = first;
                ht[ slot ].head   = idx;
                return;
            }
        }
        slot = ( slot + 1 ) & mask;
    }
    ht[ slot ].hash   = h;
    ht[ slot ].head   = idx;
    next_chain[ idx ] = -1;
}

static bool str_needs_title_clean ( const char* s )
{
    if ( !s || !s[ 0 ] )
        return false;
    if ( isspace ( (unsigned char) s[ 0 ] ) )
        return true;
    size_t len = 0;
    for ( const unsigned char* p = (const unsigned char*) s; *p; ++p, ++len )
    {
        if ( ( *p == '<' && strchr ( (const char*) p, '>' ) ) || *p == '(' || *p == 0xC2 || *p == 0xE2 || *p == 0xE3
             || *p == 0xEF )
            return true;
    }
    return len > 0 && isspace ( (unsigned char) s[ len - 1 ] );
}

static size_t deduplicate_sources ( SvGameDb* db, size_t primary_count )
{
    if ( !db || !db->entries || db->count == 0 )
        return 0;

    size_t n      = db->count;
    size_t ht_cap = 16;
    while ( ht_cap < n * 2 )
        ht_cap <<= 1;
    size_t mask = ht_cap - 1;

    DedupHashBucket* steam_ht = (DedupHashBucket*) malloc ( ht_cap * sizeof ( DedupHashBucket ) );
    DedupHashBucket* gog_ht   = (DedupHashBucket*) malloc ( ht_cap * sizeof ( DedupHashBucket ) );
    DedupHashBucket* en_ht    = (DedupHashBucket*) malloc ( ht_cap * sizeof ( DedupHashBucket ) );
    int32_t*         next_en  = (int32_t*) malloc ( n * sizeof ( int32_t ) );

    if ( !steam_ht || !gog_ht || !en_ht || !next_en )
    {
        free ( steam_ht );
        free ( gog_ht );
        free ( en_ht );
        free ( next_en );
        return SIZE_MAX;
    }

    memset ( steam_ht, 0xFF, ht_cap * sizeof ( DedupHashBucket ) );
    memset ( gog_ht, 0xFF, ht_cap * sizeof ( DedupHashBucket ) );
    memset ( en_ht, 0xFF, ht_cap * sizeof ( DedupHashBucket ) );
    memset ( next_en, 0xFF, n * sizeof ( int32_t ) );

    size_t write_idx    = 0;
    size_t merged_count = 0;
    bool   merge_ok     = true;

    for ( size_t i = 0; i < n; ++i )
    {
        SvGameEntry* e = &db->entries[ i ];
        if ( e->is_custom || sv_strncasecmp ( e->id, "custom_", 7 ) == 0
             || sv_strncasecmp ( e->id, "custom:", 7 ) == 0 )
        {
            if ( write_idx != i )
                db->entries[ write_idx ] = *e;
            ++write_idx;
            continue;
        }
        if ( str_needs_title_clean ( e->title ) )
        {
            char clean_t[ SV_MAX_NAME ];
            sv_names_clean_en ( e->title, clean_t, sizeof ( clean_t ) );
            sv_strlcpy ( e->title, clean_t, sizeof ( e->title ) );
        }
        if ( str_needs_title_clean ( e->zh_cn ) )
        {
            char clean_z[ SV_MAX_NAME ];
            sv_names_clean_zh ( e->zh_cn, e->title, clean_z, sizeof ( clean_z ) );
            sv_strlcpy ( e->zh_cn, clean_z, sizeof ( e->zh_cn ) );
        }
        canonicalize_entry_identity ( e );
        sanitize_non_custom_entry_templates ( e );

        // Localized names are display metadata only: originals and remakes may share one.
        char nen[ SV_MAX_NAME ];
        normalize_title_for_dedup ( e->title, nen, sizeof ( nen ) );

        int32_t hit = -1;
        if ( e->steam_id[ 0 ] )
            hit = dedup_ht_find_str ( steam_ht, mask, e->steam_id, db->entries, true );
        if ( hit < 0 && e->gog_id[ 0 ] )
        {
            int32_t cand = dedup_ht_find_str ( gog_ht, mask, e->gog_id, db->entries, false );
            if ( cand >= 0 && same_gog_game ( &db->entries[ cand ], e ) )
                hit = cand;
        }
        if ( hit < 0 && nen[ 0 ] )
            hit = dedup_ht_find_title ( en_ht, mask, nen, next_en, db->entries, e );

        if ( hit >= 0 )
        {
            SvGameEntry* dst       = &db->entries[ hit ];
            bool         had_steam = dst->steam_id[ 0 ] != '\0';
            bool         had_gog   = dst->gog_id[ 0 ] != '\0';
            if ( !merge_game_entry_into ( dst, e, i >= primary_count ) )
                merge_ok = false;
            if ( !had_steam && dst->steam_id[ 0 ] )
                dedup_ht_put_str ( steam_ht, mask, dst->steam_id, hit, db->entries, true );
            if ( !had_gog && dst->gog_id[ 0 ] )
                dedup_ht_put_str ( gog_ht, mask, dst->gog_id, hit, db->entries, false );
            sv_game_entry_free ( e );
            ++merged_count;
        }
        else if ( i >= primary_count && !e->win_templates.count && !e->reg_templates.count )
        {
            // Metadata-only GSM rows enrich known games but cannot create empty entries.
            sv_game_entry_free ( e );
        }
        else
        {
            int32_t idx = (int32_t) write_idx;
            if ( write_idx != i )
                db->entries[ write_idx ] = *e;
            if ( db->entries[ idx ].steam_id[ 0 ] )
                dedup_ht_put_str ( steam_ht, mask, db->entries[ idx ].steam_id, idx, db->entries, true );
            if ( db->entries[ idx ].gog_id[ 0 ] )
                dedup_ht_put_str ( gog_ht, mask, db->entries[ idx ].gog_id, idx, db->entries, false );
            if ( nen[ 0 ] )
                dedup_ht_put_title ( en_ht, mask, nen, idx, db->entries, next_en );
            ++write_idx;
        }
    }

    db->count = write_idx;
    memset ( gog_ht, 0xFF, ht_cap * sizeof ( DedupHashBucket ) );
    for ( size_t i = 0; i < db->count; ++i )
    {
        SvGameEntry* e = &db->entries[ i ];
        if ( e->is_custom || e->steam_id[ 0 ] || !e->gog_id[ 0 ] )
            continue;
        if ( dedup_ht_find_str ( gog_ht, mask, e->gog_id, db->entries, false ) >= 0 )
            snprintf ( e->id, sizeof ( e->id ), "pcgw_%08x", fnv1a_32 ( e->title ) );
        else
            dedup_ht_put_str ( gog_ht, mask, e->gog_id, (int32_t) i, db->entries, false );
    }

    free ( steam_ht );
    free ( gog_ht );
    free ( en_ht );
    free ( next_en );
    return merge_ok ? merged_count : SIZE_MAX;
}

size_t sv_gamedb_deduplicate ( SvGameDb* db )
{
    return deduplicate_sources ( db, db ? db->count : 0 );
}

static bool is_valid_sv_placeholder_body ( const char* body )
{
    static const char* const valid_phs[] = {
        "game",
        "steam",
        "uplay",
        "ubisoftconnect",
        "uid",
        "username",
        "userprofile",
        "userprofile/documents",
        "userprofile/appdata/locallow",
        "appdata",
        "localappdata",
        "programfiles",
        "programfilesx86",
        "programdata",
        "public",
        "windir",
        "hkcu",
        "hklm",
        "wow64",
    };
    for ( size_t i = 0; i < sizeof ( valid_phs ) / sizeof ( valid_phs[ 0 ] ); ++i )
    {
        if ( strcmp ( body, valid_phs[ i ] ) == 0 )
            return true;
    }
    return false;
}

static bool convert_gsm_tpl_to_sv ( const char* raw, bool is_reg, char* out, size_t cap )
{
    if ( !raw || !out || cap == 0 )
        return false;
    out[ 0 ] = '\0';

    while ( isspace ( (unsigned char) *raw ) )
        ++raw;
    size_t rlen = strlen ( raw );
    while ( rlen > 0 && isspace ( (unsigned char) raw[ rlen - 1 ] ) )
        --rlen;
    if ( rlen == 0 || rlen >= SV_MAX_PATH )
        return false;

    char buf[ SV_MAX_PATH ];
    memcpy ( buf, raw, rlen );
    buf[ rlen ] = '\0';

    // Unwrap simple {{file|...}} / {{folder|...}} / {{registry|...}} / {{code|...}} wrappers
    static const char* const wrappers[] = { "{{file|", "{{folder|", "{{registry|", "{{code|" };
    for ( size_t i = 0; i < sizeof ( wrappers ) / sizeof ( wrappers[ 0 ] ); ++i )
    {
        size_t wlen = strlen ( wrappers[ i ] );
        size_t blen = strlen ( buf );
        if ( blen > wlen + 2 && sv_strncasecmp ( buf, wrappers[ i ], wlen ) == 0
             && strcmp ( buf + blen - 2, "}}" ) == 0 )
        {
            memmove ( buf, buf + wlen, blen - wlen - 2 );
            buf[ blen - wlen - 2 ] = '\0';
            break;
        }
    }

    // Fix triple-brace {{{p| -> {{p|
    char        tmp[ SV_MAX_PATH ];
    const char* hit = nullptr;
    while ( ( hit = sv_strcasestr ( buf, "{{{p" ) ) != nullptr )
    {
        size_t pre = (size_t) ( hit - buf );
        snprintf ( tmp, sizeof ( tmp ), "%.*s{{p%s", (int) pre, buf, hit + 4 );
        sv_strlcpy ( buf, tmp, sizeof ( buf ) );
    }

    // Some wiki-derived paths contain encoded ampersands.
    char* encoded;
    while ( ( encoded = strstr ( buf, "&amp;" ) ) != nullptr )
        memmove ( encoded + 1, encoded + 5, strlen ( encoded + 5 ) + 1 );

    // Convert Ludusavi <...> tokens & %ENV% tokens
    convert_ludusavi_tpl_to_sv ( buf, tmp, sizeof ( tmp ) );
    sv_strlcpy ( buf, tmp, sizeof ( buf ) );

    static const struct
    {
        const char* env_tok;
        const char* sv_tok;
    } env_map[] = {
        { "%localappdata%low", "{{p|userprofile/appdata/locallow}}" },
        { "%localappdata%", "{{p|localappdata}}" },
        { "%appdata%", "{{p|appdata}}" },
        { "%userprofile%", "{{p|userprofile}}" },
        { "%programfiles(x86)%", "{{p|programfilesx86}}" },
        { "%programfiles%", "{{p|programfiles}}" },
        { "%programdata%", "{{p|programdata}}" },
        { "%allusersprofile%", "{{p|programdata}}" },
        { "%public%", "{{p|public}}" },
        { "%windir%", "{{p|windir}}" },
        { "%username%", "{{p|username}}" },
    };
    for ( size_t m = 0; m < sizeof ( env_map ) / sizeof ( env_map[ 0 ] ); ++m )
    {
        while ( ( hit = sv_strcasestr ( buf, env_map[ m ].env_tok ) ) != nullptr )
        {
            size_t pre  = (size_t) ( hit - buf );
            size_t elen = strlen ( env_map[ m ].env_tok );
            snprintf ( tmp, sizeof ( tmp ), "%.*s%s%s", (int) pre, buf, env_map[ m ].sv_tok, hit + elen );
            sv_strlcpy ( buf, tmp, sizeof ( buf ) );
        }
    }

    // Canonicalize every {{...}} placeholder
    size_t      w = 0;
    const char* p = buf;
    while ( *p && w + 1 < sizeof ( tmp ) )
    {
        if ( *p == '<' || *p == '>' )
            return false;
        if ( p[ 0 ] == '{' && p[ 1 ] == '{' )
        {
            const char* end = strstr ( p + 2, "}}" );
            if ( !end )
                return false;
            const char* bar = memchr ( p + 2, '|', (size_t) ( end - ( p + 2 ) ) );
            if ( !bar )
                return false;

            char   kind[ 32 ] = { 0 };
            size_t kw         = 0;
            for ( const char* q = p + 2; q < bar && kw + 1 < sizeof ( kind ); ++q )
            {
                if ( !isspace ( (unsigned char) *q ) )
                    kind[ kw++ ] = (char) tolower ( (unsigned char) *q );
            }
            if ( strcmp ( kind, "p" ) != 0 && strcmp ( kind, "path" ) != 0 )
                return false;

            char   body[ 128 ] = { 0 };
            size_t bw          = 0;
            for ( const char* q = bar + 1; q < end && bw + 1 < sizeof ( body ); ++q )
            {
                char ch = *q;
                if ( isspace ( (unsigned char) ch ) || ch == '|' )
                    continue;
                if ( ch == '\\' )
                    ch = '/';
                if ( ch == '/' && bw > 0 && body[ bw - 1 ] == '/' )
                    continue;
                body[ bw++ ] = (char) tolower ( (unsigned char) ch );
            }
            const char* mapped = body;
            if ( strcmp ( body, "hkey_current_user" ) == 0 )
                mapped = "hkcu";
            else if ( strcmp ( body, "hkey_local_machine" ) == 0 )
                mapped = "hklm";
            else if ( strcmp ( body, "allusersprofile" ) == 0 )
                mapped = "programdata";
            else if ( strcmp ( body, "userprofile/appdata/roaming" ) == 0 )
                mapped = "appdata";
            else if ( strcmp ( body, "userprofile/appdata/local" ) == 0 )
                mapped = "localappdata";
            else if ( strcmp ( body, "programfiles(x86)" ) == 0 )
                mapped = "programfilesx86";
            else if ( strcmp ( body, "documents" ) == 0 )
                mapped = "userprofile/documents";
            else if ( strcmp ( body, "locallow" ) == 0 )
                mapped = "userprofile/appdata/locallow";

            if ( !is_valid_sv_placeholder_body ( mapped ) )
                return false;

            const char* hive = nullptr;
            if ( is_reg && strcmp ( mapped, "hkcu" ) == 0 )
                hive = "HKEY_CURRENT_USER";
            else if ( is_reg && strcmp ( mapped, "hklm" ) == 0 )
                hive = "HKEY_LOCAL_MACHINE";
            else if ( is_reg && w && strcmp ( mapped, "wow64" ) == 0 )
                hive = "WOW6432Node";
            int nwr = hive ? snprintf ( tmp + w, sizeof ( tmp ) - w, "%s", hive )
                           : snprintf ( tmp + w, sizeof ( tmp ) - w, "{{p|%s}}", mapped );
            if ( nwr <= 0 || (size_t) nwr >= sizeof ( tmp ) - w )
                return false;
            w += (size_t) nwr;
            p = end + 2;
            continue;
        }
        if ( *p == '{' || *p == '}' )
            return false;
        tmp[ w++ ] = *p++;
    }
    if ( *p )
        return false;
    tmp[ w ] = '\0';

    sv_path_normalize_win ( tmp );
    restore_placeholder_slashes ( tmp );

    // Resolve common equivalent spellings before comparing paths from different sources.
    static const struct
    {
        const char* from;
        const char* to;
    } aliases[] = {
        { "{{p|userprofile}}\\AppData\\LocalLow\\", "{{p|userprofile/appdata/locallow}}\\" },
        { "{{p|appdata}}\\..\\LocalLow\\", "{{p|userprofile/appdata/locallow}}\\" },
        { "{{p|localappdata}}\\..\\LocalLow\\", "{{p|userprofile/appdata/locallow}}\\" },
        { "{{p|localappdata}}Low\\", "{{p|userprofile/appdata/locallow}}\\" },
        { "{{p|appdata}}LocalLow\\", "{{p|userprofile/appdata/locallow}}\\" },
        { "{{p|userprofile/documents}}\\..\\", "{{p|userprofile}}\\" },
        { "{{p|game}}\\cfg\\..\\", "{{p|game}}\\" },
    };
    for ( size_t i = 0; i < sizeof ( aliases ) / sizeof ( aliases[ 0 ] ); ++i )
    {
        size_t len = strlen ( aliases[ i ].from );
        if ( sv_strncasecmp ( tmp, aliases[ i ].from, len ) == 0 )
        {
            if ( snprintf ( buf, sizeof ( buf ), "%s%s", aliases[ i ].to, tmp + len ) >= (int) sizeof ( buf ) )
                return false;
            sv_strlcpy ( tmp, buf, sizeof ( tmp ) );
            break;
        }
    }
    if ( strstr ( tmp, "\\..\\" ) || str_ends_with_ci ( tmp, "\\.." )
         || sv_strcasestr ( tmp, "\\Library\\Application Support\\" ) )
        return false;

    size_t flen = strlen ( tmp );
    while ( flen > 3 && tmp[ flen - 1 ] == '\\' )
        tmp[ --flen ] = '\0';

    const char* separator = strchr ( tmp, '\\' );
    if ( !separator || !separator[ 1 ] )
        return false;
    if ( is_reg )
    {
        if ( sv_strncasecmp ( tmp, "HKEY_CURRENT_USER\\", 18 ) != 0
             && sv_strncasecmp ( tmp, "HKEY_LOCAL_MACHINE\\", 19 ) != 0
             && sv_strncasecmp ( tmp, "{{p|wow64}}\\", 12 ) != 0 )
            return false;
        if ( sv_strcasecmp ( separator + 1, "Software" ) == 0 )
            return false;
    }
    else
    {
        const char* rest   = separator + 1;
        bool        drive  = separator == tmp + 2 && isalpha ( (unsigned char) tmp[ 0 ] ) && tmp[ 1 ] == ':';
        bool        rooted = tmp[ 0 ] == '{' && tmp[ 1 ] == '{' && strstr ( tmp, "}}" ) == separator - 2;
        if ( !( drive || rooted ) || strchr ( rest, ':' ) || strcmp ( rest, "*" ) == 0 || strcmp ( rest, "**" ) == 0
             || strcmp ( rest, "*.*" ) == 0 || strcmp ( rest, "." ) == 0 || strcmp ( rest, "{{p|uid}}" ) == 0
             || sv_strncasecmp ( tmp, "{{p|uid}}", 9 ) == 0 || sv_strncasecmp ( tmp, "{{p|username}}", 14 ) == 0
             || sv_strncasecmp ( tmp, "{{p|hkcu}}", 10 ) == 0 || sv_strncasecmp ( tmp, "{{p|hklm}}", 10 ) == 0
             || sv_strncasecmp ( tmp, "{{p|wow64}}", 11 ) == 0 || sv_is_pure_config_template ( tmp ) )
            return false;
    }

    sv_strlcpy ( out, tmp, cap );
    return out[ 0 ] != '\0';
}

// GSM does not separate settings from gameplay. Use it for names and only
// add paths with evidence of a save, never an untagged registry or engine root.
static bool plausible_gsm_save ( const char* tpl )
{
    const char* leaf = sv_path_basename ( tpl );
    if ( !leaf || sv_strcasecmp ( leaf, "-userprefs.save" ) == 0 || sv_strcasestr ( leaf, "config" )
         || sv_strcasestr ( leaf, "setting" ) || sv_strcasestr ( leaf, "option" )
         || sv_strcasestr ( leaf, "preference" ) || sv_strcasestr ( leaf, "graphic" )
         || sv_strcasestr ( leaf, "controlmap" ) )
        return false;
    static const char* const exts[] = { ".sav", ".sav.bak", ".rpgsave", ".rvdata2", ".rxdata", ".sol", ".ess" };
    static const char* const dirs[] = { "profiles", "profile", "userprofiles", "worlds", "wgs", "remote" };
    for ( size_t i = 0; i < sizeof ( exts ) / sizeof ( exts[ 0 ] ); ++i )
        if ( str_ends_with_ci ( leaf, exts[ i ] ) )
            return true;
    for ( size_t i = 0; i < sizeof ( dirs ) / sizeof ( dirs[ 0 ] ); ++i )
        if ( sv_strcasecmp ( leaf, dirs[ i ] ) == 0 )
            return true;
    return sv_strcasestr ( leaf, "save" ) || sv_strcasestr ( leaf, "progress" )
        || sv_strcasestr ( tpl, "\\savegames\\" ) || sv_strcasestr ( tpl, "\\savedata\\" )
        || sv_strcasestr ( tpl, "\\saves\\" ) || sv_strcasestr ( tpl, "\\remote\\" );
}

static uint16_t rd_le16 ( const uint8_t* p )
{
    return (uint16_t) p[ 0 ] | ( (uint16_t) p[ 1 ] << 8 );
}

static uint32_t rd_le32 ( const uint8_t* p )
{
    return (uint32_t) p[ 0 ] | ( (uint32_t) p[ 1 ] << 8 ) | ( (uint32_t) p[ 2 ] << 16 ) | ( (uint32_t) p[ 3 ] << 24 );
}

static bool download_gsm_sqlite_via_range ( const char* out_sqlite_path, char* err_buf, size_t err_cap )
{
    const SvHttpHeader api_hdrs[] = {
        { "User-Agent", "SaveVault/1.3.1" },
        { "Accept", "application/json" },
    };
    SvHttpResponse rel_resp = { 0 };
    if ( !sv_http_request (
             "GET",
             "https://api.github.com/repos/dyang886/Game-Save-Manager/releases/latest",
             api_hdrs,
             2,
             nullptr,
             0,
             &rel_resp
         )
         || rel_resp.status_code != 200 || !rel_resp.body )
    {
        if ( err_buf && err_cap )
            snprintf ( err_buf, err_cap, "GSM release API HTTP %d", rel_resp.status_code );
        sv_http_response_free ( &rel_resp );
        return false;
    }

    cJSON* root = cJSON_ParseWithLength ( rel_resp.body, rel_resp.body_len );
    sv_http_response_free ( &rel_resp );
    if ( !root )
        return false;

    char     zip_url[ 1024 ] = "";
    uint64_t zip_size        = 0;
    cJSON*   assets          = cJSON_GetObjectItemCaseSensitive ( root, "assets" );
    cJSON*   asset           = nullptr;
    cJSON_ArrayForEach ( asset, assets )
    {
        cJSON* name = cJSON_GetObjectItemCaseSensitive ( asset, "name" );
        cJSON* url  = cJSON_GetObjectItemCaseSensitive ( asset, "browser_download_url" );
        cJSON* sz   = cJSON_GetObjectItemCaseSensitive ( asset, "size" );
        if ( cJSON_IsString ( name ) && name->valuestring && str_ends_with_ci ( name->valuestring, ".zip" )
             && cJSON_IsString ( url ) && url->valuestring && cJSON_IsNumber ( sz ) && sz->valuedouble > 65536.0 )
        {
            sv_strlcpy ( zip_url, url->valuestring, sizeof ( zip_url ) );
            zip_size = (uint64_t) sz->valuedouble;
            break;
        }
    }
    cJSON_Delete ( root );
    if ( !zip_url[ 0 ] || zip_size < 1024 )
        return false;

    uint64_t tail_len = zip_size < 131072ULL ? zip_size : 131072ULL;
    char     range_hdr[ 96 ];
    snprintf (
        range_hdr,
        sizeof ( range_hdr ),
        "bytes=%llu-%llu",
        (unsigned long long) ( zip_size - tail_len ),
        (unsigned long long) ( zip_size - 1 )
    );
    const SvHttpHeader tail_hdrs[] = {
        { "User-Agent", "SaveVault/1.3.1" },
        { "Range", range_hdr },
    };
    SvHttpResponse tail_resp = { 0 };
    if ( !sv_http_request ( "GET", zip_url, tail_hdrs, 2, nullptr, 0, &tail_resp )
         || ( tail_resp.status_code != 206 && tail_resp.status_code != 200 ) || tail_resp.body_len < 22 )
    {
        sv_http_response_free ( &tail_resp );
        return false;
    }

    const uint8_t* tail     = (const uint8_t*) tail_resp.body;
    int64_t        eocd_pos = -1;
    for ( int64_t i = (int64_t) tail_resp.body_len - 22; i >= 0; --i )
    {
        if ( tail[ i ] == 'P' && tail[ i + 1 ] == 'K' && tail[ i + 2 ] == 5 && tail[ i + 3 ] == 6 )
        {
            eocd_pos = i;
            break;
        }
    }
    if ( eocd_pos < 0 )
    {
        sv_http_response_free ( &tail_resp );
        return false;
    }
    uint32_t cd_size   = rd_le32 ( tail + eocd_pos + 12 );
    uint32_t cd_offset = rd_le32 ( tail + eocd_pos + 16 );
    sv_http_response_free ( &tail_resp );
    if ( cd_size == 0 || cd_size > 16 * 1024 * 1024 )
        return false;

    snprintf ( range_hdr, sizeof ( range_hdr ), "bytes=%u-%u", cd_offset, cd_offset + cd_size - 1 );
    SvHttpResponse cd_resp = { 0 };
    if ( !sv_http_request ( "GET", zip_url, tail_hdrs, 2, nullptr, 0, &cd_resp )
         || ( cd_resp.status_code != 206 && cd_resp.status_code != 200 ) || cd_resp.body_len < 46 )
    {
        sv_http_response_free ( &cd_resp );
        return false;
    }

    bool     found_db   = false;
    uint16_t db_method  = 0;
    uint32_t db_comp_sz = 0;
    uint32_t db_lfh_off = 0;

    const uint8_t* cd  = (const uint8_t*) cd_resp.body;
    size_t         pos = 0;
    while ( pos + 46 <= cd_resp.body_len )
    {
        if ( !( cd[ pos ] == 'P' && cd[ pos + 1 ] == 'K' && cd[ pos + 2 ] == 1 && cd[ pos + 3 ] == 2 ) )
            break;
        uint16_t method    = rd_le16 ( cd + pos + 10 );
        uint32_t comp_sz   = rd_le32 ( cd + pos + 20 );
        uint32_t uncomp_sz = rd_le32 ( cd + pos + 24 );
        uint16_t fn_len    = rd_le16 ( cd + pos + 28 );
        uint16_t ex_len    = rd_le16 ( cd + pos + 30 );
        uint16_t cm_len    = rd_le16 ( cd + pos + 32 );
        uint32_t lfh_off   = rd_le32 ( cd + pos + 42 );
        if ( pos + 46 + fn_len > cd_resp.body_len )
            break;
        if ( uncomp_sz > 0 && fn_len < SV_MAX_PATH )
        {
            char fn[ SV_MAX_PATH ];
            memcpy ( fn, cd + pos + 46, fn_len );
            fn[ fn_len ] = '\0';
            for ( char* c = fn; *c; ++c )
            {
                if ( *c == '\\' )
                    *c = '/';
            }
            if ( str_ends_with_ci ( fn, "database/database.db" ) )
            {
                found_db   = true;
                db_method  = method;
                db_comp_sz = comp_sz;
                db_lfh_off = lfh_off;
                break;
            }
        }
        pos += 46u + fn_len + ex_len + cm_len;
    }
    sv_http_response_free ( &cd_resp );
    if ( !found_db || db_comp_sz == 0 || db_comp_sz > 64 * 1024 * 1024 )
        return false;

    snprintf ( range_hdr, sizeof ( range_hdr ), "bytes=%u-%u", db_lfh_off, db_lfh_off + db_comp_sz + 512u );
    SvHttpResponse blob_resp = { 0 };
    if ( !sv_http_request ( "GET", zip_url, tail_hdrs, 2, nullptr, 0, &blob_resp )
         || ( blob_resp.status_code != 206 && blob_resp.status_code != 200 ) || blob_resp.body_len < 30 )
    {
        sv_http_response_free ( &blob_resp );
        return false;
    }

    const uint8_t* b = (const uint8_t*) blob_resp.body;
    if ( !( b[ 0 ] == 'P' && b[ 1 ] == 'K' && b[ 2 ] == 3 && b[ 3 ] == 4 ) )
    {
        sv_http_response_free ( &blob_resp );
        return false;
    }
    uint16_t lfn_len = rd_le16 ( b + 26 );
    uint16_t lex_len = rd_le16 ( b + 28 );
    size_t   data_st = 30u + lfn_len + lex_len;
    if ( data_st + db_comp_sz > blob_resp.body_len )
    {
        sv_http_response_free ( &blob_resp );
        return false;
    }

    bool ok = false;
    if ( db_method == 0 )
    {
        ok = sv_write_entire_file ( out_sqlite_path, b + data_st, db_comp_sz );
    }
    else if ( db_method == 8 )
    {
        size_t out_len = 0;
        void*  infl    = tinfl_decompress_mem_to_heap ( b + data_st, db_comp_sz, &out_len, 0 );
        if ( infl && out_len > 16 && memcmp ( infl, "SQLite format 3", 15 ) == 0 )
            ok = sv_write_entire_file ( out_sqlite_path, infl, out_len );
        free ( infl );
    }
    sv_http_response_free ( &blob_resp );
    return ok;
}

static bool is_chinese_name ( const char* title )
{
    wchar_t wide[ SV_MAX_NAME ] = { 0 };
    if ( title )
        sv_utf8_to_wide_buf ( title, wide, SV_MAX_NAME );
    for ( const wchar_t* p = wide; *p; ++p )
        if ( *p >= 0x4E00 && *p <= 0x9FFF )
            return true;
    return false;
}

static bool import_gsm_sqlite_into_db ( const char* sqlite_path, SvGameDb* out_db )
{
    sv_gamedb_init ( out_db );
    HMODULE hsql = LoadLibraryExW ( L"winsqlite3.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32 );
    if ( !hsql )
        return false;

    typedef struct sqlite3      sqlite3;
    typedef struct sqlite3_stmt sqlite3_stmt;
    typedef int ( *fn_open_v2 ) ( const char*, sqlite3**, int, const char* );
    typedef int ( *fn_prepare_v2 ) ( sqlite3*, const char*, int, sqlite3_stmt**, const char** );
    typedef int ( *fn_step ) ( sqlite3_stmt* );
    typedef const unsigned char* ( *fn_col_text ) ( sqlite3_stmt*, int );
    typedef int ( *fn_finalize ) ( sqlite3_stmt* );
    typedef int ( *fn_close ) ( sqlite3* );

    fn_open_v2    p_open     = (fn_open_v2) (void*) GetProcAddress ( hsql, "sqlite3_open_v2" );
    fn_prepare_v2 p_prepare  = (fn_prepare_v2) (void*) GetProcAddress ( hsql, "sqlite3_prepare_v2" );
    fn_step       p_step     = (fn_step) (void*) GetProcAddress ( hsql, "sqlite3_step" );
    fn_col_text   p_col_text = (fn_col_text) (void*) GetProcAddress ( hsql, "sqlite3_column_text" );
    fn_finalize   p_finalize = (fn_finalize) (void*) GetProcAddress ( hsql, "sqlite3_finalize" );
    fn_close      p_close    = (fn_close) (void*) GetProcAddress ( hsql, "sqlite3_close" );

    if ( !p_open || !p_prepare || !p_step || !p_col_text || !p_finalize || !p_close )
    {
        FreeLibrary ( hsql );
        return false;
    }

    sqlite3* sdb = nullptr;
    if ( p_open ( sqlite_path, &sdb, 0x00000001 /* SQLITE_OPEN_READONLY */, nullptr ) != 0 || !sdb )
    {
        if ( sdb )
            p_close ( sdb );
        FreeLibrary ( hsql );
        return false;
    }

    sqlite3_stmt* stmt = nullptr;
    const char*   sql  = "SELECT title, CAST(wiki_page_id AS TEXT), install_folder, "
                         "CAST(steam_id AS TEXT), CAST(gog_id AS TEXT), save_location, platform, zh_CN FROM games";
    if ( p_prepare ( sdb, sql, -1, &stmt, nullptr ) != 0 || !stmt )
    {
        p_close ( sdb );
        FreeLibrary ( hsql );
        return false;
    }

    size_t       cap = 4096;
    size_t       cnt = 0;
    SvGameEntry* arr = (SvGameEntry*) calloc ( cap, sizeof ( SvGameEntry ) );
    if ( !arr )
    {
        p_finalize ( stmt );
        p_close ( sdb );
        FreeLibrary ( hsql );
        return false;
    }

    int step = 0;
    while ( ( step = p_step ( stmt ) ) == 100 /* SQLITE_ROW */ )
    {
        const char* title       = (const char*) p_col_text ( stmt, 0 );
        const char* inst_folder = (const char*) p_col_text ( stmt, 2 );
        const char* steam_id    = (const char*) p_col_text ( stmt, 3 );
        const char* gog_id      = (const char*) p_col_text ( stmt, 4 );
        const char* save_loc    = (const char*) p_col_text ( stmt, 5 );
        const char* plat_json   = (const char*) p_col_text ( stmt, 6 );
        const char* zh_cn       = (const char*) p_col_text ( stmt, 7 );

        if ( !title || !title[ 0 ] || !save_loc || !save_loc[ 0 ] )
            continue;
        if ( steam_id && steam_id[ 0 ] && sv_names_is_excluded ( steam_id ) )
            continue;

        SvGameEntry cur = { 0 };
        sv_strlist_init ( &cur.win_templates );
        sv_strlist_init ( &cur.reg_templates );
        sv_strlist_init ( &cur.exe_names );

        sv_names_clean_en ( title, cur.title, sizeof ( cur.title ) );
        if ( !cur.title[ 0 ] )
            continue;

        if ( steam_id && isdigit ( (unsigned char) steam_id[ 0 ] ) )
            sv_strlcpy ( cur.steam_id, steam_id, sizeof ( cur.steam_id ) );
        if ( gog_id && *gog_id && gog_id[ strspn ( gog_id, "0123456789" ) ] == '\0' )
            sv_strlcpy ( cur.gog_id, gog_id, sizeof ( cur.gog_id ) );
        if ( inst_folder && inst_folder[ 0 ] )
            sv_strlcpy ( cur.install_folder, inst_folder, sizeof ( cur.install_folder ) );

        if ( is_chinese_name ( zh_cn ) && strcmp ( cur.steam_id, "304430" ) != 0 )
            sv_names_clean_zh ( zh_cn, cur.title, cur.zh_cn, sizeof ( cur.zh_cn ) );

        if ( plat_json && plat_json[ 0 ] == '[' )
        {
            cJSON* pj = cJSON_Parse ( plat_json );
            if ( cJSON_IsArray ( pj ) && cJSON_GetArraySize ( pj ) > 0 )
            {
                cJSON* p0 = cJSON_GetArrayItem ( pj, 0 );
                if ( cJSON_IsString ( p0 ) && p0->valuestring )
                    sv_strlcpy ( cur.platform, p0->valuestring, sizeof ( cur.platform ) );
            }
            cJSON_Delete ( pj );
        }

        cJSON* sl = cJSON_Parse ( save_loc );
        if ( cJSON_IsObject ( sl ) )
        {
            cJSON* win_arr = cJSON_GetObjectItemCaseSensitive ( sl, "win" );
            cJSON* item    = nullptr;
            cJSON_ArrayForEach ( item, win_arr )
            {
                if ( cJSON_IsString ( item ) && item->valuestring )
                {
                    char conv[ SV_MAX_PATH ];
                    if ( convert_gsm_tpl_to_sv ( item->valuestring, false, conv, sizeof ( conv ) )
                         && plausible_gsm_save ( conv ) )
                        sv_strlist_push_unique_ci ( &cur.win_templates, conv );
                }
            }
            cJSON* reg_arr = cJSON_GetObjectItemCaseSensitive ( sl, "reg" );
            cJSON_ArrayForEach ( item, reg_arr )
            {
                if ( cJSON_IsString ( item ) && item->valuestring )
                {
                    char conv[ SV_MAX_PATH ];
                    if ( convert_gsm_tpl_to_sv ( item->valuestring, true, conv, sizeof ( conv ) )
                         && plausible_gsm_save ( conv ) )
                        sv_strlist_push_unique_ci ( &cur.reg_templates, conv );
                }
            }
        }
        cJSON_Delete ( sl );

        cur.auto_monitor = true;
        canonicalize_entry_identity ( &cur );
        sanitize_non_custom_entry_templates ( &cur );
        if ( cnt == cap )
        {
            size_t       next_cap = cap * 2;
            SvGameEntry* next     = (SvGameEntry*) realloc ( arr, next_cap * sizeof ( SvGameEntry ) );
            if ( !next )
            {
                sv_game_entry_free ( &cur );
                break;
            }
            arr = next;
            cap = next_cap;
        }
        arr[ cnt++ ] = cur;
    }

    p_finalize ( stmt );
    p_close ( sdb );
    FreeLibrary ( hsql );

    if ( step != 101 /* SQLITE_DONE */ || cnt == 0 )
    {
        sv_game_entries_free ( arr, cnt );
        return false;
    }
    out_db->entries = arr;
    out_db->count   = cnt;
    return true;
}

static bool append_db_move ( SvGameDb* dst, SvGameDb* src )
{
    if ( !src || src->count == 0 )
        return true;
    SvGameEntry* next = (SvGameEntry*) realloc ( dst->entries, ( dst->count + src->count ) * sizeof ( SvGameEntry ) );
    if ( !next )
        return false;
    dst->entries = next;
    memcpy ( dst->entries + dst->count, src->entries, src->count * sizeof ( SvGameEntry ) );
    dst->count += src->count;
    free ( src->entries );
    src->entries = nullptr;
    src->count   = 0;
    return true;
}

bool sv_gamedb_update_multi_source (
    SvGameDb*   db,
    const char* out_svdb_path,
    size_t*     out_sources_ok,
    size_t*     out_merged_dups,
    char*       err_buf,
    size_t      err_cap
)
{
    if ( out_sources_ok )
        *out_sources_ok = 0;
    if ( out_merged_dups )
        *out_merged_dups = 0;
    if ( err_buf && err_cap )
        err_buf[ 0 ] = '\0';
    if ( !db )
        return false;

    char appdata[ SV_MAX_PATH ], yaml_tmp[ SV_MAX_PATH ], gsm_tmp[ SV_MAX_PATH ];
    sv_get_appdata_dir ( appdata, sizeof ( appdata ) );
    sv_ensure_dir ( appdata );
    sv_path_join ( yaml_tmp, sizeof ( yaml_tmp ), appdata, "manifest_ludu.tmp.yaml" );
    sv_path_join ( gsm_tmp, sizeof ( gsm_tmp ), appdata, "gsm_upstream.tmp.db" );

    // 1. Load existing SVDB first so verified official zh_cn titles take priority
    SvGameDb base_db;
    sv_gamedb_init ( &base_db );
    if ( out_svdb_path && out_svdb_path[ 0 ] && sv_file_exists ( out_svdb_path )
         && !read_svdb ( &base_db, out_svdb_path ) )
    {
        if ( err_buf && err_cap )
            sv_strlcpy ( err_buf, "Unable to read existing game database", err_cap );
        return false;
    }

    size_t sources_ok      = 0;
    char   ludu_err[ 128 ] = "";
    char   gsm_err[ 128 ]  = "";

    // 2. Source A: Ludusavi manifest.yaml
    SvGameDb ludu_db;
    sv_gamedb_init ( &ludu_db );
    int         sc       = 0;
    const char* ludu_url = "https://raw.githubusercontent.com/mtkennerly/ludusavi-manifest/master/data/manifest.yaml";
    if ( sv_http_download_to_file ( ludu_url, nullptr, 0, yaml_tmp, &sc, ludu_err, sizeof ( ludu_err ) ) )
    {
        if ( sv_gamedb_import_manifest_yaml ( &ludu_db, yaml_tmp, nullptr ) && ludu_db.count > 0 )
            ++sources_ok;
        else if ( !ludu_err[ 0 ] )
            sv_strlcpy ( ludu_err, "Ludusavi manifest parse failed", sizeof ( ludu_err ) );
    }
    sv_remove_tree ( yaml_tmp );

    // 3. Source B: dyang886/Game-Save-Manager upstream database
    SvGameDb gsm_db;
    sv_gamedb_init ( &gsm_db );
    if ( download_gsm_sqlite_via_range ( gsm_tmp, gsm_err, sizeof ( gsm_err ) ) )
    {
        if ( import_gsm_sqlite_into_db ( gsm_tmp, &gsm_db ) && gsm_db.count > 0 )
            ++sources_ok;
        else if ( !gsm_err[ 0 ] )
            sv_strlcpy ( gsm_err, "GSM SQLite parse failed", sizeof ( gsm_err ) );
    }
    sv_remove_tree ( gsm_tmp );

    if ( sources_ok == 0 )
    {
        if ( err_buf && err_cap )
        {
            snprintf (
                err_buf,
                err_cap,
                "Ludusavi(%s); GSM(%s)",
                ludu_err[ 0 ] ? ludu_err : "failed",
                gsm_err[ 0 ] ? gsm_err : "failed"
            );
        }
        sv_gamedb_free ( &base_db );
        sv_gamedb_free ( &ludu_db );
        sv_gamedb_free ( &gsm_db );
        return false;
    }

    SvGameDb builtin_db;
    sv_gamedb_init ( &builtin_db );
    load_builtin_games ( &builtin_db );

    SvGameDb combined      = base_db;
    bool     appended      = builtin_db.count && append_db_move ( &combined, &ludu_db );
    size_t   primary_count = combined.count;
    appended = appended && append_db_move ( &combined, &builtin_db ) && append_db_move ( &combined, &gsm_db );
    sv_gamedb_free ( &ludu_db );
    sv_gamedb_free ( &gsm_db );
    sv_gamedb_free ( &builtin_db );

    size_t merged_dups = appended ? deduplicate_sources ( &combined, primary_count ) : SIZE_MAX;
    if ( merged_dups == SIZE_MAX )
    {
        if ( err_buf && err_cap )
            sv_strlcpy ( err_buf, "Unable to merge game databases", err_cap );
        sv_gamedb_free ( &combined );
        return false;
    }

    // Prune any Steam entries known to be pure online / non-games in local names cache
    size_t w = 0;
    for ( size_t i = 0; i < combined.count; ++i )
    {
        if ( combined.entries[ i ].steam_id[ 0 ] && sv_names_is_excluded ( combined.entries[ i ].steam_id ) )
        {
            sv_game_entry_free ( &combined.entries[ i ] );
            continue;
        }
        if ( w != i )
            combined.entries[ w ] = combined.entries[ i ];
        ++w;
    }
    combined.count = w;

    if ( !combined.count || ( out_svdb_path && out_svdb_path[ 0 ] && !sv_gamedb_save ( &combined, out_svdb_path ) ) )
    {
        if ( err_buf && err_cap )
            sv_strlcpy ( err_buf, "Unable to save game database", err_cap );
        sv_gamedb_free ( &combined );
        return false;
    }

    sv_gamedb_free ( db );
    *db = combined;
    if ( out_sources_ok )
        *out_sources_ok = sources_ok;
    if ( out_merged_dups )
        *out_merged_dups = merged_dups;
    return db->count > 0;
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
        get_env_dir ( nullptr, "AppData\\LocalLow", buf, cap );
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
    const char*           game_id,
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
    if ( gameplay_only && sv_is_pure_config_template ( templated_path ) )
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
                    {
                        SvGameplayStats stats = sv_gameplay_stats ( game_id, all.items[ i ] );
                        mt                    = stats.mtime_ms;
                        fl                    = stats.files;
                    }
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
                {
                    // Select the newest account, not just its newest file. Other
                    // slots and indices matched by the same wildcard must travel too.
                    const char* leaf = sv_path_basename ( base );
                    if ( game_id && ( strchr ( leaf, '*' ) || strchr ( leaf, '?' ) )
                         && sv_file_exists ( all.items[ best_i ] ) )
                    {
                        char parent[ SV_MAX_PATH ];
                        sv_path_dirname ( parent, sizeof ( parent ), all.items[ best_i ] );
                        for ( size_t j = 0; j < all.count; ++j )
                        {
                            char candidate[ SV_MAX_PATH ];
                            sv_path_dirname ( candidate, sizeof ( candidate ), all.items[ j ] );
                            if ( sv_strcasecmp ( parent, candidate ) == 0 )
                                sv_strlist_push_unique_ci ( &resolved_list, all.items[ j ] );
                        }
                    }
                    else
                        sv_strlist_push_unique_ci ( &resolved_list, all.items[ best_i ] );
                }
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
                {
                    SvGameplayStats stats     = sv_gameplay_stats ( game_id, resolved_list.items[ i ] );
                    sz                        = stats.size_bytes;
                    mt                        = stats.mtime_ms;
                    files                     = stats.files;
                    arr[ valid ].support_only = stats.main_files == 0;
                }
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
        nullptr,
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
    bool                  watch_targets,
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
        const char* wtpl = out->entry.win_templates.items[ i ];
        if ( !out->entry.install_path[ 0 ] && sv_strcasestr ( wtpl, "{{p|game}}" ) != nullptr )
            continue;
        SvResolvedPath* sub     = nullptr;
        size_t          sub_cnt = 0;
        resolve_template_paths_internal (
            is_custom_entry ? nullptr : sv_progress_scope ( out->entry.id, wtpl ),
            wtpl,
            false,
            true,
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
    for (
        size_t i = 0;
        ( is_custom_entry || !sv_progress_scoped ( out->entry.id ) ) && i < out->entry.reg_templates.count;
        ++i
    )
    {
        SvResolvedPath* sub     = nullptr;
        size_t          sub_cnt = 0;
        resolve_template_paths_internal (
            nullptr,
            out->entry.reg_templates.items[ i ],
            true,
            true,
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
                if ( sv_strcasecmp ( all[ i ].resolved, all[ j ].resolved ) == 0 )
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

    // A separate index can be useful (e.g. Forza), but is not a save by itself.
    bool has_main = false;
    for ( size_t i = 0; i < all_cnt; ++i )
        if ( !all[ i ].support_only )
        {
            has_main = true;
            break;
        }
    // Never list a settings-only directory as a save. The monitor may still need
    // its executable to notice the very first slot created during gameplay.
    bool pending = watch_targets && out->entry.auto_monitor && ( all_cnt || is_custom_entry )
                && ( out->entry.exe_names.count || out->entry.is_installed );
    if ( !has_main && !pending )
    {
        free ( all );
        sv_game_entry_free ( &out->entry );
        return false;
    }

    if ( out->entry.is_installed )
    {
        sv_discover_game_exes ( out->entry.install_path, &out->entry.exe_names );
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
    bool                  watch_targets;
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
                 ctx->watch_targets,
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
    return sv_names_is_excluded ( appid );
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
        if ( !sv_dir_exists ( remote ) )
            continue;
        SvGameplayStats stats = sv_gameplay_stats ( sv_progress_scope ( appid, remote ), remote );
        uint64_t        sz = stats.size_bytes, mt = stats.mtime_ms;
        if ( sz == 0 || stats.main_files == 0 )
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

static void scan_games (
    const SvGameDb*       db,
    const SvLauncherInfo* launcher,
    const SvConfig*       cfg,
    const SvGameEntry*    custom_games,
    size_t                custom_count,
    bool                  watch_targets,
    SvDetectedGame**      out_games,
    size_t*               out_count
)
{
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
                ctxs[ t ].watch_targets = watch_targets;
                ctxs[ t ].db            = db;
                ctxs[ t ].launcher      = launcher;
                ctxs[ t ].cfg           = cfg;
                ctxs[ t ].mon_en        = &mon_en;
                ctxs[ t ].mon_dis       = &mon_dis;
                ctxs[ t ].start_idx     = s;
                ctxs[ t ].end_idx       = e;
                hs[ t ]                 = CreateThread ( nullptr, 0, deep_scan_worker, &ctxs[ t ], 0, nullptr );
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
                if ( clone_entry_and_resolve (
                         &db->entries[ i ],
                         launcher,
                         cfg,
                         &mon_en,
                         &mon_dis,
                         watch_targets,
                         &det
                     ) )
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
            if ( clone_entry_and_resolve ( &custom_games[ i ], launcher, cfg, &mon_en, &mon_dis, watch_targets, &det ) )
            {
                push_detected_game ( &res, &cnt, &cap, &det );
            }
        }
    }

    sv_strlist_free ( &mon_en );
    sv_strlist_free ( &mon_dis );

    // Canonically deduplicate final detected games by entry.id, steam_id, or overlapping resolved save paths
    for ( size_t i = 0; i < cnt; ++i )
    {
        SvDetectedGame* a        = &res[ i ];
        bool            a_custom = a->entry.is_custom || sv_strncasecmp ( a->entry.id, "custom_", 7 ) == 0
                                || sv_strncasecmp ( a->entry.id, "custom:", 7 ) == 0;
        for ( size_t j = i + 1; j < cnt; )
        {
            SvDetectedGame* b        = &res[ j ];
            bool            b_custom = b->entry.is_custom || sv_strncasecmp ( b->entry.id, "custom_", 7 ) == 0
                                    || sv_strncasecmp ( b->entry.id, "custom:", 7 ) == 0;
            bool            same     = ( a->entry.id[ 0 ] && sv_strcasecmp ( a->entry.id, b->entry.id ) == 0 );
            if ( !same && !a_custom && !b_custom )
            {
                if ( a->entry.steam_id[ 0 ] && b->entry.steam_id[ 0 ]
                     && strcmp ( a->entry.steam_id, b->entry.steam_id ) == 0 )
                {
                    same = true;
                }
                else if ( !dedup_entries_conflict ( &a->entry, &b->entry ) )
                {
                    for ( size_t pa = 0; pa < a->path_count && !same; ++pa )
                    {
                        if ( a->paths[ pa ].type == SV_PATH_REG )
                            continue;
                        for ( size_t pb = 0; pb < b->path_count; ++pb )
                        {
                            if ( b->paths[ pb ].type == SV_PATH_REG )
                                continue;
                            if ( resolved_path_nested ( &a->paths[ pa ], &b->paths[ pb ] )
                                 || resolved_path_nested ( &b->paths[ pb ], &a->paths[ pa ] ) )
                            {
                                same = true;
                                break;
                            }
                        }
                    }
                }
            }

            if ( same )
            {
                merge_game_entry_into ( &a->entry, &b->entry, false );
                if ( !a->entry.is_installed && b->entry.is_installed )
                {
                    a->entry.is_installed = true;
                    sv_strlcpy ( a->entry.install_path, b->entry.install_path, sizeof ( a->entry.install_path ) );
                }
                if ( !a->latest_backup_str[ 0 ] && b->latest_backup_str[ 0 ] )
                    sv_strlcpy ( a->latest_backup_str, b->latest_backup_str, sizeof ( a->latest_backup_str ) );
                if ( b->latest_mtime_ms > a->latest_mtime_ms )
                    a->latest_mtime_ms = b->latest_mtime_ms;
                a->running_now = a->running_now || b->running_now;

                for ( size_t pb = 0; pb < b->path_count; ++pb )
                {
                    const SvResolvedPath* cand   = &b->paths[ pb ];
                    bool                  nested = false;
                    for ( size_t pa = 0; pa < a->path_count; ++pa )
                    {
                        if ( cand->type == SV_PATH_REG && a->paths[ pa ].type == SV_PATH_REG )
                        {
                            if ( sv_strcasecmp ( cand->resolved, a->paths[ pa ].resolved ) == 0 )
                            {
                                nested = true;
                                break;
                            }
                        }
                        else if ( resolved_path_nested ( cand, &a->paths[ pa ] ) )
                        {
                            nested = true;
                            break;
                        }
                        else if ( resolved_path_nested ( &a->paths[ pa ], cand ) )
                        {
                            a->paths[ pa ] = *cand;
                            nested         = true;
                            break;
                        }
                    }
                    if ( !nested )
                    {
                        SvResolvedPath* next_p =
                            (SvResolvedPath*) realloc ( a->paths, ( a->path_count + 1 ) * sizeof ( SvResolvedPath ) );
                        if ( next_p )
                        {
                            a->paths                    = next_p;
                            a->paths[ a->path_count++ ] = *cand;
                        }
                    }
                }
                uint64_t total_sz = 0;
                for ( size_t pa = 0; pa < a->path_count; ++pa )
                    total_sz += a->paths[ pa ].size_bytes;
                a->save_size = total_sz;

                sv_game_entry_free ( &b->entry );
                free ( b->paths );
                memmove ( res + j, res + j + 1, ( cnt - j - 1 ) * sizeof ( SvDetectedGame ) );
                --cnt;
            }
            else
            {
                ++j;
            }
        }
    }

    cnt = sv_names_prune_excluded ( res, cnt );
    sv_names_apply ( res, cnt );
    *out_games = res;
    *out_count = cnt;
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
    scan_games ( db, launcher, cfg, custom_games, custom_count, false, out_games, out_count );
}

void sv_scan_watch_targets (
    const SvGameDb*       db,
    const SvLauncherInfo* launcher,
    const SvConfig*       cfg,
    const SvGameEntry*    custom_games,
    size_t                custom_count,
    SvDetectedGame**      out_games,
    size_t*               out_count
)
{
    scan_games ( db, launcher, cfg, custom_games, custom_count, true, out_games, out_count );
}

bool sv_game_has_mixed_progress ( const SvDetectedGame* game )
{
    if ( !game || game->entry.is_custom || !sv_progress_scoped ( game->entry.id ) )
        return false;
    if ( sv_progress_mixed ( game->entry.id ) )
        return true;
    for ( size_t i = 0; i < game->path_count; ++i )
        if ( !sv_progress_scope ( game->entry.id, game->paths[ i ].template_str ) )
            return true; // Opaque WGS path.
    return false;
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
