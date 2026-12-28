#include "cli.h"

#include "cJSON.h"
#include "sv_backup.h"
#include "sv_cloud.h"
#include "sv_config.h"
#include "sv_gamedb.h"
#include "sv_i18n.h"
#include "sv_launcher.h"
#include "sv_names.h"
#include "sv_poster.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void sv_cli_print_help ( void )
{
    printf (
        "GameSaver %s (Linux x86_64 C23)\n"
        "Usage: gamesaver [COMMAND] [ARGS...]\n\n"
        "Commands:\n"
        "  (none)                          Launch GTK3 desktop GUI\n"
        "  --version                       Show version\n"
        "  --help                          Show this help\n"
        "  --self-test                     Run core + UI verification self-test\n"
        "  scan [--json]                   Scan installed & detected game saves\n"
        "  backup <game_id|all>            Back up a game or all detected games\n"
        "  list [game_id]                  List local backup versions\n"
        "  restore <game_id> <ver> [--force]  Restore a backup version\n"
        "  verify <game_id> [ver]          Verify backup integrity checksum\n"
        "  export <out.zip> [game_id...]   Export backups to .zip/.svb archive\n"
        "  import <in.zip> [--config]      Import backups from .zip/.svb archive\n"
        "  posters [--fetch]               Inspect or fetch Steam cover posters\n",
        SV_APP_VERSION
    );
}

bool sv_cli_is_subcommand ( const char* arg )
{
    if ( !arg || !arg[ 0 ] )
        return false;
    static const char* const cmds[] = {
        "--version",
        "-v",
        "--help",
        "-h",
        "scan",
        "backup",
        "list",
        "restore",
        "verify",
        "export",
        "import",
        "posters",
        nullptr
    };
    for ( size_t i = 0; cmds[ i ]; ++i )
    {
        if ( strcmp ( arg, cmds[ i ] ) == 0 )
            return true;
    }
    return false;
}

static void load_world (
    SvConfig*        cfg,
    SvLauncherInfo*  li,
    SvGameDb*        db,
    SvGameEntry**    custom,
    size_t*          custom_cnt,
    SvDetectedGame** games,
    size_t*          game_cnt
)
{
    sv_config_load ( cfg, nullptr );
    sv_launcher_init ( li );
    sv_launcher_detect ( li );
    sv_gamedb_init ( db );
    sv_gamedb_load ( db, cfg->db_path );
    sv_custom_games_load ( nullptr, custom, custom_cnt );
    if ( games && game_cnt )
    {
        sv_scan_games ( db, li, cfg, *custom, *custom_cnt, false, games, game_cnt );
    }
}

static void free_world (
    SvLauncherInfo* li,
    SvGameDb*       db,
    SvGameEntry*    custom,
    size_t          custom_cnt,
    SvDetectedGame* games,
    size_t          game_cnt
)
{
    if ( games )
        sv_detected_games_free ( games, game_cnt );
    sv_game_entries_free ( custom, custom_cnt );
    sv_gamedb_free ( db );
    sv_launcher_free ( li );
}

static int cmd_scan ( int argc, char** argv )
{
    bool            as_json = ( argc >= 3 && strcmp ( argv[ 2 ], "--json" ) == 0 );
    SvConfig        cfg;
    SvLauncherInfo  li;
    SvGameDb        db;
    SvGameEntry*    custom     = nullptr;
    size_t          custom_cnt = 0;
    SvDetectedGame* games      = nullptr;
    size_t          cnt        = 0;
    load_world ( &cfg, &li, &db, &custom, &custom_cnt, &games, &cnt );

    if ( as_json )
    {
        cJSON* arr = cJSON_CreateArray ();
        for ( size_t i = 0; i < cnt; ++i )
        {
            cJSON* o = cJSON_CreateObject ();
            cJSON_AddStringToObject ( o, "id", games[ i ].entry.id );
            cJSON_AddStringToObject ( o, "title", games[ i ].entry.title );
            cJSON_AddStringToObject ( o, "zh_cn", games[ i ].entry.zh_cn );
            cJSON_AddStringToObject ( o, "platform", games[ i ].entry.platform );
            cJSON_AddBoolToObject ( o, "installed", games[ i ].entry.is_installed );
            cJSON_AddNumberToObject ( o, "save_size", (double) games[ i ].save_size );
            cJSON_AddNumberToObject ( o, "path_count", (double) games[ i ].path_count );
            cJSON_AddBoolToObject ( o, "mixed_progress", sv_game_has_mixed_progress ( &games[ i ] ) );
            cJSON_AddItemToArray ( arr, o );
        }
        char* s = cJSON_Print ( arr );
        cJSON_Delete ( arr );
        if ( s )
        {
            puts ( s );
            free ( s );
        }
    }
    else
    {
        printf ( "Detected %zu games (DB entries: %zu):\n", cnt, db.count );
        for ( size_t i = 0; i < cnt; ++i )
        {
            char sz[ 32 ];
            sv_format_size ( games[ i ].save_size, sz, sizeof ( sz ) );
            printf (
                "  %-18s %-36s [%s] %s (%zu paths)%s\n",
                games[ i ].entry.id,
                sv_game_display_name ( &games[ i ].entry ),
                games[ i ].entry.platform,
                sz,
                games[ i ].path_count,
                sv_game_has_mixed_progress ( &games[ i ] ) ? " [MIXED · manual restore only]" : ""
            );
        }
    }

    free_world ( &li, &db, custom, custom_cnt, games, cnt );
    return 0;
}

static int cmd_backup ( int argc, char** argv )
{
    if ( argc < 3 )
    {
        fprintf ( stderr, "Usage: gamesaver backup <game_id|all>\n" );
        return 1;
    }
    const char* target = argv[ 2 ];
    bool        all    = ( strcmp ( target, "all" ) == 0 );

    SvConfig        cfg;
    SvLauncherInfo  li;
    SvGameDb        db;
    SvGameEntry*    custom     = nullptr;
    size_t          custom_cnt = 0;
    SvDetectedGame* games      = nullptr;
    size_t          cnt        = 0;
    load_world ( &cfg, &li, &db, &custom, &custom_cnt, &games, &cnt );

    int matched = 0, failures = 0;
    for ( size_t i = 0; i < cnt; ++i )
    {
        if ( !all && strcmp ( games[ i ].entry.id, target ) != 0 )
            continue;
        ++matched;
        char     ver[ 32 ] = "", err[ 256 ] = "";
        bool     created = false;
        SvStatus st      = sv_backup_game_ex2 (
            &cfg,
            &games[ i ],
            ver,
            sizeof ( ver ),
            nullptr,
            nullptr,
            (int) i,
            (int) cnt,
            &created,
            false,
            err,
            sizeof ( err )
        );
        if ( st == SV_OK )
        {
            printf (
                "%s: %s (%s)%s\n",
                games[ i ].entry.id,
                ver,
                created ? "created" : "unchanged",
                sv_game_has_mixed_progress ( &games[ i ] ) ? " [MIXED · manual restore only]" : ""
            );
        }
        else
        {
            fprintf ( stderr, "%s: failed (%s)\n", games[ i ].entry.id, err );
            ++failures;
        }
    }
    free_world ( &li, &db, custom, custom_cnt, games, cnt );
    if ( !all && matched == 0 )
    {
        fprintf ( stderr, "Game not found: %s\n", target );
        return 1;
    }
    return failures > 0 ? 1 : 0;
}

static int cmd_list ( int argc, char** argv )
{
    const char* filter = ( argc >= 3 ) ? argv[ 2 ] : nullptr;
    SvConfig    cfg;
    sv_config_load ( &cfg, nullptr );
    SvBackupGameGroup* groups = nullptr;
    size_t             cnt    = 0;
    if ( !sv_list_backups ( &cfg, &groups, &cnt ) )
    {
        fprintf ( stderr, "Failed to list backups.\n" );
        return 1;
    }
    for ( size_t i = 0; i < cnt; ++i )
    {
        if ( filter && strcmp ( groups[ i ].game_id, filter ) != 0 )
            continue;
        char tot[ 32 ];
        sv_format_size ( groups[ i ].total_size, tot, sizeof ( tot ) );
        printf (
            "%s (%s) - %zu versions, %s\n",
            groups[ i ].game_id,
            groups[ i ].game_title,
            groups[ i ].version_count,
            tot
        );
        for ( size_t j = 0; j < groups[ i ].version_count; ++j )
        {
            const SvBackupVersion* v = &groups[ i ].versions[ j ];
            char                   vsz[ 32 ];
            sv_format_size ( v->size_bytes, vsz, sizeof ( vsz ) );
            printf (
                "  %s  %-10s %s%s%s\n",
                v->version_id,
                vsz,
                v->is_permanent ? "[PINNED] " : "",
                v->mixed_progress ? "[MIXED · manual restore only] " : "",
                v->note[ 0 ] ? v->note : ""
            );
        }
    }
    sv_backup_groups_free ( groups, cnt );
    return 0;
}

static int cmd_restore ( int argc, char** argv )
{
    if ( argc < 4 )
    {
        fprintf ( stderr, "Usage: gamesaver restore <game_id> <version_id> [--force]\n" );
        return 1;
    }
    const char* gid   = argv[ 2 ];
    const char* vid   = argv[ 3 ];
    bool        force = ( argc >= 5 && strcmp ( argv[ 4 ], "--force" ) == 0 );

    SvConfig cfg;
    sv_config_load ( &cfg, nullptr );
    SvLauncherInfo li;
    sv_launcher_init ( &li );
    sv_launcher_detect ( &li );

    SvBackupGameGroup* groups = nullptr;
    size_t             cnt    = 0;
    sv_list_backups ( &cfg, &groups, &cnt );

    const SvBackupVersion* found = nullptr;
    for ( size_t i = 0; i < cnt && !found; ++i )
    {
        if ( strcmp ( groups[ i ].game_id, gid ) != 0 )
            continue;
        for ( size_t j = 0; j < groups[ i ].version_count; ++j )
        {
            if ( strcmp ( groups[ i ].versions[ j ].version_id, vid ) == 0 )
            {
                found = &groups[ i ].versions[ j ];
                break;
            }
        }
    }

    int rc = 1;
    if ( !found )
    {
        fprintf ( stderr, "Backup version not found: %s / %s\n", gid, vid );
    }
    else
    {
        bool conflict   = false;
        char err[ 256 ] = "";
        if ( found->mixed_progress )
            fprintf ( stderr, "MIXED: restoring the entire save may also replace preferences.\n" );
        SvStatus st = sv_restore_game ( &cfg, &li, found, force, &conflict, err, sizeof ( err ) );
        if ( st == SV_OK )
        {
            printf ( "Restored %s %s\n", gid, vid );
            rc = 0;
        }
        else
        {
            fprintf ( stderr, "Restore failed%s: %s\n", conflict ? " (local newer, pass --force)" : "", err );
        }
    }
    sv_backup_groups_free ( groups, cnt );
    sv_launcher_free ( &li );
    return rc;
}

static int cmd_verify ( int argc, char** argv )
{
    if ( argc < 3 )
    {
        fprintf ( stderr, "Usage: gamesaver verify <game_id> [version_id]\n" );
        return 1;
    }
    const char* gid = argv[ 2 ];
    const char* vid = ( argc >= 4 ) ? argv[ 3 ] : nullptr;

    SvConfig cfg;
    sv_config_load ( &cfg, nullptr );
    SvBackupGameGroup* groups = nullptr;
    size_t             cnt    = 0;
    sv_list_backups ( &cfg, &groups, &cnt );

    int checked = 0, failed = 0;
    for ( size_t i = 0; i < cnt; ++i )
    {
        if ( strcmp ( groups[ i ].game_id, gid ) != 0 )
            continue;
        for ( size_t j = 0; j < groups[ i ].version_count; ++j )
        {
            if ( vid && strcmp ( groups[ i ].versions[ j ].version_id, vid ) != 0 )
                continue;
            ++checked;
            char err[ 256 ] = "";
            if ( sv_verify_backup_version ( &groups[ i ].versions[ j ], err, sizeof ( err ) ) )
            {
                printf ( "OK: %s %s\n", gid, groups[ i ].versions[ j ].version_id );
            }
            else
            {
                fprintf ( stderr, "FAIL: %s %s (%s)\n", gid, groups[ i ].versions[ j ].version_id, err );
                ++failed;
            }
        }
    }
    sv_backup_groups_free ( groups, cnt );
    if ( checked == 0 )
    {
        fprintf ( stderr, "No matching backups found.\n" );
        return 1;
    }
    return failed > 0 ? 1 : 0;
}

static int cmd_export ( int argc, char** argv )
{
    if ( argc < 3 )
    {
        fprintf ( stderr, "Usage: gamesaver export <out.zip> [game_id...]\n" );
        return 1;
    }
    SvConfig cfg;
    sv_config_load ( &cfg, nullptr );
    const char** gids       = ( argc > 3 ) ? (const char**) ( argv + 3 ) : nullptr;
    size_t       gid_cnt    = ( argc > 3 ) ? (size_t) ( argc - 3 ) : 0;
    char         err[ 256 ] = "";
    SvStatus     st = sv_export_archive ( &cfg, gids, gid_cnt, 0, false, false, argv[ 2 ], err, sizeof ( err ) );
    if ( st != SV_OK )
    {
        fprintf ( stderr, "Export failed: %s\n", err );
        return 1;
    }
    printf ( "Exported to %s\n", argv[ 2 ] );
    return 0;
}

static int cmd_import ( int argc, char** argv )
{
    if ( argc < 3 )
    {
        fprintf ( stderr, "Usage: gamesaver import <in.zip> [--config]\n" );
        return 1;
    }
    bool     imp_cfg = ( argc >= 4 && strcmp ( argv[ 3 ], "--config" ) == 0 );
    SvConfig cfg;
    sv_config_load ( &cfg, nullptr );
    int      imported   = 0;
    char     err[ 256 ] = "";
    SvStatus st         = sv_import_archive ( &cfg, argv[ 2 ], imp_cfg, &imported, err, sizeof ( err ) );
    if ( st != SV_OK )
    {
        fprintf ( stderr, "Import failed: %s\n", err );
        return 1;
    }
    printf ( "Imported %d backup versions from %s\n", imported, argv[ 2 ] );
    return 0;
}

static int cmd_posters ( int argc, char** argv )
{
    bool            fetch = ( argc >= 3 && strcmp ( argv[ 2 ], "--fetch" ) == 0 );
    SvConfig        cfg;
    SvLauncherInfo  li;
    SvGameDb        db;
    SvGameEntry*    custom     = nullptr;
    size_t          custom_cnt = 0;
    SvDetectedGame* games      = nullptr;
    size_t          cnt        = 0;
    load_world ( &cfg, &li, &db, &custom, &custom_cnt, &games, &cnt );

    int found = 0, fetched = 0;
    for ( size_t i = 0; i < cnt; ++i )
    {
        SvGameEntry* e = &games[ i ].entry;
        if ( e->poster_path[ 0 ] )
        {
            ++found;
            printf ( "%-18s %s\n", e->id, e->poster_path );
        }
        else if ( fetch && e->steam_id[ 0 ] )
        {
            char cached[ SV_MAX_PATH ] = "";
            if ( sv_poster_fetch_steam ( e->steam_id, cached, sizeof ( cached ) ) )
            {
                ++found;
                ++fetched;
                printf ( "%-18s %s (fetched)\n", e->id, cached );
            }
        }
    }
    printf ( "Posters: %zu games, %d resolved%s\n", cnt, found, fetch ? " (online fetch attempted)" : "" );
    free_world ( &li, &db, custom, custom_cnt, games, cnt );
    (void) fetched;
    return 0;
}

int sv_cli_run ( int argc, char** argv )
{
    if ( argc < 2 )
        return 1;
    const char* cmd = argv[ 1 ];
    if ( strcmp ( cmd, "--version" ) == 0 || strcmp ( cmd, "-v" ) == 0 )
    {
        printf ( "GameSaver %s (Linux x86_64 C23)\n", SV_APP_VERSION );
        return 0;
    }
    if ( strcmp ( cmd, "--help" ) == 0 || strcmp ( cmd, "-h" ) == 0 )
    {
        sv_cli_print_help ();
        return 0;
    }
    if ( strcmp ( cmd, "scan" ) == 0 )
        return cmd_scan ( argc, argv );
    if ( strcmp ( cmd, "backup" ) == 0 )
        return cmd_backup ( argc, argv );
    if ( strcmp ( cmd, "list" ) == 0 )
        return cmd_list ( argc, argv );
    if ( strcmp ( cmd, "restore" ) == 0 )
        return cmd_restore ( argc, argv );
    if ( strcmp ( cmd, "verify" ) == 0 )
        return cmd_verify ( argc, argv );
    if ( strcmp ( cmd, "export" ) == 0 )
        return cmd_export ( argc, argv );
    if ( strcmp ( cmd, "import" ) == 0 )
        return cmd_import ( argc, argv );
    if ( strcmp ( cmd, "posters" ) == 0 )
        return cmd_posters ( argc, argv );
    return 1;
}
