#include "cJSON.h"
#include "miniz.h"
#include "sv_agent_ipc.h"
#include "sv_backup.h"
#include "sv_cloud.h"
#include "sv_config.h"
#include "sv_gamedb.h"
#include "sv_i18n.h"
#include "sv_launcher.h"
#include "sv_log.h"
#include "sv_names.h"
#include "sv_poster.h"
#include "sv_types.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <utime.h>

static int g_pass = 0;
static int g_fail = 0;

#define CHECK( cond, msg )                                                                                             \
    do                                                                                                                 \
    {                                                                                                                  \
        if ( !( cond ) )                                                                                               \
        {                                                                                                              \
            printf ( "[FAIL] %s (line %d)\n", ( msg ), __LINE__ );                                                     \
            ++g_fail;                                                                                                  \
        }                                                                                                              \
        else                                                                                                           \
        {                                                                                                              \
            ++g_pass;                                                                                                  \
        }                                                                                                              \
    }                                                                                                                  \
    while ( 0 )

static void setup_test_env ( char* root, size_t cap )
{
    snprintf ( root, cap, "/tmp/gamesaver_test_%d", (int) getpid () );
    sv_remove_tree ( root );
    sv_ensure_dir ( root );

    char home[ SV_MAX_PATH ], cfg[ SV_MAX_PATH ], data[ SV_MAX_PATH ], cache[ SV_MAX_PATH ], logs[ SV_MAX_PATH ],
        steam[ SV_MAX_PATH ];
    sv_path_join ( home, sizeof ( home ), root, "home" );
    sv_path_join ( cfg, sizeof ( cfg ), root, "config" );
    sv_path_join ( data, sizeof ( data ), root, "data" );
    sv_path_join ( cache, sizeof ( cache ), root, "cache" );
    sv_path_join ( logs, sizeof ( logs ), root, "logs" );
    sv_path_join ( steam, sizeof ( steam ), root, "steam" );
    sv_ensure_dir ( home );
    sv_ensure_dir ( cfg );
    sv_ensure_dir ( data );
    sv_ensure_dir ( cache );
    sv_ensure_dir ( logs );
    sv_ensure_dir ( steam );

    unsetenv ( "WINEPREFIX" );
    setenv ( "XDG_CONFIG_HOME", cfg, 1 );
    setenv ( "XDG_CACHE_HOME", cache, 1 );
    setenv ( "GAMESAVER_HOME", home, 1 );
    setenv ( "GAMESAVER_CONFIG_DIR", cfg, 1 );
    setenv ( "GAMESAVER_DATA_DIR", data, 1 );
    setenv ( "GAMESAVER_CACHE_DIR", cache, 1 );
    setenv ( "GAMESAVER_LOG_DIR", logs, 1 );
    setenv ( "GAMESAVER_STEAM_ROOT", steam, 1 );
    setenv ( "GAMESAVER_RUNTIME_DIR", root, 1 );
}

static void test_crypto_and_config ( const char* root )
{
    printf ( "--- test_crypto_and_config ---\n" );
    uint8_t h[ 32 ];
    char    hex[ 65 ];
    sv_sha256_bytes ( "abc", 3, h );
    sv_bytes_to_hex ( h, 32, hex );
    CHECK (
        strcmp ( hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad" ) == 0,
        "SHA-256 known vector"
    );

    const char* secret = "MyWebDavSecret!99";
    char*       enc    = sv_secret_protect_str ( secret );
    CHECK ( enc != nullptr && strstr ( enc, "MyWebDavSecret" ) == nullptr, "Protected secret hides plaintext" );
    char* dec = sv_secret_unprotect_str ( enc );
    CHECK ( dec != nullptr && strcmp ( dec, secret ) == 0, "Secret AES-GCM decrypt roundtrip" );
    free ( enc );
    free ( dec );

    char obs[ 128 ] = "", rev[ 128 ] = "";
    CHECK ( sv_obscure_encode ( "rclone-pass-123", obs, sizeof ( obs ) ), "Rclone obscure encode" );
    CHECK (
        sv_obscure_reveal ( obs, rev, sizeof ( rev ) ) && strcmp ( rev, "rclone-pass-123" ) == 0,
        "Rclone obscure roundtrip"
    );

    char cfg_path[ SV_MAX_PATH ];
    sv_path_join ( cfg_path, sizeof ( cfg_path ), root, "test_cfg.json" );
    SvConfig cfg;
    sv_config_defaults ( &cfg );
    cfg.max_backups    = 9;
    cfg.webdav.enabled = true;
    sv_strlcpy ( cfg.webdav.url, "https://dav.example.com/gs", sizeof ( cfg.webdav.url ) );
    sv_strlcpy ( cfg.webdav.username, "u1", sizeof ( cfg.webdav.username ) );
    sv_strlcpy ( cfg.webdav.password, "pw_hidden", sizeof ( cfg.webdav.password ) );
    CHECK ( sv_config_save ( &cfg, cfg_path ), "Config save" );

    char* raw = nullptr;
    CHECK (
        sv_read_entire_file ( cfg_path, &raw, nullptr ) && strstr ( raw, "pw_hidden" ) == nullptr,
        "Saved config.json hides plaintext password"
    );
    free ( raw );

    SvConfig loaded;
    CHECK (
        sv_config_load ( &loaded, cfg_path ) && loaded.max_backups == 9
            && strcmp ( loaded.webdav.password, "pw_hidden" ) == 0,
        "Config load decrypts password"
    );
}

static void test_svdb_and_names ( void )
{
    printf ( "--- test_svdb_and_names ---\n" );
    sv_names_reset_memory_cache ();

    SvGameDb db;
    sv_gamedb_init ( &db );
    CHECK ( sv_gamedb_load ( &db, nullptr ) && db.count >= 10, "Load games_db.svdb (or built-in fallback)" );
    printf ( "  Loaded %zu DB entries\n", db.count );
    sv_gamedb_free ( &db );

    char en[ SV_MAX_NAME ] = "", zh[ SV_MAX_NAME ] = "";
    sv_names_clean_en ( "  ELDEN RING\xE2\x84\xA2  ", en, sizeof ( en ) );
    CHECK ( strcmp ( en, "ELDEN RING" ) == 0, "Clean English title strips TM and spaces" );

    sv_names_clean_zh ( "《艾尔登法环》 (电子游戏)", "ELDEN RING", zh, sizeof ( zh ) );
    CHECK ( strcmp ( zh, "艾尔登法环" ) == 0, "Clean Chinese title strips wiki suffix and brackets" );

    sv_names_clean_zh ( "Cyberpunk 2077：赛博朋克 2077", "Cyberpunk 2077", zh, sizeof ( zh ) );
    CHECK ( strcmp ( zh, "赛博朋克 2077" ) == 0, "Clean Chinese title strips duplicated English prefix" );

    int mp_only[]   = { 1, 36 };
    int sp_and_mp[] = { 2, 1, 36 };
    CHECK (
        sv_names_classify_steam_excluded ( 0, false, mp_only, 2, nullptr, 0 ),
        "Online-only MP classified as excluded"
    );
    CHECK (
        !sv_names_classify_steam_excluded ( 0, false, sp_and_mp, 3, nullptr, 0 ),
        "Single-player + MP NOT excluded"
    );
    CHECK ( sv_names_classify_steam_excluded ( 1, false, sp_and_mp, 3, nullptr, 0 ), "Non-game app type excluded" );

    CHECK (
        sv_names_is_excluded ( "570" ) && sv_names_is_excluded ( "730" ) && sv_names_is_excluded ( "1517290" )
            && sv_names_is_excluded_game_id ( "steam_730" ) && sv_names_is_excluded_game_id ( "steam:570" )
            && !sv_names_is_excluded_game_id ( "custom_730" ) && !sv_names_is_excluded ( "1245620" ),
        "Clean profiles exclude Dota 2, CS2 and Battlefield 2042 but keep games with a local campaign"
    );
    CHECK (
        sv_is_non_save_filename ( "user_convars.vcfg" ) && sv_is_non_save_filename ( "voice_ban.dt" )
            && !sv_is_non_save_filename ( "machine_convars.vcfg" ) && !sv_is_non_save_filename ( "slot1.sav" ),
        "Steam client preferences are not game progress"
    );

    sv_names_cache_set ( "999999", "网络竞技场", "Online Arena", true );
    SvDetectedGame arr[ 2 ] = { 0 };
    sv_strlcpy ( arr[ 0 ].entry.id, "steam_999999", sizeof ( arr[ 0 ].entry.id ) );
    sv_strlcpy ( arr[ 0 ].entry.steam_id, "999999", sizeof ( arr[ 0 ].entry.steam_id ) );
    sv_strlcpy ( arr[ 1 ].entry.id, "steam_1245620", sizeof ( arr[ 1 ].entry.id ) );
    sv_strlcpy ( arr[ 1 ].entry.steam_id, "1245620", sizeof ( arr[ 1 ].entry.steam_id ) );
    sv_strlcpy ( arr[ 1 ].entry.title, "ELDEN RING", sizeof ( arr[ 1 ].entry.title ) );
    size_t kept = sv_names_prune_excluded ( arr, 2 );
    CHECK (
        kept == 1 && strcmp ( arr[ 0 ].entry.id, "steam_1245620" ) == 0,
        "sv_names_prune_excluded removes online-only game"
    );
}

static void test_steam_proton_and_linux_resolution ( const char* root )
{
    printf ( "--- test_steam_proton_and_linux_resolution ---\n" );
    char steam[ SV_MAX_PATH ], home[ SV_MAX_PATH ];
    sv_path_join ( steam, sizeof ( steam ), root, "steam" );
    sv_path_join ( home, sizeof ( home ), root, "home" );

    // Create Steam libraryfolders.vdf, loginusers.vdf, appmanifest_1245620.acf, compatdata, and userdata remote
    char sa_dir[ SV_MAX_PATH ], game_dir[ SV_MAX_PATH ], pfx_save[ SV_MAX_PATH ], ud_remote[ SV_MAX_PATH ];
    sv_path_join ( sa_dir, sizeof ( sa_dir ), steam, "steamapps" );
    sv_path_join ( game_dir, sizeof ( game_dir ), sa_dir, "common/ELDEN RING" );
    sv_path_join (
        pfx_save,
        sizeof ( pfx_save ),
        sa_dir,
        "compatdata/1245620/pfx/drive_c/users/steamuser/AppData/Roaming/EldenRing/123456"
    );
    sv_path_join ( ud_remote, sizeof ( ud_remote ), steam, "userdata/123456/646570/remote" );
    sv_ensure_dir ( game_dir );
    sv_ensure_dir ( pfx_save );
    sv_ensure_dir ( ud_remote );

    char sl2[ SV_MAX_PATH ], rem_f[ SV_MAX_PATH ];
    sv_path_join ( sl2, sizeof ( sl2 ), pfx_save, "ER0000.sl2" );
    sv_path_join ( rem_f, sizeof ( rem_f ), ud_remote, "run.save" );
    sv_write_entire_file ( sl2, "PROTON_SAVE_V1", 14 );
    sv_write_entire_file ( rem_f, "CLOUD_SAVE_V1", 13 );
    char online_dir[ SV_MAX_PATH ], online_file[ SV_MAX_PATH ];
    sv_path_join ( online_dir, sizeof ( online_dir ), steam, "userdata/123456/730/remote/cfg" );
    sv_ensure_dir ( online_dir );
    sv_path_join ( online_file, sizeof ( online_file ), online_dir, "cs2_preferred_items.txt" );
    CHECK ( sv_write_entire_file ( online_file, "preference", 10 ), "Set up a Steam preferences-only directory" );

    char lf_path[ SV_MAX_PATH ], acf_path[ SV_MAX_PATH ], lu_path[ SV_MAX_PATH ];
    sv_path_join ( lf_path, sizeof ( lf_path ), sa_dir, "libraryfolders.vdf" );
    sv_path_join ( acf_path, sizeof ( acf_path ), sa_dir, "appmanifest_1245620.acf" );
    sv_path_join ( lu_path, sizeof ( lu_path ), steam, "config/loginusers.vdf" );

    char lf_body[ SV_MAX_PATH + 128 ];
    snprintf ( lf_body, sizeof ( lf_body ), "\"libraryfolders\" { \"0\" { \"path\" \"%s\" } }\n", steam );
    sv_write_entire_file ( lf_path, lf_body, strlen ( lf_body ) );

    const char* acf_body =
        "\"AppState\" { \"appid\" \"1245620\" \"name\" \"ELDEN RING\" \"installdir\" \"ELDEN RING\" }\n";
    sv_write_entire_file ( acf_path, acf_body, strlen ( acf_body ) );

    // steamid64 = 76561197960265728 + 123456 = 76561197960389184
    const char* lu_body = "\"users\" { \"76561197960389184\" { \"AccountName\" \"tester\" \"PersonaName\" \"Tester\" "
                          "\"MostRecent\" \"1\" } }\n";
    sv_write_entire_file ( lu_path, lu_body, strlen ( lu_body ) );

    // Also create a custom native Linux save under %USERPROFILE%/Documents/MyCustom/save.dat
    char nat_save[ SV_MAX_PATH ];
    sv_path_join ( nat_save, sizeof ( nat_save ), home, "Documents/MyCustom/save.dat" );
    sv_write_entire_file ( nat_save, "NATIVE_LINUX_SAVE", 17 );

    SvLauncherInfo li;
    sv_launcher_init ( &li );
    sv_launcher_detect ( &li );
    CHECK ( strcmp ( li.steam_account_id, "123456" ) == 0, "Steam loginusers.vdf extracts 32-bit account ID" );
    CHECK (
        li.steam_app_ids.count == 1 && strcmp ( li.steam_app_ids.items[ 0 ], "1245620" ) == 0,
        "appmanifest_1245620.acf parsed"
    );

    char pfx[ SV_MAX_PATH ] = "";
    CHECK (
        sv_launcher_find_compat_pfx ( &li, "1245620", pfx, sizeof ( pfx ) ),
        "Proton compatdata/1245620/pfx detected"
    );

    SvResolvedPath* rp    = nullptr;
    size_t          rpcnt = 0;
    sv_resolve_template_paths_ex ( "%APPDATA%\\EldenRing\\{{p|uid}}", false, game_dir, pfx, &li, false, &rp, &rpcnt );
    CHECK (
        rpcnt == 1 && strstr ( rp[ 0 ].resolved, "/compatdata/1245620/pfx/" ) != nullptr,
        "Template %APPDATA% resolves into Proton compatdata prefix"
    );
    free ( rp );

    sv_resolve_template_paths ( "<winDocuments>/MyCustom/save.dat", false, "", &li, false, &rp, &rpcnt );
    CHECK (
        rpcnt == 1 && strcmp ( rp[ 0 ].resolved, nat_save ) == 0,
        "Template <winDocuments> resolves into native Linux ~/Documents"
    );
    free ( rp );

    // Custom games + scan
    SvGameEntry cust = { 0 };
    sv_strlist_init ( &cust.win_templates );
    sv_strlist_init ( &cust.reg_templates );
    sv_strlist_init ( &cust.exe_names );
    sv_strlcpy ( cust.id, "custom_linux_1", sizeof ( cust.id ) );
    sv_strlcpy ( cust.title, "Custom Linux Game", sizeof ( cust.title ) );
    sv_strlcpy ( cust.platform, "Custom", sizeof ( cust.platform ) );
    cust.is_custom    = true;
    cust.auto_monitor = true;
    sv_strlist_push ( &cust.win_templates, "%USERPROFILE%/Documents/MyCustom" );
    sv_strlist_push ( &cust.exe_names, "custom_game" );
    CHECK ( sv_custom_games_save ( nullptr, &cust, 1 ), "Save custom_games.json" );
    sv_game_entry_free ( &cust );

    SvGameEntry* loaded_cust     = nullptr;
    size_t       loaded_cust_cnt = 0;
    CHECK (
        sv_custom_games_load ( nullptr, &loaded_cust, &loaded_cust_cnt ) && loaded_cust_cnt == 1,
        "Load custom_games.json"
    );

    SvConfig cfg;
    sv_config_defaults ( &cfg );
    SvGameDb db;
    sv_gamedb_init ( &db );
    sv_gamedb_load ( &db, cfg.db_path );

    SvDetectedGame* det     = nullptr;
    size_t          det_cnt = 0;
    sv_scan_games ( &db, &li, &cfg, loaded_cust, loaded_cust_cnt, false, &det, &det_cnt );
    bool found_elden = false, found_ud = false, found_custom = false, found_online = false;
    for ( size_t i = 0; i < det_cnt; ++i )
    {
        if ( strcmp ( det[ i ].entry.id, "steam_1245620" ) == 0 )
            found_elden = true;
        if ( strcmp ( det[ i ].entry.id, "steam_646570" ) == 0 )
            found_ud = true;
        if ( strcmp ( det[ i ].entry.id, "custom_linux_1" ) == 0 )
            found_custom = true;
        if ( strcmp ( det[ i ].entry.id, "steam_730" ) == 0 )
            found_online = true;
    }
    CHECK ( !found_online, "Ignore online-only preferences during Steam userdata discovery" );
    CHECK ( found_elden, "Scan detects Proton game from games_db.svdb" );
    CHECK ( found_ud, "Scan detects Steam userdata/<uid>/<appid>/remote" );
    CHECK ( found_custom, "Scan detects custom_games.json entry" );

    sv_detected_games_free ( det, det_cnt );
    sv_game_entries_free ( loaded_cust, loaded_cust_cnt );
    sv_gamedb_free ( &db );
    sv_launcher_free ( &li );
}

static void test_backup_dedup_pin_prune_restore_export_cloud ( const char* root )
{
    printf ( "--- test_backup_dedup_pin_prune_restore_export_cloud ---\n" );
    char save_dir[ SV_MAX_PATH ], save_file[ SV_MAX_PATH ], noise_log[ SV_MAX_PATH ], shader_dir[ SV_MAX_PATH ],
        shader_f[ SV_MAX_PATH ];
    sv_path_join ( save_dir, sizeof ( save_dir ), root, "home/SaveTest" );
    sv_path_join ( shader_dir, sizeof ( shader_dir ), save_dir, "ShaderCache" );
    sv_ensure_dir ( shader_dir );
    sv_path_join ( save_file, sizeof ( save_file ), save_dir, "slot1.sav" );
    sv_path_join ( noise_log, sizeof ( noise_log ), save_dir, "debug.log" );
    sv_path_join ( shader_f, sizeof ( shader_f ), shader_dir, "cache.bin" );
    sv_write_entire_file ( save_file, "SAVE_V1", 7 );
    sv_write_entire_file ( noise_log, "NOISE_LOG", 9 );
    sv_write_entire_file ( shader_f, "SHADER", 6 );

    SvConfig cfg;
    sv_config_defaults ( &cfg );
    cfg.max_backups = 2;

    SvDetectedGame game = { 0 };
    sv_strlcpy ( game.entry.id, "test_game_1", sizeof ( game.entry.id ) );
    sv_strlcpy ( game.entry.title, "Test Game 1", sizeof ( game.entry.title ) );
    sv_strlcpy ( game.entry.platform, "Linux", sizeof ( game.entry.platform ) );
    game.paths      = (SvResolvedPath*) calloc ( 1, sizeof ( SvResolvedPath ) );
    game.path_count = 1;
    sv_strlcpy ( game.paths[ 0 ].template_str, "%USERPROFILE%/SaveTest", sizeof ( game.paths[ 0 ].template_str ) );
    sv_strlcpy (
        game.paths[ 0 ].final_template,
        "{{p|userprofile}}/SaveTest",
        sizeof ( game.paths[ 0 ].final_template )
    );
    sv_strlcpy ( game.paths[ 0 ].resolved, save_dir, sizeof ( game.paths[ 0 ].resolved ) );
    game.paths[ 0 ].type = SV_PATH_DIR;

    char ver1[ 32 ] = "", ver2[ 32 ] = "", ver3[ 32 ] = "", ver4[ 32 ] = "";
    bool created = false;
    CHECK (
        sv_backup_game_ex2 ( &cfg, &game, ver1, sizeof ( ver1 ), nullptr, nullptr, 0, 1, &created, false, nullptr, 0 )
                == SV_OK
            && created,
        "First backup created"
    );

    // Verify volatile noise filtered
    char backed_log[ SV_MAX_PATH * 2 ], backed_shader[ SV_MAX_PATH * 2 ];
    snprintf ( backed_log, sizeof ( backed_log ), "%s/test_game_1/%s/path1/debug.log", cfg.backup_dir, ver1 );
    snprintf ( backed_shader, sizeof ( backed_shader ), "%s/test_game_1/%s/path1/ShaderCache", cfg.backup_dir, ver1 );
    CHECK (
        !sv_file_exists ( backed_log ) && !sv_dir_exists ( backed_shader ),
        "Volatile .log and ShaderCache filtered out"
    );

    // Dedup when content unchanged (even if noise changes)
    sv_write_entire_file ( noise_log, "NOISE_CHANGED", 13 );
    CHECK (
        sv_backup_game_ex2 ( &cfg, &game, ver2, sizeof ( ver2 ), nullptr, nullptr, 0, 1, &created, true, nullptr, 0 )
                == SV_OK
            && !created,
        "SHA-256 fingerprint deduplicates unchanged save"
    );

    // Pin ver1, then create 3 more versions -> max_backups=2 keeps ver1 (pinned) + 2 newest unpinned = 3 total
    SvBackupGameGroup* groups = nullptr;
    size_t             gcnt   = 0;
    CHECK ( sv_list_backups ( &cfg, &groups, &gcnt ) && gcnt == 1 && groups[ 0 ].version_count == 1, "List 1 backup" );
    CHECK (
        sv_set_backup_pin ( &groups[ 0 ].versions[ 0 ], true )
            && sv_set_backup_note ( &groups[ 0 ].versions[ 0 ], "Keep me" ),
        "Pin and set note on backup"
    );
    CHECK (
        sv_verify_backup_version ( &groups[ 0 ].versions[ 0 ], nullptr, 0 ),
        "Verify backup SHA-256 checksum passes"
    );
    sv_backup_groups_free ( groups, gcnt );

    sv_write_entire_file ( save_file, "SAVE_V2", 7 );
    sv_backup_game_ex2 ( &cfg, &game, ver2, sizeof ( ver2 ), nullptr, nullptr, 0, 1, &created, false, nullptr, 0 );
    sv_write_entire_file ( save_file, "SAVE_V3", 7 );
    sv_backup_game_ex2 ( &cfg, &game, ver3, sizeof ( ver3 ), nullptr, nullptr, 0, 1, &created, false, nullptr, 0 );
    sv_write_entire_file ( save_file, "SAVE_V4", 7 );
    sv_backup_game_ex2 ( &cfg, &game, ver4, sizeof ( ver4 ), nullptr, nullptr, 0, 1, &created, false, nullptr, 0 );

    sv_list_backups ( &cfg, &groups, &gcnt );
    CHECK ( gcnt == 1 && groups[ 0 ].version_count == 3, "Pruning keeps pinned + max_backups(2) unpinned" );

    // Restore ver1 (which is pinned & oldest -> has SAVE_V1) with force=true
    const SvBackupVersion* v1_ptr = nullptr;
    for ( size_t i = 0; i < groups[ 0 ].version_count; ++i )
    {
        if ( strcmp ( groups[ 0 ].versions[ i ].version_id, ver1 ) == 0 )
            v1_ptr = &groups[ 0 ].versions[ i ];
    }
    CHECK ( v1_ptr != nullptr, "Pinned ver1 still present after pruning" );
    if ( v1_ptr )
    {
        SvLauncherInfo li;
        sv_launcher_init ( &li );
        CHECK ( sv_restore_game ( &cfg, &li, v1_ptr, true, nullptr, nullptr, 0 ) == SV_OK, "Restore pinned ver1" );
        char*  restored = nullptr;
        size_t rlen     = 0;
        CHECK (
            sv_read_entire_file ( save_file, &restored, &rlen ) && rlen == 7 && memcmp ( restored, "SAVE_V1", 7 ) == 0,
            "Restored file content matches SAVE_V1"
        );
        free ( restored );
        sv_launcher_free ( &li );
    }

    // Export .svb & import into fresh backup dir
    char exp_svb[ SV_MAX_PATH ];
    sv_path_join ( exp_svb, sizeof ( exp_svb ), root, "export_test.svb" );
    CHECK (
        sv_export_archive ( &cfg, nullptr, 0, 0, false, false, exp_svb, nullptr, 0 ) == SV_OK
            && sv_file_exists ( exp_svb ),
        "Export .svb archive"
    );

    // Cloud atomic sync (Google Drive + OneDrive)
    char gd_dir[ SV_MAX_PATH ], od_dir[ SV_MAX_PATH ];
    sv_path_join ( gd_dir, sizeof ( gd_dir ), root, "home/GoogleDrive/GameSaver" );
    sv_path_join ( od_dir, sizeof ( od_dir ), root, "home/OneDrive/GameSaver" );
    sv_ensure_dir ( gd_dir );
    sv_ensure_dir ( od_dir );
    cfg.redundant_cloud_backup = true;
    sv_gdrive_bind_local_dir ( &cfg.gdrive, gd_dir, nullptr, 0 );
    sv_onedrive_bind_local_dir ( &cfg.onedrive, od_dir, nullptr, 0 );
    int up = 0, dn = 0;
    CHECK (
        sv_cloud_sync_all ( &cfg, SV_CLOUD_NONE, SV_SYNC_INCREMENTAL, &up, &dn, nullptr, 0 ) == SV_OK && up == 6,
        "Cloud atomic sync uploaded 3 versions x 2 providers = 6"
    );

    // Ensure no leftover .uploading_*.tmp files
    char gd_game[ SV_MAX_PATH + 64 ];
    snprintf ( gd_game, sizeof ( gd_game ), "%s/game_saver/test_game_1", gd_dir );
    bool leftover_tmp = false;
    DIR* d            = opendir ( gd_game );
    if ( d )
    {
        struct dirent* ent;
        while ( ( ent = readdir ( d ) ) != nullptr )
        {
            if ( strncmp ( ent->d_name, ".uploading_", 11 ) == 0 )
                leftover_tmp = true;
        }
        closedir ( d );
    }
    CHECK ( !leftover_tmp, "No leftover .uploading_*.tmp files after atomic rename" );

    // Delete local backups, then bidirectional sync downloads from Google Drive & import test
    for ( size_t i = 0; i < groups[ 0 ].version_count; ++i )
    {
        sv_delete_backup_version ( &groups[ 0 ].versions[ i ] );
    }
    sv_backup_groups_free ( groups, gcnt );

    up = 0;
    dn = 0;
    CHECK (
        sv_cloud_sync_all ( &cfg, SV_CLOUD_GDRIVE, SV_SYNC_BIDIRECTIONAL, &up, &dn, nullptr, 0 ) == SV_OK && dn == 3,
        "Cloud bidirectional sync restored 3 versions from Google Drive"
    );

    char imp_dir[ SV_MAX_PATH ];
    sv_path_join ( imp_dir, sizeof ( imp_dir ), root, "imp_backups" );
    sv_strlcpy ( cfg.backup_dir, imp_dir, sizeof ( cfg.backup_dir ) );
    int imported = 0;
    CHECK (
        sv_import_archive ( &cfg, exp_svb, false, &imported, nullptr, 0 ) == SV_OK && imported == 3,
        "Import .svb archive restores 3 versions"
    );

    free ( game.paths );
}

static void test_log_rotation ( const char* root )
{
    printf ( "--- test_log_rotation ---\n" );
    (void) root;
    sv_log_clear ();
    sv_log_set_retention ( 7, 1 ); // 1 MB max total -> per-file cap 512 KB (clamped min 256 KB)
    char big[ 900 ];
    memset ( big, 'A', sizeof ( big ) - 1 );
    big[ sizeof ( big ) - 1 ] = '\0';
    for ( int i = 0; i < 700; ++i )
    {
        SV_LOG_INFO ( "test", "line %d %s", i, big );
    }
    char dir[ SV_MAX_PATH ];
    sv_log_get_dir ( dir, sizeof ( dir ) );
    int  log_files = 0;
    DIR* d         = opendir ( dir );
    if ( d )
    {
        struct dirent* ent;
        while ( ( ent = readdir ( d ) ) != nullptr )
        {
            if ( strstr ( ent->d_name, ".log" ) )
                ++log_files;
        }
        closedir ( d );
    }
    CHECK ( log_files >= 2, "Log rotation creates archived gamesaver-*.log files" );
    char* tail = sv_log_read_tail ( 4096 );
    CHECK ( tail != nullptr && strstr ( tail, "line 699" ) != nullptr, "Log tail reads newest entries" );
    free ( tail );
}

static void test_external_launchers ( const char* root )
{
    printf ( "--- test_external_launchers ---\n" );
    const char* home = getenv ( "GAMESAVER_HOME" );
    char        file[ SV_MAX_PATH ], body[ SV_MAX_PATH * 2 ];
    // Heroic GOG + Flatpak Epic/Legendary + Lutris + Bottles + default ~/.wine
    sv_path_join ( file, sizeof ( file ), home, ".config/heroic/gog_store/installed.json" );
    snprintf (
        body,
        sizeof ( body ),
        "{\"installed\":[{\"appName\":\"1001\",\"title\":\"Hero Quest\","
        "\"install_path\":\"%s/Games/Hero Quest\"}]}",
        home
    );
    sv_write_entire_file ( file, body, strlen ( body ) );
    sv_path_join ( file, sizeof ( file ), home, "Games/Hero Quest" );
    sv_ensure_dir ( file );
    sv_path_join ( file, sizeof ( file ), home, ".config/heroic/GamesConfig/1001.json" );
    snprintf ( body, sizeof ( body ), "{\"1001\":{\"winePrefix\":\"%s/hero\"}}", home );
    sv_write_entire_file ( file, body, strlen ( body ) );

    sv_path_join (
        file,
        sizeof ( file ),
        home,
        ".var/app/com.heroicgameslauncher.hgl/config/heroic/legendaryConfig/legendary/installed.json"
    );
    snprintf (
        body,
        sizeof ( body ),
        "{\"epic_app\":{\"app_name\":\"epic_app\",\"title\":\"Epic Flatpak\","
        "\"install_path\":\"%s/Games/EpicFlatpak\"}}",
        home
    );
    sv_write_entire_file ( file, body, strlen ( body ) );
    sv_path_join ( file, sizeof ( file ), home, "Games/EpicFlatpak" );
    sv_ensure_dir ( file );

    sv_path_join ( file, sizeof ( file ), home, ".config/lutris/games/test.yml" );
    const char* lutris = "name: Lutris Quest\ngame:\n  prefix: ~/lutris\n  exe: ~/Games/Lutris Quest/game.exe\n";
    sv_write_entire_file ( file, lutris, strlen ( lutris ) );
    sv_path_join ( file, sizeof ( file ), home, "Games/Lutris Quest" );
    sv_ensure_dir ( file );
    sv_path_join ( file, sizeof ( file ), home, ".local/share/bottles/bottles/Demo/bottle.yml" );
    const char* bottle = "Name: Demo\nExternal_Programs:\n  uuid:\n    name: Bottle Quest\n";
    sv_write_entire_file ( file, bottle, strlen ( bottle ) );
    const char* prefixes[]  = { "hero/pfx", "lutris", ".local/share/bottles/bottles/Demo", ".wine" };
    const char* platforms[] = { "Heroic", "Lutris", "Bottles", "Wine" };
    const char* titles[]    = { "Hero Quest", "Lutris Quest", "Bottle Quest", "Wine Quest" };
    const char* tpls[]      = {
        "%APPDATA%/Quest0",
        "{{p|localappdata}}/Quest1",
        "{{p|userprofile/documents}}/Quest2",
        "%APPDATA%/Quest3",
    };
    const char* rel_paths[] = {
        "AppData/Roaming/Quest0/data.sav",
        "AppData/Local/Quest1/data.sav",
        "Documents/Quest2/data.sav",
        "AppData/Roaming/Quest3/data.sav",
    };
    char saves[ 4 ][ SV_MAX_PATH ];
    for ( size_t i = 0; i < 4; ++i )
    {
        snprintf ( body, sizeof ( body ), "%s/drive_c/users/Player/%s", prefixes[ i ], rel_paths[ i ] );
        sv_path_join ( saves[ i ], sizeof ( saves[ i ] ), home, body );
        sv_write_entire_file ( saves[ i ], "data", 4 );
    }

    SvLauncherInfo li;
    sv_launcher_init ( &li );
    sv_launcher_detect ( &li );
    CHECK (
        li.ext_ids.count == 4 && li.wine_prefixes.count == 4,
        "Heroic (native+Flatpak), Lutris, Bottles, and default Wine"
    );
    CHECK ( sv_launcher_match_external ( &li, "", "", "1001", "" ) >= 0, "Heroic GOG ID lookup" );
    CHECK ( sv_launcher_match_external ( &li, "Epic Flatpak", "", "", "" ) >= 0, "Heroic Flatpak Epic lookup" );

    // Poster discovery: flat <appid>_library_600x900.jpg, <appid>/library_600x900.jpg,
    // <appid>/<hash>/library_600x900.jpg, and ~/.cache/GameSaver/posters/<appid>.jpg priority
    char poster[ SV_MAX_PATH ] = "", cache_dir[ SV_MAX_PATH ] = "";
    sv_poster_cache_dir ( cache_dir, sizeof ( cache_dir ) );
    CHECK (
        strstr ( cache_dir, "/posters" ) != nullptr && sv_dir_exists ( cache_dir ),
        "Poster cache directory exists"
    );

    SvGameEntry pe_flat = { 0 };
    sv_strlcpy ( pe_flat.id, "steam_555", sizeof ( pe_flat.id ) );
    sv_strlcpy ( pe_flat.steam_id, "555", sizeof ( pe_flat.steam_id ) );
    sv_path_join ( file, sizeof ( file ), root, "steam/appcache/librarycache/555_library_600x900.jpg" );
    sv_write_entire_file ( file, "flat", 4 );
    CHECK (
        sv_poster_find_local ( &pe_flat, &li, nullptr, poster, sizeof ( poster ) ) && strcmp ( file, poster ) == 0,
        "Steam flat <appid>_library_600x900.jpg"
    );

    SvGameEntry pe_dir = { 0 };
    sv_strlcpy ( pe_dir.id, "steam_556", sizeof ( pe_dir.id ) );
    sv_strlcpy ( pe_dir.steam_id, "556", sizeof ( pe_dir.steam_id ) );
    sv_path_join ( file, sizeof ( file ), root, "steam/appcache/librarycache/556/library_600x900.jpg" );
    sv_write_entire_file ( file, "dir", 3 );
    CHECK (
        sv_poster_find_local ( &pe_dir, &li, nullptr, poster, sizeof ( poster ) ) && strcmp ( file, poster ) == 0,
        "Steam <appid>/library_600x900.jpg"
    );

    SvGameEntry pe_hash = { 0 };
    sv_strlcpy ( pe_hash.id, "steam_123", sizeof ( pe_hash.id ) );
    sv_strlcpy ( pe_hash.steam_id, "123", sizeof ( pe_hash.steam_id ) );
    sv_path_join ( file, sizeof ( file ), root, "steam/appcache/librarycache/123/hash/library_600x900.jpg" );
    sv_write_entire_file ( file, "test", 4 );
    CHECK (
        sv_poster_find_local ( &pe_hash, &li, nullptr, poster, sizeof ( poster ) ) && strcmp ( file, poster ) == 0,
        "Steam portrait under app hash"
    );

    sv_path_join ( file, sizeof ( file ), cache_dir, "123.jpg" );
    sv_write_entire_file ( file, "cache", 5 );
    CHECK (
        sv_poster_find_local ( &pe_hash, &li, nullptr, poster, sizeof ( poster ) ) && strcmp ( file, poster ) == 0,
        "XDG poster cache takes priority over librarycache"
    );

    SvGameEntry pe_bad = { 0 };
    sv_strlcpy ( pe_bad.id, "bad", sizeof ( pe_bad.id ) );
    sv_strlcpy ( pe_bad.steam_id, "../123", sizeof ( pe_bad.steam_id ) );
    CHECK ( !sv_poster_find_local ( &pe_bad, &li, nullptr, poster, sizeof ( poster ) ), "Reject non-numeric app IDs" );

    SvConfig cfg;
    sv_config_defaults ( &cfg );
    sv_path_join ( cfg.backup_dir, sizeof ( cfg.backup_dir ), root, "launcher-backups" );
    SvGameEntry entries[ 4 ] = { 0 };
    for ( size_t i = 0; i < 4; ++i )
    {
        sv_strlcpy ( entries[ i ].title, titles[ i ], sizeof ( entries[ i ].title ) );
        snprintf ( entries[ i ].id, sizeof ( entries[ i ].id ), "quest%zu", i );
        snprintf ( body, sizeof ( body ), "%s", tpls[ i ] );
        sv_strlist_push ( &entries[ i ].win_templates, body );
    }
    sv_strlcpy ( entries[ 0 ].steam_id, "123", sizeof ( entries[ 0 ].steam_id ) );
    SvDetectedGame* games = nullptr;
    size_t          count = 0;
    sv_scan_games ( nullptr, &li, &cfg, entries, 4, false, &games, &count );
    for ( size_t i = 0; i < 4; ++i )
    {
        const SvDetectedGame* game = nullptr;
        for ( size_t j = 0; j < count; ++j )
            if ( !strcmp ( entries[ i ].id, games[ j ].entry.id ) )
                game = &games[ j ];
        CHECK ( game && !strcmp ( game->entry.platform, platforms[ i ] ) && game->path_count == 1, platforms[ i ] );
        if ( i == 0 && game )
        {
            CHECK (
                game->entry.poster_path[ 0 ] != '\0' && sv_file_exists ( game->entry.poster_path ),
                "sv_scan_games resolves poster_path via sv_poster_find_local"
            );
        }
        if ( game )
        {
            char version[ 64 ];
            CHECK (
                sv_backup_game ( &cfg, game, version, sizeof ( version ), nullptr, 0 ) == SV_OK,
                "Backup external save"
            );
            unlink ( saves[ i ] );
        }
        sv_game_entry_free ( &entries[ i ] );
    }
    SvBackupGameGroup* groups = nullptr;
    size_t             n      = 0;
    CHECK ( sv_list_backups ( &cfg, &groups, &n ) && n == 4, "Read external backups" );
    for ( size_t i = 0; i < n; ++i )
        CHECK (
            sv_restore_game ( &cfg, &li, &groups[ i ].versions[ 0 ], true, nullptr, nullptr, 0 ) == SV_OK,
            "Restore external save"
        );
    for ( size_t i = 0; i < 4; ++i )
        CHECK ( sv_file_exists ( saves[ i ] ), "Restore to original Wine user" );

    char ext_zip[ SV_MAX_PATH ];
    sv_path_join ( ext_zip, sizeof ( ext_zip ), root, "external_launchers.svb" );
    CHECK (
        sv_export_archive ( &cfg, nullptr, 0, 0, false, false, ext_zip, nullptr, 0 ) == SV_OK
            && sv_file_exists ( ext_zip ),
        "Export external launcher backups to .svb"
    );

    sv_backup_groups_free ( groups, n );
    sv_detected_games_free ( games, count );
    sv_launcher_free ( &li );
}

static void set_file_mtime_sec ( const char* path, time_t sec )
{
    struct utimbuf ut = { .actime = sec, .modtime = sec };
    utime ( path, &ut );
}

static bool file_is ( const char* path, const char* expected )
{
    char* data = nullptr;
    bool  ok   = sv_read_entire_file ( path, &data, nullptr ) && !strcmp ( data, expected );
    free ( data );
    return ok;
}

static bool snapshot_contains ( const char* parent, const char* expected )
{
    DIR* d = opendir ( parent );
    if ( !d )
        return false;
    bool           ok = false;
    struct dirent* entry;
    while ( ( entry = readdir ( d ) ) )
    {
        if ( entry->d_name[ 0 ] == '.' )
            continue;
        char path[ SV_MAX_PATH ], file[ SV_MAX_PATH ], meta[ SV_MAX_PATH ];
        sv_path_join ( path, sizeof ( path ), parent, entry->d_name );
        sv_path_join ( file, sizeof ( file ), path, "path1/slot1.sav" );
        sv_path_join ( meta, sizeof ( meta ), path, "backup_info.json" );
        if ( file_is ( file, expected ) && sv_file_exists ( meta ) )
        {
            ok = true;
            break;
        }
    }
    closedir ( d );
    return ok;
}

static void test_v130_dedup_and_three_mode_newest_wins_sync ( const char* root )
{
    printf ( "[TEST] v1.3.0 GameDB deduplicate, Download-Only & Newest-Wins Bidirectional Sync\n" );

    // 1. Canonical GameDB deduplication
    SvGameDb db;
    sv_gamedb_init ( &db );
    db.count   = 3;
    db.entries = (SvGameEntry*) calloc ( 3, sizeof ( SvGameEntry ) );
    sv_strlcpy ( db.entries[ 0 ].id, "steam_1245620", sizeof ( db.entries[ 0 ].id ) );
    sv_strlcpy ( db.entries[ 0 ].title, "ELDEN RING", sizeof ( db.entries[ 0 ].title ) );
    sv_strlcpy ( db.entries[ 0 ].zh_cn, "艾尔登法环", sizeof ( db.entries[ 0 ].zh_cn ) );
    sv_strlcpy ( db.entries[ 0 ].steam_id, "1245620", sizeof ( db.entries[ 0 ].steam_id ) );
    sv_strlist_push ( &db.entries[ 0 ].win_templates, "{{p|appdata}}/EldenRing/{{p|uid}}" );

    sv_strlcpy ( db.entries[ 1 ].id, "ludu_elden_ring", sizeof ( db.entries[ 1 ].id ) );
    sv_strlcpy ( db.entries[ 1 ].title, "Elden Ring™", sizeof ( db.entries[ 1 ].title ) );
    sv_strlcpy ( db.entries[ 1 ].steam_id, "1245620", sizeof ( db.entries[ 1 ].steam_id ) );
    sv_strlist_push ( &db.entries[ 1 ].win_templates, "{{p|appdata}}/EldenRing/GraphicsConfig.xml" );
    sv_strlist_push ( &db.entries[ 1 ].win_templates, "{{p|appdata}}/EldenRing/{{p|uid}}" );
    sv_strlist_push ( &db.entries[ 1 ].exe_names, "eldenring.exe" );

    sv_strlcpy ( db.entries[ 2 ].id, "gsm_elden_ring", sizeof ( db.entries[ 2 ].id ) );
    sv_strlcpy ( db.entries[ 2 ].title, "Elden Ring", sizeof ( db.entries[ 2 ].title ) );
    sv_strlist_push ( &db.entries[ 2 ].exe_names, "eldenring_alt.exe" );

    size_t merged = sv_gamedb_deduplicate ( &db );
    CHECK ( merged == 2 && db.count == 1, "Deduplicated 3 Elden Ring entries into 1 canonical entry" );
    CHECK ( strcmp ( db.entries[ 0 ].zh_cn, "艾尔登法环" ) == 0, "Preserved verified zh_cn title" );
    CHECK ( db.entries[ 0 ].exe_names.count == 2, "Merged unique exe_names across sources" );
    sv_gamedb_free ( &db );

    CHECK (
        sv_is_non_save_filename ( "ServerManager_V2.sav" ) && sv_is_non_save_filename ( "chapter.save.upload" )
            && sv_is_non_save_filename ( "config.py" ) && !sv_is_non_save_filename ( "profile.sav" ),
        "Skip management and upload markers, keep game saves"
    );
    db.count             = 4;
    db.entries           = calloc ( db.count, sizeof ( SvGameEntry ) );
    const char* titles[] = { "Resident Evil 4", "Resident Evil 4 Remake", "N", "N++" };
    for ( size_t i = 0; i < db.count; ++i )
    {
        SvGameEntry* e = &db.entries[ i ];
        sv_strlcpy ( e->title, titles[ i ], sizeof ( e->title ) );
        sv_strlcpy ( e->zh_cn, "中文同名", sizeof ( e->zh_cn ) );
        if ( i < 2 )
            sv_strlcpy ( e->gog_id, "12345", sizeof ( e->gog_id ) );
        sv_strlist_push ( &e->win_templates, "{{p|appdata}}/Game/Save" );
    }
    CHECK (
        sv_gamedb_deduplicate ( &db ) == 0 && db.count == 4,
        "GOG bundles, localizations and plus signs cannot conflate different games"
    );
    sv_gamedb_free ( &db );
    // 2. 3-mode sync: Download-Only & Bidirectional Newest-Wins
    char save_dir[ SV_MAX_PATH ], save_file[ SV_MAX_PATH ], bk_a[ SV_MAX_PATH ], bk_b[ SV_MAX_PATH ],
        cld_dir[ SV_MAX_PATH ];
    sv_path_join ( save_dir, sizeof ( save_dir ), root, "v130_saves" );
    sv_path_join ( save_file, sizeof ( save_file ), save_dir, "slot1.sav" );
    sv_path_join ( bk_a, sizeof ( bk_a ), root, "v130_bk_a" );
    sv_path_join ( bk_b, sizeof ( bk_b ), root, "v130_bk_b" );
    sv_path_join ( cld_dir, sizeof ( cld_dir ), root, "v130_cloud" );
    sv_ensure_dir ( save_dir );
    sv_ensure_dir ( bk_a );
    sv_ensure_dir ( bk_b );
    sv_ensure_dir ( cld_dir );

    SvGameEntry cust = { 0 };
    sv_strlcpy ( cust.id, "custom_v130_sync", sizeof ( cust.id ) );
    sv_strlcpy ( cust.title, "V130 Sync Quest", sizeof ( cust.title ) );
    sv_strlcpy ( cust.platform, "Custom", sizeof ( cust.platform ) );
    sv_strlist_push ( &cust.win_templates, save_dir );
    cust.is_installed = true;

    SvLauncherInfo li;
    sv_launcher_init ( &li );

    // Create newer cloud backup from machine A (mtime = 1800000500)
    const char* cloud_payload = "CLOUD_NEWER_SAVE_PAYLOAD_V2";
    sv_write_entire_file ( save_file, cloud_payload, strlen ( cloud_payload ) );
    set_file_mtime_sec ( save_file, (time_t) 1800000500 );

    SvConfig cfg_a;
    sv_config_defaults ( &cfg_a );
    sv_strlcpy ( cfg_a.backup_dir, bk_a, sizeof ( cfg_a.backup_dir ) );
    cfg_a.gdrive.enabled = true;
    sv_strlcpy ( cfg_a.gdrive.local_sync_dir, cld_dir, sizeof ( cfg_a.gdrive.local_sync_dir ) );

    SvDetectedGame* det_a = nullptr;
    size_t          cnt_a = 0;
    sv_scan_games ( nullptr, &li, &cfg_a, &cust, 1, false, &det_a, &cnt_a );
    CHECK ( cnt_a == 1, "Detected custom_v130_sync on machine A" );
    char ver_cloud[ 64 ] = "";
    CHECK (
        sv_backup_game ( &cfg_a, &det_a[ 0 ], ver_cloud, sizeof ( ver_cloud ), nullptr, 0 ) == SV_OK,
        "Machine A backup"
    );
    sv_detected_games_free ( det_a, cnt_a );

    int up = 0, dn = 0;
    CHECK (
        sv_cloud_sync_all_with_db (
            &cfg_a,
            nullptr,
            &li,
            &cust,
            1,
            SV_CLOUD_NONE,
            SV_SYNC_INCREMENTAL,
            nullptr,
            nullptr,
            &up,
            &dn,
            nullptr,
            0
        ) == SV_OK
            && up == 1,
        "Uploaded machine A backup to cloud"
    );

    // Machine B has an OLDER local backup + older live save (mtime = 1800000100)
    const char* old_local = "LOCAL_OLDER_SAVE_V1";
    sv_write_entire_file ( save_file, old_local, strlen ( old_local ) );
    set_file_mtime_sec ( save_file, (time_t) 1800000100 );

    SvConfig cfg_b;
    sv_config_defaults ( &cfg_b );
    sv_strlcpy ( cfg_b.backup_dir, bk_b, sizeof ( cfg_b.backup_dir ) );
    cfg_b.gdrive.enabled = true;
    sv_strlcpy ( cfg_b.gdrive.local_sync_dir, cld_dir, sizeof ( cfg_b.gdrive.local_sync_dir ) );

    // Create a local-only version on B to verify SV_SYNC_DOWNLOAD_ONLY does NOT upload it!
    char local_only_ver[ 64 ] = "2025-01-01_00-00-01";
    char local_only_dir[ SV_MAX_PATH + 128 ], local_only_info[ SV_MAX_PATH + 160 ];
    snprintf ( local_only_dir, sizeof ( local_only_dir ), "%s/%s/%s", bk_b, cust.id, local_only_ver );
    sv_ensure_dir ( local_only_dir );
    sv_path_join ( local_only_info, sizeof ( local_only_info ), local_only_dir, "backup_info.json" );
    const char* dummy_meta =
        "{\"game_id\":\"custom_v130_sync\",\"title\":\"V130 Sync "
        "Quest\",\"created_ms\":1735689601000,\"latest_save_mtime_ms\":1735689601000,\"backup_paths\":[]}";
    sv_write_entire_file ( local_only_info, dummy_meta, strlen ( dummy_meta ) );

    up = 0;
    dn = 0;
    CHECK (
        sv_cloud_sync_all_with_db (
            &cfg_b,
            nullptr,
            &li,
            &cust,
            1,
            SV_CLOUD_NONE,
            SV_SYNC_DOWNLOAD_ONLY,
            nullptr,
            nullptr,
            &up,
            &dn,
            nullptr,
            0
        ) == SV_OK,
        "SV_SYNC_DOWNLOAD_ONLY succeeded"
    );
    CHECK ( up == 0 && dn == 1, "Download-only downloaded 1 cloud version and uploaded 0 local versions" );
    char should_not_exist_zip[ SV_MAX_PATH + 160 ];
    snprintf (
        should_not_exist_zip,
        sizeof ( should_not_exist_zip ),
        "%s/game_saver/%s/%s.zip",
        cld_dir,
        cust.id,
        local_only_ver
    );
    CHECK ( !sv_file_exists ( should_not_exist_zip ), "Download-only did not upload local-only version to cloud" );

    CHECK ( file_is ( save_file, old_local ), "Download-only leaves live progress unchanged" );
    cfg_b.sync_mode              = SV_SYNC_DOWNLOAD_ONLY;
    cfg_b.scheduled_action       = SV_SCHED_CLOUD_DOWNLOAD_ONLY;
    cfg_b.scheduled_sync_enabled = true;
    cfg_b.scheduled_anchor_unix  = 1800001000;
    CHECK ( sv_config_save ( &cfg_b, nullptr ), "Save download-only schedule before executing" );
    SvScheduleResult scheduled         = { 0 };
    char             sync_error[ 256 ] = "";
    CHECK (
        sv_run_scheduled_task (
            &cfg_b,
            nullptr,
            &li,
            &cust,
            1,
            nullptr,
            nullptr,
            &scheduled,
            sync_error,
            sizeof ( sync_error )
        ) == SV_OK
            && scheduled.uploaded == 0 && file_is ( save_file, old_local ) && !sv_file_exists ( should_not_exist_zip ),
        "Scheduled download-only does not restore or upload"
    );
    SvConfig saved;
    CHECK (
        sv_config_load ( &saved, nullptr ) && saved.sync_mode == SV_SYNC_DOWNLOAD_ONLY
            && saved.scheduled_action == SV_SCHED_CLOUD_DOWNLOAD_ONLY && saved.last_scheduled_run_unix > 0,
        "Download-only settings and scheduled run time survive reload"
    );
    SvConfig old_session = saved;
    saved.max_backups    = 11;
    CHECK (
        sv_config_save ( &saved, nullptr ) && sv_config_record_schedule_run ( &old_session ),
        "Background schedule completion updates only the timestamp"
    );
    SvConfig persisted;
    CHECK (
        sv_config_load ( &persisted, nullptr ) && persisted.max_backups == 11,
        "Schedule completion keeps settings edited during sync"
    );
    sv_strlist_free ( &persisted.install_override_ids );
    sv_strlist_free ( &persisted.install_override_paths );
    sv_strlist_free ( &saved.install_override_ids );
    sv_strlist_free ( &saved.install_override_paths );
    char pre[ SV_MAX_PATH ];
    sv_path_join ( pre, sizeof ( pre ), getenv ( "GAMESAVER_DATA_DIR" ), "PreRestore/custom_v130_sync" );
    CHECK ( sv_write_entire_file ( pre, "block", 5 ), "Created PreRestore failure fixture" );
    CHECK (
        sv_cloud_sync_all_with_db (
            &cfg_b,
            nullptr,
            &li,
            &cust,
            1,
            SV_CLOUD_NONE,
            SV_SYNC_BIDIRECTIONAL,
            nullptr,
            nullptr,
            &up,
            &dn,
            sync_error,
            sizeof ( sync_error )
        ) != SV_OK
            && sync_error[ 0 ] && file_is ( save_file, old_local ),
        "Snapshot failure stops restore before live files change"
    );
    unlink ( pre );
    char config_file[ SV_MAX_PATH ], stale[ SV_MAX_PATH ];
    sv_path_join ( config_file, sizeof ( config_file ), save_dir, "GraphicsConfig.xml" );
    sv_write_entire_file ( config_file, "display", 7 );
    set_file_mtime_sec ( config_file, 1800001400 );
    sv_path_join ( stale, sizeof ( stale ), save_dir, "stale.sav" );
    sv_write_entire_file ( stale, "old", 3 );
    set_file_mtime_sec ( stale, 1800000100 );
    CHECK (
        sv_cloud_sync_all_with_db (
            &cfg_b,
            nullptr,
            &li,
            &cust,
            1,
            SV_CLOUD_NONE,
            SV_SYNC_BIDIRECTIONAL,
            nullptr,
            nullptr,
            &up,
            &dn,
            sync_error,
            sizeof ( sync_error )
        ) == SV_OK
            && !dn && file_is ( save_file, cloud_payload ),
        "Switching from download-only restores an already downloaded version that is still remote"
    );
    CHECK (
        snapshot_contains ( pre, old_local ) && file_is ( config_file, "display" ) && !sv_file_exists ( stale ),
        "PreRestore keeps the previous save and exact replacement preserves unrelated configuration"
    );
    sv_write_entire_file ( save_file, old_local, strlen ( old_local ) );
    set_file_mtime_sec ( save_file, 1800000499 );
    CHECK (
        sv_cloud_sync_all_with_db (
            &cfg_b,
            nullptr,
            &li,
            &cust,
            1,
            SV_CLOUD_NONE,
            SV_SYNC_BIDIRECTIONAL,
            nullptr,
            nullptr,
            &up,
            &dn,
            nullptr,
            0
        ) == SV_OK
            && !up && !dn && file_is ( save_file, old_local ),
        "Conflicting saves one second apart do not overwrite one another"
    );
    set_file_mtime_sec ( save_file, 1800000100 );
    char missing_cloud[ SV_MAX_PATH ];
    sv_path_join ( missing_cloud, sizeof ( missing_cloud ), root, "empty_provider" );
    sv_ensure_dir ( missing_cloud );
    sv_strlcpy ( cfg_b.gdrive.local_sync_dir, missing_cloud, sizeof ( cfg_b.gdrive.local_sync_dir ) );
    CHECK (
        sv_cloud_sync_all_with_db (
            &cfg_b,
            nullptr,
            &li,
            &cust,
            1,
            SV_CLOUD_NONE,
            SV_SYNC_BIDIRECTIONAL,
            nullptr,
            nullptr,
            &up,
            &dn,
            nullptr,
            0
        ) == SV_OK
            && file_is ( save_file, old_local ),
        "A local-only historical version cannot replace live progress"
    );
    sv_strlcpy ( cfg_b.gdrive.local_sync_dir, cld_dir, sizeof ( cfg_b.gdrive.local_sync_dir ) );
    // Now test Bidirectional Newest-Wins on fresh machine C where cloud is newer than live save -> auto-restores live
    // save!
    char bk_c[ SV_MAX_PATH ];
    sv_path_join ( bk_c, sizeof ( bk_c ), root, "v130_bk_c" );
    sv_ensure_dir ( bk_c );
    SvConfig cfg_c = cfg_b;
    sv_strlcpy ( cfg_c.backup_dir, bk_c, sizeof ( cfg_c.backup_dir ) );

    sv_write_entire_file ( save_file, old_local, strlen ( old_local ) );
    set_file_mtime_sec ( save_file, (time_t) 1800000100 );

    up = 0;
    dn = 0;
    CHECK (
        sv_cloud_sync_all_with_db (
            &cfg_c,
            nullptr,
            &li,
            &cust,
            1,
            SV_CLOUD_NONE,
            SV_SYNC_BIDIRECTIONAL,
            nullptr,
            nullptr,
            &up,
            &dn,
            nullptr,
            0
        ) == SV_OK
            && dn == 1,
        "Bidirectional newest-wins sync downloaded cloud version"
    );
    char*  live_after = nullptr;
    size_t live_len   = 0;
    CHECK (
        sv_read_entire_file ( save_file, &live_after, &live_len ) && live_after
            && strcmp ( live_after, cloud_payload ) == 0,
        "Bidirectional newest-wins auto-restored newer cloud save over older local save"
    );
    free ( live_after );

    // Finally make local live save EVEN NEWER (mtime = 1800000900) -> Bidirectional sync auto-backups & uploads it!
    const char* newest_local = "LOCAL_NEWEST_SAVE_PAYLOAD_V3";
    sv_write_entire_file ( save_file, newest_local, strlen ( newest_local ) );
    set_file_mtime_sec ( save_file, (time_t) 1800000900 );
    sleep ( 1 );
    up = 0;
    dn = 0;
    CHECK (
        sv_cloud_sync_all_with_db (
            &cfg_c,
            nullptr,
            &li,
            &cust,
            1,
            SV_CLOUD_NONE,
            SV_SYNC_BIDIRECTIONAL,
            nullptr,
            nullptr,
            &up,
            &dn,
            nullptr,
            0
        ) == SV_OK
            && up >= 1,
        "Bidirectional newest-wins auto-backed-up and uploaded newer local live save"
    );

    sv_game_entry_free ( &cust );
    sv_launcher_free ( &li );
}

static void sample_file ( const char* root, const char* rel, const char* data, time_t sec )
{
    char file[ SV_MAX_PATH ], dir[ SV_MAX_PATH ];
    sv_path_join ( file, sizeof ( file ), root, rel );
    sv_path_dirname ( dir, sizeof ( dir ), file );
    if ( !sv_ensure_dir ( dir ) || !sv_write_entire_file ( file, data, strlen ( data ) ) )
    {
        CHECK ( false, rel );
        return;
    }
    set_file_mtime_sec ( file, sec );
}

static void sample_path ( SvResolvedPath* rp, const char* dir, const char* name, SvPathType type )
{
    rp->type = type;
    sv_path_join ( rp->resolved, sizeof ( rp->resolved ), dir, name );
    sv_strlcpy ( rp->final_template, rp->resolved, sizeof ( rp->final_template ) );
}

static void test_progress_detection ( const char* root )
{
    printf ( "--- test_progress_detection ---\n" );
    // Exercise the scanner and the bytes actually used for deduplication, including nested roots.
    static const struct
    {
        const char *app, *slot, *other;
        bool        companion;
    } cases[] = {
        { "2288340", "Campaign.sav", "Campaign.sav.bak", true },
        { "2407270", "ai-limit_sav-data.sav", "AiLimitDefenseArchive/0.sav", true },
        { "582160", "1.save", "1.save.upload", false },
        { "3058630", "Garage.drivergarage", "backup_last/a.carfinalstatewithconsumable", true },
        { "2379780", "1/save.jkr", "settings.jkr", false },
        { "2358720", "ArchiveSaveFile.1.sav", "ShareArchiveSaveFile.sav", true },
        { "1588550", "STORY/SLOT_A.CPK", "SETTINGS.CPK", false },
        { "3548580", "-234.es3", "options.es3", false },
        { "949230", "City.cok", "City.cok.cid", true },
        { "1903340", "EXPEDITION_0.sav", "SavesContainer.sav", true },
        { "2592160", "SaveSlot0.sav", "Index.sav", true },
        { "4150720", "GameData.sav", "SystemData.sav", false },
        { "1366540", "auto.dsv", "Achievement/record.data", true },
        { "2488620", "savegame@midsessions#A.RBQ", "savegame@profile#QKRHMYXE", true },
        { "3059520", "savegame@profile#NXDSMWW.BWW", "savegame@highlights#A.BWW", false },
        { "2369390", "saveSlot0.sav.save", "character0_2.char.save", true },
        { "2909400", "ff7rebirth1.sav", "ff7rebirthcommon.sav", true },
        { "637650", "gameplay/slot0/gameplay0.save", "system_data.save", true },
        { "2515020", "0001.png", "system.png", true },
        { "1293830", "User_001.ProfileData", "User_001.UserPurchasesTelemetry", false },
        { "1551360", "User_001.ProfileData", "InputTranslationManager_01/Profiles", false },
        { "2483190", "ContainersRoot/x/C_ProfileData", "ContainersRoot/x/blob", true },
        { "2322010", "GOWRSAVE0", "userpreferences", false },
        { "2384580", "SLOT0001.dat", "USER.dat", true },
        { "304430", "INSIDE.sav", "settings.sav", false },
        { "1627720", "SaveData-1.sav", "Account_0.sav", true },
        { "345350", "lrff13-1.dat", "lrff13-options.dat", false },
        { "2375550", "save0/data.sav", "system/data.sys", true },
        { "1363080", "autosave.sav", "autosave_descr.sav", true },
        { "524220", "SlotData_0.dat", "SystemData.dat", false },
        { "499170", "intro.history", "options.dat", false },
        { "4115450", "PBZSaveGame.sav", "mod-specific.sav", false },
        { "3357650", "data01Slot.bin", "data00.bin", true },
        { "1174180", "SRDR30000", "SRDR30000.bak", true },
        { "1282100", "save_0.sav", "profile.sav", true },
        { "391220", "save1.dat", "profile.dat", true },
        { "3489700", "StellarBladeSave1.sav", "preferences.sav", false },
        { "2277560", "maingame0.sav", "maingame0.sav.bk", true },
    };
    char dir[ SV_MAX_PATH ];
    sv_path_join ( dir, sizeof ( dir ), root, "rules" );
    for ( size_t i = 0; i < sizeof ( cases ) / sizeof ( cases[ 0 ] ); i++ )
    {
        SvResolvedPath rp   = { 0 };
        SvDetectedGame live = { .paths = &rp, .path_count = 1 };
        snprintf ( live.entry.id, sizeof ( live.entry.id ), "steam_%s", cases[ i ].app );
        sample_path ( &rp, dir, cases[ i ].app, SV_PATH_DIR );
        sample_file ( rp.resolved, cases[ i ].other, "side", 1800000500 );
        char fp[ 65 ], after[ 65 ];
        CHECK ( !sv_compute_source_fingerprint ( &live, fp, sizeof ( fp ) ), cases[ i ].app );
        sample_file ( rp.resolved, cases[ i ].slot, "slot", 1800000000 );
        SvGameplayStats stats = sv_walk_progress_stats ( sv_game_progress_id ( &live.entry ), rp.resolved, nullptr );
        CHECK (
            stats.files == 1 && stats.mtime == 1800000000000ULL && stats.size == 4
                && stats.selected == ( cases[ i ].companion ? 2u : 1u )
                && sv_compute_source_fingerprint ( &live, fp, sizeof ( fp ) ),
            cases[ i ].slot
        );
        sample_file ( rp.resolved, cases[ i ].other, "updated", 1800000600 );
        CHECK (
            sv_compute_source_fingerprint ( &live, after, sizeof ( after ) ) && !strcmp ( fp, after ),
            cases[ i ].other
        );
        sample_file ( rp.resolved, cases[ i ].slot, "next", 1800000000 );
        CHECK (
            sv_compute_source_fingerprint ( &live, after, sizeof ( after ) ) && strcmp ( fp, after ),
            cases[ i ].slot
        );
    }
    char forza[ SV_MAX_PATH ];
    sv_path_join ( forza, sizeof ( forza ), dir, "forza" );
    sample_file ( forza, "extended-123-manifest.json", "index", 1800000000 );
    sample_file ( forza, "123_16D460.json", "account", 1800000000 );
    sample_file ( forza, "display.json", "settings", 1800000300 );
    SvGameplayStats fh6 = sv_walk_progress_stats ( "steam_2483190", forza, nullptr );
    CHECK (
        fh6.selected == 2 && !fh6.files && !fh6.mtime,
        "Only the requested Forza manifests travel with the main save"
    );
    SvResolvedPath paths[ 2 ] = { 0 };
    SvDetectedGame live       = { .paths = paths, .path_count = 1 };
    strcpy ( live.entry.id, "steam:524220" );
    sample_path ( &paths[ 0 ], dir, "524220/SlotData_0.dat", SV_PATH_FILE );
    sample_path ( &paths[ 1 ], dir, "aux/GameData.dat", SV_PATH_FILE );
    sample_file ( dir, "aux/GameData.dat", "side", 1800000500 );
    char fp[ 65 ], after[ 65 ];
    bool ok         = sv_compute_source_fingerprint ( &live, fp, sizeof ( fp ) );
    live.path_count = 2;
    CHECK (
        ok && sv_compute_source_fingerprint ( &live, after, sizeof ( after ) ) && !strcmp ( fp, after ),
        "Support-only path must not change active path count"
    );
    sample_path ( &paths[ 1 ], dir, "aux", SV_PATH_DIR );
    CHECK (
        sv_compute_source_fingerprint ( &live, after, sizeof ( after ) ) && !strcmp ( fp, after ),
        "Companion directory must not change content fingerprint"
    );
    live.entry.is_custom = true;
    strcpy ( live.entry.id, "custom_524220" );
    strcpy ( live.entry.steam_id, "524220" );
    CHECK (
        !sv_game_progress_id ( &live.entry ) && sv_compute_source_fingerprint ( &live, after, sizeof ( after ) )
            && strcmp ( fp, after ),
        "A custom path can explicitly include the same files"
    );
    sample_file ( dir, "wgs/account/8FBA", "opaque", 1800000000 );
    char wgs[ SV_MAX_PATH ];
    sv_path_join ( wgs, sizeof ( wgs ), dir, "wgs" );
    CHECK ( sv_walk_progress_stats ( "1551360", wgs, nullptr ).files == 1, "Xbox WGS blobs remain visible" );
}

static bool sample_is ( const char* base, const char* name, const char* data )
{
    char file[ SV_MAX_PATH ];
    sv_path_join ( file, sizeof ( file ), base, name );
    return data ? file_is ( file, data ) : !sv_path_exists ( file );
}

static void test_progress_restore ( const char* root )
{
    printf ( "--- test_progress_restore ---\n" );
    SvConfig cfg;
    sv_config_defaults ( &cfg );
    cfg.max_backups       = 1;
    cfg.hash_algo         = SV_HASH_NONE;
    cfg.verify_on_restore = false;
    sv_path_join ( cfg.backup_dir, sizeof ( cfg.backup_dir ), root, "v131_backups" );
    SvLauncherInfo li;
    sv_launcher_init ( &li );
    SvResolvedPath rp   = { 0 };
    SvDetectedGame live = { .paths = &rp, .path_count = 1 };
    strcpy ( live.entry.id, "steam_2369390" );
    strcpy ( live.entry.title, "Far Cry 6" );
    sample_path ( &rp, root, "home/farcry", SV_PATH_DIR );
    sample_file ( rp.resolved, "character0_2.char.save", "character", 1800000800 );
    sample_file ( rp.resolved, "saveSlot1.sav.save", "", 1800000000 );
    char ver[ 32 ], zip[ SV_MAX_PATH ], err[ 256 ] = "";
    sv_path_join ( zip, sizeof ( zip ), root, "v131_test.zip" );
    CHECK (
        sv_backup_game ( &cfg, &live, ver, sizeof ( ver ), err, sizeof ( err ) ) != SV_OK
            && sv_export_live_game_zip ( &cfg, &live, zip, err, sizeof ( err ) ) != SV_OK && !sv_file_exists ( zip ),
        "No empty or character-only Far Cry backup or export"
    );
    strcpy ( live.entry.id, "steam_524220" );
    strcpy ( live.entry.title, "NieR" );
    sample_path ( &rp, root, "home/nier", SV_PATH_DIR );
    sample_file ( rp.resolved, "SlotData_0.dat", "main", 1800000000 );
    sample_file ( rp.resolved, "GameData.dat", "support", 1800000700 );
    sample_file ( rp.resolved, "SystemData.dat", "original", 1800000800 );
    CHECK ( sv_backup_game ( &cfg, &live, ver, sizeof ( ver ), err, sizeof ( err ) ) == SV_OK, "Save NieR progress" );
    SvBackupGameGroup* groups = nullptr;
    size_t             n      = 0;
    bool               listed = sv_list_backups ( &cfg, &groups, &n ) && n == 1 && groups[ 0 ].version_count == 1;
    CHECK ( listed, "Only one valid initial archive" );
    if ( listed )
    {
        SvBackupVersion* v = groups[ 0 ].versions;
        CHECK (
            v->latest_save_mtime_ms == 1800000000000ULL && v->progress_schema == 1 && !v->mixed_progress
                && strcmp ( v->source_fingerprint, v->content_sha256 )
                && sv_verify_backup_version ( v, err, sizeof ( err ) ) && sv_verify_gameplay ( v )
                && sample_is ( v->full_path, "path1/SlotData_0.dat", "main" )
                && sample_is ( v->full_path, "path1/GameData.dat", "support" )
                && sample_is ( v->full_path, "path1/SystemData.dat", nullptr ),
            "Only slots determine time, all archived bytes are verified"
        );
        sample_file ( rp.resolved, "GameData.dat", "new-index", 1800000900 );
        sample_file ( rp.resolved, "SystemData.dat", "display", 1800001000 );
        bool made = true;
        CHECK (
            sv_backup_game_ex2 (
                &cfg,
                &live,
                ver,
                sizeof ( ver ),
                nullptr,
                nullptr,
                0,
                1,
                &made,
                true,
                err,
                sizeof ( err )
            ) == SV_OK
                && !made && !sv_restore_check_conflict ( &cfg, &li, v ),
            "Companion or preference changes do not create versions or a false newer-save warning"
        );
        sample_file ( rp.resolved, "SlotData_0.dat", "newer", 1800000100 );
        sample_file ( rp.resolved, "SlotData_1.dat", "extra-slot", 1800000200 );
        sample_file ( rp.resolved, "user-mod/data.sav", "unknown", 1800000300 );
        sample_file ( v->full_path, "path1/GameData.dat", "changed", 1800000700 );
        CHECK (
            !sv_verify_backup_version ( v, err, sizeof ( err ) )
                && sv_restore_game ( &cfg, &li, v, true, nullptr, err, sizeof ( err ) ) != SV_OK
                && sample_is ( rp.resolved, "SlotData_0.dat", "newer" ),
            "Forced restore cannot bypass companion integrity"
        );
        sample_file ( v->full_path, "path1/GameData.dat", "support", 1800000700 );
        CHECK (
            sv_restore_game ( &cfg, &li, v, true, nullptr, err, sizeof ( err ) ) == SV_OK
                && sample_is ( rp.resolved, "SlotData_0.dat", "main" )
                && sample_is ( rp.resolved, "GameData.dat", "support" )
                && sample_is ( rp.resolved, "SystemData.dat", "display" )
                && sample_is ( rp.resolved, "SlotData_1.dat", "extra-slot" )
                && sample_is ( rp.resolved, "user-mod/data.sav", "unknown" ),
            "Restoring progress keeps local settings, unknown files and missing slots"
        );
        // Emulate a legacy archive with a newer display setting and the previous all-file fingerprint.
        char extra[ SV_MAX_PATH ];
        sv_path_join ( extra, sizeof ( extra ), rp.resolved, "SlotData_1.dat" );
        unlink ( extra );
        sample_file ( v->full_path, "path1/SystemData.dat", "old-setting", 1800001200 );
        v->progress_schema      = 0;
        v->content_sha256[ 0 ]  = 0;
        v->latest_save_mtime_ms = 1800001200000ULL;
        SvResolvedPath old_path = { 0 };
        sample_path ( &old_path, v->full_path, "path1", SV_PATH_DIR );
        SvDetectedGame old = { .paths = &old_path, .path_count = 1 };
        CHECK (
            sv_compute_source_fingerprint ( &old, v->source_fingerprint, sizeof ( v->source_fingerprint ) ),
            "Build the pre-upgrade all-file fingerprint"
        );
        CHECK (
            sv_set_backup_note ( v, "v130" ) && sv_pack_version_zip ( v, zip ),
            "Legacy metadata with preferences"
        );
        mz_zip_archive arc    = { 0 };
        bool           opened = mz_zip_reader_init_file ( &arc, zip, 0 ) != 0;
        CHECK (
            opened && mz_zip_reader_locate_file ( &arc, "path1/SlotData_0.dat", nullptr, 0 ) >= 0
                && mz_zip_reader_locate_file ( &arc, "path1/GameData.dat", nullptr, 0 ) >= 0
                && mz_zip_reader_locate_file ( &arc, "path1/SystemData.dat", nullptr, 0 ) < 0
                && sample_is ( v->full_path, "path1/SystemData.dat", "old-setting" ),
            "Legacy upload excludes preferences without changing the source"
        );
        if ( opened )
            mz_zip_reader_end ( &arc );
        uint64_t mt = 1;
        char     fp[ 65 ];
        CHECK (
            sv_zip_progress ( zip, live.entry.id, &mt, fp ) && !mt && !fp[ 0 ]
                && !sv_restore_matches_game ( &cfg, &li, v, &live ),
            "Legacy mixed timestamp cannot authorize automatic replacement"
        );
        int up = 0, down = 0;
        cfg.gdrive.enabled = true;
        sv_path_join ( cfg.gdrive.local_sync_dir, sizeof ( cfg.gdrive.local_sync_dir ), root, "old-playable" );
        sv_ensure_dir ( cfg.gdrive.local_sync_dir );
        CHECK (
            sv_cloud_sync_all_with_db (
                &cfg,
                nullptr,
                &li,
                nullptr,
                0,
                SV_CLOUD_GDRIVE,
                SV_SYNC_INCREMENTAL,
                nullptr,
                nullptr,
                &up,
                &down,
                err,
                sizeof ( err )
            ) == SV_OK
                && up == 1,
            "An old version with a main slot can still upload unchanged"
        );
        sample_file ( rp.resolved, "GameData.dat", "updated", 1800001100 );
        made = true;
        CHECK (
            sv_backup_game_ex2 (
                &cfg,
                &live,
                ver,
                sizeof ( ver ),
                nullptr,
                nullptr,
                0,
                1,
                &made,
                true,
                err,
                sizeof ( err )
            ) == SV_OK
                && !made,
            "First post-upgrade scan compares the old main save without creating a duplicate"
        );
        sample_file ( rp.resolved, "SlotData_0.dat", "modern", 1800000200 );
        CHECK (
            sv_restore_game ( &cfg, &li, v, true, nullptr, err, sizeof ( err ) ) == SV_OK
                && sample_is ( rp.resolved, "SlotData_0.dat", "main" )
                && sample_is ( rp.resolved, "SystemData.dat", "display" ),
            "Manual legacy restore filters out settings"
        );
        sample_file ( rp.resolved, "SlotData_0.dat", "modern", 1800000200 );
        sv_path_join ( extra, sizeof ( extra ), v->full_path, "path1/SlotData_0.dat" );
        unlink ( extra );
        CHECK (
            sv_restore_game ( &cfg, &li, v, true, nullptr, err, sizeof ( err ) ) != SV_OK
                && sample_is ( rp.resolved, "SlotData_0.dat", "modern" ),
            "Manual restore rejects an old archive with no playable slot"
        );
        sv_path_join ( cfg.gdrive.local_sync_dir, sizeof ( cfg.gdrive.local_sync_dir ), root, "old-incomplete" );
        sv_ensure_dir ( cfg.gdrive.local_sync_dir );
        CHECK (
            sv_cloud_sync_all_with_db (
                &cfg,
                nullptr,
                &li,
                nullptr,
                0,
                SV_CLOUD_GDRIVE,
                SV_SYNC_INCREMENTAL,
                nullptr,
                nullptr,
                &up,
                &down,
                err,
                sizeof ( err )
            ) == SV_OK
                && !up,
            "An incomplete old version is neither re-uploaded nor removed"
        );
        CHECK (
            sv_backup_game ( &cfg, &live, ver, sizeof ( ver ), err, sizeof ( err ) ) == SV_OK
                && strcmp ( v->version_id, ver ) && sample_is ( v->full_path, "path1/SystemData.dat", "old-setting" ),
            "Retention protects old versions even when one current backup is allowed"
        );
    }
    sv_backup_groups_free ( groups, n );
    groups = nullptr;
    n      = 0;
    sv_path_join ( cfg.backup_dir, sizeof ( cfg.backup_dir ), root, "v131_ff16" );
    sample_path ( &rp, root, "home/ff16", SV_PATH_DIR );
    strcpy ( live.entry.id, "steam_2515020" );
    strcpy ( live.entry.title, "FFXVI" );
    sample_file ( rp.resolved, "0001.png", "png-slot", 1800000000 );
    sample_file ( rp.resolved, "system.png", "old-system", 1800000050 );
    listed = sv_backup_game ( &cfg, &live, ver, sizeof ( ver ), err, sizeof ( err ) ) == SV_OK
          && sv_list_backups ( &cfg, &groups, &n ) && n == 1;
    CHECK ( listed, "FFXVI slot PNG is a valid save" );
    if ( listed )
    {
        SvBackupVersion* v = groups[ 0 ].versions;
        sample_file ( rp.resolved, "system.png", "local-system", 1800000100 );
        sample_file ( rp.resolved, "0001.png", "new-slot", 1800000200 );
        CHECK (
            sv_restore_game ( &cfg, &li, v, true, nullptr, err, sizeof ( err ) ) == SV_OK
                && sample_is ( rp.resolved, "system.png", "local-system" )
                && sample_is ( rp.resolved, "0001.png", "png-slot" ),
            "An existing mixed companion takes priority over an older copy"
        );
        char system[ SV_MAX_PATH ];
        sv_path_join ( system, sizeof ( system ), rp.resolved, "system.png" );
        unlink ( system );
        CHECK (
            sv_restore_game ( &cfg, &li, v, true, nullptr, err, sizeof ( err ) ) == SV_OK
                && sample_is ( rp.resolved, "system.png", "old-system" ),
            "A missing mixed companion is filled from the archive"
        );
        sv_backup_groups_free ( groups, n );
    }
    sv_path_join ( cfg.backup_dir, sizeof ( cfg.backup_dir ), root, "v131_wgs" );
    sample_path ( &rp, root, "home/Xbox/SystemAppData/wgs", SV_PATH_DIR );
    strcpy ( live.entry.id, "steam_1551360" );
    strcpy ( live.entry.title, "Forza Horizon 5" );
    sample_file ( rp.resolved, "XUID/opaque", "container", 1800000200 );
    listed = sv_backup_game ( &cfg, &live, ver, sizeof ( ver ), err, sizeof ( err ) ) == SV_OK
          && sv_list_backups ( &cfg, &groups, &n ) && n == 1;
    CHECK ( listed && sv_game_has_mixed_progress ( &live ), "A WGS path retains opaque blobs and is labeled mixed" );
    if ( listed )
    {
        SvBackupVersion* v = groups[ 0 ].versions;
        CHECK (
            v->mixed_progress && sample_is ( v->full_path, "path1/XUID/opaque", "container" )
                && sv_verify_gameplay ( v ),
            "Mixed WGS archive retains original scope during verification"
        );
        v->mixed_progress = false;
        CHECK (
            !sv_restore_matches_game ( &cfg, &li, v, &live ),
            "WGS cannot be automatically restored even without a mixed flag"
        );
        sv_backup_groups_free ( groups, n );
    }
    sv_launcher_free ( &li );
}

static void test_mixed_sync ( const char* root )
{
    printf ( "--- test_mixed_sync ---\n" );
    SvConfig cfg;
    sv_config_defaults ( &cfg );
    sv_path_join ( cfg.backup_dir, sizeof ( cfg.backup_dir ), root, "mixed-a" );
    cfg.gdrive.enabled = true;
    sv_path_join ( cfg.gdrive.local_sync_dir, sizeof ( cfg.gdrive.local_sync_dir ), root, "mixed-cloud" );
    sv_ensure_dir ( cfg.gdrive.local_sync_dir );
    SvLauncherInfo li;
    sv_launcher_init ( &li );
    SvResolvedPath rp = { 0 };
    sample_path ( &rp, root, "home/mixed", SV_PATH_DIR );
    SvDetectedGame live = { .paths = &rp, .path_count = 1 };
    strcpy ( live.entry.id, "steam_3059520" );
    strcpy ( live.entry.title, "F1 25" );
    sv_strlist_push ( &live.entry.win_templates, rp.resolved );
    SvGameDb    db   = { .entries = &live.entry, .count = 1 };
    const char *main = "savegame@profile#NXDSMWW.BWW", *index = "savegame@profile#QKRHMYXE";
    sample_file ( rp.resolved, index, "index", 1800000600 );
    SvDetectedGame* games = nullptr;
    size_t          count = 0;
    sv_scan_games ( &db, &li, &cfg, nullptr, 0, false, &games, &count );
    CHECK ( !count, "An index alone is not shown as playable" );
    sv_detected_games_free ( games, count );
    sample_file ( rp.resolved, main, "first", 1800000200 );
    sv_scan_games ( &db, &li, &cfg, nullptr, 0, false, &games, &count );
    CHECK (
        count == 1 && games[ 0 ].save_size == 5 && games[ 0 ].latest_mtime_ms == 1800000200000ULL
            && sv_game_has_mixed_progress ( &games[ 0 ] ),
        "F1 is labeled as mixed and detected by payload, not the index"
    );
    sv_detected_games_free ( games, count );
    char ver[ 32 ], err[ 256 ] = "";
    CHECK (
        sv_backup_game ( &cfg, &live, ver, sizeof ( ver ), err, sizeof ( err ) ) == SV_OK,
        "First complete F1 save"
    );
    sample_file ( rp.resolved, main, "cloud", 1800000500 );
    bool made = false;
    CHECK (
        sv_backup_game_ex2 (
            &cfg,
            &live,
            ver,
            sizeof ( ver ),
            nullptr,
            nullptr,
            0,
            1,
            &made,
            true,
            err,
            sizeof ( err )
        ) == SV_OK
            && made,
        "A change to an opaque record stores a separate version"
    );
    int up = 0, dn = 0;
    CHECK (
        sv_cloud_sync_all_with_db (
            &cfg,
            &db,
            &li,
            nullptr,
            0,
            SV_CLOUD_GDRIVE,
            SV_SYNC_INCREMENTAL,
            nullptr,
            nullptr,
            &up,
            &dn,
            err,
            sizeof ( err )
        ) == SV_OK
            && up == 2,
        "Mixed archives can be uploaded"
    );
    sv_path_join ( cfg.backup_dir, sizeof ( cfg.backup_dir ), root, "mixed-b" );
    sample_file ( rp.resolved, main, "local", 1800000000 );
    CHECK (
        sv_cloud_sync_all_with_db (
            &cfg,
            &db,
            &li,
            nullptr,
            0,
            SV_CLOUD_GDRIVE,
            SV_SYNC_BIDIRECTIONAL,
            nullptr,
            nullptr,
            &up,
            &dn,
            err,
            sizeof ( err )
        ) == SV_OK
            && dn == 2 && sample_is ( rp.resolved, main, "local" ),
        "Newer mixed archives download without replacing live progress"
    );
    SvBackupGameGroup* groups = nullptr;
    size_t             n      = 0;
    bool               listed = sv_list_backups ( &cfg, &groups, &n ) && n == 1 && groups[ 0 ].version_count == 2;
    CHECK ( listed, "Both F1 versions are still in history" );
    if ( listed )
    {
        SvBackupVersion* v = groups[ 0 ].versions;
        char             path[ SV_MAX_PATH ], *text = nullptr;
        sv_path_join ( path, sizeof ( path ), v->full_path, "backup_info.json" );
        sv_read_entire_file ( path, &text, nullptr );
        cJSON* meta = text ? cJSON_Parse ( text ) : nullptr;
        CHECK (
            v->mixed_progress && cJSON_IsTrue ( cJSON_GetObjectItemCaseSensitive ( meta, "mixed_progress" ) ),
            "Mixed metadata flag recorded"
        );
        free ( text );
        cJSON_Delete ( meta );
        v->mixed_progress = false;
        CHECK (
            !sv_restore_matches_game ( &cfg, &li, v, &live ),
            "An absent mixed flag cannot authorize automatic restore"
        );
        CHECK (
            sv_restore_game ( &cfg, &li, v, true, nullptr, err, sizeof ( err ) ) == SV_OK
                && sample_is ( rp.resolved, main, "cloud" ) && sample_is ( rp.resolved, index, "index" ),
            "Explicit manual restore of the complete mixed save is available"
        );
    }
    sv_backup_groups_free ( groups, n );
    sv_game_entry_free ( &live.entry );
    sv_launcher_free ( &li );
}

static void test_parallel_batch ( const char* root )
{
    enum
    {
        COUNT = 4
    };
    SvGameEntry custom[ COUNT ] = { 0 };
    SvConfig    cfg;
    sv_config_defaults ( &cfg );
    sv_path_join ( cfg.backup_dir, sizeof ( cfg.backup_dir ), root, "batch-local" );
    sv_path_join ( cfg.gdrive.local_sync_dir, sizeof ( cfg.gdrive.local_sync_dir ), root, "batch-cloud" );
    cfg.gdrive.enabled             = true;
    cfg.cloud_download_concurrency = cfg.cloud_upload_concurrency = cfg.local_backup_concurrency = 3;
    sv_ensure_dir ( cfg.gdrive.local_sync_dir );
    for ( int i = 0; i < COUNT; ++i )
    {
        char dir[ SV_MAX_PATH ], file[ SV_MAX_PATH ];
        snprintf ( custom[ i ].id, sizeof ( custom[ i ].id ), "custom_batch_%d", i );
        snprintf ( custom[ i ].title, sizeof ( custom[ i ].title ), "Batch Game %d", i );
        custom[ i ].is_custom = custom[ i ].is_installed = true;
        sv_path_join ( dir, sizeof ( dir ), root, custom[ i ].id );
        sv_ensure_dir ( dir );
        sv_path_join ( file, sizeof ( file ), dir, "game.sav" );
        sv_write_entire_file ( file, custom[ i ].title, strlen ( custom[ i ].title ) );
        sv_strlist_push ( &custom[ i ].win_templates, dir );
    }
    SvLauncherInfo li;
    sv_launcher_init ( &li );
    SvDetectedGame* games = nullptr;
    size_t          count = 0;
    sv_scan_games ( nullptr, &li, &cfg, custom, COUNT, false, &games, &count );
    int ok = 0, created = 0, up = 0, dn = 0;
    sv_backup_games ( &cfg, games, count, nullptr, nullptr, &ok, &created );
    CHECK ( ok == COUNT && created == COUNT, "Parallel backup creates one version per game" );
    sv_backup_games ( &cfg, games, count, nullptr, nullptr, &ok, &created );
    CHECK ( ok == COUNT && created == 0, "Parallel backup skips unchanged progress" );
    if ( count )
    {
        SvDetectedGame legacy = games[ 0 ];
        sv_strlcpy ( legacy.entry.id, "steam_730", sizeof ( legacy.entry.id ) );
        legacy.entry.is_custom = false;
        CHECK (
            sv_backup_game ( &cfg, &legacy, nullptr, 0, nullptr, 0 ) == SV_OK,
            "Seed a legacy online-only backup next to the local saves"
        );
    }
    CHECK (
        sv_cloud_sync_all ( &cfg, SV_CLOUD_GDRIVE, SV_SYNC_INCREMENTAL, &up, &dn, nullptr, 0 ) == SV_OK && up == COUNT
            && !dn,
        "Parallel upload includes all local games and skips legacy online-only backups"
    );
    sv_path_join ( cfg.backup_dir, sizeof ( cfg.backup_dir ), root, "batch-download" );
    CHECK (
        sv_cloud_sync_all ( &cfg, SV_CLOUD_GDRIVE, SV_SYNC_DOWNLOAD_ONLY, &up, &dn, nullptr, 0 ) == SV_OK && !up
            && dn == COUNT,
        "Parallel download retrieves all game versions without uploading"
    );
    SvBackupGameGroup* groups = nullptr;
    size_t             n      = 0;
    bool               valid  = sv_list_backups ( &cfg, &groups, &n ) && n == COUNT;
    for ( size_t i = 0; i < n; ++i )
        valid = valid && groups[ i ].version_count == 1 && sv_verify_gameplay ( &groups[ i ].versions[ 0 ] );
    CHECK ( valid, "Downloaded batch passes gameplay fingerprint verification" );
    sv_backup_groups_free ( groups, n );
    sv_detected_games_free ( games, count );
    sv_launcher_free ( &li );
    for ( int i = 0; i < COUNT; ++i )
        sv_game_entry_free ( &custom[ i ] );
}

int main ( void )
{
    char root[ SV_MAX_PATH ];
    setup_test_env ( root, sizeof ( root ) );

    test_crypto_and_config ( root );
    test_svdb_and_names ();
    test_steam_proton_and_linux_resolution ( root );
    test_backup_dedup_pin_prune_restore_export_cloud ( root );
    test_external_launchers ( root );
    test_log_rotation ( root );
    test_v130_dedup_and_three_mode_newest_wins_sync ( root );
    test_progress_detection ( root );
    test_progress_restore ( root );
    test_mixed_sync ( root );
    test_parallel_batch ( root );

    sv_remove_tree ( root );
    printf ( "RESULTS: %d passed, %d failed\n", g_pass, g_fail );
    return g_fail == 0 ? 0 : 1;
}
