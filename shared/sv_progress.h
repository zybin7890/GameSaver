#pragma once

#include "sv_types.h"

#include <string.h>

// MAIN supplies the play clock and the deduplication fingerprint. SUPPORT must
// travel with a real save, but never creates a version by itself. IGNORE stays
// local, including when a version made by an older release is restored.
typedef enum SvProgressRole
{
    SV_PROGRESS_IGNORE,
    SV_PROGRESS_SUPPORT,
    SV_PROGRESS_MAIN,
    SV_PROGRESS_UNSCOPED
} SvProgressRole;

static inline unsigned sv_progress_appid ( const char* id )
{
    if ( !id )
        return 0;
    if ( sv_strncasecmp ( id, "steam_", 6 ) == 0 || sv_strncasecmp ( id, "steam:", 6 ) == 0 )
        id += 6;
    unsigned app = 0;
    while ( *id )
    {
        if ( *id < '0' || *id > '9' || app > 99999999u )
            return 0;
        app = app * 10 + (unsigned) ( *id++ - '0' );
    }
    return app;
}

static inline bool svp_prefix ( const char* s, const char* prefix )
{
    return sv_strncasecmp ( s, prefix, strlen ( prefix ) ) == 0;
}

static inline bool svp_suffix ( const char* s, const char* suffix )
{
    size_t len = strlen ( s ), tail = strlen ( suffix );
    return len >= tail && sv_strcasecmp ( s + len - tail, suffix ) == 0;
}

static inline bool svp_numbered ( const char* s, const char* prefix, const char* suffix )
{
    if ( strlen ( s ) < strlen ( prefix ) || !svp_prefix ( s, prefix ) )
        return false;
    s += strlen ( prefix );
    const char* first = s;
    while ( *s >= '0' && *s <= '9' )
        ++s;
    return s > first && sv_strcasecmp ( s, suffix ) == 0;
}

// Match whole directory components in native Windows and Proton paths alike.
static inline bool svp_under ( const char* path, const char* dir )
{
    const size_t n = strlen ( dir );
    while ( *path )
    {
        const size_t len = strcspn ( path, "/\\" );
        if ( !path[ len ] )
            break;
        if ( len >= n && svp_prefix ( path, dir ) && ( len == n || dir[ n - 1 ] == '_' ) )
            return true;
        path += len + 1;
    }
    return false;
}

static inline const char* svp_leaf ( const char* path )
{
    const char* name = path;
    for ( const char* p = path; *p; ++p )
        if ( *p == '/' || *p == '\\' )
            name = p + 1;
    return name;
}

// A save may be JSON, INI or DAT. Match an entire settings stem in a
// recognised format instead of rejecting an extension or a substring.
static inline bool svp_config_file ( const char* name )
{
    static const char* const stems[] = {
        "config",
        "configuration",
        "gameconfig",
        "userconfig",
        "localconfig",
        "settings",
        "gamesettings",
        "gamesetting",
        "gameusersettings",
        "usersettings",
        "usersettingsavegame",
        "usersetting",
        "localsettings",
        "preferences",
        "userpreferences",
        "options",
        "gameoptions",
        "graphics",
        "graphicssettings",
        "graphicsettings",
        "graphicsconfig",
        "video",
        "videosettings",
        "displaysettings",
        "resolution",
        "hardware",
        "hardwarespecs",
        "audio",
        "audiosettings",
        "storedaudiosettings",
        "soundsettings",
        "controls",
        "keybinds",
        "keybindings",
        "input",
        "inputsettings",
        "controllersettings",
        "camerasettings",
        "ffbusersettings",
        "menusettings",
        "nameplatesettings",
        "savesettings"
    };
    static const char* const formats[] = {
        ".json",
        ".xml",
        ".ini",
        ".cfg",
        ".conf",
        ".config",
        ".yaml",
        ".yml",
        ".toml",
        ".sav",
        ".save",
        ".dat",
        ".bin",
        ".txt",
        ".vdf",
        ".vcfg",
        ".prefs"
    };
    if ( sv_strcasecmp ( name, "UserConfigSelections" ) == 0 || sv_strcasecmp ( name, "cache-manifest.json" ) == 0
         || sv_strcasecmp ( name, "ProfileSettings" ) == 0 )
        return true;
    size_t stem = strcspn ( name, "." );
    if ( !stem || !name[ stem ] )
        return false;
    const char* dot  = name + stem;
    size_t      ext  = 1 + strcspn ( dot + 1, "." );
    const char* tail = dot + ext;
    if ( *tail && sv_strcasecmp ( tail, ".bak" ) && sv_strcasecmp ( tail, ".old" ) && sv_strcasecmp ( tail, ".backup" )
         && sv_strcasecmp ( tail, ".bk" ) && sv_strcasecmp ( tail, ".bkA" ) )
        return false;
    for ( size_t i = 0; i < sizeof ( formats ) / sizeof ( formats[ 0 ] ); ++i )
        if ( strlen ( formats[ i ] ) == ext && !sv_strncasecmp ( dot, formats[ i ], ext ) )
        {
            char   normalized[ 32 ];
            size_t n = 0;
            for ( size_t k = 0; k < stem; ++k )
            {
                if ( name[ k ] == '-' || name[ k ] == '_' || name[ k ] == ' ' )
                    continue;
                if ( n == sizeof ( normalized ) - 1 )
                    return false;
                normalized[ n++ ] = name[ k ];
            }
            normalized[ n ] = 0;
            for ( size_t j = 0; j < sizeof ( stems ) / sizeof ( stems[ 0 ] ); ++j )
                if ( !sv_strcasecmp ( normalized, stems[ j ] ) )
                    return true;
            return false;
        }
    return false;
}

// File rules are deliberately scoped by AppID. Generic names like SystemData,
// profile, *.png and *.sav have different meanings in different games.
static inline SvProgressRole sv_progress_classify ( unsigned app, const char* path )
{
    const char* f = svp_leaf ( path );
    switch ( app )
    {
    case 2288340: // ACE COMBAT 8: replays, online credentials/cache and System.sav are separate.
        if ( sv_strcasecmp ( f, "Campaign.sav" ) == 0 )
            return SV_PROGRESS_MAIN;
        if ( sv_strcasecmp ( f, "Campaign.sav.bak" ) == 0 )
            return SV_PROGRESS_SUPPORT;
        break;
    case 2407270: // AI LIMIT
        if ( svp_under ( path, "AiLimitDefenseArchive" ) && svp_numbered ( f, "", ".sav" ) )
            return SV_PROGRESS_SUPPORT;
        if ( sv_strcasecmp ( f, "ai-limit_sav-data.sav" ) == 0 || svp_numbered ( f, "slot", ".sav" )
             || svp_numbered ( f, "", ".sav" ) )
            return SV_PROGRESS_MAIN;
        if ( svp_prefix ( f, "ai-limit_sav-" ) && svp_suffix ( f, "data.sav" ) )
            return SV_PROGRESS_SUPPORT;
        break;
    case 582160: // Assassin's Creed Origins
        if ( svp_numbered ( f, "", ".save" ) )
            return SV_PROGRESS_MAIN;
        break;
    case 3058630: // Assetto Corsa EVO
        if ( svp_suffix ( f, ".carfinalstatewithconsumable" ) )
            return svp_under ( path, "backup_last" ) ? SV_PROGRESS_SUPPORT : SV_PROGRESS_MAIN;
        if ( svp_suffix ( f, ".drivergarage" ) || svp_suffix ( f, ".gamemodesave" )
             || svp_suffix ( f, ".freeroamsave" ) )
            return SV_PROGRESS_MAIN;
        break;
    case 2379780: // Balatro
        if ( sv_strcasecmp ( f, "save.jkr" ) == 0 || sv_strcasecmp ( f, "profile.jkr" ) == 0
             || sv_strcasecmp ( f, "meta.jkr" ) == 0 )
            return SV_PROGRESS_MAIN;
        break;
    case 2358720: // Black Myth: Wukong
        if ( svp_numbered ( f, "ArchiveSaveFile.", ".sav" ) )
            return SV_PROGRESS_MAIN;
        if ( sv_strcasecmp ( f, "ShareArchiveSaveFile.sav" ) == 0 )
            return SV_PROGRESS_SUPPORT;
        break;
    case 1588550: // Cairn
        if ( svp_prefix ( f, "SLOT_" ) && svp_suffix ( f, ".CPK" ) )
            return SV_PROGRESS_MAIN;
        break;
    case 3548580: // Chill with You uses opaque, numerically named ES3 records.
    {
        // Hashes may have a platform, month or long timestamp suffix.
        const char* key    = *f == '-' ? f + 1 : f;
        size_t      digits = strspn ( key, "0123456789" );
        if ( digits && ( key[ digits ] == '.' || key[ digits ] == '_' ) && svp_suffix ( f, ".es3" ) )
            return SV_PROGRESS_MAIN;
    }
    break;
    case 949230: // Cities: Skylines II
        if ( svp_suffix ( f, ".cok" ) )
            return SV_PROGRESS_MAIN;
        if ( svp_suffix ( f, ".cok.cid" ) )
            return SV_PROGRESS_SUPPORT;
        break;
    case 1903340: // Clair Obscur
        if ( svp_prefix ( f, "EXPEDITION_" ) && svp_suffix ( f, ".sav" ) )
            return SV_PROGRESS_MAIN;
        if ( sv_strcasecmp ( f, "SavesContainer.sav" ) == 0 || sv_strcasecmp ( f, "PlatformSaveData.sav" ) == 0 )
            return SV_PROGRESS_SUPPORT;
        break;
    case 2592160: // Dispatch
        if ( svp_prefix ( f, "SaveSlot" ) && svp_suffix ( f, ".sav" ) && !svp_suffix ( f, "_BACKUP.sav" ) )
            return SV_PROGRESS_MAIN;
        if ( ( svp_prefix ( f, "SaveSlot" ) || svp_prefix ( f, "Index" ) )
             && ( svp_suffix ( f, ".sav" ) || svp_suffix ( f, ".bak" ) ) )
            return SV_PROGRESS_SUPPORT;
        break;
    case 4150720: // Drunken Goddess Reflux
        if ( sv_strcasecmp ( f, "GameData.sav" ) == 0 )
            return SV_PROGRESS_MAIN;
        break;
    case 2384580: // Dynasty Warriors: Origins. A new profile can exist before the first playable slot.
        if ( svp_numbered ( f, "SLOT", ".dat" ) || sv_strcasecmp ( f, "AUTO.dat" ) == 0 )
            return SV_PROGRESS_MAIN;
        if ( sv_strcasecmp ( f, "USER.dat" ) == 0 )
            return SV_PROGRESS_SUPPORT;
        break;
    case 1366540: // Dyson Sphere Program
        if ( svp_suffix ( f, ".dsv" ) )
            return SV_PROGRESS_MAIN;
        if ( sv_strcasecmp ( f, "steam_autocloud.vdf" ) == 0 || sv_strcasecmp ( f, "remotecache.vdf" ) == 0 )
            break;
        if ( svp_under ( path, "Achievement" ) || svp_under ( path, "Property" ) || svp_under ( path, "Blueprints" ) )
            return SV_PROGRESS_SUPPORT;
        break;
    case 2488620: // F1 24
    case 3059520: // F1 25: the small index must travel with the payload.
        if ( svp_prefix ( f, "savegame@profile#" ) || svp_prefix ( f, "savegame@midsessions" ) )
        {
            if ( svp_suffix ( f, "#QKRHMYXE" ) )
                return SV_PROGRESS_SUPPORT;
            if ( svp_suffix ( f, ".BWW" ) || svp_suffix ( f, ".RBQ" ) )
                return SV_PROGRESS_MAIN;
        }
        break;
    case 2369390: // Far Cry 6: character data alone is not a playable campaign.
        if ( svp_prefix ( f, "saveSlot" ) && svp_suffix ( f, ".sav.save" ) )
            return SV_PROGRESS_MAIN;
        if ( svp_prefix ( f, "character" ) && svp_suffix ( f, ".char.save" ) )
            return SV_PROGRESS_SUPPORT;
        break;
    case 2909400: // FFVII Rebirth
        if ( svp_numbered ( f, "ff7rebirth", ".sav" ) )
            return SV_PROGRESS_MAIN;
        if ( sv_strcasecmp ( f, "ff7rebirthcommon.sav" ) == 0 )
            return SV_PROGRESS_SUPPORT;
        break;
    case 637650: // FFXV: system_data includes New Game Plus, not just preferences.
        if ( svp_numbered ( f, "gameplay", ".save" ) )
            return SV_PROGRESS_MAIN;
        if ( sv_strcasecmp ( f, "universal_data.save" ) == 0 || sv_strcasecmp ( f, "system_data.save" ) == 0 )
            return SV_PROGRESS_SUPPORT;
        break;
    case 2515020: // FFXVI actually stores its slots inside PNG containers.
        if ( svp_numbered ( f, "", ".png" ) || sv_strcasecmp ( f, "auto.png" ) == 0 )
            return SV_PROGRESS_MAIN;
        if ( sv_strcasecmp ( f, "system.png" ) == 0 )
            return SV_PROGRESS_SUPPORT;
        break;
    case 1293830: // Forza Horizon 4
    case 1551360: // Forza Horizon 5
    case 2483190: // Forza Horizon 6
        if ( svp_prefix ( f, "InputTranslationManager" ) || svp_under ( path, "InputTranslationManager_" )
             || svp_under ( path, "InputTranslationManager" ) || svp_suffix ( f, ".UserPurchasesTelemetry" )
             || svp_prefix ( f, "Photo_" ) || svp_under ( path, "Photo_" ) || svp_prefix ( f, "GarageThumbnail_" )
             || svp_suffix ( f, "Thumb.png" ) || svp_suffix ( f, "Thumb.webp" ) || svp_prefix ( f, "CampaignThumb_" ) )
            break;
        if ( svp_suffix ( f, ".ProfileData" ) || sv_strcasecmp ( f, "C_ProfileData" ) == 0 )
            return SV_PROGRESS_MAIN;
        // Keep the Xbox container graph, player creations and profile companions together.
        if ( app == 2483190
             && ( svp_numbered ( f, "", ".json" ) || svp_numbered ( f, "", "_16D460.json" )
                  || svp_numbered ( f, "extended-", "-manifest.json" ) ) )
            return SV_PROGRESS_SUPPORT;
        if ( ( svp_prefix ( f, "User_" )
                 && ( svp_suffix ( f, ".VersionFlags" ) || svp_suffix ( f, ".TransactionLogFile" ) ) )
             || svp_under ( path, "ContainersRoot" ) || svp_suffix ( f, "ProfileBackup" ) || svp_suffix ( f, "Meta" )
             || svp_prefix ( f, "Livery_" ) || svp_prefix ( f, "SoulBoundLivery_" ) || svp_prefix ( f, "BaseLivery_" )
             || svp_prefix ( f, "Tuning_" ) )
            return SV_PROGRESS_SUPPORT;
        break;
    case 2322010: // God of War Ragnarok
        if ( svp_numbered ( f, "GOWRSAVE", "" ) )
            return SV_PROGRESS_MAIN;
        break;
    case 304430: // INSIDE
        if ( sv_strcasecmp ( f, "INSIDE.sav" ) == 0 || sv_strcasecmp ( f, "Game2.sav" ) == 0 )
            return SV_PROGRESS_MAIN;
        break;
    case 1627720: // Lies of P
        if ( svp_prefix ( f, "SaveData-" ) && svp_suffix ( f, ".sav" ) )
            return SV_PROGRESS_MAIN;
        if ( svp_prefix ( f, "Account_" ) && svp_suffix ( f, ".sav" ) )
            return SV_PROGRESS_SUPPORT;
        break;
    case 345350: // Lightning Returns
        if ( svp_numbered ( f, "lrff13-", ".dat" ) )
            return SV_PROGRESS_MAIN;
        break;
    case 2375550: // Like a Dragon Gaiden
        if ( sv_strcasecmp ( f, "data.sav" ) == 0 )
            return SV_PROGRESS_MAIN;
        if ( sv_strcasecmp ( f, "data.sys" ) == 0 || ( svp_prefix ( f, "save" ) && svp_suffix ( f, ".dds" ) ) )
            return SV_PROGRESS_SUPPORT;
        break;
    case 1363080: // Manor Lords
        if ( sv_strcasecmp ( f, "menu.sav" ) == 0 || sv_strcasecmp ( f, "rtsSettings.sav" ) == 0 )
            break;
        if ( svp_suffix ( f, "_descr.sav" ) )
            return SV_PROGRESS_SUPPORT;
        if ( svp_suffix ( f, ".sav" ) )
            return SV_PROGRESS_MAIN;
        break;
    case 524220: // NieR:Automata
        if ( svp_numbered ( f, "SlotData_", ".dat" ) )
            return SV_PROGRESS_MAIN;
        if ( sv_strcasecmp ( f, "GameData.dat" ) == 0 )
            return SV_PROGRESS_SUPPORT;
        break;
    case 499170: // Order of the Sinking Star
        if ( svp_suffix ( f, ".history" ) || svp_suffix ( f, ".sokoban_status" ) )
            return SV_PROGRESS_MAIN;
        break;
    case 4115450: // Phantom Blade Zero: do not include mod-specific .sav files.
        if ( sv_strcasecmp ( f, "PBZSaveGame.sav" ) == 0 || ( *f >= '0' && *f <= '9' && svp_suffix ( f, ".sav" ) ) )
            return SV_PROGRESS_MAIN;
        break;
    case 3357650: // PRAGMATA
        if ( svp_numbered ( f, "data", "Slot.bin" ) )
            return SV_PROGRESS_MAIN;
        if ( strlen ( f ) > 4 && svp_prefix ( f, "data" ) && f[ 4 ] >= '0' && f[ 4 ] <= '9'
             && svp_suffix ( f, ".bin" ) )
            return SV_PROGRESS_SUPPORT;
        break;
    case 1174180: // Red Dead Redemption 2
        if ( svp_numbered ( f, "SRDR", "" ) )
            return SV_PROGRESS_MAIN;
        if ( svp_numbered ( f, "SRDR", ".bak" ) )
            return SV_PROGRESS_SUPPORT;
        break;
    case 1282100: // Remnant II
        if ( svp_numbered ( f, "save_", ".sav" ) )
            return SV_PROGRESS_MAIN;
        if ( sv_strcasecmp ( f, "profile.sav" ) == 0
             || ( ( svp_prefix ( f, "profile.bak" ) || svp_prefix ( f, "save_" ) ) && !svp_suffix ( f, ".sav" ) ) )
            return SV_PROGRESS_SUPPORT;
        break;
    case 391220: // Rise of the Tomb Raider
        if ( svp_numbered ( f, "save", ".dat" ) || sv_strcasecmp ( f, "lastauto.dat" ) == 0
             || sv_strcasecmp ( f, "lastcamp.dat" ) == 0 )
            return SV_PROGRESS_MAIN;
        if ( sv_strcasecmp ( f, "profile.dat" ) == 0 || sv_strcasecmp ( f, "lastbackup.dat" ) == 0 )
            return SV_PROGRESS_SUPPORT;
        break;
    case 3489700: // Stellar Blade
        if ( svp_numbered ( f, "StellarBladeSave", ".sav" ) )
            return SV_PROGRESS_MAIN;
        break;
    case 2277560: // WUCHANG
        if ( svp_numbered ( f, "maingame", ".sav" ) )
            return SV_PROGRESS_MAIN;
        if ( svp_prefix ( f, "maingame" ) && ( svp_suffix ( f, ".sav.bk" ) || svp_suffix ( f, ".sav.bkA" ) ) )
            return SV_PROGRESS_SUPPORT;
        break;
    default:
        return SV_PROGRESS_UNSCOPED;
    }
    return SV_PROGRESS_IGNORE;
}

static inline bool sv_progress_scoped ( const char* game_id )
{
    return sv_progress_classify ( sv_progress_appid ( game_id ), "" ) != SV_PROGRESS_UNSCOPED;
}

// The relative filename alone cannot identify an Xbox WGS container when
// the template ends in wgs. Carry that context through staging and restore.
static inline const char* sv_progress_scope ( const char* game_id, const char* tpl )
{
    if ( tpl && ( svp_under ( tpl, "wgs" ) || sv_strcasecmp ( svp_leaf ( tpl ), "wgs" ) == 0 ) )
        return NULL;
    return sv_progress_scoped ( game_id ) ? game_id : NULL;
}

static inline SvProgressRole sv_progress_role ( const char* game_id, const char* path )
{
    unsigned app = sv_progress_appid ( game_id );
    if ( !app || !path )
        return SV_PROGRESS_MAIN;
    // Xbox WGS uses opaque container IDs, not the Steam filenames. Retain its
    // container intact without applying another store's filename patterns.
    if ( svp_under ( path, "wgs" ) )
        return SV_PROGRESS_MAIN;
    SvProgressRole role = sv_progress_classify ( app, path );
    return role == SV_PROGRESS_UNSCOPED ? SV_PROGRESS_MAIN : role;
}

// These titles use opaque primary records that can include preferences.
// Save their bytes intact, label the ambiguity, and require manual restore.
static inline bool sv_progress_mixed ( const char* game_id )
{
    unsigned app = sv_progress_appid ( game_id );
    return app == 2488620 || app == 3059520 || app == 3548580;
}

static inline bool sv_progress_keep_local ( const char* game_id, const char* path )
{
    if ( !path )
        return false;
    const char* f = svp_leaf ( path );
    switch ( sv_progress_appid ( game_id ) )
    {
    case 2384580:
        return sv_strcasecmp ( f, "USER.dat" ) == 0;
    case 637650:
        return sv_strcasecmp ( f, "system_data.save" ) == 0;
    case 2909400:
        return sv_strcasecmp ( f, "ff7rebirthcommon.sav" ) == 0;
    case 2515020:
        return sv_strcasecmp ( f, "system.png" ) == 0;
    case 2375550:
        return sv_strcasecmp ( f, "data.sys" ) == 0;
    case 391220:
        return sv_strcasecmp ( f, "profile.dat" ) == 0;
    default:
        return false;
    }
}
