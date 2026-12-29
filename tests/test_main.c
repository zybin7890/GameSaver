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

// clang-format off
#include <winsock2.h>
#include <ws2tcpip.h>
#include <bcrypt.h>
// clang-format on

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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

static void make_temp_root ( char* out, size_t cap )
{
    char tmp[ SV_MAX_PATH ] = "";
    GetTempPathA ( SV_MAX_PATH, tmp );
    snprintf ( out, cap, "%sSaveVaultTest_%lu", tmp, (unsigned long) GetTickCount () );
    sv_remove_tree ( out );
    sv_ensure_dir ( out );
}

static void test_util_and_dpapi ( void )
{
    printf ( "--- test_util_and_dpapi ---\n" );
    const char* secret = "SuperSecret_WebDAV_Pass_123!@#";
    char*       enc    = sv_dpapi_protect_str ( secret );
    CHECK ( enc != nullptr && strlen ( enc ) > 0, "DPAPI encrypt non-empty" );
    CHECK ( strstr ( enc, "SuperSecret" ) == nullptr, "DPAPI ciphertext hides plaintext" );
    char* dec = sv_dpapi_unprotect_str ( enc );
    CHECK ( dec != nullptr && strcmp ( dec, secret ) == 0, "DPAPI decrypt roundtrip" );
    free ( enc );
    free ( dec );

    uint8_t h[ 32 ];
    char    hex[ 65 ];
    sv_sha256_bytes ( "abc", 3, h );
    sv_bytes_to_hex ( h, 32, hex );
    CHECK (
        strcmp ( hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad" ) == 0,
        "SHA-256 known vector"
    );

    CHECK ( sv_glob_match_ci ( "save_*.dat", "SAVE_01.DAT" ), "Glob wildcard *" );
    CHECK ( sv_glob_match_ci ( "slot?.sav", "slot3.sav" ), "Glob wildcard ?" );
    CHECK ( !sv_glob_match_ci ( "slot?.sav", "slot10.sav" ), "Glob ? rejects 2 chars" );

    char gd_sec[ 128 ] = "", od_sec[ 128 ] = "";
    bool gd_rev =
        sv_obscure_reveal ( "eX8GpZTVx3vxMWVkuuBdDWmAUE6rGhTwVrvG9GhllYccSdj2-mvHVg", gd_sec, sizeof ( gd_sec ) );
    bool od_rev =
        sv_obscure_reveal ( "_JUdzh3LnKNqSPcf4Wu5fgMFIQOI8glZu_akYgR8yf6egowNBg-R", od_sec, sizeof ( od_sec ) );
    CHECK ( gd_rev && strlen ( gd_sec ) >= 16, "Builtin Google Drive Desktop OAuth secret reveals cleanly" );
    CHECK ( od_rev && strlen ( od_sec ) >= 16, "Builtin OneDrive Desktop OAuth secret reveals cleanly" );
    SecureZeroMemory ( gd_sec, sizeof ( gd_sec ) );
    SecureZeroMemory ( od_sec, sizeof ( od_sec ) );
}

static void test_game_sorting ( const char* root )
{
    SvDetectedGame a = {
        .entry             = { .zh_cn = "阿尔法" },
        .latest_mtime_ms   = 1,
        .latest_backup_str = "2026-11-02_09-00-00",
        .save_size         = UINT64_MAX
    };
    SvDetectedGame b = {
        .entry             = { .zh_cn = "北京" },
        .latest_mtime_ms   = 2,
        .latest_backup_str = "2026-11-01_09-00-00",
        .save_size         = 1
    };
    static const struct
    {
        SvSortMode mode;
        int        sign;
    } cases[] = {
        { SV_SORT_NAME_ASC, -1 },
        { SV_SORT_NAME_DESC, 1 },
        { SV_SORT_SAVE_TIME, 1 },
        { SV_SORT_SAVE_TIME_ASC, -1 },
        { SV_SORT_BACKUP_TIME, -1 },
        { SV_SORT_BACKUP_TIME_ASC, 1 },
        { SV_SORT_SIZE_DESC, -1 },
        { SV_SORT_SIZE_ASC, 1 },
    };
    bool order_ok = true, settings_ok = true;
    char path[ SV_MAX_PATH ];
    sv_path_join ( path, sizeof ( path ), root, "sort.json" );
    for ( size_t i = 0; i < sizeof ( cases ) / sizeof ( cases[ 0 ] ); ++i )
    {
        SvSortMode mode = cases[ i ].mode;
        int        cmp  = sv_compare_detected_games ( &a, &b, mode );
        int        rev  = sv_compare_detected_games ( &b, &a, mode );
        order_ok &=
            ( ( cmp > 0 ) - ( cmp < 0 ) == cases[ i ].sign ) && ( ( rev > 0 ) - ( rev < 0 ) == -cases[ i ].sign );
        SvConfig cfg;
        sv_config_defaults ( &cfg );
        cfg.sort_mode = mode;
        settings_ok &= sv_config_save ( &cfg, path ) && sv_config_load ( &cfg, path ) && cfg.sort_mode == mode;
    }
    CHECK ( order_ok, "Eight sort orders with Chinese Pinyin, timestamps and 64-bit size" );
    CHECK ( settings_ok, "Every sort choice persists through config reload" );
    a.latest_backup_str[ 0 ] = '\0';
    CHECK (
        sv_compare_detected_games ( &a, &b, SV_SORT_BACKUP_TIME ) > 0
            && sv_compare_detected_games ( &a, &b, SV_SORT_BACKUP_TIME_ASC ) > 0,
        "Unbacked games follow dated backups"
    );
}

static void test_config_roundtrip ( const char* root )
{
    printf ( "--- test_config_roundtrip ---\n" );
    char guide_path[ SV_MAX_PATH ];
    sv_path_join ( guide_path, sizeof ( guide_path ), root, "guide-profile.json" );
    SvConfig guide;
    CHECK ( sv_config_load ( &guide, guide_path ) && !guide.guide_seen
            && sv_config_load_strict ( &guide, guide_path ) && !guide.guide_seen,
            "A fresh profile keeps the welcome guide pending until dismissed" );
    guide.guide_seen = true;
    CHECK ( sv_config_save ( &guide, guide_path ) && sv_config_load ( &guide, guide_path ) && guide.guide_seen,
            "Completed guide stays dismissed on launch" );
    const char legacy[] = "{\"backup_dir\":\"C:/Games\",\"max_backups\":5}";
    CHECK ( sv_write_entire_file ( guide_path, legacy, sizeof ( legacy ) - 1 )
            && sv_config_load_strict ( &guide, guide_path ) && guide.guide_seen, "Upgrades skip the guide" );
    CHECK ( guide.confirm_delete_version, "Existing profiles require confirmation before deleting a backup" );
    guide.confirm_delete_version = false;
    CHECK ( sv_config_save ( &guide, guide_path ) && sv_config_load ( &guide, guide_path )
            && !guide.confirm_delete_version, "Delete confirmation opt-out persists" );
    guide.confirm_delete_version = true;
    CHECK ( sv_config_save ( &guide, guide_path ) && sv_config_load_strict ( &guide, guide_path )
            && guide.confirm_delete_version, "Delete confirmation can be re-enabled in Settings" );
    const char malformed[] = "{\"backup_dir\":\"C:/Games\",\"max_backups\":5,\"confirm_delete_version\":0}";
    CHECK ( sv_write_entire_file ( guide_path, malformed, sizeof ( malformed ) - 1 )
            && sv_config_load_strict ( &guide, guide_path ) && guide.confirm_delete_version,
            "Invalid delete preferences keep confirmation enabled" );
    char cfg_path[ SV_MAX_PATH ], exp_path[ SV_MAX_PATH ];
    sv_path_join ( cfg_path, sizeof ( cfg_path ), root, "cfg.json" );
    sv_path_join ( exp_path, sizeof ( exp_path ), root, "cfg_export.json" );

    SvConfig cfg;
    sv_config_defaults ( &cfg );
    CHECK ( cfg.confirm_delete_version, "Fresh profiles require confirmation before deleting a backup" );
    cfg.max_backups       = 128;
    cfg.sync_mode         = SV_SYNC_INCREMENTAL;
    cfg.view_mode         = SV_VIEW_LIST;
    cfg.sort_mode         = SV_SORT_BACKUP_TIME;
    cfg.restore_sort_mode = SV_RSORT_COUNT_ASC;
    cfg.restore_view_mode = SV_RVIEW_LARGE_GRID;
    cfg.close_to_tray     = true;
    cfg.hide_tray_icon    = true;
    cfg.webdav.enabled    = true;
    sv_strlcpy ( cfg.webdav.url, "https://dav.example.com/SaveVault", sizeof ( cfg.webdav.url ) );
    sv_strlcpy ( cfg.webdav.username, "tester", sizeof ( cfg.webdav.username ) );
    sv_strlcpy ( cfg.webdav.password, "wd_secret_xyz", sizeof ( cfg.webdav.password ) );
    cfg.rclone.enabled = true;
    sv_strlcpy ( cfg.rclone.remote, "gsm-webdav:GameSaver", sizeof ( cfg.rclone.remote ) );
    sv_strlcpy ( cfg.rclone.config_path, "C:\\FakeRclone\\rclone.conf", sizeof ( cfg.rclone.config_path ) );
    sv_strlcpy ( cfg.gdrive.refresh_token, "gd_rt_secret_999", sizeof ( cfg.gdrive.refresh_token ) );
    cfg.onedrive.use_local_sync = true;
    sv_strlcpy ( cfg.onedrive.local_sync_dir, "C:\\FakeOneDrive", sizeof ( cfg.onedrive.local_sync_dir ) );

    CHECK ( sv_config_save ( &cfg, cfg_path ), "Config save" );
    char* raw = nullptr;
    CHECK ( sv_read_entire_file ( cfg_path, &raw, nullptr ), "Read saved config" );
    CHECK ( strstr ( raw, "wd_secret_xyz" ) == nullptr, "Saved config does NOT store plaintext password" );
    CHECK ( strstr ( raw, "gd_rt_secret_999" ) == nullptr, "Saved config does NOT store plaintext refresh token" );
    free ( raw );

    SvConfig loaded;
    CHECK ( sv_config_load ( &loaded, cfg_path ), "Config load" );
    CHECK ( loaded.max_backups == 128, "max_backups=128 preserved" );
    CHECK ( loaded.sync_mode == SV_SYNC_INCREMENTAL, "sync_mode preserved" );
    {
        char modes_path[ SV_MAX_PATH ];
        sv_path_join ( modes_path, sizeof ( modes_path ), root, "download-only.json" );
        SvConfig download         = cfg, reopened;
        download.sync_mode        = SV_SYNC_DOWNLOAD_ONLY;
        download.scheduled_action = SV_SCHED_CLOUD_DOWNLOAD_ONLY;
        CHECK (
            sv_config_save ( &download, modes_path ) && sv_config_load ( &reopened, modes_path )
                && reopened.sync_mode == SV_SYNC_DOWNLOAD_ONLY
                && reopened.scheduled_action == SV_SCHED_CLOUD_DOWNLOAD_ONLY
                && sv_config_load_strict ( &reopened, modes_path ) && reopened.sync_mode == SV_SYNC_DOWNLOAD_ONLY,
            "Download-only remains read-only across UI and agent config reloads"
        );
    }
    CHECK ( loaded.view_mode == SV_VIEW_LIST, "view_mode preserved" );
    CHECK ( loaded.sort_mode == SV_SORT_BACKUP_TIME, "sort_mode preserved" );
    CHECK ( loaded.restore_sort_mode == SV_RSORT_COUNT_ASC, "restore_sort_mode=SV_RSORT_COUNT_ASC preserved" );
    CHECK ( loaded.restore_view_mode == SV_RVIEW_LARGE_GRID, "restore_view_mode=SV_RVIEW_LARGE_GRID preserved" );
    CHECK ( loaded.close_to_tray == true, "close_to_tray=true preserved" );
    CHECK ( loaded.hide_tray_icon == true, "hide_tray_icon=true preserved" );
    CHECK (
        loaded.onedrive.use_local_sync && strcmp ( loaded.onedrive.local_sync_dir, "C:\\FakeOneDrive" ) == 0,
        "use_local_sync & local_sync_dir preserved"
    );
    CHECK ( strcmp ( loaded.webdav.password, "wd_secret_xyz" ) == 0, "WebDAV password decrypted" );
    CHECK (
        loaded.rclone.enabled && strcmp ( loaded.rclone.remote, "gsm-webdav:GameSaver" ) == 0
            && strcmp ( loaded.rclone.config_path, "C:\\FakeRclone\\rclone.conf" ) == 0,
        "rclone config roundtrip preserved"
    );
    CHECK ( strcmp ( loaded.gdrive.refresh_token, "gd_rt_secret_999" ) == 0, "GDrive token decrypted" );

    char disp_time[ 32 ] = "";
    sv_format_version_display ( "2026-12-01_18-30-05", disp_time, sizeof ( disp_time ) );
    CHECK ( strcmp ( disp_time, "2026-12-01 18:30:05" ) == 0, "Backup version timestamp formats cleanly" );

    // Google OAuth JSON import test
    char oauth_json[ SV_MAX_PATH ];
    sv_path_join ( oauth_json, sizeof ( oauth_json ), root, "client_secret.json" );
    const char* gj =
        "{\"installed\":{\"client_id\":\"cid-123.apps.googleusercontent.com\",\"client_secret\":\"sec-456\"}}";
    sv_write_entire_file ( oauth_json, gj, strlen ( gj ) );
    SvOAuthCloudConfig gd_cfg = loaded.gdrive;
    gd_cfg.enabled            = true;
    gd_cfg.expires_at_unix    = 12345;
    sv_strlcpy ( gd_cfg.account_email, "previous@example.com", sizeof ( gd_cfg.account_email ) );
    sv_strlcpy ( gd_cfg.access_token, "old-access", sizeof ( gd_cfg.access_token ) );
    char gerr[ 128 ] = "";
    CHECK (
        sv_gdrive_import_oauth_json ( oauth_json, &gd_cfg, gerr, sizeof ( gerr ) )
            && strcmp ( gd_cfg.client_id, "cid-123.apps.googleusercontent.com" ) == 0
            && strcmp ( gd_cfg.client_secret, "sec-456" ) == 0 && gd_cfg.force_api_mode && !gd_cfg.use_local_sync,
        "Google OAuth JSON import extracts credentials and sets force_api_mode=true, use_local_sync=false"
    );
    CHECK (
        !gd_cfg.enabled && !gd_cfg.access_token[ 0 ] && !gd_cfg.refresh_token[ 0 ] && !gd_cfg.account_email[ 0 ]
            && gd_cfg.expires_at_unix == 0,
        "Changing Google client never carries over the previous account or tokens"
    );
    const char* incomplete = "{\"installed\":{\"client_id\":\"incomplete\"}}";
    sv_write_entire_file ( oauth_json, incomplete, strlen ( incomplete ) );
    CHECK (
        !sv_gdrive_import_oauth_json ( oauth_json, &gd_cfg, gerr, sizeof ( gerr ) )
            && strcmp ( gd_cfg.client_id, "cid-123.apps.googleusercontent.com" ) == 0
            && strcmp ( gd_cfg.client_secret, "sec-456" ) == 0,
        "Incomplete Google credentials leave the previous client intact"
    );
    SvConfig persisted;
    CHECK (
        sv_config_load ( &persisted, cfg_path ) && strcmp ( persisted.gdrive.refresh_token, "gd_rt_secret_999" ) == 0,
        "Preparing Google credentials does not replace the saved grant"
    );
    persisted.gdrive = gd_cfg;
    sv_strlcpy ( persisted.gdrive.refresh_token, "new-refresh", sizeof ( persisted.gdrive.refresh_token ) );
    raw = nullptr;
    CHECK (
        sv_config_save ( &persisted, cfg_path ) && sv_read_entire_file ( cfg_path, &raw, nullptr )
            && strstr ( raw, "client_secret_dpapi" ) && !strstr ( raw, "sec-456" ) && !strstr ( raw, "new-refresh" ),
        "New Google grant is persisted using DPAPI without plaintext credentials"
    );
    free ( raw );
    CHECK (
        sv_config_load ( &persisted, cfg_path ) && strcmp ( persisted.gdrive.client_secret, "sec-456" ) == 0
            && strcmp ( persisted.gdrive.refresh_token, "new-refresh" ) == 0
            && strcmp ( persisted.gdrive.client_id, gd_cfg.client_id ) == 0,
        "Google desktop client and its refresh token survive restart together"
    );

    // Preserve Web OAuth mode when refresh_token is present and !use_local_sync
    SvConfig oauth_cfg;
    sv_config_defaults ( &oauth_cfg );
    sv_strlcpy ( oauth_cfg.gdrive.refresh_token, "rt_gd_test", sizeof ( oauth_cfg.gdrive.refresh_token ) );
    oauth_cfg.gdrive.use_local_sync = false;
    oauth_cfg.gdrive.force_api_mode = false;
    sv_strlcpy ( oauth_cfg.onedrive.refresh_token, "rt_od_test", sizeof ( oauth_cfg.onedrive.refresh_token ) );
    oauth_cfg.onedrive.use_local_sync = false;
    oauth_cfg.onedrive.force_api_mode = false;
    sv_cloud_auto_resolve_modes ( &oauth_cfg );
    CHECK (
        !oauth_cfg.gdrive.use_local_sync && oauth_cfg.gdrive.force_api_mode && !oauth_cfg.onedrive.use_local_sync
            && oauth_cfg.onedrive.force_api_mode,
        "sv_cloud_auto_resolve_modes preserves Web OAuth API mode when refresh_token present"
    );

    CHECK ( sv_config_export ( &loaded, exp_path, false ), "Config export without secrets" );
    CHECK ( sv_read_entire_file ( exp_path, &raw, nullptr ), "Read exported config" );
    CHECK ( strstr ( raw, "wd_secret_xyz" ) == nullptr, "Exported sanitized config hides secrets" );
    free ( raw );

    // Verify new defaults & concurrency clamping + /game_saver normalization
    SvConfig def_cfg;
    sv_config_defaults ( &def_cfg );
    CHECK ( !def_cfg.redundant_cloud_backup, "redundant_cloud_backup defaults to false" );
    CHECK (
        def_cfg.auto_backup_enabled && def_cfg.auto_backup_mode == SV_AUTO_BACKUP_IMMEDIATE && def_cfg.monitor_enabled
            && !def_cfg.scheduled_sync_enabled,
        "Auto backup defaults to enabled IMMEDIATE mode"
    );
    CHECK ( def_cfg.restore_sort_mode == SV_RSORT_BACKUP_NEW, "restore_sort_mode defaults to SV_RSORT_BACKUP_NEW" );
    CHECK ( def_cfg.restore_view_mode == SV_RVIEW_LIST, "restore_view_mode defaults to SV_RVIEW_LIST" );
    CHECK ( !def_cfg.close_to_tray, "close_to_tray defaults to false" );
    CHECK ( !def_cfg.hide_tray_icon, "hide_tray_icon defaults to false" );
    CHECK (
        def_cfg.local_backup_concurrency == 12 && def_cfg.cloud_upload_concurrency == 12
            && def_cfg.cloud_download_concurrency == 12,
        "Concurrency defaults are 12"
    );
    CHECK (
        strcmp ( def_cfg.onedrive.remote_folder, "game_saver" ) == 0
            && strcmp ( def_cfg.gdrive.remote_folder, "game_saver" ) == 0,
        "Default remote_folder is game_saver"
    );

    char clamp_path[ SV_MAX_PATH ];
    sv_path_join ( clamp_path, sizeof ( clamp_path ), root, "clamp_cfg.json" );
    const char* raw_clamp = "{\"redundant_cloud_backup\":true,"
                            "\"local_backup_concurrency\":0,"
                            "\"cloud_upload_concurrency\":99,"
                            "\"cloud_download_concurrency\":6,"
                            "\"onedrive\":{\"enabled\":false,\"remote_folder\":\"SaveVault\"},"
                            "\"gdrive\":{\"enabled\":true,\"remote_folder\":\"/custom_saves/\"}}";
    sv_write_entire_file ( clamp_path, raw_clamp, strlen ( raw_clamp ) );
    SvConfig clamped;
    CHECK ( sv_config_load ( &clamped, clamp_path ), "Load clamping test config" );
    CHECK ( clamped.redundant_cloud_backup == true, "redundant_cloud_backup=true loaded" );
    CHECK ( clamped.local_backup_concurrency == 1, "local_backup_concurrency clamped min to 1" );
    CHECK ( clamped.cloud_upload_concurrency == 32, "cloud_upload_concurrency clamped max to 32" );
    CHECK ( clamped.cloud_download_concurrency == 6, "cloud_download_concurrency=6 preserved" );
    CHECK (
        strcmp ( clamped.onedrive.remote_folder, "game_saver" ) == 0,
        "Legacy unconfigured SaveVault normalized to game_saver"
    );
    CHECK (
        strcmp ( clamped.gdrive.remote_folder, "custom_saves" ) == 0,
        "Configured custom remote_folder slashes trimmed"
    );

    // Out-of-range restore_sort_mode and restore_view_mode fall back to defaults
    const char* raw_rsort_low  = "{\"restore_sort_mode\":-1,\"restore_view_mode\":-1}";
    const char* raw_rsort_high = "{\"restore_sort_mode\":99,\"restore_view_mode\":99}";
    SvConfig    rsort_low, rsort_high;
    sv_write_entire_file ( clamp_path, raw_rsort_low, strlen ( raw_rsort_low ) );
    CHECK (
        sv_config_load ( &rsort_low, clamp_path ) && rsort_low.restore_sort_mode == SV_RSORT_BACKUP_NEW
            && rsort_low.restore_view_mode == SV_RVIEW_LIST,
        "Negative restore_sort_mode/restore_view_mode fall back to defaults"
    );
    sv_write_entire_file ( clamp_path, raw_rsort_high, strlen ( raw_rsort_high ) );
    CHECK (
        sv_config_load ( &rsort_high, clamp_path ) && rsort_high.restore_sort_mode == SV_RSORT_BACKUP_NEW
            && rsort_high.restore_view_mode == SV_RVIEW_LIST,
        "Out-of-range high restore_sort_mode/restore_view_mode fall back to defaults"
    );

    // Mutually exclusive auto_backup_enabled / auto_backup_mode round-trip
    SvConfig ab_cfg, ab_loaded;
    sv_config_defaults ( &ab_cfg );
    ab_cfg.auto_backup_enabled = true;
    ab_cfg.auto_backup_mode    = SV_AUTO_BACKUP_SCHEDULED;
    CHECK (
        sv_config_save ( &ab_cfg, clamp_path ) && sv_config_load ( &ab_loaded, clamp_path )
            && ab_loaded.auto_backup_enabled && ab_loaded.auto_backup_mode == SV_AUTO_BACKUP_SCHEDULED
            && !ab_loaded.monitor_enabled && ab_loaded.scheduled_sync_enabled,
        "SV_AUTO_BACKUP_SCHEDULED sets monitor_enabled=false, scheduled_sync_enabled=true"
    );
    ab_cfg.auto_backup_enabled    = false;
    ab_cfg.auto_backup_mode       = SV_AUTO_BACKUP_SCHEDULED;
    ab_cfg.auto_sync_after_backup = false;
    CHECK (
        sv_config_save ( &ab_cfg, clamp_path ) && sv_config_load ( &ab_loaded, clamp_path )
            && !ab_loaded.auto_backup_enabled && ab_loaded.auto_backup_mode == SV_AUTO_BACKUP_SCHEDULED
            && !ab_loaded.monitor_enabled && !ab_loaded.scheduled_sync_enabled && !ab_loaded.auto_sync_after_backup,
        "Disabled SV_AUTO_BACKUP_SCHEDULED and auto_sync_after_backup=false persist cleanly"
    );

    // Strict config load & unreadable/locked/corrupt config protection (never overwrite existing file!)
    {
        char missing_cfg[ SV_MAX_PATH ], corrupt_cfg[ SV_MAX_PATH ], locked_cfg[ SV_MAX_PATH ];
        sv_path_join ( missing_cfg, sizeof ( missing_cfg ), root, "nonexistent_cfg.json" );
        sv_path_join ( corrupt_cfg, sizeof ( corrupt_cfg ), root, "corrupt_cfg.json" );
        sv_path_join ( locked_cfg, sizeof ( locked_cfg ), root, "locked_cfg.json" );
        SvConfig probe_cfg;
        CHECK (
            !sv_config_load_strict ( &probe_cfg, missing_cfg ) && !sv_file_exists ( missing_cfg ),
            "sv_config_load_strict rejects missing config without writing defaults"
        );
        sv_write_entire_file ( corrupt_cfg, "{broken_json", 12 );
        CHECK (
            !sv_config_load_strict ( &probe_cfg, corrupt_cfg ) && !sv_config_load ( &probe_cfg, corrupt_cfg ),
            "Corrupt JSON fails both sv_config_load_strict and sv_config_load"
        );
        sv_write_entire_file ( corrupt_cfg, "{}", 2 );
        CHECK (
            !sv_config_load_strict ( &probe_cfg, corrupt_cfg ),
            "sv_config_load_strict rejects empty {} missing explicit backup_dir and max_backups"
        );
        sv_write_entire_file ( corrupt_cfg, "{\"backup_dir\":\"C:\\\\Backups\",\"max_backups\":0}", 44 );
        CHECK (
            !sv_config_load_strict ( &probe_cfg, corrupt_cfg ),
            "sv_config_load_strict rejects non-positive max_backups"
        );
        const char* precious = "{\"backup_dir\":\"C:\\\\PreciousBackups\",\"max_backups\":42}";
        sv_write_entire_file ( locked_cfg, precious, strlen ( precious ) );
        wchar_t* wlocked = sv_utf8_to_wide ( locked_cfg );
        HANDLE   hlock   = wlocked ? CreateFileW (
                                         wlocked,
                                         GENERIC_READ | GENERIC_WRITE,
                                         0,
                                         nullptr,
                                         OPEN_EXISTING,
                                         FILE_ATTRIBUTE_NORMAL,
                                         nullptr
                                     )
                                   : INVALID_HANDLE_VALUE;
        free ( wlocked );
        CHECK ( hlock != INVALID_HANDLE_VALUE, "Exclusively lock config file for unreadable test" );
        if ( hlock != INVALID_HANDLE_VALUE )
        {
            CHECK (
                !sv_config_load_strict ( &probe_cfg, locked_cfg ) && !sv_config_load ( &probe_cfg, locked_cfg ),
                "Exclusively locked config fails load instead of silently returning defaults"
            );
            CloseHandle ( hlock );
        }
        CHECK (
            sv_config_load_strict ( &probe_cfg, locked_cfg ) && probe_cfg.max_backups == 42,
            "Locked config file contents (max_backups=42) remain intact after failed load"
        );

        // Also test gs.exe --prune-now exit code on corrupt/locked config
        char exe_dir[ SV_MAX_PATH ], agent_exe[ SV_MAX_PATH ], bad_appdata[ SV_MAX_PATH ], bad_cfg_file[ SV_MAX_PATH ];
        sv_get_exe_dir ( exe_dir, sizeof ( exe_dir ) );
        sv_path_join ( agent_exe, sizeof ( agent_exe ), exe_dir, "gs.exe" );
        if ( sv_file_exists ( agent_exe ) )
        {
            sv_path_join ( bad_appdata, sizeof ( bad_appdata ), root, "PruneNowStrictAppData" );
            sv_ensure_dir ( bad_appdata );
            sv_path_join ( bad_cfg_file, sizeof ( bad_cfg_file ), bad_appdata, "config.json" );
            sv_write_entire_file ( bad_cfg_file, "{corrupt_for_prune", 18 );
            char prev_appdata[ SV_MAX_PATH ] = "";
            GetEnvironmentVariableA ( "GAMESAVER_APPDATA_DIR", prev_appdata, sizeof ( prev_appdata ) );
            SetEnvironmentVariableA ( "GAMESAVER_APPDATA_DIR", bad_appdata );

            wchar_t* wagent = sv_utf8_to_wide ( agent_exe );
            wchar_t  pcmd[ SV_MAX_PATH + 32 ];
            _snwprintf ( pcmd, SV_MAX_PATH + 32, L"\"%ls\" --prune-now", wagent );
            STARTUPINFOW        psi = { .cb = sizeof ( psi ), .dwFlags = STARTF_USESHOWWINDOW, .wShowWindow = SW_HIDE };
            PROCESS_INFORMATION ppi = { 0 };
            DWORD               pcode = 0;
            if ( wagent
                 && CreateProcessW (
                     nullptr,
                     pcmd,
                     nullptr,
                     nullptr,
                     FALSE,
                     CREATE_NO_WINDOW,
                     nullptr,
                     nullptr,
                     &psi,
                     &ppi
                 ) )
            {
                WaitForSingleObject ( ppi.hProcess, 10000 );
                GetExitCodeProcess ( ppi.hProcess, &pcode );
                CloseHandle ( ppi.hThread );
                CloseHandle ( ppi.hProcess );
            }
            free ( wagent );
            SetEnvironmentVariableA ( "GAMESAVER_APPDATA_DIR", prev_appdata[ 0 ] ? prev_appdata : nullptr );
            char* still_raw = nullptr;
            bool  preserved = sv_read_entire_file ( bad_cfg_file, &still_raw, nullptr )
                           && strcmp ( still_raw, "{corrupt_for_prune" ) == 0;
            free ( still_raw );
            CHECK (
                pcode != 0 && preserved,
                "gs.exe --prune-now aborts with non-zero exit code on invalid config without overwriting it"
            );
        }
    }
}

static void test_placeholders_glob_and_reg ( const char* root )
{
    printf ( "--- test_placeholders_glob_and_reg ---\n" );
    char game_dir[ SV_MAX_PATH ], save_dir[ SV_MAX_PATH ], f1[ SV_MAX_PATH ], f2[ SV_MAX_PATH ];
    sv_path_join ( game_dir, sizeof ( game_dir ), root, "FakeGame" );
    sv_path_join ( save_dir, sizeof ( save_dir ), game_dir, "Saves\\slot1" );
    sv_ensure_dir ( save_dir );
    sv_path_join ( f1, sizeof ( f1 ), save_dir, "profile_01.sav" );
    sv_path_join ( f2, sizeof ( f2 ), save_dir, "other.tmp" );
    sv_write_entire_file ( f1, "SAVE_DATA_V1", 12 );
    sv_write_entire_file ( f2, "TMP", 3 );

    SvLauncherInfo li;
    sv_launcher_init ( &li );
    sv_strlcpy ( li.steam_account_id, "12345678", sizeof ( li.steam_account_id ) );

    SvResolvedPath* paths = nullptr;
    size_t          cnt   = 0;
    sv_resolve_template_paths ( "{{p|game}}\\Saves\\**\\profile_*.sav", false, game_dir, &li, false, &paths, &cnt );
    CHECK ( cnt == 1, "Glob ** and * resolved exactly 1 file" );
    if ( cnt == 1 )
    {
        CHECK ( paths[ 0 ].type == SV_PATH_FILE, "Resolved type is FILE" );
        CHECK ( paths[ 0 ].size_bytes == 12, "Resolved size is 12 bytes" );
        CHECK (
            sv_strcasestr ( paths[ 0 ].final_template, "{{p|game}}\\Saves\\slot1\\profile_01.sav" ) != nullptr,
            "Final template reconstructs {{p|game}} without wildcards"
        );
    }
    free ( paths );

    // Registry create, detect, backup size
    HKEY hk = nullptr;
    if ( RegCreateKeyExW (
             HKEY_CURRENT_USER,
             L"Software\\SaveVaultUnitTest",
             0,
             nullptr,
             0,
             KEY_WRITE,
             nullptr,
             &hk,
             nullptr
         )
         == ERROR_SUCCESS )
    {
        const wchar_t* val = L"HelloRegSave";
        RegSetValueExW (
            hk,
            L"SlotName",
            0,
            REG_SZ,
            (const BYTE*) val,
            (DWORD) ( ( wcslen ( val ) + 1 ) * sizeof ( wchar_t ) )
        );
        RegCloseKey ( hk );
    }
    sv_resolve_template_paths ( "{{p|hkcu}}\\Software\\SaveVaultUnitTest", true, "", &li, false, &paths, &cnt );
    CHECK ( cnt == 1 && paths[ 0 ].type == SV_PATH_REG && paths[ 0 ].size_bytes > 0, "Registry save detected & sized" );
    free ( paths );
    RegDeleteTreeW ( HKEY_CURRENT_USER, L"Software\\SaveVaultUnitTest" );
    sv_launcher_free ( &li );
}

static void test_backup_restore_pin_export ( const char* root )
{
    printf ( "--- test_backup_restore_pin_export ---\n" );
    char game_dir[ SV_MAX_PATH ], save_dir[ SV_MAX_PATH ], save_file[ SV_MAX_PATH ];
    sv_path_join ( game_dir, sizeof ( game_dir ), root, "GameInst" );
    sv_path_join ( save_dir, sizeof ( save_dir ), game_dir, "SaveData" );
    sv_ensure_dir ( save_dir );
    sv_path_join ( save_file, sizeof ( save_file ), save_dir, "hero.sav" );
    sv_write_entire_file ( save_file, "LEVEL_10_GOLD_500", 17 );

    SvConfig cfg;
    sv_config_defaults ( &cfg );
    sv_path_join ( cfg.backup_dir, sizeof ( cfg.backup_dir ), root, "Backups" );
    cfg.max_backups = 2;

    SvLauncherInfo li;
    sv_launcher_init ( &li );
    sv_strlist_push ( &li.install_roots, root );

    SvDetectedGame dg = { 0 };
    sv_strlcpy ( dg.entry.id, "custom_hero_1", sizeof ( dg.entry.id ) );
    sv_strlcpy ( dg.entry.title, "Hero Test", sizeof ( dg.entry.title ) );
    sv_strlcpy ( dg.entry.install_folder, "GameInst", sizeof ( dg.entry.install_folder ) );
    sv_strlcpy ( dg.entry.install_path, game_dir, sizeof ( dg.entry.install_path ) );
    dg.paths      = (SvResolvedPath*) calloc ( 1, sizeof ( SvResolvedPath ) );
    dg.path_count = 1;
    sv_strlcpy ( dg.paths[ 0 ].template_str, "{{p|game}}\\SaveData", sizeof ( dg.paths[ 0 ].template_str ) );
    sv_strlcpy ( dg.paths[ 0 ].final_template, "{{p|game}}\\SaveData", sizeof ( dg.paths[ 0 ].final_template ) );
    sv_strlcpy ( dg.paths[ 0 ].resolved, save_dir, sizeof ( dg.paths[ 0 ].resolved ) );
    dg.paths[ 0 ].type = SV_PATH_DIR;

    char v1[ 32 ] = "", v2[ 32 ] = "", v3[ 32 ] = "", err[ 256 ] = "";
    CHECK ( sv_backup_game ( &cfg, &dg, v1, sizeof ( v1 ), err, sizeof ( err ) ) == SV_OK, "Backup v1" );
    Sleep ( 50 );
    sv_write_entire_file ( save_file, "LEVEL_20", 8 );
    CHECK ( sv_backup_game ( &cfg, &dg, v2, sizeof ( v2 ), err, sizeof ( err ) ) == SV_OK, "Backup v2" );

    SvBackupGameGroup* groups = nullptr;
    size_t             gcnt   = 0;
    CHECK (
        sv_list_backups ( &cfg, &groups, &gcnt ) && gcnt == 1 && groups[ 0 ].version_count == 2,
        "Listed 2 backup versions"
    );
    // Pin v1 (which is versions[1] since newest-first)
    for ( size_t j = 0; j < groups[ 0 ].version_count; ++j )
    {
        if ( strcmp ( groups[ 0 ].versions[ j ].version_id, v1 ) == 0 )
        {
            CHECK ( sv_set_backup_pin ( &groups[ 0 ].versions[ j ], true ), "Pin v1" );
        }
    }
    sv_backup_groups_free ( groups, gcnt );

    // Backup v3 & v4 -> max_backups=2 non-permanent, plus 1 pinned -> total 3 versions must remain, v1 MUST survive!
    // Content must change between backups: dedup skips identical fingerprints.
    Sleep ( 50 );
    sv_write_entire_file ( save_file, "LEVEL_30_SILVER", 15 );
    CHECK ( sv_backup_game ( &cfg, &dg, v3, sizeof ( v3 ), err, sizeof ( err ) ) == SV_OK, "Backup v3" );
    Sleep ( 50 );
    sv_write_entire_file ( save_file, "LEVEL_40_BRONZE", 15 );
    char v4[ 32 ] = "";
    CHECK ( sv_backup_game ( &cfg, &dg, v4, sizeof ( v4 ), err, sizeof ( err ) ) == SV_OK, "Backup v4" );

    CHECK (
        sv_list_backups ( &cfg, &groups, &gcnt ) && gcnt == 1 && groups[ 0 ].version_count == 3,
        "Rolling prune keeps 2 unpinned + 1 pinned = 3 versions"
    );
    bool                   v1_survived = false;
    const SvBackupVersion* v1_ptr      = nullptr;
    for ( size_t j = 0; j < groups[ 0 ].version_count; ++j )
    {
        if ( strcmp ( groups[ 0 ].versions[ j ].version_id, v1 ) == 0 )
        {
            v1_survived = true;
            v1_ptr      = &groups[ 0 ].versions[ j ];
        }
    }
    CHECK ( v1_survived, "Pinned backup v1 survived rolling rotation" );

    // Test sv_restore_check_conflict & restore v1
    sv_write_entire_file ( save_file, "NEWER_LOCAL_SAVE", 16 );
    Sleep ( 50 );
    // Force local save mtime into future (> 60s) to verify conflict detection
    wchar_t* wsf = sv_utf8_to_wide ( save_file );
    if ( wsf )
    {
        HANDLE hsf = CreateFileW (
            wsf,
            FILE_WRITE_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr,
            OPEN_EXISTING,
            0,
            nullptr
        );
        if ( hsf != INVALID_HANDLE_VALUE )
        {
            FILETIME ft;
            GetSystemTimeAsFileTime ( &ft );
            ULARGE_INTEGER uli = { .LowPart = ft.dwLowDateTime, .HighPart = ft.dwHighDateTime };
            uli.QuadPart += 120ULL * 10000000ULL;
            ft.dwLowDateTime  = uli.LowPart;
            ft.dwHighDateTime = uli.HighPart;
            SetFileTime ( hsf, nullptr, nullptr, &ft );
            CloseHandle ( hsf );
        }
        free ( wsf );
    }
    CHECK ( sv_restore_check_conflict ( &cfg, &li, v1_ptr ), "Conflict detected when local save is newer" );

    // Delete local save and restore v1
    sv_remove_tree ( save_dir );
    CHECK ( !sv_restore_check_conflict ( &cfg, &li, v1_ptr ), "No conflict when local save missing" );
    bool conflict = false;
    CHECK (
        sv_restore_game ( &cfg, &li, v1_ptr, false, &conflict, err, sizeof ( err ) ) == SV_OK,
        "Restore v1 succeeded"
    );
    char*  restored = nullptr;
    size_t rlen     = 0;
    CHECK (
        sv_read_entire_file ( save_file, &restored, &rlen ) && rlen == 17
            && memcmp ( restored, "LEVEL_10_GOLD_500", 17 ) == 0,
        "Restored file content matches v1 byte-for-byte"
    );
    free ( restored );

    // Export .svb archive, wipe backups, import .svb
    char svb_path[ SV_MAX_PATH ];
    sv_path_join ( svb_path, sizeof ( svb_path ), root, "export.svb" );
    CHECK (
        sv_export_archive ( &cfg, nullptr, 0, 2, true, false, svb_path, err, sizeof ( err ) ) == SV_OK,
        "Export .svb archive"
    );
    sv_backup_groups_free ( groups, gcnt );
    sv_remove_tree ( cfg.backup_dir );
    int imp_vers = 0;
    CHECK (
        sv_import_archive ( &cfg, svb_path, false, &imp_vers, err, sizeof ( err ) ) == SV_OK && imp_vers == 3,
        "Import .svb archive restored all 3 versions"
    );

    CHECK (
        sv_list_backups ( &cfg, &groups, &gcnt ) && gcnt == 1 && groups[ 0 ].version_count == 3,
        "Imported backups listed accurately"
    );

    // Standalone .zip export with Chinese UTF-8 filename (both version & live game)
    char ver_zip[ SV_MAX_PATH ], live_zip[ SV_MAX_PATH ];
    sv_path_join ( ver_zip, sizeof ( ver_zip ), root, "版本导出_测试.zip" );
    sv_path_join ( live_zip, sizeof ( live_zip ), root, "实时存档_测试.zip" );
    CHECK (
        sv_export_version_zip ( &groups[ 0 ].versions[ 0 ], ver_zip, err, sizeof ( err ) ) == SV_OK
            && sv_file_exists ( ver_zip ),
        "sv_export_version_zip creates UTF-8 .zip archive"
    );
    CHECK (
        sv_export_live_game_zip ( &cfg, &dg, live_zip, err, sizeof ( err ) ) == SV_OK && sv_file_exists ( live_zip ),
        "sv_export_live_game_zip creates UTF-8 .zip archive"
    );

    sv_backup_groups_free ( groups, gcnt );
    sv_remove_tree ( cfg.backup_dir );
    imp_vers = 0;
    CHECK (
        sv_import_archive ( &cfg, live_zip, false, &imp_vers, err, sizeof ( err ) ) == SV_OK && imp_vers == 1,
        "Live game .zip archive re-imports cleanly"
    );
    CHECK (
        sv_list_backups ( &cfg, &groups, &gcnt ) && gcnt == 1 && groups[ 0 ].version_count == 1,
        "Re-imported live .zip version is listable"
    );
    sv_backup_groups_free ( groups, gcnt );
    free ( dg.paths );
    sv_launcher_free ( &li );
}

static void test_backup_dedup_skips_unchanged ( const char* root )
{
    printf ( "--- test_backup_dedup_skips_unchanged ---\n" );
    char game_dir[ SV_MAX_PATH ], save_dir[ SV_MAX_PATH ], save_file[ SV_MAX_PATH ];
    sv_path_join ( game_dir, sizeof ( game_dir ), root, "DedupGame" );
    sv_path_join ( save_dir, sizeof ( save_dir ), game_dir, "Saves" );
    sv_ensure_dir ( save_dir );
    sv_path_join ( save_file, sizeof ( save_file ), save_dir, "slot.dat" );
    sv_write_entire_file ( save_file, "DEDUP_PAYLOAD_V1", 16 );

    SvConfig cfg;
    sv_config_defaults ( &cfg );
    sv_path_join ( cfg.backup_dir, sizeof ( cfg.backup_dir ), root, "DedupBackups" );
    cfg.max_backups = 10;

    SvDetectedGame dg = { 0 };
    sv_strlcpy ( dg.entry.id, "custom_dedup_1", sizeof ( dg.entry.id ) );
    sv_strlcpy ( dg.entry.title, "Dedup Test", sizeof ( dg.entry.title ) );
    sv_strlcpy ( dg.entry.install_folder, "DedupGame", sizeof ( dg.entry.install_folder ) );
    sv_strlcpy ( dg.entry.install_path, game_dir, sizeof ( dg.entry.install_path ) );
    dg.paths      = (SvResolvedPath*) calloc ( 1, sizeof ( SvResolvedPath ) );
    dg.path_count = 1;
    sv_strlcpy ( dg.paths[ 0 ].template_str, "Saves", sizeof ( dg.paths[ 0 ].template_str ) );
    sv_strlcpy ( dg.paths[ 0 ].final_template, "Saves", sizeof ( dg.paths[ 0 ].final_template ) );
    sv_strlcpy ( dg.paths[ 0 ].resolved, save_dir, sizeof ( dg.paths[ 0 ].resolved ) );
    dg.paths[ 0 ].type = SV_PATH_DIR;

    char v1[ 32 ] = "", err[ 256 ] = "";
    CHECK (
        sv_backup_game ( &cfg, &dg, v1, sizeof ( v1 ), err, sizeof ( err ) ) == SV_OK && v1[ 0 ],
        "First backup creates version"
    );

    // Unchanged content: second backup must be skipped and report the same version id.
    char v2[ 32 ] = "";
    CHECK (
        sv_backup_game ( &cfg, &dg, v2, sizeof ( v2 ), err, sizeof ( err ) ) == SV_OK,
        "Unchanged backup returns SV_OK"
    );
    CHECK ( strcmp ( v1, v2 ) == 0, "Unchanged backup returns latest version id" );

    SvBackupGameGroup* groups = nullptr;
    size_t             gcnt   = 0;
    CHECK (
        sv_list_backups ( &cfg, &groups, &gcnt ) && gcnt == 1 && groups[ 0 ].version_count == 1,
        "No duplicate version created for unchanged content"
    );
    if ( gcnt == 1 && groups[ 0 ].version_count == 1 )
    {
        CHECK (
            groups[ 0 ].versions[ 0 ].source_fingerprint[ 0 ] != '\0',
            "backup_info.json carries source_fingerprint"
        );
    }
    sv_backup_groups_free ( groups, gcnt );

    // Changed content: new version created.
    Sleep ( 50 );
    sv_write_entire_file ( save_file, "DEDUP_PAYLOAD_V2", 16 );
    char v3[ 32 ] = "";
    CHECK (
        sv_backup_game ( &cfg, &dg, v3, sizeof ( v3 ), err, sizeof ( err ) ) == SV_OK && strcmp ( v3, v1 ) != 0,
        "Changed content creates a new version"
    );
    CHECK (
        sv_list_backups ( &cfg, &groups, &gcnt ) && gcnt == 1 && groups[ 0 ].version_count == 2,
        "Two versions after content change"
    );
    sv_backup_groups_free ( groups, gcnt );

    // Legacy backup_info.json without source_fingerprint must fall back to a normal backup.
    char info_path[ SV_MAX_PATH ];
    char gpath[ SV_MAX_PATH ], vpath[ SV_MAX_PATH ];
    sv_path_join ( gpath, sizeof ( gpath ), cfg.backup_dir, "custom_dedup_1" );
    sv_path_join ( vpath, sizeof ( vpath ), gpath, v3 );
    sv_path_join ( info_path, sizeof ( info_path ), vpath, "backup_info.json" );
    char* raw = nullptr;
    CHECK ( sv_read_entire_file ( info_path, &raw, nullptr ), "Read backup_info.json" );
    char* hit = strstr ( raw, "\"source_fingerprint\"" );
    if ( hit )
    {
        char* q1 = strchr ( hit + strlen ( "\"source_fingerprint\"" ), '"' );
        if ( q1 )
        {
            char* q2 = strchr ( q1 + 1, '"' );
            if ( q2 && q2 > q1 )
            {
                memmove ( q1 + 1, q2, strlen ( q2 ) + 1 ); // empty the value, JSON stays valid
                sv_write_entire_file ( info_path, raw, strlen ( raw ) );
            }
        }
    }
    free ( raw );
    char v4[ 32 ] = "";
    CHECK (
        sv_backup_game ( &cfg, &dg, v4, sizeof ( v4 ), err, sizeof ( err ) ) == SV_OK && v4[ 0 ]
            && strcmp ( v4, v3 ) != 0,
        "Legacy backup without fingerprint backs up normally"
    );
    CHECK (
        sv_list_backups ( &cfg, &groups, &gcnt ) && gcnt == 1 && groups[ 0 ].version_count == 3,
        "Legacy fallback created third version"
    );
    sv_backup_groups_free ( groups, gcnt );

    sv_remove_tree ( cfg.backup_dir );
    free ( dg.paths );
}

static void test_manifest_yaml_parser ( const char* root )
{
    printf ( "--- test_manifest_yaml_parser ---\n" );
    const char* sample_yaml = "---\n"
                              "\"Test Quest RPG\":\n"
                              "  files:\n"
                              "    \"<winAppData>/TestQuest/Saves\":\n"
                              "      tags:\n"
                              "        - save\n"
                              "      when:\n"
                              "        - os: windows\n"
                              "    \"<xdgData>/TestQuest\":\n"
                              "      when:\n"
                              "        - os: linux\n"
                              "  installDir:\n"
                              "    TestQuest: {}\n"
                              "  launch:\n"
                              "    \"<base>/TestQuest.exe\":\n"
                              "      - when:\n"
                              "          - os: windows\n"
                              "  registry:\n"
                              "    HKEY_CURRENT_USER/SOFTWARE/TestQuest:\n"
                              "      tags:\n"
                              "        - save\n"
                              "  steam:\n"
                              "    id: 999999\n";

    char ypath[ SV_MAX_PATH ], dbpath[ SV_MAX_PATH ];
    sv_path_join ( ypath, sizeof ( ypath ), root, "sample.yaml" );
    sv_path_join ( dbpath, sizeof ( dbpath ), root, "test.svdb" );
    sv_write_entire_file ( ypath, sample_yaml, strlen ( sample_yaml ) );

    SvGameDb db;
    sv_gamedb_init ( &db );
    CHECK ( sv_gamedb_import_manifest_yaml ( &db, ypath, dbpath ), "YAML manifest parsed & saved SVDB" );
    CHECK ( db.count == 1, "Parsed 1 game" );
    if ( db.count == 1 )
    {
        CHECK ( strcmp ( db.entries[ 0 ].steam_id, "999999" ) == 0, "Steam ID parsed" );
        CHECK ( strcmp ( db.entries[ 0 ].install_folder, "TestQuest" ) == 0, "installDir parsed" );
        CHECK (
            db.entries[ 0 ].win_templates.count == 1
                && sv_strcasestr ( db.entries[ 0 ].win_templates.items[ 0 ], "{{p|appdata}}\\TestQuest\\Saves" )
                       != nullptr,
            "Windows template converted & Linux skipped"
        );
        CHECK (
            db.entries[ 0 ].exe_names.count == 1
                && sv_strcasecmp ( db.entries[ 0 ].exe_names.items[ 0 ], "TestQuest.exe" ) == 0,
            "Launch executable extracted"
        );
        CHECK ( db.entries[ 0 ].reg_templates.count == 1, "Registry template parsed" );
    }
    sv_gamedb_free ( &db );

    sv_gamedb_init ( &db );
    CHECK ( sv_gamedb_load ( &db, dbpath ) && db.count == 1, "Reloaded SVDB binary cache" );
    sv_gamedb_free ( &db );
}

// Minimal local WebDAV mock server for live HTTP sync verification
typedef struct MockDav
{
    SOCKET        srv;
    int           port;
    char          root_dir[ SV_MAX_PATH ];
    char          expected_auth[ 128 ];
    volatile LONG auth_hits;
    volatile LONG mutations;
    volatile LONG stop;
} MockDav;

static DWORD WINAPI mock_dav_thread ( LPVOID param )
{
    MockDav* md = (MockDav*) param;
    while ( !InterlockedCompareExchange ( &md->stop, 0, 0 ) )
    {
        fd_set fds;
        FD_ZERO ( &fds );
        FD_SET ( md->srv, &fds );
        struct timeval tv = { .tv_sec = 0, .tv_usec = 100000 };
        if ( select ( 0, &fds, nullptr, nullptr, &tv ) <= 0 )
            continue;
        SOCKET cli = accept ( md->srv, nullptr, nullptr );
        if ( cli == INVALID_SOCKET )
            continue;

        char* buf   = (char*) malloc ( 262144 );
        int   total = 0;
        if ( buf )
        {
            int r = recv ( cli, buf, 262143, 0 );
            if ( r > 0 )
            {
                total             = r;
                buf[ total ]      = '\0';
                char* hdr_end     = strstr ( buf, "\r\n\r\n" );
                int   content_len = 0;
                char* cl          = (char*) sv_strcasestr ( buf, "Content-Length:" );
                if ( cl && hdr_end && cl < hdr_end )
                    content_len = atoi ( cl + 15 );
                while ( hdr_end && ( total - (int) ( hdr_end + 4 - buf ) ) < content_len && total < 262140 )
                {
                    int r2 = recv ( cli, buf + total, 262143 - total, 0 );
                    if ( r2 <= 0 )
                        break;
                    total += r2;
                    buf[ total ] = '\0';
                }

                char method[ 32 ] = "", req_path[ 512 ] = "";
                sscanf ( buf, "%31s %511s", method, req_path );
                if ( md->expected_auth[ 0 ] )
                {
                    char expected_hdr[ 160 ];
                    snprintf ( expected_hdr, sizeof ( expected_hdr ), "Authorization: %s", md->expected_auth );
                    if ( !hdr_end || !sv_strcasestr ( buf, expected_hdr )
                         || sv_strcasestr ( buf, expected_hdr ) > hdr_end )
                    {
                        const char* res = "HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Basic "
                                          "realm=\"GameSaver\"\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                        send ( cli, res, (int) strlen ( res ), 0 );
                        free ( buf );
                        closesocket ( cli );
                        continue;
                    }
                    InterlockedIncrement ( &md->auth_hits );
                }
                char disk_path[ SV_MAX_PATH ];
                sv_path_join (
                    disk_path,
                    sizeof ( disk_path ),
                    md->root_dir,
                    req_path[ 0 ] == '/' ? req_path + 1 : req_path
                );

                if ( !strcmp ( method, "MKCOL" ) || !strcmp ( method, "PUT" ) || !strcmp ( method, "DELETE" )
                     || !strcmp ( method, "MOVE" ) )
                    InterlockedIncrement ( &md->mutations );
                if ( strcmp ( method, "MKCOL" ) == 0 )
                {
                    sv_ensure_dir ( disk_path );
                    const char* res = "HTTP/1.1 201 Created\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                    send ( cli, res, (int) strlen ( res ), 0 );
                }
                else if ( strcmp ( method, "PUT" ) == 0 && hdr_end )
                {
                    int  body_off = (int) ( hdr_end + 4 - buf );
                    char parent_dir[ SV_MAX_PATH ];
                    sv_path_dirname ( parent_dir, sizeof ( parent_dir ), disk_path );
                    sv_ensure_dir ( parent_dir );
                    sv_write_entire_file ( disk_path, buf + body_off, (size_t) ( total - body_off ) );
                    const char* res = "HTTP/1.1 201 Created\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                    send ( cli, res, (int) strlen ( res ), 0 );
                }
                else if ( strcmp ( method, "HEAD" ) == 0 )
                {
                    char*  fdata = nullptr;
                    size_t flen  = 0;
                    if ( sv_read_entire_file ( disk_path, &fdata, &flen ) )
                    {
                        char hdr[ 256 ];
                        snprintf (
                            hdr,
                            sizeof ( hdr ),
                            "HTTP/1.1 200 OK\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n",
                            flen
                        );
                        send ( cli, hdr, (int) strlen ( hdr ), 0 );
                        free ( fdata );
                    }
                    else
                    {
                        const char* res = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                        send ( cli, res, (int) strlen ( res ), 0 );
                    }
                }
                else if ( strcmp ( method, "GET" ) == 0 )
                {
                    char*  fdata = nullptr;
                    size_t flen  = 0;
                    if ( sv_read_entire_file ( disk_path, &fdata, &flen ) )
                    {
                        char hdr[ 256 ];
                        snprintf (
                            hdr,
                            sizeof ( hdr ),
                            "HTTP/1.1 200 OK\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n",
                            flen
                        );
                        send ( cli, hdr, (int) strlen ( hdr ), 0 );
                        send ( cli, fdata, (int) flen, 0 );
                        free ( fdata );
                    }
                    else
                    {
                        const char* res = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                        send ( cli, res, (int) strlen ( res ), 0 );
                    }
                }
                else if ( strcmp ( method, "DELETE" ) == 0 )
                {
                    if ( sv_path_exists ( disk_path ) )
                    {
                        sv_remove_tree ( disk_path );
                        const char* res = "HTTP/1.1 204 No Content\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                        send ( cli, res, (int) strlen ( res ), 0 );
                    }
                    else
                    {
                        const char* res = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                        send ( cli, res, (int) strlen ( res ), 0 );
                    }
                }
                else if ( !strcmp ( method, "PROPFIND" ) && !strcmp ( req_path, "/sign-in" ) )
                {
                    const char* res = "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: 18\r\n"
                                      "Connection: close\r\n\r\n<html>login</html>";
                    send ( cli, res, (int) strlen ( res ), 0 );
                }
                else if ( strcmp ( method, "PROPFIND" ) == 0 )
                {
                    bool is_dir  = sv_dir_exists ( disk_path );
                    bool is_file = !is_dir && sv_file_exists ( disk_path );
                    if ( !is_dir && !is_file )
                    {
                        const char* res = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                        send ( cli, res, (int) strlen ( res ), 0 );
                    }
                    else
                    {
                        char norm_req[ 512 ];
                        sv_strlcpy ( norm_req, req_path, sizeof ( norm_req ) );
                        size_t nrl = strlen ( norm_req );
                        while ( nrl > 1 && norm_req[ nrl - 1 ] == '/' )
                            norm_req[ --nrl ] = '\0';
                        char xml[ 16384 ] =
                            "<?xml version=\"1.0\" encoding=\"utf-8\"?><D:multistatus xmlns:D=\"DAV:\">";
                        if ( is_file )
                        {
                            char*  tmpf = nullptr;
                            size_t tmpl = 0;
                            sv_read_entire_file ( disk_path, &tmpf, &tmpl );
                            free ( tmpf );
                            char item[ 1024 ];
                            snprintf (
                                item,
                                sizeof ( item ),
                                "<D:response><D:href>%s</D:href><D:propstat><D:prop><D:resourcetype/"
                                "><D:getcontentlength>%zu</D:getcontentlength></D:prop><D:status>HTTP/1.1 200 "
                                "OK</D:status></D:propstat></D:response>",
                                norm_req,
                                tmpl
                            );
                            strncat ( xml, item, sizeof ( xml ) - strlen ( xml ) - 64 );
                        }
                        else
                        {
                            char self_item[ 1024 ];
                            snprintf (
                                self_item,
                                sizeof ( self_item ),
                                "<D:response><D:href>%s/</D:href><D:propstat><D:prop><D:resourcetype><D:collection/></"
                                "D:resourcetype></D:prop><D:status>HTTP/1.1 200 "
                                "OK</D:status></D:propstat></D:response>",
                                norm_req
                            );
                            strncat ( xml, self_item, sizeof ( xml ) - strlen ( xml ) - 64 );
                            bool depth0 = ( sv_strcasestr ( buf, "Depth: 0" ) != nullptr );
                            if ( !depth0 )
                            {
                                char pat[ SV_MAX_PATH ];
                                sv_path_join ( pat, sizeof ( pat ), disk_path, "*" );
                                wchar_t*         wp = sv_utf8_to_wide ( pat );
                                WIN32_FIND_DATAW fd;
                                HANDLE           h = wp ? FindFirstFileW ( wp, &fd ) : INVALID_HANDLE_VALUE;
                                free ( wp );
                                if ( h != INVALID_HANDLE_VALUE )
                                {
                                    do
                                    {
                                        if ( wcscmp ( fd.cFileName, L"." ) == 0 || wcscmp ( fd.cFileName, L".." ) == 0 )
                                            continue;
                                        char nm[ SV_MAX_NAME ];
                                        sv_wide_to_utf8_buf ( fd.cFileName, nm, sizeof ( nm ) );
                                        char item[ 1024 ];
                                        if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
                                        {
                                            snprintf (
                                                item,
                                                sizeof ( item ),
                                                "<D:response><D:href>%s/%s/</"
                                                "D:href><D:propstat><D:prop><D:resourcetype><D:collection/></"
                                                "D:resourcetype></D:prop><D:status>HTTP/1.1 200 "
                                                "OK</D:status></D:propstat></D:response>",
                                                norm_req,
                                                nm
                                            );
                                        }
                                        else
                                        {
                                            uint64_t fsz = ( (uint64_t) fd.nFileSizeHigh << 32 ) | fd.nFileSizeLow;
                                            snprintf (
                                                item,
                                                sizeof ( item ),
                                                "<D:response><D:href>%s/%s</D:href><D:propstat><D:prop><D:resourcetype/"
                                                "><D:getcontentlength>%llu</D:getcontentlength></D:prop><D:status>HTTP/"
                                                "1.1 200 OK</D:status></D:propstat></D:response>",
                                                norm_req,
                                                nm,
                                                (unsigned long long) fsz
                                            );
                                        }
                                        strncat ( xml, item, sizeof ( xml ) - strlen ( xml ) - 64 );
                                    }
                                    while ( FindNextFileW ( h, &fd ) );
                                    FindClose ( h );
                                }
                            }
                        }
                        strncat ( xml, "</D:multistatus>", sizeof ( xml ) - strlen ( xml ) - 1 );
                        char hdr[ 256 ];
                        snprintf (
                            hdr,
                            sizeof ( hdr ),
                            "HTTP/1.1 207 Multi-Status\r\nContent-Type: application/xml; "
                            "charset=utf-8\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n",
                            strlen ( xml )
                        );
                        send ( cli, hdr, (int) strlen ( hdr ), 0 );
                        send ( cli, xml, (int) strlen ( xml ), 0 );
                    }
                }
            }
            free ( buf );
        }
        closesocket ( cli );
    }
    return 0;
}

typedef struct CloudProgressProbe
{
    int  scans;
    int  started;
    int  active;
    int  transferred[ SV_CLOUD_RCLONE + 1 ];
    int  planned[ SV_CLOUD_RCLONE + 1 ];
    int  checked;
    int  pruned[ SV_CLOUD_RCLONE + 1 ];
    int  prune_total;
    bool invalid;
    bool up_to_date;
} CloudProgressProbe;

static void probe_cloud_progress ( void* ctx, const SvProgressInfo* p )
{
    CloudProgressProbe* r  = ctx;
    SvCloudProvider     id = p->provider;
    if ( id <= SV_CLOUD_NONE || id > SV_CLOUD_RCLONE || !p->cur_provider[ 0 ] )
    {
        r->invalid = true;
        return;
    }
    r->invalid |= p->provider_done < 0 || p->provider_done > p->provider_total;
    if ( p->provider_active )
        r->active |= 1 << id;
    else
        r->active &= ~( 1 << id );
    if ( p->phase == SV_PROG_CLOUD_SCAN )
    {
        r->invalid |= p->overall_items_done < r->checked || p->overall_items_done > p->overall_items_total;
        r->checked = p->overall_items_done;
        r->scans |= 1 << id;
        r->up_to_date |= p->up_to_date;
        return;
    }
    if ( p->phase == SV_PROG_CLOUD_PRUNE )
    {
        r->invalid |= p->provider_done < r->pruned[ id ] || p->overall_items_done > p->overall_items_total;
        r->pruned[ id ] = p->provider_done;
        r->prune_total  = p->overall_items_total;
        return;
    }
    r->invalid |= p->provider_done < r->transferred[ id ] || !p->provider_total
               || ( r->planned[ id ] && r->planned[ id ] != p->provider_total );
    if ( p->provider_active )
        r->started |= 1 << id;
    r->transferred[ id ] = p->provider_done;
    r->planned[ id ]     = p->provider_total;
}

static void test_webdav_sync_roundtrip ( const char* root )
{
    printf ( "--- test_webdav_sync_roundtrip ---\n" );
    WSADATA wsa;
    WSAStartup ( MAKEWORD ( 2, 2 ), &wsa );

    MockDav md = { 0 };
    sv_path_join ( md.root_dir, sizeof ( md.root_dir ), root, "WebDavServer" );
    sv_ensure_dir ( md.root_dir );
    sv_strlcpy ( md.expected_auth, "Basic dTpw", sizeof ( md.expected_auth ) ); // "u:p"
    md.srv                  = socket ( AF_INET, SOCK_STREAM, IPPROTO_TCP );
    struct sockaddr_in addr = { .sin_family = AF_INET, .sin_addr.s_addr = htonl ( INADDR_LOOPBACK ), .sin_port = 0 };
    bind ( md.srv, (struct sockaddr*) &addr, sizeof ( addr ) );
    listen ( md.srv, 32 );
    int alen = sizeof ( addr );
    getsockname ( md.srv, (struct sockaddr*) &addr, &alen );
    md.port = ntohs ( addr.sin_port );

    HANDLE ht = CreateThread ( nullptr, 0, mock_dav_thread, &md, 0, nullptr );

    // Create a local backup and sync to WebDAV, wipe local, sync down!
    char game_dir[ SV_MAX_PATH ], save_file[ SV_MAX_PATH ];
    sv_path_join ( game_dir, sizeof ( game_dir ), root, "DavGame" );
    sv_ensure_dir ( game_dir );
    sv_path_join ( save_file, sizeof ( save_file ), game_dir, "cloud.sav" );
    sv_write_entire_file ( save_file, "CLOUD_SYNC_OK", 13 );

    SvConfig cfg;
    sv_config_defaults ( &cfg );
    sv_path_join ( cfg.backup_dir, sizeof ( cfg.backup_dir ), root, "DavBackups" );
    cfg.webdav.enabled = true;
    snprintf ( cfg.webdav.url, sizeof ( cfg.webdav.url ), "http://127.0.0.1:%d/GameSaver", md.port );
    sv_strlcpy ( cfg.webdav.username, "u", sizeof ( cfg.webdav.username ) );
    sv_strlcpy ( cfg.webdav.password, "p", sizeof ( cfg.webdav.password ) );

    char msg[ 256 ] = "";
    sv_ensure_dir ( md.root_dir );
    char srv_sv[ SV_MAX_PATH ];
    sv_path_join ( srv_sv, sizeof ( srv_sv ), md.root_dir, "GameSaver" );
    sv_ensure_dir ( srv_sv );
    CHECK ( sv_webdav_test ( &cfg.webdav, msg, sizeof ( msg ) ) == SV_OK, "Native WebDAV PROPFIND test OK" );
    CHECK ( md.auth_hits > 0, "Native WebDAV authenticated with Basic Auth header via WinHTTP" );
    CHECK ( sv_webdav_same_origin ( "https://DAV.example.org:443/a", "https://dav.example.org/b" )
            && !sv_webdav_same_origin ( "https://dav.example.org", "http://dav.example.org" )
            && !sv_webdav_same_origin ( "https://dav.example.org", "https://dav.example.org:1443/" )
            && !sv_webdav_same_origin ( "https://dav.example.org", "https://dav.example.org.other/" )
            && !sv_webdav_same_origin ( "https://dav.example.org", "https://name@dav.example.org/" ),
            "WebDAV keeps credentials only on the same scheme, host and port" );
    SvWebDavConfig edited = cfg.webdav;
    snprintf ( edited.url, sizeof ( edited.url ), "http://127.0.0.1:%d/sign-in", md.port );
    CHECK ( sv_webdav_test ( &edited, msg, sizeof ( msg ) ) != SV_OK && strstr ( msg, "200" ),
            "An HTTP 200 login page cannot replace a working WebDAV account" );
    edited = cfg.webdav;
    edited.password[ 0 ] = '\0';
    CHECK ( sv_webdav_test ( &edited, msg, sizeof ( msg ) ) == SV_ERR_INVALID, "Empty credentials stop before transport" );
    sv_strlcpy ( edited.password, "not-a-login", sizeof ( edited.password ) );
    CHECK ( sv_webdav_test ( &edited, msg, sizeof ( msg ) ) == SV_ERR_AUTH && strstr ( msg, "401" )
            && !strstr ( msg, edited.password ), "WebDAV 401 is actionable and does not expose credentials" );
    CHECK ( sv_webdav_is_jianguoyun ( "https://dav.jianguoyun.com/dav/my-saves" )
            && !sv_webdav_is_jianguoyun ( "https://dav.jianguoyun.com.example.net/dav/" ),
            "Nutstore hints are scoped to the provider's origin" );

    SvDetectedGame dg = { 0 };
    sv_strlcpy ( dg.entry.id, "custom_dav_1", sizeof ( dg.entry.id ) );
    sv_strlcpy ( dg.entry.title, "DavGame", sizeof ( dg.entry.title ) );
    dg.paths      = (SvResolvedPath*) calloc ( 1, sizeof ( SvResolvedPath ) );
    dg.path_count = 1;
    sv_strlcpy ( dg.paths[ 0 ].template_str, save_file, sizeof ( dg.paths[ 0 ].template_str ) );
    sv_strlcpy ( dg.paths[ 0 ].final_template, save_file, sizeof ( dg.paths[ 0 ].final_template ) );
    sv_strlcpy ( dg.paths[ 0 ].resolved, save_file, sizeof ( dg.paths[ 0 ].resolved ) );
    dg.paths[ 0 ].type = SV_PATH_FILE;

    char ver[ 32 ] = "";
    CHECK (
        sv_backup_game ( &cfg, &dg, ver, sizeof ( ver ), msg, sizeof ( msg ) ) == SV_OK,
        "Backup before cloud upload"
    );
    free ( dg.paths );

    int up = 0, down = 0;
    CHECK (
        sv_cloud_sync_all ( &cfg, SV_CLOUD_WEBDAV, SV_SYNC_INCREMENTAL, &up, &down, msg, sizeof ( msg ) ) == SV_OK
            && up == 1 && down == 0,
        "WebDAV incremental sync uploaded 1 version"
    );

    // Second incremental sync uploads 0 (already present remotely)
    up   = 0;
    down = 0;
    CHECK (
        sv_cloud_sync_all ( &cfg, SV_CLOUD_WEBDAV, SV_SYNC_INCREMENTAL, &up, &down, msg, sizeof ( msg ) ) == SV_OK
            && up == 0 && down == 0,
        "WebDAV incremental sync skips already-uploaded version"
    );

    // Wipe local backups: incremental sync must NOT download remote versions; bidirectional MUST discover & download!
    sv_remove_tree ( cfg.backup_dir );
    sv_ensure_dir ( cfg.backup_dir );
    up   = 0;
    down = 0;
    CHECK (
        sv_cloud_sync_all ( &cfg, SV_CLOUD_WEBDAV, SV_SYNC_INCREMENTAL, &up, &down, msg, sizeof ( msg ) ) == SV_OK
            && down == 0,
        "WebDAV incremental sync does not pull remote backups"
    );

    LONG mutations_before = md.mutations;
    CHECK (
        sv_cloud_sync_all ( &cfg, SV_CLOUD_WEBDAV, SV_SYNC_DOWNLOAD_ONLY, &up, &down, msg, sizeof ( msg ) ) == SV_OK
            && down == 1 && up == 0 && md.mutations == mutations_before,
        "WebDAV download-only fetches the missing version without any remote write request"
    );
    sv_remove_tree ( cfg.backup_dir );
    sv_ensure_dir ( cfg.backup_dir );
    up   = 0;
    down = 0;
    CHECK (
        sv_cloud_sync_all ( &cfg, SV_CLOUD_WEBDAV, SV_SYNC_BIDIRECTIONAL, &up, &down, msg, sizeof ( msg ) ) == SV_OK
            && down == 1,
        "WebDAV bidirectional sync discovered and downloaded 1 remote game version"
    );

    SvBackupGameGroup* groups = nullptr;
    size_t             gcnt   = 0;
    CHECK (
        sv_list_backups ( &cfg, &groups, &gcnt ) && gcnt == 1 && groups[ 0 ].version_count == 1,
        "Downloaded version unpacked and readable"
    );

    // Local OneDrive/DriveFS 1-click folder-bind & sync test (both incremental and bidirectional)
    char local_cloud[ SV_MAX_PATH ], local_gd[ SV_MAX_PATH ];
    sv_path_join ( local_cloud, sizeof ( local_cloud ), root, "LocalOneDriveSim" );
    sv_path_join ( local_gd, sizeof ( local_gd ), root, "LocalGDriveSim" );
    sv_ensure_dir ( local_cloud );
    sv_ensure_dir ( local_gd );
    cfg.webdav.enabled = false;
    CHECK (
        sv_onedrive_bind_local_dir ( &cfg.onedrive, local_cloud, msg, sizeof ( msg ) ) == SV_OK && cfg.onedrive.enabled
            && cfg.onedrive.use_local_sync,
        "sv_onedrive_bind_local_dir enables local 1-click sync"
    );
    CHECK (
        sv_gdrive_bind_local_dir ( &cfg.gdrive, local_gd, msg, sizeof ( msg ) ) == SV_OK && cfg.gdrive.enabled
            && cfg.gdrive.use_local_sync,
        "sv_gdrive_bind_local_dir enables local 1-click sync"
    );
    cfg.gdrive.enabled = false;

    up   = 0;
    down = 0;
    CHECK (
        sv_cloud_sync_all ( &cfg, SV_CLOUD_ONEDRIVE, SV_SYNC_INCREMENTAL, &up, &down, msg, sizeof ( msg ) ) == SV_OK
            && up == 1 && down == 0,
        "Local OneDrive 1-click mode incremental upload succeeded"
    );

    // Verify sv_cloud_sync_game sanitizes ':' in game_id (e.g. "custom:dav_1" -> "custom_dav_1")
    up   = 0;
    down = 0;
    CHECK (
        sv_cloud_sync_game (
            &cfg,
            SV_CLOUD_ONEDRIVE,
            SV_SYNC_INCREMENTAL,
            "custom:dav_1",
            &up,
            &down,
            msg,
            sizeof ( msg )
        ) == SV_OK
            && up == 0,
        "sv_cloud_sync_game sanitizes colon in game_id cleanly"
    );

    sv_remove_tree ( cfg.backup_dir );
    sv_ensure_dir ( cfg.backup_dir );
    up   = 0;
    down = 0;
    CHECK (
        sv_cloud_sync_all ( &cfg, SV_CLOUD_ONEDRIVE, SV_SYNC_BIDIRECTIONAL, &up, &down, msg, sizeof ( msg ) ) == SV_OK
            && down == 1,
        "Local OneDrive 1-click mode bidirectional restore succeeded"
    );
    sv_backup_groups_free ( groups, gcnt );

    // Verify /game_saver folder was created in LocalOneDriveSim
    char od_gs_dir[ SV_MAX_PATH ];
    sv_path_join ( od_gs_dir, sizeof ( od_gs_dir ), local_cloud, "game_saver\\custom_dav_1" );
    CHECK ( sv_dir_exists ( od_gs_dir ), "Local OneDrive sync uses /game_saver remote_folder" );

    // Multi-cloud redundant backup & concurrency pool test (WebDAV + OneDrive + GDrive)
    char gd_gs_dir[ SV_MAX_PATH ];
    sv_path_join ( gd_gs_dir, sizeof ( gd_gs_dir ), local_gd, "game_saver\\custom_dav_1" );
    sv_remove_tree ( od_gs_dir );
    sv_remove_tree ( gd_gs_dir );
    sv_remove_tree ( srv_sv );
    sv_ensure_dir ( srv_sv );

    // Add 2 more local versions for custom_dav_1 (total 3 versions)
    char           dg2_ver2[ 32 ] = "", dg2_ver3[ 32 ] = "";
    SvDetectedGame dg2 = { 0 };
    sv_strlcpy ( dg2.entry.id, "custom_dav_1", sizeof ( dg2.entry.id ) );
    sv_strlcpy ( dg2.entry.title, "DavGame", sizeof ( dg2.entry.title ) );
    dg2.paths      = (SvResolvedPath*) calloc ( 1, sizeof ( SvResolvedPath ) );
    dg2.path_count = 1;
    sv_strlcpy ( dg2.paths[ 0 ].template_str, save_file, sizeof ( dg2.paths[ 0 ].template_str ) );
    sv_strlcpy ( dg2.paths[ 0 ].final_template, save_file, sizeof ( dg2.paths[ 0 ].final_template ) );
    sv_strlcpy ( dg2.paths[ 0 ].resolved, save_file, sizeof ( dg2.paths[ 0 ].resolved ) );
    dg2.paths[ 0 ].type = SV_PATH_FILE;
    Sleep ( 50 );
    sv_write_entire_file ( save_file, "CLOUD_SYNC_V2", 13 );
    CHECK (
        sv_backup_game ( &cfg, &dg2, dg2_ver2, sizeof ( dg2_ver2 ), msg, sizeof ( msg ) ) == SV_OK,
        "Create v2 for multi-cloud test"
    );
    Sleep ( 50 );
    sv_write_entire_file ( save_file, "CLOUD_SYNC_V3", 13 );
    CHECK (
        sv_backup_game ( &cfg, &dg2, dg2_ver3, sizeof ( dg2_ver3 ), msg, sizeof ( msg ) ) == SV_OK,
        "Create v3 for multi-cloud test"
    );
    free ( dg2.paths );

    // 1) redundant_cloud_backup == false -> only active_cloud (OneDrive) receives uploads (3 versions), WebDAV & GDrive
    // stay empty
    cfg.webdav.enabled             = true;
    cfg.onedrive.enabled           = true;
    cfg.gdrive.enabled             = true;
    cfg.active_cloud               = SV_CLOUD_ONEDRIVE;
    cfg.redundant_cloud_backup     = false;
    cfg.cloud_upload_concurrency   = 4;
    cfg.cloud_download_concurrency = 4;
    up                             = 0;
    down                           = 0;
    CHECK (
        sv_cloud_sync_all ( &cfg, SV_CLOUD_NONE, SV_SYNC_INCREMENTAL, &up, &down, msg, sizeof ( msg ) ) == SV_OK
            && up == 3 && down == 0,
        "Single-cloud mode (redundant=false) uploads only to active_cloud"
    );
    CHECK (
        sv_dir_exists ( od_gs_dir ) && !sv_dir_exists ( gd_gs_dir ),
        "Single-cloud mode leaves non-active GDrive untouched"
    );

    // 2) redundant_cloud_backup == true -> WebDAV (3) + GDrive (3) receive uploads concurrently; OneDrive skips
    // already-present 3 => up == 6
    cfg.redundant_cloud_backup = true;
    up                         = 0;
    down                       = 0;
    CloudProgressProbe copies  = { 0 };
    CHECK (
        sv_cloud_sync_all_ex (
            &cfg,
            SV_CLOUD_NONE,
            SV_SYNC_INCREMENTAL,
            probe_cloud_progress,
            &copies,
            &up,
            &down,
            msg,
            sizeof ( msg )
        ) == SV_OK
            && up == 6 && down == 0,
        "Redundant multi-cloud mode uploads copies to all enabled clouds concurrently"
    );
    CHECK (
        !copies.invalid && !copies.active && !copies.up_to_date && copies.checked == 3
            && copies.started == ( ( 1 << SV_CLOUD_WEBDAV ) | ( 1 << SV_CLOUD_GDRIVE ) )
            && copies.transferred[ SV_CLOUD_WEBDAV ] == 3 && copies.transferred[ SV_CLOUD_GDRIVE ] == 3
            && !copies.planned[ SV_CLOUD_ONEDRIVE ],
        "Only providers needing copies report transfers, each counts its own three versions"
    );
    CHECK ( sv_dir_exists ( gd_gs_dir ), "GDrive /game_saver populated in redundant mode" );

    // 3) Wipe local backups and run bidirectional sync with 4 download threads across all 3 clouds -> unpack lock
    // prevents double-counting (down == 3)
    sv_remove_tree ( cfg.backup_dir );
    sv_ensure_dir ( cfg.backup_dir );
    up   = 0;
    down = 0;
    CHECK (
        sv_cloud_sync_all ( &cfg, SV_CLOUD_NONE, SV_SYNC_BIDIRECTIONAL, &up, &down, msg, sizeof ( msg ) ) == SV_OK
            && down == 3,
        "Concurrent multi-cloud bidirectional sync restores each version once without overwrite"
    );
    CHECK (
        sv_list_backups ( &cfg, &groups, &gcnt ) && gcnt == 1 && groups[ 0 ].version_count == 3,
        "All 3 versions restored intact after multi-cloud bidirectional sync"
    );
    sv_backup_groups_free ( groups, gcnt );

    char damaged[ SV_MAX_PATH ], partial[ SV_MAX_PATH ];
    sv_path_join ( damaged, sizeof ( damaged ), gd_gs_dir, "damaged.zip" );
    sv_write_entire_file ( damaged, "incomplete archive", 18 );
    sv_path_join ( partial, sizeof ( partial ), cfg.backup_dir, "custom_dav_1\\damaged" );
    CloudProgressProbe failed = { 0 };
    CHECK (
        sv_cloud_sync_all_ex (
            &cfg,
            SV_CLOUD_NONE,
            SV_SYNC_BIDIRECTIONAL,
            probe_cloud_progress,
            &failed,
            &up,
            &down,
            msg,
            sizeof ( msg )
        ) != SV_OK
            && down == 0 && strstr ( msg, "Google Drive" ) && strstr ( msg, "2/3" ),
        "Damaged cloud backup reports the failed provider and preserves other providers' success"
    );
    CHECK ( !sv_dir_exists ( partial ), "Failed download does not publish a partial backup" );
    CHECK (
        !failed.invalid && !failed.active && !failed.up_to_date && failed.planned[ SV_CLOUD_GDRIVE ] == 1
            && failed.transferred[ SV_CLOUD_GDRIVE ] == 0,
        "A failed download never fills the provider bar or signals up to date"
    );

    // Dedicated rclone provider test (independent from native WebDAV)
    sv_remove_tree ( damaged );
    char rc_root[ SV_MAX_PATH ], rc_conf[ SV_MAX_PATH ], rc_obs[ 256 ] = "";
    sv_path_join ( rc_root, sizeof ( rc_root ), md.root_dir, "RcloneRoot" );
    sv_ensure_dir ( rc_root );
    sv_path_join ( rc_conf, sizeof ( rc_conf ), root, "test_rclone.conf" );
    CHECK ( sv_obscure_encode ( "p", rc_obs, sizeof ( rc_obs ) ), "Obscure password for temp rclone.conf" );
    char rc_ini[ 1024 ];
    snprintf (
        rc_ini,
        sizeof ( rc_ini ),
        "[mockdav]\ntype = webdav\nurl = http://127.0.0.1:%d/RcloneRoot\nvendor = other\nuser = u\npass = %s\n",
        md.port,
        rc_obs
    );
    sv_write_entire_file ( rc_conf, rc_ini, strlen ( rc_ini ) );

    SvStrList rc_remotes;
    sv_strlist_init ( &rc_remotes );
    CHECK (
        sv_rclone_list_remotes ( rc_conf, &rc_remotes ) == SV_OK && rc_remotes.count == 1
            && strcmp ( rc_remotes.items[ 0 ], "mockdav" ) == 0,
        "sv_rclone_list_remotes discovers [mockdav] from rclone.conf"
    );
    sv_strlist_free ( &rc_remotes );

    cfg.rclone.enabled = true;
    sv_strlcpy ( cfg.rclone.remote, "mockdav:GameSaver", sizeof ( cfg.rclone.remote ) );
    sv_strlcpy ( cfg.rclone.config_path, rc_conf, sizeof ( cfg.rclone.config_path ) );
    CHECK (
        sv_rclone_test ( &cfg.rclone, msg, sizeof ( msg ) ) == SV_OK,
        "sv_rclone_test connects to mockdav:GameSaver"
    );

    // Single-provider rclone upload (3 versions), download-only, bidirectional sync
    up   = 0;
    down = 0;
    CHECK (
        sv_cloud_sync_all ( &cfg, SV_CLOUD_RCLONE, SV_SYNC_INCREMENTAL, &up, &down, msg, sizeof ( msg ) ) == SV_OK
            && up == 3 && down == 0,
        "rclone incremental sync uploaded 3 versions"
    );
    sv_remove_tree ( cfg.backup_dir );
    sv_ensure_dir ( cfg.backup_dir );
    LONG rc_mut_before         = md.mutations;
    up                         = 0;
    down                       = 0;
    CloudProgressProbe fetched = { 0 };
    CHECK (
        sv_cloud_sync_all_ex (
            &cfg,
            SV_CLOUD_RCLONE,
            SV_SYNC_DOWNLOAD_ONLY,
            probe_cloud_progress,
            &fetched,
            &up,
            &down,
            msg,
            sizeof ( msg )
        ) == SV_OK
            && down == 3 && up == 0 && md.mutations == rc_mut_before,
        "rclone download-only fetches 3 versions with zero remote mutations"
    );
    CHECK (
        !fetched.invalid && !fetched.active && fetched.scans == ( 1 << SV_CLOUD_RCLONE )
            && fetched.planned[ SV_CLOUD_RCLONE ] == 3 && fetched.transferred[ SV_CLOUD_RCLONE ] == 3,
        "A single rclone download reports only rclone, ending at 3/3"
    );
    sv_remove_tree ( cfg.backup_dir );
    sv_ensure_dir ( cfg.backup_dir );
    up   = 0;
    down = 0;
    CHECK (
        sv_cloud_sync_all ( &cfg, SV_CLOUD_RCLONE, SV_SYNC_BIDIRECTIONAL, &up, &down, msg, sizeof ( msg ) ) == SV_OK
            && down == 3,
        "rclone bidirectional sync restores 3 versions"
    );
    // 4-provider concurrent redundant sync check (all 4 already hold 3 versions -> up == 0, down == 0)
    up                           = 0;
    down                         = 0;
    CloudProgressProbe unchanged = { 0 };
    CHECK (
        sv_cloud_sync_all_ex (
            &cfg,
            SV_CLOUD_NONE,
            SV_SYNC_INCREMENTAL,
            probe_cloud_progress,
            &unchanged,
            &up,
            &down,
            msg,
            sizeof ( msg )
        ) == SV_OK
            && up == 0 && down == 0,
        "4-provider redundant sync (WebDAV + rclone + OneDrive + GDrive) completes cleanly"
    );
    CHECK (
        !unchanged.invalid && !unchanged.active && !unchanged.started && unchanged.up_to_date && unchanged.checked == 4,
        "All four checks finish without any false transfer activity when already up to date"
    );
    // Invalid Windows local path rejected by rclone validator
    SvRcloneConfig bad_rc = cfg.rclone;
    sv_strlcpy ( bad_rc.remote, "C:\\NotARemote\\Backups", sizeof ( bad_rc.remote ) );
    CHECK ( sv_rclone_test ( &bad_rc, msg, sizeof ( msg ) ) == SV_ERR_INVALID, "rclone rejects Windows drive path" );

    InterlockedExchange ( &md.stop, 1 );
    WaitForSingleObject ( ht, 2000 );
    CloseHandle ( ht );
    closesocket ( md.srv );
    WSACleanup ();
}

static void test_agent_ipc_lifecycle ( void )
{
    printf ( "--- test_agent_ipc_lifecycle ---\n" );
    // Quit any pre-existing agent so our test starts clean
    sv_agent_send_cmd ( "QUIT", nullptr, 0 );
    Sleep ( 200 );

    if ( !sv_agent_launch_if_needed () )
    {
        printf ( "[SKIP] gs.exe not beside test binary\n" );
        return;
    }
    SvAgentStatus st = { 0 };
    for ( int i = 0; i < 40; ++i )
    {
        if ( sv_agent_query_status ( &st ) && st.connected && st.ready )
            break;
        Sleep ( 100 );
    }
    CHECK ( st.connected && st.ready && st.pid != 0, "Agent IPC reported a ready monitor and PID within 4 seconds" );
    CHECK ( st.working_set_kb > 0 && st.working_set_kb < 12288, "Agent memory working set is ultra-light (<12MB)" );
    printf (
        "   Agent PID=%u, Memory=%.2f MB, WatchedGames=%d\n",
        st.pid,
        (double) st.working_set_kb / 1024.0,
        st.watched_games
    );
    CHECK ( sv_agent_send_cmd ( "QUIT", nullptr, 0 ), "Agent QUIT command accepted" );
    Sleep ( 250 );
}

static void test_poster_resolution ( const char* root )
{
    printf ( "--- test_poster_resolution ---\n" );
    char steam_root[ SV_MAX_PATH ], lib_dir[ SV_MAX_PATH ], nested_dir[ SV_MAX_PATH ];
    sv_path_join ( steam_root, sizeof ( steam_root ), root, "SteamFake" );
    sv_path_join ( lib_dir, sizeof ( lib_dir ), steam_root, "appcache\\librarycache" );
    sv_path_join ( nested_dir, sizeof ( nested_dir ), lib_dir, "2358720\\abcd1234" );
    sv_ensure_dir ( nested_dir );

    char p1[ SV_MAX_PATH ], p2[ SV_MAX_PATH ], custom_img[ SV_MAX_PATH ];
    sv_path_join ( p1, sizeof ( p1 ), lib_dir, "1245620_library_600x900.jpg" );
    sv_path_join ( p2, sizeof ( p2 ), nested_dir, "library_600x900_schinese.jpg" );
    sv_path_join ( custom_img, sizeof ( custom_img ), root, "custom_cover.png" );
    sv_write_entire_file ( p1, "FAKEJPG1", 8 );
    sv_write_entire_file ( p2, "FAKEJPG2", 8 );
    sv_write_entire_file ( custom_img, "FAKEPNG", 7 );

    SvLauncherInfo li;
    sv_launcher_init ( &li );
    sv_strlcpy ( li.steam_path, steam_root, sizeof ( li.steam_path ) );
    SvConfig cfg;
    sv_config_defaults ( &cfg );
    sv_path_join ( cfg.backup_dir, sizeof ( cfg.backup_dir ), root, "PosterBackups" );

    char        out[ SV_MAX_PATH ] = "";
    SvGameEntry e1                 = { 0 };
    sv_strlcpy ( e1.id, "test_er", sizeof ( e1.id ) );
    sv_strlcpy ( e1.steam_id, "1245620", sizeof ( e1.steam_id ) );
    CHECK (
        sv_poster_find_local ( &e1, &li, &cfg, out, sizeof ( out ) )
            && sv_strcasestr ( out, "1245620_library_600x900.jpg" ),
        "Resolves classic Steam library_600x900.jpg"
    );

    SvGameEntry e2 = { 0 };
    sv_strlcpy ( e2.id, "test_bmw", sizeof ( e2.id ) );
    sv_strlcpy ( e2.steam_id, "2358720", sizeof ( e2.steam_id ) );
    CHECK (
        sv_poster_find_local ( &e2, &li, &cfg, out, sizeof ( out ) )
            && sv_strcasestr ( out, "library_600x900_schinese.jpg" ),
        "Resolves modern hashed Steam librarycache poster"
    );

    char bf_dir[ SV_MAX_PATH ], bf_blur[ SV_MAX_PATH ], bf_cap[ SV_MAX_PATH ];
    sv_path_join ( bf_dir, sizeof ( bf_dir ), lib_dir, "2807960\\hash9999" );
    sv_ensure_dir ( bf_dir );
    sv_path_join ( bf_blur, sizeof ( bf_blur ), lib_dir, "2807960\\library_hero_blur.jpg" );
    sv_path_join ( bf_cap, sizeof ( bf_cap ), bf_dir, "library_capsule_schinese.jpg" );
    sv_write_entire_file ( bf_blur, "FAKEBLUR", 8 );
    sv_write_entire_file ( bf_cap, "FAKECAPS", 8 );
    SvGameEntry e_bf = { 0 };
    sv_strlcpy ( e_bf.id, "steam_2807960", sizeof ( e_bf.id ) );
    sv_strlcpy ( e_bf.steam_id, "2807960", sizeof ( e_bf.steam_id ) );
    CHECK (
        sv_poster_find_local ( &e_bf, &li, &cfg, out, sizeof ( out ) )
            && sv_strcasestr ( out, "library_capsule_schinese.jpg" ),
        "Resolves hashed Steam library_capsule_schinese.jpg over blur"
    );

    char hero_dir[ SV_MAX_PATH ], hero_img[ SV_MAX_PATH ], hdr_sub[ SV_MAX_PATH ], hdr_img[ SV_MAX_PATH ];
    sv_path_join ( hero_dir, sizeof ( hero_dir ), lib_dir, "9999990" );
    sv_path_join ( hdr_sub, sizeof ( hdr_sub ), hero_dir, "hashabc" );
    sv_ensure_dir ( hdr_sub );
    sv_path_join ( hero_img, sizeof ( hero_img ), hero_dir, "library_hero.jpg" );
    sv_path_join ( hdr_img, sizeof ( hdr_img ), hdr_sub, "library_header.jpg" );
    // Size > 4096 bytes so allow_any_img would pick library_hero.jpg if evaluated too early
    uint8_t big_jpg[ 4200 ] = { 0xFF, 0xD8, 0xFF, 0xE0 };
    sv_write_entire_file ( hero_img, big_jpg, sizeof ( big_jpg ) );
    sv_write_entire_file ( hdr_img, "FAKEHDR", 7 );
    SvGameEntry e_hdr = { 0 };
    sv_strlcpy ( e_hdr.id, "steam_9999990", sizeof ( e_hdr.id ) );
    sv_strlcpy ( e_hdr.steam_id, "9999990", sizeof ( e_hdr.steam_id ) );
    CHECK (
        sv_poster_find_local ( &e_hdr, &li, &cfg, out, sizeof ( out ) ) && sv_strcasestr ( out, "library_header.jpg" ),
        "Prefers hashed library_header.jpg over parent library_hero.jpg"
    );

    SvGameEntry e3 = { 0 };
    sv_strlcpy ( e3.id, "test_custom", sizeof ( e3.id ) );
    sv_strlcpy ( e3.poster_path, custom_img, sizeof ( e3.poster_path ) );
    CHECK (
        sv_poster_find_local ( &e3, &li, &cfg, out, sizeof ( out ) ) && strcmp ( out, custom_img ) == 0,
        "Resolves explicit custom poster_path"
    );

    // Verify tiny (<5KB) placeholder cached in posters/ is purged instead of returning blank gray box
    char pcache[ SV_MAX_PATH ], tiny_cache[ SV_MAX_PATH ];
    sv_poster_cache_dir ( pcache, sizeof ( pcache ) );
    sv_path_join ( tiny_cache, sizeof ( tiny_cache ), pcache, "steam_99999991.jpg" );
    uint8_t tiny_jpg[ 1655 ] = { 0xFF, 0xD8, 0xFF, 0xE0 };
    sv_write_entire_file ( tiny_cache, tiny_jpg, sizeof ( tiny_jpg ) );
    SvGameEntry e4 = { 0 };
    sv_strlcpy ( e4.id, "steam_99999991", sizeof ( e4.id ) );
    sv_strlcpy ( e4.steam_id, "99999991", sizeof ( e4.steam_id ) );
    CHECK (
        !sv_poster_find_local ( &e4, &li, &cfg, out, sizeof ( out ) ) && !sv_file_exists ( tiny_cache ),
        "Purges <5KB solid-gray placeholder in poster cache"
    );

    sv_launcher_free ( &li );
}

static void test_agent_e2e_game_exit_backup ( const char* root )
{
    printf ( "--- test_agent_e2e_game_exit_backup ---\n" );
    // Isolate test AppData completely via SAVEVAULT_APPDATA_DIR so real user config is never touched!
    char isolated_appdata[ SV_MAX_PATH ];
    sv_path_join ( isolated_appdata, sizeof ( isolated_appdata ), root, "IsolatedAppData" );
    sv_ensure_dir ( isolated_appdata );
    SetEnvironmentVariableA ( "SAVEVAULT_APPDATA_DIR", isolated_appdata );

    // Start local mock WebDAV server to verify post-exit auto-sync too
    WSADATA wsa;
    WSAStartup ( MAKEWORD ( 2, 2 ), &wsa );
    MockDav md = { 0 };
    sv_path_join ( md.root_dir, sizeof ( md.root_dir ), root, "E2EWebDav" );
    char srv_sv[ SV_MAX_PATH ];
    sv_path_join ( srv_sv, sizeof ( srv_sv ), md.root_dir, "GameSaver" );
    sv_ensure_dir ( srv_sv );
    md.srv                  = socket ( AF_INET, SOCK_STREAM, IPPROTO_TCP );
    struct sockaddr_in addr = { .sin_family = AF_INET, .sin_addr.s_addr = htonl ( INADDR_LOOPBACK ), .sin_port = 0 };
    bind ( md.srv, (struct sockaddr*) &addr, sizeof ( addr ) );
    listen ( md.srv, 8 );
    int alen = sizeof ( addr );
    getsockname ( md.srv, (struct sockaddr*) &addr, &alen );
    md.port      = ntohs ( addr.sin_port );
    HANDLE h_dav = CreateThread ( nullptr, 0, mock_dav_thread, &md, 0, nullptr );

    // Setup temporary config + custom game watching a self-copied dummy exe
    char save_dir[ SV_MAX_PATH ], save_file[ SV_MAX_PATH ], dummy_exe[ SV_MAX_PATH ];
    sv_path_join ( save_dir, sizeof ( save_dir ), root, "E2EGameSaves" );
    sv_ensure_dir ( save_dir );
    sv_path_join ( save_file, sizeof ( save_file ), save_dir, "autosave.bin" );
    char opt_file[ SV_MAX_PATH ];
    sv_path_join ( opt_file, sizeof ( opt_file ), save_dir, "settings.json" );
    sv_write_entire_file ( opt_file, "OPTIONS", 7 );

    char self_exe[ SV_MAX_PATH ] = "";
    GetModuleFileNameA ( nullptr, self_exe, sizeof ( self_exe ) );
    sv_path_join ( dummy_exe, sizeof ( dummy_exe ), root, "sv_dummy_game_test.exe" );
    CHECK ( sv_copy_file ( self_exe, dummy_exe ), "Prepared self-contained dummy game exe" );

    SvConfig cfg;
    sv_config_defaults ( &cfg );
    sv_path_join ( cfg.backup_dir, sizeof ( cfg.backup_dir ), root, "E2EBackups" );
    cfg.monitor_poll_ms        = 500;
    cfg.monitor_settle_ms      = 300;
    cfg.monitor_notify         = false;
    cfg.auto_sync_after_backup = true;
    cfg.webdav.enabled         = true;
    snprintf ( cfg.webdav.url, sizeof ( cfg.webdav.url ), "http://127.0.0.1:%d/GameSaver", md.port );
    sv_strlcpy ( cfg.webdav.username, "u", sizeof ( cfg.webdav.username ) );
    sv_strlcpy ( cfg.webdav.password, "p", sizeof ( cfg.webdav.password ) );
    sv_config_save ( &cfg, nullptr );

    SvGameEntry cg = { 0 };
    sv_strlcpy ( cg.id, "custom_e2e_dummy", sizeof ( cg.id ) );
    sv_strlcpy ( cg.title, "E2E Dummy Game", sizeof ( cg.title ) );
    sv_strlcpy ( cg.platform, "Custom", sizeof ( cg.platform ) );
    cg.is_custom    = true;
    cg.auto_monitor = true;
    sv_strlist_init ( &cg.win_templates );
    sv_strlist_init ( &cg.reg_templates );
    sv_strlist_init ( &cg.exe_names );
    sv_strlist_push ( &cg.win_templates, save_dir );
    sv_strlist_push ( &cg.exe_names, "sv_dummy_game_test.exe" );
    sv_custom_games_save ( nullptr, &cg, 1 );
    sv_game_entry_free ( &cg );
    SetEnvironmentVariableA ( "GAMESAVER_SKIP_LAUNCHERS", nullptr );

    sv_agent_send_cmd ( "QUIT", nullptr, 0 );
    Sleep ( 250 );
    CHECK ( sv_agent_launch_if_needed (), "Launched agent for E2E monitor test" );
    SvAgentStatus st = { 0 };
    for ( int i = 0; i < 40; ++i )
    {
        if ( sv_agent_query_status ( &st ) && st.connected && st.ready )
            break;
        Sleep ( 100 );
    }
    CHECK ( st.connected && st.ready && st.watched_games >= 1, "Agent ready with watched game for E2E" );

    // Launch dummy game for ~1.4 seconds so agent detects launch, then exits
    wchar_t* wexe = sv_utf8_to_wide ( dummy_exe );
    wchar_t  cmd[ SV_MAX_PATH + 64 ];
    _snwprintf ( cmd, SV_MAX_PATH + 64, L"\"%ls\" --dummy-game 1400", wexe );
    STARTUPINFOW        si = { .cb = sizeof ( si ), .dwFlags = STARTF_USESHOWWINDOW, .wShowWindow = SW_HIDE };
    PROCESS_INFORMATION pi = { 0 };
    BOOL                spawned =
        CreateProcessW ( nullptr, cmd, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi );
    CHECK ( spawned != FALSE, "Spawned dummy game process" );
    if ( spawned )
    {
        PROCESS_INFORMATION second = { 0 };
        _snwprintf ( cmd, SV_MAX_PATH + 64, L"\"%ls\" --dummy-game 3500", wexe );
        BOOL overlapping =
            CreateProcessW ( nullptr, cmd, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &second );
        CHECK ( overlapping, "Spawned overlapping process for the same game" );
        // At monitor startup the directory contained only settings.
        sv_write_entire_file ( save_file, "E2E_BEFORE_EXIT", 15 );
        WaitForSingleObject ( pi.hProcess, 8000 );
        CloseHandle ( pi.hThread );
        CloseHandle ( pi.hProcess );
        if ( overlapping )
        {
            Sleep ( 900 );
            SvBackupGameGroup* early       = nullptr;
            size_t             early_count = 0;
            sv_list_backups ( &cfg, &early, &early_count );
            CHECK (
                early_count == 0 && sv_agent_query_status ( &st ) && st.active_games == 1,
                "First process exit leaves the game active without creating a backup"
            );
            sv_backup_groups_free ( early, early_count );
            WaitForSingleObject ( second.hProcess, 8000 );
            CloseHandle ( second.hThread );
            CloseHandle ( second.hProcess );
        }
    }
    free ( wexe );

    // Wait up to 4s for agent settle + auto backup + cloud upload
    SvBackupGameGroup* groups = nullptr;
    size_t             gcnt   = 0;
    for ( int i = 0; i < 40; ++i )
    {
        sv_list_backups ( &cfg, &groups, &gcnt );
        if ( gcnt > 0 )
            break;
        sv_backup_groups_free ( groups, gcnt );
        groups = nullptr;
        gcnt   = 0;
        Sleep ( 100 );
    }
    CHECK (
        gcnt == 1 && groups[ 0 ].version_count == 1 && strcmp ( groups[ 0 ].game_id, "custom_e2e_dummy" ) == 0,
        "Agent detected game exit and performed immediate auto-backup"
    );

    if ( gcnt == 1 && groups[ 0 ].version_count == 1 )
    {
        char first[ SV_MAX_PATH ], skipped[ SV_MAX_PATH ];
        sv_path_join ( first, sizeof ( first ), groups[ 0 ].versions[ 0 ].full_path, "path1\\autosave.bin" );
        sv_path_join ( skipped, sizeof ( skipped ), groups[ 0 ].versions[ 0 ].full_path, "path1\\settings.json" );
        CHECK (
            sv_file_exists ( first ) && !sv_file_exists ( skipped ),
            "Exit monitoring caught the first playable save without the startup options"
        );
    }
    // Wait briefly for post-backup WebDAV upload file to land
    char dav_game_dir[ SV_MAX_PATH ];
    sv_path_join ( dav_game_dir, sizeof ( dav_game_dir ), srv_sv, "custom_e2e_dummy" );
    bool cloud_uploaded = false;
    for ( int i = 0; i < 30; ++i )
    {
        uint64_t fcnt = 0;
        sv_walk_stats ( dav_game_dir, false, nullptr, nullptr, &fcnt );
        if ( fcnt >= 1 )
        {
            cloud_uploaded = true;
            break;
        }
        Sleep ( 100 );
    }
    CHECK ( cloud_uploaded, "Agent immediately synced backup to WebDAV after game exit" );
    sv_backup_groups_free ( groups, gcnt );

    sv_agent_send_cmd ( "QUIT", nullptr, 0 );
    Sleep ( 250 );
    InterlockedExchange ( &md.stop, 1 );
    WaitForSingleObject ( h_dav, 2000 );
    CloseHandle ( h_dav );
    closesocket ( md.srv );
    WSACleanup ();
    SetEnvironmentVariableA ( "SAVEVAULT_APPDATA_DIR", nullptr );
}

static void test_logging_and_multiplatform ( const char* root )
{
    printf ( "--- test_logging_and_multiplatform ---\n" );
    CHECK ( sv_log_clear (), "sv_log_clear succeeds" );
    SV_LOG_INFO ( "测试", "普通信息日志 line1\nline2" );
    SV_LOG_WARN ( "测试", "警告日志 %d", 42 );
    SV_LOG_ERR ( "测试", "错误日志 %s", "boom" );

    char log_path[ SV_MAX_PATH ] = "";
    sv_log_get_path ( log_path, sizeof ( log_path ) );
    CHECK ( sv_file_exists ( log_path ), "Log file created at gamesaver.log" );

    char* tail = sv_log_read_tail ( 4096 );
    CHECK (
        tail != nullptr && strstr ( tail, "[INFO] [测试] 普通信息日志 line1 line2" ) != nullptr
            && strstr ( tail, "[WARN] [测试] 警告日志 42" ) != nullptr
            && strstr ( tail, "[ERROR] [测试] 错误日志 boom" ) != nullptr,
        "sv_log_read_tail contains sanitized INFO/WARN/ERROR entries"
    );
    free ( tail );

    CHECK ( sv_log_clear (), "sv_log_clear truncates log" );
    tail = sv_log_read_tail ( 4096 );
    CHECK ( tail != nullptr && tail[ 0 ] == '\0', "Cleared log reads empty" );
    free ( tail );

    // Multi-platform classification checks
    SvLauncherInfo li;
    sv_launcher_init ( &li );
    char epic_dir[ SV_MAX_PATH ], egstore[ SV_MAX_PATH ], ubi_dir[ SV_MAX_PATH ], ubi_state[ SV_MAX_PATH ];
    sv_path_join ( epic_dir, sizeof ( epic_dir ), root, "EpicGameInst" );
    sv_path_join ( egstore, sizeof ( egstore ), epic_dir, ".egstore" );
    sv_ensure_dir ( egstore );
    sv_path_join ( ubi_dir, sizeof ( ubi_dir ), root, "UbiGameInst" );
    sv_ensure_dir ( ubi_dir );
    sv_path_join ( ubi_state, sizeof ( ubi_state ), ubi_dir, "uplay_install.state" );
    sv_write_entire_file ( ubi_state, "1", 1 );

    SvResolvedPath xbox_rp = { 0 };
    sv_strlcpy (
        xbox_rp.resolved,
        "C:\\Users\\test\\AppData\\Local\\Packages\\Game_8wekyb\\SystemAppData\\wgs\\123",
        sizeof ( xbox_rp.resolved )
    );
    CHECK (
        strcmp ( sv_launcher_detect_platform ( &li, "", &xbox_rp, 1, "PC" ), "Xbox" ) == 0,
        "Detects Xbox from SystemAppData\\wgs save path"
    );
    CHECK (
        strcmp ( sv_launcher_detect_platform ( &li, "D:\\XboxGames\\Starfield\\Content", nullptr, 0, "PC" ), "Xbox" )
            == 0,
        "Detects Xbox from XboxGames install path"
    );
    CHECK (
        strcmp ( sv_launcher_detect_platform ( &li, epic_dir, nullptr, 0, "PC" ), "Epic" ) == 0,
        "Detects Epic from .egstore signature"
    );
    CHECK (
        strcmp ( sv_launcher_detect_platform ( &li, "D:\\EA Games\\Mass Effect", nullptr, 0, "PC" ), "EA" ) == 0,
        "Detects EA from EA Games install path"
    );
    CHECK (
        strcmp ( sv_launcher_detect_platform ( &li, ubi_dir, nullptr, 0, "PC" ), "Ubisoft" ) == 0,
        "Detects Ubisoft from uplay_install.state signature"
    );
    CHECK (
        strcmp (
            sv_launcher_detect_platform ( &li, "D:\\Rockstar Games\\Red Dead Redemption 2", nullptr, 0, "PC" ),
            "Rockstar"
        ) == 0,
        "Detects Rockstar from Rockstar Games install path"
    );
    CHECK (
        strcmp ( sv_launcher_detect_platform ( &li, "D:\\GOG Galaxy\\Games\\Cyberpunk", nullptr, 0, "PC" ), "GOG" )
            == 0,
        "Detects GOG from GOG Galaxy install path"
    );
    CHECK (
        strcmp (
            sv_launcher_detect_platform ( &li, "D:\\SteamLibrary\\steamapps\\common\\EldenRing", nullptr, 0, "PC" ),
            "Steam"
        ) == 0,
        "Detects Steam from steamapps\\common install path"
    );
    CHECK (
        strcmp ( sv_launcher_detect_platform ( &li, epic_dir, nullptr, 0, "Custom" ), "Custom" ) == 0,
        "Preserves Custom platform"
    );
    sv_launcher_free ( &li );
}

typedef struct TestProgRec
{
    CRITICAL_SECTION cs;
    bool             cs_init;
    int              calls;
    bool             saw_local;
    bool             saw_cloud_scan;
    bool             saw_cloud_up;
    bool             saw_cloud_down;
    int              max_local_games_done;
    bool             local_went_backwards;
    SvProgressInfo   last;
} TestProgRec;

static void test_progress_cb ( void* ctx, const SvProgressInfo* info )
{
    TestProgRec* r = (TestProgRec*) ctx;
    if ( !r || !info )
        return;
    if ( r->cs_init )
        EnterCriticalSection ( &r->cs );
    r->calls++;
    if ( info->phase == SV_PROG_LOCAL_BACKUP )
    {
        r->saw_local = true;
        if ( info->overall_games_done < r->max_local_games_done )
            r->local_went_backwards = true;
        if ( info->overall_games_done > r->max_local_games_done )
            r->max_local_games_done = info->overall_games_done;
    }
    else if ( info->phase == SV_PROG_CLOUD_SCAN )
        r->saw_cloud_scan = true;
    else if ( info->phase == SV_PROG_CLOUD_UPLOAD )
        r->saw_cloud_up = true;
    else if ( info->phase == SV_PROG_CLOUD_DOWNLOAD )
        r->saw_cloud_down = true;
    r->last = *info;
    if ( r->cs_init )
        LeaveCriticalSection ( &r->cs );
}

static void test_scheduled_sync_and_progress ( const char* root )
{
    printf ( "--- test_scheduled_sync_and_progress ---\n" );

    // 1. Config persistence & clamping for scheduled sync/upload fields
    SvConfig def_cfg;
    sv_config_defaults ( &def_cfg );
    CHECK (
        !def_cfg.scheduled_sync_enabled && def_cfg.scheduled_type == SV_SCHED_TYPE_INTERVAL
            && def_cfg.scheduled_interval_min == 60 && def_cfg.scheduled_hour == 22 && def_cfg.scheduled_minute == 0
            && def_cfg.scheduled_action == SV_SCHED_BACKUP_AND_UPLOAD && def_cfg.scheduled_anchor_unix == 0
            && def_cfg.last_scheduled_run_unix == 0,
        "Scheduled sync defaults: disabled, interval 60 min, 22:00, BACKUP_AND_UPLOAD, anchor=0, last_run=0"
    );

    char scfg_path[ SV_MAX_PATH ];
    sv_path_join ( scfg_path, sizeof ( scfg_path ), root, "sched_cfg.json" );
    def_cfg.scheduled_sync_enabled  = true;
    def_cfg.scheduled_type          = SV_SCHED_TYPE_DAILY_AT;
    def_cfg.scheduled_interval_min  = 30;
    def_cfg.scheduled_hour          = 21;
    def_cfg.scheduled_minute        = 45;
    def_cfg.scheduled_action        = SV_SCHED_CLOUD_SYNC_BIDIR;
    def_cfg.scheduled_anchor_unix   = 1796149000ULL;
    def_cfg.last_scheduled_run_unix = 1796150000ULL;
    CHECK ( sv_config_save ( &def_cfg, scfg_path ), "Save scheduled config" );
    SvConfig loaded = { 0 };
    CHECK (
        sv_config_load ( &loaded, scfg_path ) && loaded.scheduled_sync_enabled == true
            && loaded.scheduled_type == SV_SCHED_TYPE_DAILY_AT && loaded.scheduled_interval_min == 30
            && loaded.scheduled_hour == 21 && loaded.scheduled_minute == 45
            && loaded.scheduled_action == SV_SCHED_CLOUD_SYNC_BIDIR && loaded.scheduled_anchor_unix == 1796149000ULL
            && loaded.last_scheduled_run_unix == 1796150000ULL,
        "Load scheduled config preserves scheduled_sync_enabled=true and metadata"
    );

    // Clamping test
    char sclamp_path[ SV_MAX_PATH ];
    sv_path_join ( sclamp_path, sizeof ( sclamp_path ), root, "sched_clamp.json" );
    const char* raw_sc = "{\"scheduled_sync_enabled\":true,\"scheduled_type\":99,\"scheduled_interval_min\":0,"
                         "\"scheduled_hour\":-5,\"scheduled_minute\":-1,\"scheduled_action\":99}";
    sv_write_entire_file ( sclamp_path, raw_sc, strlen ( raw_sc ) );
    SvConfig sclamped = { 0 };
    CHECK (
        sv_config_load ( &sclamped, sclamp_path ) && sclamped.scheduled_type == SV_SCHED_TYPE_INTERVAL
            && sclamped.scheduled_interval_min == 1 && sclamped.scheduled_hour == 0 && sclamped.scheduled_minute == 0
            && sclamped.scheduled_action == SV_SCHED_BACKUP_AND_UPLOAD,
        "Scheduled lower clamping (interval=1, hour=0, min=0) and invalid enum fallbacks"
    );

    const char* raw_sc2 = "{\"scheduled_interval_min\":5000,\"scheduled_hour\":25,\"scheduled_minute\":75}";
    sv_write_entire_file ( sclamp_path, raw_sc2, strlen ( raw_sc2 ) );
    CHECK (
        sv_config_load ( &sclamped, sclamp_path ) && sclamped.scheduled_interval_min == 1440
            && sclamped.scheduled_hour == 23 && sclamped.scheduled_minute == 59,
        "Scheduled upper clamping (interval=1440, hour=23, min=59)"
    );

    // 2. sv_schedule_is_due & sv_schedule_next_run_unix edge cases
    SvConfig due_cfg;
    sv_config_defaults ( &due_cfg );
    due_cfg.scheduled_interval_min = 15;
    CHECK ( !sv_schedule_is_due ( &due_cfg, 1000000ULL ), "Schedule disabled -> not due" );
    CHECK ( sv_schedule_next_run_unix ( &due_cfg, 1000000ULL ) == 0ULL, "Schedule disabled -> next_run=0" );
    due_cfg.scheduled_sync_enabled  = true;
    due_cfg.last_scheduled_run_unix = 0;
    due_cfg.scheduled_anchor_unix   = 0;
    CHECK ( sv_schedule_is_due ( &due_cfg, 1000000ULL ), "Schedule enabled & never run -> due immediately" );
    due_cfg.last_scheduled_run_unix = 1000000ULL;
    CHECK ( !sv_schedule_is_due ( &due_cfg, 1000899ULL ), "Elapsed 899s < 900s -> not due" );
    CHECK ( sv_schedule_is_due ( &due_cfg, 1000900ULL ), "Elapsed 900s == 15m -> due" );
    CHECK (
        sv_schedule_next_run_unix ( &due_cfg, 1000500ULL ) == 1000900ULL,
        "Interval next_run equals last_run + 900s"
    );
    CHECK ( !sv_schedule_is_due ( &due_cfg, 999000ULL ), "Clock skew (now < last_run) -> safe false" );

    // 2b. Daily clock time (SV_SCHED_TYPE_DAILY_AT) edge cases
    struct tm d1_tm = {
        .tm_year  = 2026 - 1900,
        .tm_mon   = 5,
        .tm_mday  = 15,
        .tm_hour  = 22,
        .tm_min   = 30,
        .tm_sec   = 0,
        .tm_isdst = -1
    };
    uint64_t  day1_22_30 = (uint64_t) mktime ( &d1_tm );
    struct tm d2_tm      = {
        .tm_year  = 2026 - 1900,
        .tm_mon   = 5,
        .tm_mday  = 16,
        .tm_hour  = 22,
        .tm_min   = 30,
        .tm_sec   = 0,
        .tm_isdst = -1
    };
    uint64_t day2_22_30 = (uint64_t) mktime ( &d2_tm );

    SvConfig daily_cfg;
    sv_config_defaults ( &daily_cfg );
    daily_cfg.scheduled_sync_enabled = true;
    daily_cfg.scheduled_type         = SV_SCHED_TYPE_DAILY_AT;
    daily_cfg.scheduled_hour         = 22;
    daily_cfg.scheduled_minute       = 30;
    CHECK ( !sv_schedule_is_due ( &daily_cfg, day1_22_30 - 1ULL ), "Daily 22:30 not due at 22:29:59" );
    CHECK (
        sv_schedule_next_run_unix ( &daily_cfg, day1_22_30 - 1ULL ) == day1_22_30,
        "Daily next_run before target is today 22:30"
    );
    CHECK ( sv_schedule_is_due ( &daily_cfg, day1_22_30 ), "Daily 22:30 due exactly at 22:30:00" );
    CHECK ( sv_schedule_is_due ( &daily_cfg, day1_22_30 + 45ULL ), "Daily 22:30 due at 22:30:45" );

    daily_cfg.last_scheduled_run_unix = day1_22_30;
    CHECK ( !sv_schedule_is_due ( &daily_cfg, day1_22_30 ), "Already ran today -> not due again at 22:30:00" );
    CHECK ( !sv_schedule_is_due ( &daily_cfg, day1_22_30 + 5399ULL ), "Already ran today -> not due at 23:59:59" );
    CHECK ( !sv_schedule_is_due ( &daily_cfg, day2_22_30 - 1ULL ), "Next day 22:29:59 -> not due yet" );
    CHECK (
        sv_schedule_next_run_unix ( &daily_cfg, day1_22_30 + 300ULL ) == day2_22_30,
        "After today run -> next_run is tomorrow 22:30"
    );
    CHECK ( sv_schedule_is_due ( &daily_cfg, day2_22_30 ), "Next day 22:30:00 -> due again" );

    daily_cfg.last_scheduled_run_unix = 0;
    daily_cfg.scheduled_anchor_unix   = day1_22_30 + 1800ULL; // Enabled/edited at 23:00
    CHECK (
        !sv_schedule_is_due ( &daily_cfg, day1_22_30 + 1800ULL ),
        "Enabled at 23:00 after today 22:30 passed -> waits until tomorrow"
    );
    CHECK (
        sv_schedule_next_run_unix ( &daily_cfg, day1_22_30 + 1800ULL ) == day2_22_30,
        "Enabled at 23:00 -> next_run is tomorrow 22:30"
    );
    CHECK ( sv_schedule_is_due ( &daily_cfg, day2_22_30 ), "Enabled at 23:00 -> becomes due tomorrow 22:30" );

    // 3. Scheduled execution + progress callback counts with local mock WebDAV & local OneDrive
    char sched_root[ SV_MAX_PATH ], sched_app[ SV_MAX_PATH ], save_dir[ SV_MAX_PATH ], save_file[ SV_MAX_PATH ];
    sv_path_join ( sched_root, sizeof ( sched_root ), root, "SchedTest" );
    sv_path_join ( sched_app, sizeof ( sched_app ), sched_root, "AppData" );
    sv_path_join ( save_dir, sizeof ( save_dir ), sched_root, "GameSaves" );
    sv_ensure_dir ( sched_app );
    sv_ensure_dir ( save_dir );
    sv_path_join ( save_file, sizeof ( save_file ), save_dir, "slot0.sav" );
    sv_write_entire_file ( save_file, "SCHED_SAVE_V1", 13 );

    char prev_app[ SV_MAX_PATH ] = "";
    GetEnvironmentVariableA ( "GAMESAVER_APPDATA_DIR", prev_app, sizeof ( prev_app ) );
    SetEnvironmentVariableA ( "GAMESAVER_APPDATA_DIR", sched_app );

    WSADATA wsa;
    WSAStartup ( MAKEWORD ( 2, 2 ), &wsa );
    MockDav md = { 0 };
    sv_path_join ( md.root_dir, sizeof ( md.root_dir ), sched_root, "DavSrv" );
    char srv_sv[ SV_MAX_PATH ];
    sv_path_join ( srv_sv, sizeof ( srv_sv ), md.root_dir, "GameSaver" );
    sv_ensure_dir ( srv_sv );
    md.srv                  = socket ( AF_INET, SOCK_STREAM, IPPROTO_TCP );
    struct sockaddr_in addr = { .sin_family = AF_INET, .sin_addr.s_addr = htonl ( INADDR_LOOPBACK ), .sin_port = 0 };
    bind ( md.srv, (struct sockaddr*) &addr, sizeof ( addr ) );
    listen ( md.srv, 16 );
    int alen = sizeof ( addr );
    getsockname ( md.srv, (struct sockaddr*) &addr, &alen );
    md.port      = ntohs ( addr.sin_port );
    HANDLE h_dav = CreateThread ( nullptr, 0, mock_dav_thread, &md, 0, nullptr );

    SvConfig rcfg;
    sv_config_defaults ( &rcfg );
    sv_path_join ( rcfg.backup_dir, sizeof ( rcfg.backup_dir ), sched_root, "Backups" );
    rcfg.scheduled_sync_enabled = true;
    rcfg.scheduled_interval_min = 10;
    rcfg.scheduled_action       = SV_SCHED_BACKUP_AND_UPLOAD;

    SvGameEntry cg = { 0 };
    sv_strlcpy ( cg.id, "custom_sched_1", sizeof ( cg.id ) );
    sv_strlcpy ( cg.title, "Scheduled Test Game", sizeof ( cg.title ) );
    sv_strlcpy ( cg.platform, "Custom", sizeof ( cg.platform ) );
    cg.is_custom = true;
    sv_strlist_init ( &cg.win_templates );
    sv_strlist_init ( &cg.reg_templates );
    sv_strlist_init ( &cg.exe_names );
    sv_strlist_push ( &cg.win_templates, save_dir );

    SvGameDb empty_db;
    sv_gamedb_init ( &empty_db );
    SvLauncherInfo empty_li;
    sv_launcher_init ( &empty_li );

    // 3a) SV_SCHED_BACKUP_AND_UPLOAD without cloud enabled -> local backup succeeds, cloud_skipped=true
    SvScheduleResult sres       = { 0 };
    TestProgRec      prec       = { 0 };
    char             err[ 256 ] = "";
    CHECK (
        sv_run_scheduled_task (
            &rcfg,
            &empty_db,
            &empty_li,
            &cg,
            1,
            test_progress_cb,
            &prec,
            &sres,
            err,
            sizeof ( err )
        ) == SV_OK
            && sres.games_backed_up == 1 && sres.uploaded == 0 && sres.cloud_skipped && rcfg.last_scheduled_run_unix > 0
            && prec.saw_local,
        "Scheduled BACKUP_AND_UPLOAD without cloud backs up locally and sets cloud_skipped"
    );

    // 3b) Enable WebDAV + Local OneDrive (redundant multi-cloud), run SV_SCHED_CLOUD_UPLOAD_ONLY
    char local_od[ SV_MAX_PATH ];
    sv_path_join ( local_od, sizeof ( local_od ), sched_root, "LocalOD" );
    sv_ensure_dir ( local_od );
    rcfg.webdav.enabled = true;
    snprintf ( rcfg.webdav.url, sizeof ( rcfg.webdav.url ), "http://127.0.0.1:%d/GameSaver", md.port );
    sv_strlcpy ( rcfg.webdav.username, "u", sizeof ( rcfg.webdav.username ) );
    sv_strlcpy ( rcfg.webdav.password, "p", sizeof ( rcfg.webdav.password ) );
    sv_onedrive_bind_local_dir ( &rcfg.onedrive, local_od, err, sizeof ( err ) );
    rcfg.redundant_cloud_backup = true;
    rcfg.scheduled_action       = SV_SCHED_CLOUD_UPLOAD_ONLY;

    memset ( &prec, 0, sizeof ( prec ) );
    CHECK (
        sv_run_scheduled_task (
            &rcfg,
            &empty_db,
            &empty_li,
            &cg,
            1,
            test_progress_cb,
            &prec,
            &sres,
            err,
            sizeof ( err )
        ) == SV_OK
            && sres.games_backed_up == 0 && sres.uploaded == 2 && sres.downloaded == 0 && prec.saw_cloud_up
            && prec.last.overall_games_done == 1 && prec.last.overall_games_total == 1
            && prec.last.overall_items_done == 2 && prec.last.overall_items_total == 2 && prec.last.cur_done == 1
            && prec.last.cur_total == 1,
        "Scheduled CLOUD_UPLOAD_ONLY counts one game version across two cloud transfers"
    );

    // 3c) Zero-op CLOUD_UPLOAD_ONLY (already synced) still completes to 100%
    memset ( &prec, 0, sizeof ( prec ) );
    CHECK (
        sv_run_scheduled_task (
            &rcfg,
            &empty_db,
            &empty_li,
            &cg,
            1,
            test_progress_cb,
            &prec,
            &sres,
            err,
            sizeof ( err )
        ) == SV_OK
            && sres.uploaded == 0 && sres.downloaded == 0 && prec.last.overall_games_total > 0
            && prec.last.overall_games_done == prec.last.overall_games_total
            && prec.last.overall_items_done == prec.last.overall_items_total,
        "Zero-op CLOUD_UPLOAD_ONLY completes progress to 100%"
    );

    // 3d) Concurrent local backup (2 games, concurrency=2) never reports backwards overall progress
    char save_dir2[ SV_MAX_PATH ], save_file2[ SV_MAX_PATH ];
    sv_path_join ( save_dir2, sizeof ( save_dir2 ), sched_root, "GameSaves2" );
    sv_ensure_dir ( save_dir2 );
    sv_path_join ( save_file2, sizeof ( save_file2 ), save_dir2, "slot1.sav" );
    sv_write_entire_file ( save_file2, "SCHED_SAVE_2", 12 );
    SvGameEntry cgs[ 2 ] = { 0 };
    cgs[ 0 ]             = cg;
    sv_strlcpy ( cgs[ 1 ].id, "custom_sched_2", sizeof ( cgs[ 1 ].id ) );
    sv_strlcpy ( cgs[ 1 ].title, "Scheduled Test Game 2", sizeof ( cgs[ 1 ].title ) );
    sv_strlcpy ( cgs[ 1 ].platform, "Custom", sizeof ( cgs[ 1 ].platform ) );
    cgs[ 1 ].is_custom = true;
    sv_strlist_init ( &cgs[ 1 ].win_templates );
    sv_strlist_init ( &cgs[ 1 ].reg_templates );
    sv_strlist_init ( &cgs[ 1 ].exe_names );
    sv_strlist_push ( &cgs[ 1 ].win_templates, save_dir );
    sv_strlist_push ( &cgs[ 1 ].win_templates, save_dir2 );
    rcfg.local_backup_concurrency = 2;
    rcfg.scheduled_action         = SV_SCHED_BACKUP_AND_UPLOAD;
    memset ( &prec, 0, sizeof ( prec ) );
    InitializeCriticalSection ( &prec.cs );
    prec.cs_init = true;
    CHECK (
        sv_run_scheduled_task (
            &rcfg,
            &empty_db,
            &empty_li,
            cgs,
            2,
            test_progress_cb,
            &prec,
            &sres,
            err,
            sizeof ( err )
        ) == SV_OK
            && sres.games_backed_up == 2 && !prec.local_went_backwards,
        "Concurrent scheduled backup overall progress is monotonically non-decreasing"
    );
    DeleteCriticalSection ( &prec.cs );
    sv_game_entry_free ( &cgs[ 1 ] );

    // 3e) Wipe local backups, run SV_SCHED_CLOUD_SYNC_BIDIR -> downloads 1 unique version and unpacks
    sv_remove_tree ( rcfg.backup_dir );
    sv_ensure_dir ( rcfg.backup_dir );
    rcfg.scheduled_action = SV_SCHED_CLOUD_SYNC_BIDIR;
    memset ( &prec, 0, sizeof ( prec ) );
    CHECK (
        sv_run_scheduled_task (
            &rcfg,
            &empty_db,
            &empty_li,
            &cg,
            1,
            test_progress_cb,
            &prec,
            &sres,
            err,
            sizeof ( err )
        ) == SV_OK
            && sres.downloaded >= 1 && prec.saw_cloud_down
            && prec.last.overall_items_done == prec.last.overall_items_total
            && prec.last.overall_games_done == prec.last.overall_games_total,
        "Scheduled CLOUD_SYNC_BIDIR restores from cloud and counts skipped duplicate download toward completion"
    );

    // 3f) Agent E2E automatic scheduled execution + explicit RUN_SCHED pipe command
    char agent_app[ SV_MAX_PATH ], agent_bk[ SV_MAX_PATH ];
    sv_path_join ( agent_app, sizeof ( agent_app ), sched_root, "AgentAppData" );
    sv_path_join ( agent_bk, sizeof ( agent_bk ), sched_root, "AgentBackups" );
    sv_ensure_dir ( agent_app );
    SetEnvironmentVariableA ( "GAMESAVER_APPDATA_DIR", agent_app );
    SetEnvironmentVariableA ( "GAMESAVER_SKIP_LAUNCHERS", "1" );

    SvConfig acfg;
    sv_config_defaults ( &acfg );
    sv_strlcpy ( acfg.backup_dir, agent_bk, sizeof ( acfg.backup_dir ) );
    sv_path_join ( acfg.db_path, sizeof ( acfg.db_path ), agent_app, "games_db.svdb" );
    sv_gamedb_save ( &empty_db, acfg.db_path );
    acfg.monitor_poll_ms         = 500;
    acfg.monitor_notify          = false;
    acfg.scheduled_sync_enabled  = true;
    acfg.scheduled_interval_min  = 5;
    acfg.scheduled_action        = SV_SCHED_BACKUP_AND_UPLOAD;
    acfg.last_scheduled_run_unix = 0;
    acfg.webdav.enabled          = true;
    snprintf ( acfg.webdav.url, sizeof ( acfg.webdav.url ), "http://127.0.0.1:%d/GameSaver", md.port );
    sv_strlcpy ( acfg.webdav.username, "u", sizeof ( acfg.webdav.username ) );
    sv_strlcpy ( acfg.webdav.password, "p", sizeof ( acfg.webdav.password ) );
    sv_config_save ( &acfg, nullptr );
    sv_custom_games_save ( nullptr, &cg, 1 );

    sv_agent_send_cmd ( "QUIT", nullptr, 0 );
    Sleep ( 200 );
    bool launched = sv_agent_launch_if_needed ();
    CHECK ( launched, "Launch isolated gs.exe for scheduled E2E" );
    if ( launched )
    {
        SvConfig loaded_acfg;
        CHECK (
            sv_config_load ( &loaded_acfg, nullptr ) && loaded_acfg.scheduled_sync_enabled,
            "scheduled_sync_enabled=true persists through sv_config_save/sv_config_load"
        );

        // Wait up to 15s for due scheduled backup+upload to back up custom_sched_1 automatically in agent
        bool ran = false;
        for ( int w = 0; w < 75; ++w )
        {
            SvBackupGameGroup* bg  = nullptr;
            size_t             bgc = 0;
            if ( sv_list_backups ( &acfg, &bg, &bgc ) )
            {
                for ( size_t gi = 0; gi < bgc; ++gi )
                {
                    if ( strcmp ( bg[ gi ].game_id, "custom_sched_1" ) == 0 && bg[ gi ].version_count >= 1 )
                    {
                        ran = true;
                        break;
                    }
                }
            }
            sv_backup_groups_free ( bg, bgc );
            if ( ran )
                break;
            Sleep ( 200 );
        }
        CHECK ( ran, "Background agent automatically runs due scheduled backup+upload" );

        // Wait for sched_running to settle before testing subsequent RUN_SCHED dedup
        for ( int w = 0; w < 50; ++w )
        {
            SvAgentStatus st_ag = { 0 };
            if ( sv_agent_query_status ( &st_ag ) && st_ag.connected && !st_ag.sched_running )
                break;
            Sleep ( 200 );
        }

        char reply[ 64 ] = "";
        CHECK (
            sv_agent_send_cmd ( "RUN_SCHED", reply, sizeof ( reply ) ) && strncmp ( reply, "OK", 2 ) == 0,
            "Agent acknowledges RUN_SCHED IPC command"
        );
        Sleep ( 1000 );
        SvBackupGameGroup* bg2         = nullptr;
        size_t             bgc2        = 0;
        size_t             custom_vers = 0;
        if ( sv_list_backups ( &acfg, &bg2, &bgc2 ) )
        {
            for ( size_t gi = 0; gi < bgc2; ++gi )
            {
                if ( strcmp ( bg2[ gi ].game_id, "custom_sched_1" ) == 0 )
                {
                    custom_vers = bg2[ gi ].version_count;
                    break;
                }
            }
        }
        CHECK ( custom_vers == 1, "Subsequent RUN_SCHED skips unchanged save (SHA-256 dedup, no duplicate version)" );
        sv_backup_groups_free ( bg2, bgc2 );

        sv_agent_send_cmd ( "QUIT", nullptr, 0 );
        Sleep ( 250 );
    }

    sv_game_entry_free ( &cg );
    SetEnvironmentVariableA ( "GAMESAVER_SKIP_LAUNCHERS", nullptr );
    sv_gamedb_free ( &empty_db );
    sv_launcher_free ( &empty_li );
    InterlockedExchange ( &md.stop, 1 );
    WaitForSingleObject ( h_dav, 2000 );
    CloseHandle ( h_dav );
    closesocket ( md.srv );
    WSACleanup ();
    SetEnvironmentVariableA ( "GAMESAVER_APPDATA_DIR", prev_app[ 0 ] ? prev_app : nullptr );
}

static void test_uninstalled_save_equal_treatment ( const char* root )
{
    printf ( "--- test_uninstalled_save_equal_treatment ---\n" );
    char fake_appdata[ SV_MAX_PATH ], prev_appdata[ SV_MAX_PATH ] = "";
    sv_path_join ( fake_appdata, sizeof ( fake_appdata ), root, "FakeRoamingAppData" );
    char save_dir[ SV_MAX_PATH ], save_file[ SV_MAX_PATH ];
    sv_path_join ( save_dir, sizeof ( save_dir ), fake_appdata, "DeletedGameCo\\Saves" );
    sv_ensure_dir ( save_dir );
    sv_path_join ( save_file, sizeof ( save_file ), save_dir, "slot0.sav" );
    sv_write_entire_file ( save_file, "UNINSTALLED_SAVE_OK", 19 );

    GetEnvironmentVariableA ( "APPDATA", prev_appdata, sizeof ( prev_appdata ) );
    SetEnvironmentVariableA ( "APPDATA", fake_appdata );

    SvGameDb db;
    sv_gamedb_init ( &db );
    db.count   = 1;
    db.entries = (SvGameEntry*) calloc ( 1, sizeof ( SvGameEntry ) );
    sv_strlcpy ( db.entries[ 0 ].id, "steam_998877", sizeof ( db.entries[ 0 ].id ) );
    sv_strlcpy ( db.entries[ 0 ].title, "Deleted Game", sizeof ( db.entries[ 0 ].title ) );
    sv_strlcpy ( db.entries[ 0 ].install_folder, "DeletedGameNonExistent", sizeof ( db.entries[ 0 ].install_folder ) );
    sv_strlcpy ( db.entries[ 0 ].steam_id, "998877", sizeof ( db.entries[ 0 ].steam_id ) );
    sv_strlcpy ( db.entries[ 0 ].platform, "Steam", sizeof ( db.entries[ 0 ].platform ) );
    sv_strlist_init ( &db.entries[ 0 ].win_templates );
    sv_strlist_init ( &db.entries[ 0 ].reg_templates );
    sv_strlist_init ( &db.entries[ 0 ].exe_names );
    sv_strlist_push ( &db.entries[ 0 ].win_templates, "{{p|appdata}}\\DeletedGameCo\\Saves" );

    SvLauncherInfo li;
    sv_launcher_init ( &li );
    SvConfig cfg;
    sv_config_defaults ( &cfg );
    sv_path_join ( cfg.backup_dir, sizeof ( cfg.backup_dir ), root, "UninstBackups" );

    SvDetectedGame* det     = nullptr;
    size_t          det_cnt = 0;
    sv_scan_games ( &db, &li, &cfg, nullptr, 0, false, &det, &det_cnt );
    CHECK (
        cfg.include_uninstalled == true && det_cnt == 1,
        "Fast/startup scan detects uninstalled game whose save files still exist"
    );
    if ( det_cnt == 1 )
    {
        CHECK (
            !det[ 0 ].entry.is_installed && det[ 0 ].path_count == 1 && det[ 0 ].save_size == 19,
            "Uninstalled game save paths and size are populated identically"
        );
    }
    sv_detected_games_free ( det, det_cnt );

    cfg.include_uninstalled = false;
    sv_scan_games ( &db, &li, &cfg, nullptr, 0, false, &det, &det_cnt );
    CHECK ( det_cnt == 1, "Uninstalled game with existing save is never skipped even if legacy flag was false" );
    sv_detected_games_free ( det, det_cnt );

    sv_launcher_free ( &li );
    sv_gamedb_free ( &db );
    SetEnvironmentVariableA ( "APPDATA", prev_appdata[ 0 ] ? prev_appdata : nullptr );
}

static void make_synthetic_backup_ver (
    const SvConfig* cfg,
    const char*     game_id,
    const char*     title,
    const char*     ver_id,
    const char*     payload
)
{
    char gdir[ SV_MAX_PATH ], vdir[ SV_MAX_PATH ], pdir[ SV_MAX_PATH ], fpath[ SV_MAX_PATH ], info[ SV_MAX_PATH ];
    sv_path_join ( gdir, sizeof ( gdir ), cfg->backup_dir, game_id );
    sv_path_join ( vdir, sizeof ( vdir ), gdir, ver_id );
    sv_path_join ( pdir, sizeof ( pdir ), vdir, "path1" );
    sv_ensure_dir ( pdir );
    sv_path_join ( fpath, sizeof ( fpath ), pdir, "save.bin" );
    sv_write_entire_file ( fpath, payload, strlen ( payload ) );
    char json[ 512 ];
    snprintf (
        json,
        sizeof ( json ),
        "{\"game_id\":\"%s\",\"title\":\"%s\",\"backup_size\":%zu,\"created_ms\":1700000000000,\"is_permanent\":false,"
        "\"note\":\"\",\"backup_paths\":[]}",
        game_id,
        title,
        strlen ( payload )
    );
    sv_path_join ( info, sizeof ( info ), vdir, "backup_info.json" );
    sv_write_entire_file ( info, json, strlen ( json ) );
}

static void test_retention_pruning_local_and_cloud ( const char* root )
{
    printf ( "--- test_retention_pruning_local_and_cloud ---\n" );
    CHECK (
        sv_compare_version_ids_asc ( "2026-12-01_10-00-00_2", "2026-12-01_10-00-00_10" ) < 0,
        "Version comparison sorts _2 older than _10 numerically"
    );
    CHECK (
        sv_compare_version_ids_asc ( "damaged", "2026-12-01_10-00-00" ) < 0,
        "Timestamped version IDs sort newer than non-timestamp names"
    );

    char rroot[ SV_MAX_PATH ];
    sv_path_join ( rroot, sizeof ( rroot ), root, "RetentionTest" );
    sv_ensure_dir ( rroot );

    SvConfig cfg;
    sv_config_defaults ( &cfg );
    sv_path_join ( cfg.backup_dir, sizeof ( cfg.backup_dir ), rroot, "Backups" );
    cfg.max_backups = 5;

    const char* gid       = "steam_777001";
    const char* vers[ 6 ] = {
        "2026-12-01_10-00-01",
        "2026-12-01_10-00-02",
        "2026-12-01_10-00-03",
        "2026-12-01_10-00-04",
        "2026-12-01_10-00-05",
        "2026-12-01_10-00-06",
    };
    for ( int i = 0; i < 5; ++i )
    {
        make_synthetic_backup_ver ( &cfg, gid, "Retention Game", vers[ i ], "SAVE_DATA" );
    }

    // Lower max_backups to 2 and prune existing local backups immediately
    cfg.max_backups = 2;
    sv_prune_all_backups ( &cfg );
    SvBackupGameGroup* groups = nullptr;
    size_t             gcnt   = 0;
    CHECK (
        sv_list_backups ( &cfg, &groups, &gcnt ) && gcnt == 1 && groups[ 0 ].version_count == 2
            && strcmp ( groups[ 0 ].versions[ 0 ].version_id, vers[ 4 ] ) == 0
            && strcmp ( groups[ 0 ].versions[ 1 ].version_id, vers[ 3 ] ) == 0,
        "sv_prune_all_backups keeps only newest N=2 local backups and deletes old excess"
    );

    // Start local mock WebDAV + Local OneDrive with old stale v1..v3 already present in cloud
    WSADATA wsa;
    WSAStartup ( MAKEWORD ( 2, 2 ), &wsa );
    MockDav md = { 0 };
    sv_path_join ( md.root_dir, sizeof ( md.root_dir ), rroot, "DavSrv" );
    char srv_sv[ SV_MAX_PATH ], dav_game[ SV_MAX_PATH ];
    sv_path_join ( srv_sv, sizeof ( srv_sv ), md.root_dir, "GameSaver" );
    sv_path_join ( dav_game, sizeof ( dav_game ), srv_sv, gid );
    sv_ensure_dir ( dav_game );
    md.srv                  = socket ( AF_INET, SOCK_STREAM, IPPROTO_TCP );
    struct sockaddr_in addr = { .sin_family = AF_INET, .sin_addr.s_addr = htonl ( INADDR_LOOPBACK ), .sin_port = 0 };
    bind ( md.srv, (struct sockaddr*) &addr, sizeof ( addr ) );
    listen ( md.srv, 16 );
    int alen = sizeof ( addr );
    getsockname ( md.srv, (struct sockaddr*) &addr, &alen );
    md.port      = ntohs ( addr.sin_port );
    HANDLE h_dav = CreateThread ( nullptr, 0, mock_dav_thread, &md, 0, nullptr );

    char local_od[ SV_MAX_PATH ], od_game[ SV_MAX_PATH ], msg[ 256 ] = "";
    sv_path_join ( local_od, sizeof ( local_od ), rroot, "LocalOD" );
    sv_ensure_dir ( local_od );
    cfg.webdav.enabled = true;
    snprintf ( cfg.webdav.url, sizeof ( cfg.webdav.url ), "http://127.0.0.1:%d/GameSaver", md.port );
    sv_strlcpy ( cfg.webdav.username, "u", sizeof ( cfg.webdav.username ) );
    sv_strlcpy ( cfg.webdav.password, "p", sizeof ( cfg.webdav.password ) );
    sv_onedrive_bind_local_dir ( &cfg.onedrive, local_od, msg, sizeof ( msg ) );
    cfg.redundant_cloud_backup = true;
    sv_path_join ( od_game, sizeof ( od_game ), local_od, "game_saver\\steam_777001" );
    sv_ensure_dir ( od_game );

    // Seed stale v1, v2, v3 zip files into both WebDAV and Local OneDrive
    char dummy_stage[ SV_MAX_PATH ], seed_zip[ SV_MAX_PATH ];
    sv_path_join ( dummy_stage, sizeof ( dummy_stage ), rroot, "SeedStage" );
    sv_ensure_dir ( dummy_stage );
    for ( int i = 0; i < 3; ++i )
    {
        SvConfig seed_cfg = cfg;
        sv_strlcpy ( seed_cfg.backup_dir, dummy_stage, sizeof ( seed_cfg.backup_dir ) );
        make_synthetic_backup_ver ( &seed_cfg, gid, "Retention Game", vers[ i ], "OLD" );
        SvBackupGameGroup* sg  = nullptr;
        size_t             sgc = 0;
        sv_list_backups ( &seed_cfg, &sg, &sgc );
        char zname[ 64 ], dav_dst[ SV_MAX_PATH ], od_dst[ SV_MAX_PATH ];
        snprintf ( zname, sizeof ( zname ), "%s.zip", vers[ i ] );
        sv_path_join ( dav_dst, sizeof ( dav_dst ), dav_game, zname );
        sv_path_join ( od_dst, sizeof ( od_dst ), od_game, zname );
        if ( sgc == 1 && sg[ 0 ].version_count > 0 )
        {
            sv_pack_version_zip ( &sg[ 0 ].versions[ 0 ], dav_dst );
            sv_copy_file ( dav_dst, od_dst );
        }
        sv_backup_groups_free ( sg, sgc );
    }
    sv_backup_groups_free ( groups, gcnt );

    // Incremental cloud backup (N=2): stale v1..v3 already pruned locally; deletes v1..v3 from BOTH WebDAV and Local
    // OneDrive
    int                up = 0, down = 0;
    CloudProgressProbe retained = { 0 };
    CHECK (
        sv_cloud_sync_all_ex (
            &cfg,
            SV_CLOUD_NONE,
            SV_SYNC_INCREMENTAL,
            probe_cloud_progress,
            &retained,
            &up,
            &down,
            msg,
            sizeof ( msg )
        ) == SV_OK
            && up == 4,
        "Cloud incremental backup uploads v4 & v5 to both providers"
    );
    CHECK (
        !retained.invalid && !retained.active && retained.prune_total == 6 && retained.pruned[ SV_CLOUD_WEBDAV ] == 3
            && retained.pruned[ SV_CLOUD_ONEDRIVE ] == 3 && retained.transferred[ SV_CLOUD_WEBDAV ] == 2
            && retained.transferred[ SV_CLOUD_ONEDRIVE ] == 2,
        "Provider progress counts six removals separately from four uploads"
    );

    uint64_t dav_fcnt = 0, od_fcnt = 0;
    sv_walk_stats ( dav_game, false, nullptr, nullptr, &dav_fcnt );
    sv_walk_stats ( od_game, false, nullptr, nullptr, &od_fcnt );
    char dav_old[ SV_MAX_PATH ], od_old[ SV_MAX_PATH ], dav_new[ SV_MAX_PATH ], od_new[ SV_MAX_PATH ];
    sv_path_join ( dav_old, sizeof ( dav_old ), dav_game, "2026-12-01_10-00-01.zip" );
    sv_path_join ( od_old, sizeof ( od_old ), od_game, "2026-12-01_10-00-03.zip" );
    sv_path_join ( dav_new, sizeof ( dav_new ), dav_game, "2026-12-01_10-00-05.zip" );
    sv_path_join ( od_new, sizeof ( od_new ), od_game, "2026-12-01_10-00-05.zip" );
    CHECK (
        dav_fcnt == 2 && od_fcnt == 2 && !sv_file_exists ( dav_old ) && !sv_file_exists ( od_old )
            && sv_file_exists ( dav_new ) && sv_file_exists ( od_new ),
        "Cloud pruning deletes old/excess versions and leaves only newest N=2 in both clouds"
    );

    // Seed an extra stale local v1 before bidirectional sync so pre-sync sv_prune_all_backups is also verified
    make_synthetic_backup_ver ( &cfg, gid, "Retention Game", vers[ 0 ], "STALE_LOCAL_V1" );

    // Seed newer v6 and stale v1 on WebDAV, run bidirectional sync (N=2) -> prunes local stale v1, downloads v6,
    // deletes v1 & v4, keeps v5 & v6
    {
        SvConfig seed_cfg = cfg;
        sv_strlcpy ( seed_cfg.backup_dir, dummy_stage, sizeof ( seed_cfg.backup_dir ) );
        make_synthetic_backup_ver ( &seed_cfg, gid, "Retention Game", vers[ 5 ], "NEW_V6" );
        SvBackupGameGroup* sg  = nullptr;
        size_t             sgc = 0;
        sv_list_backups ( &seed_cfg, &sg, &sgc );
        for ( size_t j = 0; j < ( sgc == 1 ? sg[ 0 ].version_count : 0 ); ++j )
        {
            if ( strcmp ( sg[ 0 ].versions[ j ].version_id, vers[ 5 ] ) == 0 )
            {
                sv_path_join ( seed_zip, sizeof ( seed_zip ), dav_game, "2026-12-01_10-00-06.zip" );
                sv_pack_version_zip ( &sg[ 0 ].versions[ j ], seed_zip );
            }
            else if ( strcmp ( sg[ 0 ].versions[ j ].version_id, vers[ 0 ] ) == 0 )
            {
                char stale_zip[ SV_MAX_PATH ];
                sv_path_join ( stale_zip, sizeof ( stale_zip ), dav_game, "2026-12-01_10-00-01.zip" );
                sv_pack_version_zip ( &sg[ 0 ].versions[ j ], stale_zip );
            }
        }
        sv_backup_groups_free ( sg, sgc );
    }

    up   = 0;
    down = 0;
    CHECK (
        sv_cloud_sync_all ( &cfg, SV_CLOUD_WEBDAV, SV_SYNC_BIDIRECTIONAL, &up, &down, msg, sizeof ( msg ) ) == SV_OK
            && down == 1,
        "Bidirectional sync downloads only newest missing v6 (skips stale v1)"
    );
    sv_walk_stats ( dav_game, false, nullptr, nullptr, &dav_fcnt );
    CHECK (
        dav_fcnt == 2 && !sv_file_exists ( dav_old ),
        "Bidirectional sync prunes remote excess so WebDAV retains only v5 & v6"
    );
    CHECK (
        sv_list_backups ( &cfg, &groups, &gcnt ) && gcnt == 1 && groups[ 0 ].version_count == 2
            && strcmp ( groups[ 0 ].versions[ 0 ].version_id, vers[ 5 ] ) == 0
            && strcmp ( groups[ 0 ].versions[ 1 ].version_id, vers[ 4 ] ) == 0,
        "Bidirectional sync prunes local backups so only newest v5 & v6 remain locally"
    );
    sv_backup_groups_free ( groups, gcnt );

    // Strict max_backups retention: any unpinned older version (e.g. vers[0]) is pruned.
    make_synthetic_backup_ver ( &cfg, gid, "Retention Game", vers[ 0 ], "OLD" );
    sv_prune_all_backups ( &cfg );
    groups = nullptr;
    gcnt   = 0;
    CHECK (
        sv_list_backups ( &cfg, &groups, &gcnt ) && gcnt == 1 && groups[ 0 ].version_count == 2
            && strcmp ( groups[ 0 ].versions[ 0 ].version_id, vers[ 5 ] ) == 0
            && strcmp ( groups[ 0 ].versions[ 1 ].version_id, vers[ 4 ] ) == 0,
        "Strict max_backups retention prunes unpinned older version 2026-12-01_10-00-01"
    );
    sv_backup_groups_free ( groups, gcnt );

    InterlockedExchange ( &md.stop, 1 );
    WaitForSingleObject ( h_dav, 2000 );
    CloseHandle ( h_dav );
    closesocket ( md.srv );
    WSACleanup ();
}

static void test_pack_cache_zip_reuse ( const char* root )
{
    printf ( "--- test_pack_cache_zip_reuse ---\n" );
    char rroot[ SV_MAX_PATH ], cache_dir[ SV_MAX_PATH ];
    sv_path_join ( rroot, sizeof ( rroot ), root, "PackCacheTest" );
    sv_ensure_dir ( rroot );

    SvConfig cfg;
    sv_config_defaults ( &cfg );
    sv_path_join ( cfg.backup_dir, sizeof ( cfg.backup_dir ), rroot, "Backups" );
    const char* gid = "steam_888001";
    const char* vid = "2026-12-02_09-30-00";
    make_synthetic_backup_ver ( &cfg, gid, "Cache Game", vid, "CACHE_PAYLOAD_V1" );

    SvBackupVersion ver;
    memset ( &ver, 0, sizeof ( ver ) );
    sv_strlcpy ( ver.game_id, gid, sizeof ( ver.game_id ) );
    sv_strlcpy ( ver.version_id, vid, sizeof ( ver.version_id ) );
    sv_path_join ( ver.full_path, sizeof ( ver.full_path ), cfg.backup_dir, gid );
    sv_path_join ( ver.full_path, sizeof ( ver.full_path ), ver.full_path, vid );
    sv_path_join ( cache_dir, sizeof ( cache_dir ), rroot, "PackCache" );

    char     zip1[ SV_MAX_PATH ] = "";
    uint64_t bytes1              = 0;
    bool     reused1             = true;
    bool     ok1 = sv_pack_version_zip_cached ( &ver, cache_dir, zip1, sizeof ( zip1 ), &bytes1, &reused1 );
    CHECK (
        ok1 && !reused1 && bytes1 > 0 && sv_file_exists ( zip1 ),
        "Pack cache: first call packs a fresh archive into the cache"
    );

    uint64_t expect = 0;
    bool     exp_ok = sv_pack_cache_expected_zip_size ( &ver, cache_dir, &expect );
    CHECK ( exp_ok && expect == bytes1, "Pack cache: expected zip size matches the cached archive" );

    char     zip2[ SV_MAX_PATH ] = "";
    uint64_t bytes2              = 0;
    bool     reused2             = false;
    bool     ok2 = sv_pack_version_zip_cached ( &ver, cache_dir, zip2, sizeof ( zip2 ), &bytes2, &reused2 );
    CHECK ( ok2 && reused2, "Pack cache: unchanged source reuses the cached archive" );
    CHECK (
        bytes2 == bytes1 && strcmp ( zip1, zip2 ) == 0,
        "Pack cache: reuse resolves to the same cache path and byte size"
    );

    char src_save[ SV_MAX_PATH ], src_dir[ SV_MAX_PATH ];
    sv_path_join ( src_dir, sizeof ( src_dir ), ver.full_path, "path1" );
    sv_path_join ( src_save, sizeof ( src_save ), src_dir, "save.bin" );
    sv_write_entire_file ( src_save, "CACHE_PAYLOAD_V2_CHANGED", 24 );
    char     zip3[ SV_MAX_PATH ] = "";
    uint64_t bytes3              = 0;
    bool     reused3             = true;
    bool     ok3 = sv_pack_version_zip_cached ( &ver, cache_dir, zip3, sizeof ( zip3 ), &bytes3, &reused3 );
    CHECK ( ok3 && !reused3, "Pack cache: changed source content forces a repack" );

    uint64_t freed = sv_pack_cache_trim ( cache_dir, 0 );
    CHECK ( freed > 0 && !sv_file_exists ( zip3 ), "Pack cache: trim with a zero budget evicts cached archives" );
}

static void test_backup_ex2_noise_and_cloud_auto_route ( const char* root )
{
    printf ( "--- test_backup_ex2_noise_and_cloud_auto_route ---\n" );
    char game_dir[ SV_MAX_PATH ], save_dir[ SV_MAX_PATH ], sav_file[ SV_MAX_PATH ], log_file[ SV_MAX_PATH ];
    sv_path_join ( game_dir, sizeof ( game_dir ), root, "NoiseGame" );
    sv_path_join ( save_dir, sizeof ( save_dir ), game_dir, "Saves" );
    sv_ensure_dir ( save_dir );
    sv_path_join ( sav_file, sizeof ( sav_file ), save_dir, "slot0.sav" );
    sv_write_entire_file ( sav_file, "REAL_SAVE_V1", 12 );

    SvConfig cfg;
    sv_config_defaults ( &cfg );
    sv_path_join ( cfg.backup_dir, sizeof ( cfg.backup_dir ), root, "BackupsEx2" );

    SvDetectedGame dg = { 0 };
    sv_strlcpy ( dg.entry.id, "custom_noise_1", sizeof ( dg.entry.id ) );
    sv_strlcpy ( dg.entry.title, "Noise Test", sizeof ( dg.entry.title ) );
    dg.paths      = (SvResolvedPath*) calloc ( 1, sizeof ( SvResolvedPath ) );
    dg.path_count = 1;
    sv_strlcpy ( dg.paths[ 0 ].template_str, "{{p|game}}\\Saves", sizeof ( dg.paths[ 0 ].template_str ) );
    sv_strlcpy ( dg.paths[ 0 ].final_template, "{{p|game}}\\Saves", sizeof ( dg.paths[ 0 ].final_template ) );
    sv_strlcpy ( dg.paths[ 0 ].resolved, save_dir, sizeof ( dg.paths[ 0 ].resolved ) );
    dg.paths[ 0 ].type = SV_PATH_DIR;

    char     v1[ 32 ] = "", v2[ 32 ] = "", v3[ 32 ] = "", err[ 256 ] = "";
    bool     created1 = false, created2 = true, created3 = false;
    SvStatus st1 = sv_backup_game_ex2 (
        &cfg,
        &dg,
        v1,
        sizeof ( v1 ),
        nullptr,
        nullptr,
        0,
        1,
        &created1,
        true,
        err,
        sizeof ( err )
    );
    CHECK ( st1 == SV_OK && created1, "sv_backup_game_ex2 creates first backup with out_created=true" );

    // Add volatile noise (.log) — should NOT trigger a new backup
    sv_path_join ( log_file, sizeof ( log_file ), save_dir, "engine_debug.log" );
    sv_write_entire_file ( log_file, "NOISE_ONLY_LOG", 14 );
    SvStatus st2 = sv_backup_game_ex2 (
        &cfg,
        &dg,
        v2,
        sizeof ( v2 ),
        nullptr,
        nullptr,
        0,
        1,
        &created2,
        true,
        err,
        sizeof ( err )
    );
    CHECK ( st2 == SV_OK && !created2, "sv_backup_game_ex2 ignores volatile .log noise and sets out_created=false" );

    // Modify actual .sav file — MUST trigger a new backup
    Sleep ( 1100 );
    sv_write_entire_file ( sav_file, "REAL_SAVE_V2_CHANGED", 20 );
    SvStatus st3 = sv_backup_game_ex2 (
        &cfg,
        &dg,
        v3,
        sizeof ( v3 ),
        nullptr,
        nullptr,
        0,
        1,
        &created3,
        true,
        err,
        sizeof ( err )
    );
    CHECK (
        st3 == SV_OK && created3 && strcmp ( v1, v3 ) != 0,
        "sv_backup_game_ex2 creates new backup when .sav changes"
    );
    free ( dg.paths );

    // Verify cloud auto-route respects force_api_mode vs local sync folder
    SvConfig rcfg;
    sv_config_defaults ( &rcfg );
    rcfg.gdrive.force_api_mode = true;
    rcfg.gdrive.use_local_sync = true;
    sv_cloud_auto_resolve_modes ( &rcfg );
    CHECK ( !rcfg.gdrive.use_local_sync, "sv_cloud_auto_resolve_modes honors force_api_mode=true" );
}

// Minimal local Mock Google Drive v3 API server to test upload MD5 integrity + corrupt remote DELETE
enum
{
    DRIVE_CHUNK      = 64 * 1024 * 1024,
    DRIVE_TEST_LIMIT = DRIVE_CHUNK + 2 * 1024 * 1024
};
typedef enum
{
    ACK_FULL,
    ACK_PARTIAL,
    ACK_PROBE_RESUME,
    ACK_STALLED
} MockDriveAck;

typedef struct MockGDrive
{
    SOCKET         srv;
    int            port;
    volatile LONG  stop;
    volatile LONG  return_bad_md5;
    char           existing_zip[ 64 ];
    char           existing_svb[ 64 ];
    volatile LONG  dup_listing_mode;
    volatile LONG  fail_trash_requests;
    const uint8_t* zip_payload;
    size_t         zip_payload_len;
    volatile LONG  delete_corrupt_count;
    volatile LONG  delete_keep_count;
    volatile LONG  delete_extra_dup_count;
    volatile LONG  delete_zero_dup_count;
    volatile LONG  trash_keep_count;
    volatile LONG  trash_extra_dup_count;
    volatile LONG  trash_zero_dup_count;
    volatile LONG  trash_diff_dup_count;
    volatile LONG  trash_svb_count;
    volatile LONG  download_keep_count;
    volatile LONG  download_zero_count;
    volatile LONG  upload_count;
    char           expected_md5[ 64 ];
    uint64_t       expected_size;
    MockDriveAck   ack_mode;
    uint8_t*       received;
    size_t         accepted;
    int            puts;
    int            probe_puts;
    int            last_puts;
    int            completed;
} MockGDrive;

// A real WinHTTP request must expose Drive's 308 without a Location header.
// Commit only the acknowledged prefix and hash the bytes actually received.
static void mock_drive_chunk ( MockGDrive* mg, SOCKET cli, char* header, char* payload, int buffered, int length )
{
    char        response[ 512 ], md5[ 33 ], body[ 160 ];
    const char* range = sv_strcasestr ( header, "Content-Range:" );
    size_t      first, last, size;
    int         n;
    mg->puts++;
    if ( mg->received && range && range < payload && sscanf ( range + 14, " bytes */%zu", &size ) == 1
         && size > DRIVE_CHUNK && size <= DRIVE_TEST_LIMIT && length == 0 )
    {
        mg->probe_puts++;
        if ( mg->accepted > 0 )
        {
            n = snprintf (
                response,
                sizeof ( response ),
                "HTTP/1.1 308 Resume Incomplete\r\n"
                "Range: bytes=0-%zu\r\nContent-Length: 0\r\nConnection: close\r\n\r\n",
                mg->accepted - 1
            );
        }
        else
        {
            n = snprintf (
                response,
                sizeof ( response ),
                "HTTP/1.1 308 Resume Incomplete\r\n"
                "Content-Length: 0\r\nConnection: close\r\n\r\n"
            );
        }
        send ( cli, response, n, 0 );
        return;
    }
    if ( !mg->received || !range || range >= payload
         || sscanf ( range + 14, " bytes %zu-%zu/%zu", &first, &last, &size ) != 3 || size <= DRIVE_CHUNK
         || size > DRIVE_TEST_LIMIT || last >= size || first > last || ( first && first != mg->accepted )
         || last - first + 1 != (size_t) length || buffered > length || ( !first && length != DRIVE_CHUNK ) )
    {
        const char bad[] = "HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        send ( cli, bad, sizeof ( bad ) - 1, 0 );
        return;
    }
    memcpy ( mg->received + first, payload, (size_t) buffered );
    while ( buffered < length )
    {
        int got = recv ( cli, (char*) mg->received + first + buffered, length - buffered, 0 );
        if ( got <= 0 )
            return;
        buffered += got;
    }
    if ( first && last + 1 == size )
        mg->last_puts++;
    if ( !first && mg->ack_mode == ACK_PROBE_RESUME && mg->probe_puts == 0 )
    {
        mg->accepted = DRIVE_CHUNK - 262144;
        n            = snprintf (
            response,
            sizeof ( response ),
            "HTTP/1.1 503 Service Unavailable\r\n"
            "Content-Length: 0\r\nConnection: close\r\n\r\n"
        );
    }
    else if ( !first || mg->ack_mode == ACK_STALLED )
    {
        if ( !first )
            mg->accepted = mg->ack_mode == ACK_PARTIAL ? DRIVE_CHUNK - 262144 : DRIVE_CHUNK;
        n = snprintf (
            response,
            sizeof ( response ),
            "HTTP/1.1 308 Resume Incomplete\r\n"
            "Range: bytes=0-%zu\r\nContent-Length: 0\r\nConnection: close\r\n\r\n",
            mg->accepted - 1
        );
    }
    else
    {
        if ( last + 1 != size || !sv_hash_bytes_hex ( SV_HASH_MD5, mg->received, size, md5, sizeof ( md5 ) ) )
            return;
        mg->completed++;
        snprintf (
            body,
            sizeof ( body ),
            "{\"id\":\"chunked_ok\",\"size\":\"%zu\",\"md5Checksum\":\"%s\"}",
            size,
            md5
        );
        n = snprintf (
            response,
            sizeof ( response ),
            "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
            "Content-Length: %zu\r\nConnection: close\r\n\r\n%s",
            strlen ( body ),
            body
        );
    }
    send ( cli, response, n, 0 );
}

static DWORD WINAPI mock_gdrive_thread ( LPVOID param )
{
    MockGDrive* mg = (MockGDrive*) param;
    while ( !InterlockedCompareExchange ( &mg->stop, 0, 0 ) )
    {
        fd_set fds;
        FD_ZERO ( &fds );
        FD_SET ( mg->srv, &fds );
        struct timeval tv = { .tv_sec = 0, .tv_usec = 100000 };
        if ( select ( 0, &fds, nullptr, nullptr, &tv ) <= 0 )
            continue;
        SOCKET cli = accept ( mg->srv, nullptr, nullptr );
        if ( cli == INVALID_SOCKET )
            continue;

        DWORD timeout_ms = 10000;
        setsockopt ( cli, SOL_SOCKET, SO_RCVTIMEO, (char*) &timeout_ms, sizeof ( timeout_ms ) );
        char* buf   = (char*) malloc ( 262144 );
        int   total = 0;
        if ( buf )
        {
            int r = recv ( cli, buf, 262143, 0 );
            if ( r > 0 )
            {
                total         = r;
                buf[ total ]  = '\0';
                char* hdr_end = strstr ( buf, "\r\n\r\n" );
                while ( !hdr_end && total < 262143 )
                {
                    int got = recv ( cli, buf + total, 262143 - total, 0 );
                    if ( got <= 0 )
                        break;
                    total += got;
                    buf[ total ] = 0;
                    hdr_end      = strstr ( buf, "\r\n\r\n" );
                }
                int   content_len = 0;
                char* cl          = (char*) sv_strcasestr ( buf, "\r\nContent-Length:" );
                if ( cl && hdr_end && cl < hdr_end )
                    content_len = atoi ( cl + 17 );
                if ( hdr_end && strncmp ( buf, "PUT /session ", 13 ) == 0 )
                {
                    mock_drive_chunk ( mg, cli, buf, hdr_end + 4, total - (int) ( hdr_end + 4 - buf ), content_len );
                    free ( buf );
                    closesocket ( cli );
                    continue;
                }
                while ( hdr_end && ( total - (int) ( hdr_end + 4 - buf ) ) < content_len && total < 262140 )
                {
                    int r2 = recv ( cli, buf + total, 262143 - total, 0 );
                    if ( r2 <= 0 )
                        break;
                    total += r2;
                    buf[ total ] = '\0';
                }
                char method[ 32 ] = "", req_path[ 1024 ] = "";
                sscanf ( buf, "%31s %1023s", method, req_path );

                char        body[ 1536 ] = "{}";
                const char* status       = "200 OK";
                if ( strcmp ( method, "DELETE" ) == 0 )
                {
                    if ( strstr ( req_path, "corrupt_file_id_999" ) )
                        InterlockedIncrement ( &mg->delete_corrupt_count );
                    else if ( strstr ( req_path, "good_keep_id" ) )
                        InterlockedIncrement ( &mg->delete_keep_count );
                    else if ( strstr ( req_path, "extra_dup_id" ) )
                        InterlockedIncrement ( &mg->delete_extra_dup_count );
                    else if ( strstr ( req_path, "zero_dup_id" ) )
                        InterlockedIncrement ( &mg->delete_zero_dup_count );
                    status    = "204 No Content";
                    body[ 0 ] = '\0';
                }
                else if ( strcmp ( method, "PATCH" ) == 0 && hdr_end && strstr ( hdr_end + 4, "\"trashed\":true" ) )
                {
                    if ( InterlockedCompareExchange ( &mg->fail_trash_requests, 0, 0 ) )
                    {
                        status = "500 Internal Server Error";
                        sv_strlcpy (
                            body,
                            "{\"error\":{\"code\":500,\"message\":\"mock trash failed\"}}",
                            sizeof ( body )
                        );
                    }
                    else
                    {
                        if ( strstr ( req_path, "corrupt_file_id_999" ) )
                            InterlockedIncrement ( &mg->delete_corrupt_count );
                        else if ( strstr ( req_path, "good_keep_id" ) )
                            InterlockedIncrement ( &mg->trash_keep_count );
                        else if ( strstr ( req_path, "extra_dup_id" ) )
                            InterlockedIncrement ( &mg->trash_extra_dup_count );
                        else if ( strstr ( req_path, "zero_dup_id" ) )
                            InterlockedIncrement ( &mg->trash_zero_dup_count );
                        else if ( strstr ( req_path, "diff_dup_id" ) )
                            InterlockedIncrement ( &mg->trash_diff_dup_count );
                        else if ( strstr ( req_path, "svb_alt_id" ) )
                            InterlockedIncrement ( &mg->trash_svb_count );
                        sv_strlcpy ( body, "{\"id\":\"trashed_ok\",\"trashed\":true}", sizeof ( body ) );
                    }
                }
                else if ( strcmp ( method, "GET" ) == 0 && strstr ( req_path, "alt=media" ) )
                {
                    if ( strstr ( req_path, "good_keep_id" ) && mg->zip_payload && mg->zip_payload_len > 0 )
                    {
                        InterlockedIncrement ( &mg->download_keep_count );
                        char dl_hdr[ 256 ];
                        int  hn = snprintf (
                            dl_hdr,
                            sizeof ( dl_hdr ),
                            "HTTP/1.1 200 OK\r\nContent-Type: application/zip\r\nContent-Length: %zu\r\nConnection: "
                            "close\r\n\r\n",
                            mg->zip_payload_len
                        );
                        send ( cli, dl_hdr, hn, 0 );
                        send ( cli, (const char*) mg->zip_payload, (int) mg->zip_payload_len, 0 );
                        free ( buf );
                        closesocket ( cli );
                        continue;
                    }
                    if ( strstr ( req_path, "zero_dup_id" ) )
                        InterlockedIncrement ( &mg->download_zero_count );
                    status    = "404 Not Found";
                    body[ 0 ] = '\0';
                }
                else if ( !strcmp ( method, "POST" ) && strstr ( req_path, "uploadType=resumable" ) )
                {
                    char created[ 256 ];
                    int  n = snprintf (
                        created,
                        sizeof ( created ),
                        "HTTP/1.1 200 OK\r\nLocation: http://127.0.0.1:%d/session\r\n"
                        "Content-Length: 0\r\nConnection: close\r\n\r\n",
                        mg->port
                    );
                    send ( cli, created, n, 0 );
                    free ( buf );
                    closesocket ( cli );
                    continue;
                }
                else if ( strcmp ( method, "POST" ) == 0 && strstr ( req_path, "/upload/drive/v3/files" ) )
                {
                    InterlockedIncrement ( &mg->upload_count );
                    if ( InterlockedCompareExchange ( &mg->return_bad_md5, 0, 0 ) )
                    {
                        snprintf (
                            body,
                            sizeof ( body ),
                            "{\"id\":\"corrupt_file_id_999\",\"size\":\"%llu\",\"md5Checksum\":"
                            "\"00000000000000000000000000000000\"}",
                            (unsigned long long) mg->expected_size
                        );
                    }
                    else
                    {
                        snprintf (
                            body,
                            sizeof ( body ),
                            "{\"id\":\"good_file_id_777\",\"size\":\"%llu\",\"md5Checksum\":\"%s\"}",
                            (unsigned long long) mg->expected_size,
                            mg->expected_md5
                        );
                    }
                }
                else if ( strcmp ( method, "GET" ) == 0 && strstr ( req_path, "/drive/v3/files" ) )
                {
                    if ( strstr ( req_path, "GameSaver" ) || strstr ( req_path, "gameSaverRole" ) )
                    {
                        sv_strlcpy (
                            body,
                            "{\"files\":[{\"id\":\"root_dir_id\",\"name\":\"GameSaver\",\"mimeType\":\"application/"
                            "vnd.google-apps.folder\",\"parents\":[\"root\"]}]}",
                            sizeof ( body )
                        );
                    }
                    else if ( strstr ( req_path, "root_dir_id" ) && strstr ( req_path, "custom_gd_test" ) )
                    {
                        sv_strlcpy (
                            body,
                            "{\"files\":[{\"id\":\"game_dir_id\",\"name\":\"custom_gd_test\",\"mimeType\":"
                            "\"application/vnd.google-apps.folder\",\"parents\":[\"root_dir_id\"]}]}",
                            sizeof ( body )
                        );
                    }
                    else if ( strstr ( req_path, "root_dir_id" ) )
                    {
                        sv_strlcpy (
                            body,
                            "{\"files\":[{\"id\":\"game_dir_id\",\"name\":\"custom_gd_test\",\"mimeType\":"
                            "\"application/vnd.google-apps.folder\",\"parents\":[\"root_dir_id\"]}]}",
                            sizeof ( body )
                        );
                    }
                    else if ( mg->existing_zip[ 0 ] && strstr ( req_path, "game_dir_id" ) )
                    {
                        LONG dmode = InterlockedCompareExchange ( &mg->dup_listing_mode, 0, 0 );
                        if ( dmode == 1 )
                        {
                            // 0-byte placeholder listed BEFORE two byte-identical copies (same size + md5Checksum)
                            snprintf (
                                body,
                                sizeof ( body ),
                                "{\"files\":["
                                "{\"id\":\"zero_dup_id\",\"name\":\"%s\",\"mimeType\":\"application/"
                                "zip\",\"size\":\"0\",\"parents\":[\"game_dir_id\"]},"
                                "{\"id\":\"good_keep_id\",\"name\":\"%s\",\"mimeType\":\"application/"
                                "zip\",\"size\":\"%llu\",\"md5Checksum\":\"%s\",\"parents\":[\"game_dir_id\"]},"
                                "{\"id\":\"extra_dup_id\",\"name\":\"%s\",\"mimeType\":\"application/"
                                "zip\",\"size\":\"%llu\",\"md5Checksum\":\"%s\",\"parents\":[\"game_dir_id\"]}"
                                "]}",
                                mg->existing_zip,
                                mg->existing_zip,
                                (unsigned long long) mg->expected_size,
                                mg->expected_md5,
                                mg->existing_zip,
                                (unsigned long long) mg->expected_size,
                                mg->expected_md5
                            );
                        }
                        else if ( dmode == 2 )
                        {
                            // Same filename + size, DIFFERENT md5Checksum -> BOTH must be kept
                            snprintf (
                                body,
                                sizeof ( body ),
                                "{\"files\":["
                                "{\"id\":\"good_keep_id\",\"name\":\"%s\",\"mimeType\":\"application/"
                                "zip\",\"size\":\"%llu\",\"md5Checksum\":\"%s\",\"parents\":[\"game_dir_id\"]},"
                                "{\"id\":\"diff_dup_id\",\"name\":\"%s\",\"mimeType\":\"application/"
                                "zip\",\"size\":\"%llu\",\"md5Checksum\":\"ffffffffffffffffffffffffffffffff\","
                                "\"parents\":[\"game_dir_id\"]}"
                                "]}",
                                mg->existing_zip,
                                (unsigned long long) mg->expected_size,
                                mg->expected_md5,
                                mg->existing_zip,
                                (unsigned long long) mg->expected_size
                            );
                        }
                        else if ( dmode == 3 )
                        {
                            // Same filename + size, MISSING checksum -> BOTH must be kept
                            snprintf (
                                body,
                                sizeof ( body ),
                                "{\"files\":["
                                "{\"id\":\"good_keep_id\",\"name\":\"%s\",\"mimeType\":\"application/"
                                "zip\",\"size\":\"%llu\",\"parents\":[\"game_dir_id\"]},"
                                "{\"id\":\"diff_dup_id\",\"name\":\"%s\",\"mimeType\":\"application/"
                                "zip\",\"size\":\"%llu\",\"parents\":[\"game_dir_id\"]}"
                                "]}",
                                mg->existing_zip,
                                (unsigned long long) mg->expected_size,
                                mg->existing_zip,
                                (unsigned long long) mg->expected_size
                            );
                        }
                        else if ( dmode == 4 )
                        {
                            // Same ver_id with .zip + .svb -> BOTH must be kept
                            snprintf (
                                body,
                                sizeof ( body ),
                                "{\"files\":["
                                "{\"id\":\"good_keep_id\",\"name\":\"%s\",\"mimeType\":\"application/"
                                "zip\",\"size\":\"%llu\",\"md5Checksum\":\"%s\",\"parents\":[\"game_dir_id\"]},"
                                "{\"id\":\"svb_alt_id\",\"name\":\"%s\",\"mimeType\":\"application/"
                                "octet-stream\",\"size\":\"%llu\",\"md5Checksum\":\"%s\",\"parents\":[\"game_dir_id\"]}"
                                "]}",
                                mg->existing_zip,
                                (unsigned long long) mg->expected_size,
                                mg->expected_md5,
                                mg->existing_svb,
                                (unsigned long long) mg->expected_size,
                                mg->expected_md5
                            );
                        }
                        else
                        {
                            snprintf (
                                body,
                                sizeof ( body ),
                                "{\"files\":[{\"id\":\"corrupt_file_id_999\",\"name\":\"%s\",\"mimeType\":"
                                "\"application/zip\",\"size\":\"1024\",\"parents\":[\"game_dir_id\"]}]}",
                                mg->existing_zip
                            );
                        }
                    }
                    else
                    {
                        sv_strlcpy ( body, "{\"files\":[]}", sizeof ( body ) );
                    }
                }
                else if ( strcmp ( method, "POST" ) == 0 && strstr ( req_path, "/drive/v3/files" ) )
                {
                    sv_strlcpy (
                        body,
                        "{\"id\":\"created_dir_id\",\"name\":\"folder\",\"mimeType\":\"application/"
                        "vnd.google-apps.folder\"}",
                        sizeof ( body )
                    );
                }
                char resp[ 2048 ];
                int  rn = snprintf (
                    resp,
                    sizeof ( resp ),
                    "HTTP/1.1 %s\r\nContent-Type: application/json\r\nContent-Length: %zu\r\nConnection: "
                    "close\r\n\r\n%s",
                    status,
                    strlen ( body ),
                    body
                );
                send ( cli, resp, rn, 0 );
            }
            free ( buf );
        }
        closesocket ( cli );
    }
    return 0;
}

static bool run_rclone_reveal ( const char* rclone_exe, const char* obscured, char* out_plain, size_t cap )
{
    out_plain[ 0 ] = '\0';
    char cmd[ 1024 ];
    snprintf ( cmd, sizeof ( cmd ), "\"%s\" --config NUL reveal \"%s\"", rclone_exe, obscured );
    wchar_t* wcmd = sv_utf8_to_wide ( cmd );
    if ( !wcmd )
        return false;
    SECURITY_ATTRIBUTES sa  = { .nLength = sizeof ( sa ), .bInheritHandle = TRUE };
    HANDLE              hRd = nullptr, hWr = nullptr;
    if ( !CreatePipe ( &hRd, &hWr, &sa, 0 ) )
    {
        free ( wcmd );
        return false;
    }
    SetHandleInformation ( hRd, HANDLE_FLAG_INHERIT, 0 );
    STARTUPINFOW si = {
        .cb          = sizeof ( si ),
        .dwFlags     = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW,
        .wShowWindow = SW_HIDE,
        .hStdOutput  = hWr,
        .hStdError   = hWr
    };
    PROCESS_INFORMATION pi = { 0 };
    BOOL ok = CreateProcessW ( nullptr, wcmd, nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi );
    CloseHandle ( hWr );
    free ( wcmd );
    if ( !ok )
    {
        CloseHandle ( hRd );
        return false;
    }
    char  buf[ 512 ] = "";
    DWORD total      = 0;
    for ( ;; )
    {
        DWORD rd = 0;
        if ( !ReadFile ( hRd, buf + total, (DWORD) ( sizeof ( buf ) - 1 - total ), &rd, nullptr ) || rd == 0 )
            break;
        total += rd;
        if ( total >= sizeof ( buf ) - 1 )
            break;
    }
    buf[ total ] = '\0';
    WaitForSingleObject ( pi.hProcess, 10000 );
    DWORD code = 1;
    GetExitCodeProcess ( pi.hProcess, &code );
    CloseHandle ( pi.hProcess );
    CloseHandle ( pi.hThread );
    CloseHandle ( hRd );
    while ( total > 0 && ( buf[ total - 1 ] == '\r' || buf[ total - 1 ] == '\n' ) )
        buf[ --total ] = '\0';
    sv_strlcpy ( out_plain, buf, cap );
    return code == 0;
}

static void test_v110_rclone_logs_sha256_integrity_i18n ( const char* root )
{
    printf ( "--- test_v110_rclone_logs_sha256_integrity_i18n ---\n" );

    // 1. sv_obscure_encode <-> sv_obscure_reveal + real rclone.exe reveal cross-interop
    const char* secret     = "P@ssw0rd!_GameSaver_rclone_2026";
    char        obs[ 256 ] = "", rev[ 256 ] = "", rc_rev[ 256 ] = "";
    CHECK ( sv_obscure_encode ( secret, obs, sizeof ( obs ) ) && obs[ 0 ] != '\0', "sv_obscure_encode succeeds" );
    CHECK ( strcmp ( obs, secret ) != 0, "Obscured password differs from plaintext" );
    CHECK (
        sv_obscure_reveal ( obs, rev, sizeof ( rev ) ) && strcmp ( rev, secret ) == 0,
        "sv_obscure_reveal recovers exact plaintext"
    );
    char rclone_path[ SV_MAX_PATH ] = "";
    CHECK (
        sv_find_rclone_exe ( rclone_path, sizeof ( rclone_path ) ) && sv_file_exists ( rclone_path ),
        "Official rclone.exe discovered on machine"
    );
    CHECK (
        run_rclone_reveal ( rclone_path, obs, rc_rev, sizeof ( rc_rev ) ) && strcmp ( rc_rev, secret ) == 0,
        "Official rclone.exe reveal decodes sv_obscure_encode() output to exact plaintext"
    );

    // 2. Log retention (age + total MB) under GAMESAVER_LOG_DIR
    char log_dir[ SV_MAX_PATH ];
    sv_path_join ( log_dir, sizeof ( log_dir ), root, "TestLogRetention" );
    sv_ensure_dir ( log_dir );
    SetEnvironmentVariableA ( "GAMESAVER_LOG_DIR", log_dir );
    char cur_dir[ SV_MAX_PATH ] = "";
    sv_log_get_dir ( cur_dir, sizeof ( cur_dir ) );
    CHECK ( sv_strcasecmp ( cur_dir, log_dir ) == 0, "sv_log_get_dir honors GAMESAVER_LOG_DIR" );

    // Create an old log file (30 days old) and two 700KB recent archives -> max 7d & 1MB should prune both old & oldest
    // recent
    char old_log[ SV_MAX_PATH ], big1[ SV_MAX_PATH ], big2[ SV_MAX_PATH ];
    sv_path_join ( old_log, sizeof ( old_log ), log_dir, "gamesaver-2020-01-01_000000.log" );
    sv_path_join ( big1, sizeof ( big1 ), log_dir, "gamesaver-2026-12-06_010000.log" );
    sv_path_join ( big2, sizeof ( big2 ), log_dir, "gamesaver-2026-12-07_010000.log" );
    sv_write_entire_file ( old_log, "OLD LOG LINE\r\n", 14 );
    wchar_t* wold = sv_utf8_to_wide ( old_log );
    if ( wold )
    {
        HANDLE ho = CreateFileW (
            wold,
            FILE_WRITE_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr,
            OPEN_EXISTING,
            0,
            nullptr
        );
        if ( ho != INVALID_HANDLE_VALUE )
        {
            FILETIME ft = { .dwLowDateTime = 0, .dwHighDateTime = 29000000 }; // ~year 1995
            SetFileTime ( ho, &ft, &ft, &ft );
            CloseHandle ( ho );
        }
        free ( wold );
    }
    char* chunk = (char*) malloc ( 700 * 1024 );
    memset ( chunk, 'A', 700 * 1024 );
    sv_write_entire_file ( big1, chunk, 700 * 1024 );
    Sleep ( 40 );
    sv_write_entire_file ( big2, chunk, 700 * 1024 );
    free ( chunk );

    sv_log_set_retention ( 7, 1 );
    sv_log_prune_now ();
    CHECK ( !sv_file_exists ( old_log ), "Log retention prunes archived log older than max_days" );
    CHECK (
        !sv_file_exists ( big1 ) && sv_file_exists ( big2 ),
        "Log retention prunes oldest archive to stay within max_total_mb"
    );
    SetEnvironmentVariableA ( "GAMESAVER_LOG_DIR", nullptr );
    sv_log_set_retention ( 7, 10 );

    // 3. True content SHA-256 save diffing (mtime-only touch & steam_autocloud.vdf skipped; 1-byte change triggers)
    char save_dir[ SV_MAX_PATH ], bak_dir[ SV_MAX_PATH ], save_file[ SV_MAX_PATH ], vdf_file[ SV_MAX_PATH ];
    sv_path_join ( save_dir, sizeof ( save_dir ), root, "ShaSaveSrc" );
    sv_path_join ( bak_dir, sizeof ( bak_dir ), root, "ShaBackups" );
    sv_ensure_dir ( save_dir );
    sv_ensure_dir ( bak_dir );
    sv_path_join ( save_file, sizeof ( save_file ), save_dir, "slot0.sav" );
    sv_path_join ( vdf_file, sizeof ( vdf_file ), save_dir, "steam_autocloud.vdf" );
    sv_write_entire_file ( save_file, "HERO_HP=100", 11 );
    sv_write_entire_file ( vdf_file, "vdf_v1", 6 );

    SvConfig cfg;
    sv_config_defaults ( &cfg );
    sv_strlcpy ( cfg.backup_dir, bak_dir, sizeof ( cfg.backup_dir ) );

    SvDetectedGame dg = { 0 };
    sv_strlcpy ( dg.entry.id, "custom:sha_test", sizeof ( dg.entry.id ) );
    sv_strlcpy ( dg.entry.title, "SHA Test Game", sizeof ( dg.entry.title ) );
    SvResolvedPath rp = { 0 };
    sv_strlcpy ( rp.resolved, save_dir, sizeof ( rp.resolved ) );
    sv_strlcpy ( rp.template_str, save_dir, sizeof ( rp.template_str ) );
    rp.type       = SV_PATH_DIR;
    dg.paths      = &rp;
    dg.path_count = 1;

    char v1[ 32 ] = "", v2[ 32 ] = "", v3[ 32 ] = "", err[ 256 ] = "";
    bool created1 = false, created2 = false, created3 = false;
    CHECK (
        sv_backup_game_ex2 (
            &cfg,
            &dg,
            v1,
            sizeof ( v1 ),
            nullptr,
            nullptr,
            0,
            1,
            &created1,
            true,
            err,
            sizeof ( err )
        ) == SV_OK
            && created1,
        "Initial SHA-256 backup created"
    );

    // Touch mtime of slot0.sav AND modify steam_autocloud.vdf WITHOUT changing save bytes
    Sleep ( 1100 );
    wchar_t* wsf = sv_utf8_to_wide ( save_file );
    if ( wsf )
    {
        HANDLE hs = CreateFileW (
            wsf,
            FILE_WRITE_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr,
            OPEN_EXISTING,
            0,
            nullptr
        );
        if ( hs != INVALID_HANDLE_VALUE )
        {
            FILETIME now_ft;
            GetSystemTimeAsFileTime ( &now_ft );
            SetFileTime ( hs, nullptr, nullptr, &now_ft );
            CloseHandle ( hs );
        }
        free ( wsf );
    }
    sv_write_entire_file ( vdf_file, "vdf_v2_changed", 14 );
    CHECK (
        sv_backup_game_ex2 (
            &cfg,
            &dg,
            v2,
            sizeof ( v2 ),
            nullptr,
            nullptr,
            0,
            1,
            &created2,
            true,
            err,
            sizeof ( err )
        ) == SV_OK
            && !created2,
        "mtime-only touch + steam_autocloud.vdf change skipped by true content SHA-256"
    );

    // Actual 1-byte save content change MUST create a new backup
    sv_write_entire_file ( save_file, "HERO_HP=101", 11 );
    CHECK (
        sv_backup_game_ex2 (
            &cfg,
            &dg,
            v3,
            sizeof ( v3 ),
            nullptr,
            nullptr,
            0,
            1,
            &created3,
            true,
            err,
            sizeof ( err )
        ) == SV_OK
            && created3,
        "1-byte actual save content change triggers new backup"
    );

    // 3b. Legacy backup fallback: strip content_sha256 & replace source_fingerprint with 16-char FNV-1a
    char v3_game[ SV_MAX_PATH ], v3_dir[ SV_MAX_PATH ], v3_info[ SV_MAX_PATH ];
    sv_path_join ( v3_game, sizeof ( v3_game ), bak_dir, "custom_sha_test" );
    sv_path_join ( v3_dir, sizeof ( v3_dir ), v3_game, v3 );
    sv_path_join ( v3_info, sizeof ( v3_info ), v3_dir, "backup_info.json" );
    char* info_txt = nullptr;
    if ( sv_read_entire_file ( v3_info, &info_txt, nullptr ) )
    {
        cJSON* ij = cJSON_Parse ( info_txt );
        free ( info_txt );
        if ( ij )
        {
            cJSON_DeleteItemFromObjectCaseSensitive ( ij, "content_sha256" );
            cJSON_ReplaceItemInObjectCaseSensitive (
                ij,
                "source_fingerprint",
                cJSON_CreateString ( "0123456789abcdef" )
            );
            char* patched = cJSON_Print ( ij );
            if ( patched )
            {
                sv_write_entire_file ( v3_info, patched, strlen ( patched ) );
                free ( patched );
            }
            cJSON_Delete ( ij );
        }
    }
    char v4[ 32 ] = "";
    bool created4 = true;
    CHECK (
        sv_backup_game_ex2 (
            &cfg,
            &dg,
            v4,
            sizeof ( v4 ),
            nullptr,
            nullptr,
            0,
            1,
            &created4,
            true,
            err,
            sizeof ( err )
        ) == SV_OK
            && !created4,
        "Legacy backup without content_sha256 computes fallback SHA-256 over path1 and skips duplicate backup"
    );

    // 4. Local cloud sync folder atomic staging + auto-replace 0-byte corrupt archive
    char sync_root[ SV_MAX_PATH ], corrupt_dir[ SV_MAX_PATH ], corrupt_zip[ SV_MAX_PATH ];
    sv_path_join ( sync_root, sizeof ( sync_root ), root, "LocalCloudIntegrity" );
    sv_ensure_dir ( sync_root );
    cfg.gdrive.enabled        = true;
    cfg.gdrive.use_local_sync = true;
    sv_strlcpy ( cfg.gdrive.local_sync_dir, sync_root, sizeof ( cfg.gdrive.local_sync_dir ) );
    sv_strlcpy ( cfg.gdrive.remote_folder, "GameSaver", sizeof ( cfg.gdrive.remote_folder ) );
    sv_path_join ( corrupt_dir, sizeof ( corrupt_dir ), sync_root, "GameSaver\\custom_sha_test" );
    sv_ensure_dir ( corrupt_dir );
    char zname[ 64 ];
    snprintf ( zname, sizeof ( zname ), "%s.zip", v3 );
    sv_path_join ( corrupt_zip, sizeof ( corrupt_zip ), corrupt_dir, zname );
    sv_write_entire_file ( corrupt_zip, "", 0 ); // 0-byte corrupt placeholder
    int up = 0, down = 0;
    CHECK (
        sv_cloud_sync_game (
            &cfg,
            SV_CLOUD_GDRIVE,
            SV_SYNC_INCREMENTAL,
            "custom:sha_test",
            &up,
            &down,
            err,
            sizeof ( err )
        ) == SV_OK
            && up >= 1,
        "Local cloud atomic sync succeeds and replaces 0-byte corrupt archive"
    );
    char*  zbuf = nullptr;
    size_t zlen = 0;
    CHECK (
        sv_read_entire_file ( corrupt_zip, &zbuf, &zlen ) && zlen > 32,
        "Replaced archive in local cloud sync folder is non-empty and valid"
    );
    free ( zbuf );

    // Coexisting .zip + .svb for the same ver_id in a local sync directory must BOTH be kept (default-deny dedup!)
    {
        char svb_name[ 64 ], svb_path[ SV_MAX_PATH ];
        snprintf ( svb_name, sizeof ( svb_name ), "%s.svb", v3 );
        sv_path_join ( svb_path, sizeof ( svb_path ), corrupt_dir, svb_name );
        sv_write_entire_file ( svb_path, "SVB_EXPORT_PAYLOAD", 18 );
        int lup = 0, ldown = 0;
        CHECK (
            sv_cloud_sync_all ( &cfg, SV_CLOUD_GDRIVE, SV_SYNC_BIDIRECTIONAL, &lup, &ldown, err, sizeof ( err ) )
                    == SV_OK
                && sv_file_exists ( corrupt_zip ) && sv_file_exists ( svb_path ),
            "Local sync directory keeps both .zip and .svb for the same version_id without deleting either"
        );
        sv_remove_tree ( svb_path );
    }

    // Selecting the backup folder itself must not nest it, even with old archives.
    {
        SvConfig            nested = cfg;
        SvOAuthCloudConfig* od     = &nested.onedrive;
        od->enabled = od->use_local_sync = true;
        char selected[ SV_MAX_PATH ], resolved[ SV_MAX_PATH ], history[ SV_MAX_PATH ], archive[ SV_MAX_PATH ];
        sv_path_join ( selected, sizeof ( selected ), sync_root, "gAmEsAvEr" );
        sv_path_join ( od->local_sync_dir, sizeof ( od->local_sync_dir ), sync_root, "gAmEsAvEr///" );
        sv_strlcpy ( od->remote_folder, "GameSaver", sizeof ( od->remote_folder ) );
        sv_local_cloud_root ( od, resolved, sizeof ( resolved ) );
        CHECK (
            strcmp ( resolved, selected ) == 0,
            "Selected sync root preserves spelling and trims trailing separators"
        );
        sv_strlcpy ( od->remote_folder, "game_saver", sizeof ( od->remote_folder ) );
        sv_local_cloud_root ( od, resolved, sizeof ( resolved ) );
        CHECK ( strcmp ( resolved, selected ) == 0, "Legacy remote name reuses selected GameSaver root" );

        sv_path_join ( selected, sizeof ( selected ), sync_root, "game_saver" );
        sv_strlcpy ( od->local_sync_dir, selected, sizeof ( od->local_sync_dir ) );
        sv_strlcpy ( od->remote_folder, "GameSaver", sizeof ( od->remote_folder ) );
        sv_path_join ( history, sizeof ( history ), selected, "GameSaver\\custom_sha_test" );
        sv_ensure_dir ( history );
        sv_path_join ( archive, sizeof ( archive ), history, zname );
        CHECK ( sv_copy_file ( corrupt_zip, archive ), "Seed a nested historical ZIP" );
        CHECK (
            sv_cloud_sync_game (
                &nested,
                SV_CLOUD_ONEDRIVE,
                SV_SYNC_INCREMENTAL,
                "custom:sha_test",
                &up,
                &down,
                err,
                sizeof ( err )
            ) == SV_OK
                && up == 1,
            "Skip nested history and upload only the missing backup"
        );
        char rel[ 128 ], direct[ SV_MAX_PATH ], duplicate[ SV_MAX_PATH ];
        snprintf ( rel, sizeof ( rel ), "custom_sha_test\\%s.zip", v1 );
        sv_path_join ( direct, sizeof ( direct ), selected, rel );
        sv_path_join ( duplicate, sizeof ( duplicate ), selected, "GameSaver" );
        sv_path_join ( resolved, sizeof ( resolved ), duplicate, rel );
        CHECK (
            sv_file_exists ( direct ) && !sv_file_exists ( resolved ),
            "Write directly to selected game_saver folder"
        );
        SvConfig same = nested;
        sv_strlcpy ( same.backup_dir, selected, sizeof ( same.backup_dir ) );
        char sidecar[ SV_MAX_PATH ];
        sv_path_join ( sidecar, sizeof ( sidecar ), selected, "custom_sha_test" );
        sv_path_join ( resolved, sizeof ( resolved ), sidecar, zname );
        CHECK (
            sv_cloud_sync_game (
                &same,
                SV_CLOUD_ONEDRIVE,
                SV_SYNC_INCREMENTAL,
                "custom:sha_test",
                &up,
                &down,
                err,
                sizeof ( err )
            ) == SV_ERR_INVALID
                && !up && !sv_file_exists ( resolved ) && sv_file_exists ( direct ),
            "Same desktop sync root must not create ZIPs in the live backup library"
        );
        sv_path_join ( nested.backup_dir, sizeof ( nested.backup_dir ), root, "CloudReadback" );
        sv_ensure_dir ( nested.backup_dir );
        CHECK (
            sv_cloud_sync_all ( &nested, SV_CLOUD_ONEDRIVE, SV_SYNC_BIDIRECTIONAL, &up, &down, err, sizeof ( err ) )
                    == SV_OK
                && down == 2 && sv_file_exists ( archive ),
            "Read direct and nested archives without moving historical files"
        );

        // Only download: keep every version even above the cap, do not upload or delete.
        nested.max_backups = 1;
        char only_dir[ SV_MAX_PATH ], existing[ SV_MAX_PATH ], local_only[ SV_MAX_PATH ];
        sv_path_join ( only_dir, sizeof ( only_dir ), root, "DownloadOnly" );
        sv_strlcpy ( nested.backup_dir, only_dir, sizeof ( nested.backup_dir ) );
        sv_ensure_dir ( only_dir );
        CHECK (
            sv_onedrive_download_all ( &nested, nullptr, nullptr, &down, err, sizeof ( err ) ) == SV_OK && down == 2
                && sv_file_exists ( archive ) && sv_file_exists ( direct ),
            "Download-only ignores retention and keeps both remote archives"
        );
        sv_path_join ( existing, sizeof ( existing ), only_dir, "custom_sha_test" );
        sv_path_join ( local_only, sizeof ( local_only ), existing, "local_only" );
        sv_ensure_dir ( local_only );
        sv_path_join ( resolved, sizeof ( resolved ), local_only, "backup_info.json" );
        sv_write_entire_file ( resolved, "{}", 2 );
        sv_path_join ( duplicate, sizeof ( duplicate ), selected, "custom_sha_test\\local_only.zip" );
        CHECK (
            sv_cloud_sync_all ( &nested, SV_CLOUD_ONEDRIVE, SV_SYNC_DOWNLOAD_ONLY, &up, &down, err, sizeof ( err ) )
                    == SV_OK
                && up == 0 && down == 0 && !sv_file_exists ( duplicate ) && sv_file_exists ( resolved )
                && sv_file_exists ( archive ) && sv_file_exists ( direct ) && nested.onedrive.use_local_sync,
            "Repeated download-only does not prune, upload or overwrite existing versions"
        );
        nested.gdrive = *od;
        sv_path_join ( nested.backup_dir, sizeof ( nested.backup_dir ), root, "GoogleDownloadOnly" );
        sv_ensure_dir ( nested.backup_dir );
        TestProgRec google_progress = { 0 };
        CHECK (
            sv_gdrive_download_all ( &nested, test_progress_cb, &google_progress, &down, err, sizeof ( err ) ) == SV_OK
                && down == 2 && google_progress.last.cur_total == 2 && google_progress.last.cur_done == 2
                && google_progress.last.overall_games_total == 1 && google_progress.last.overall_games_done == 1
                && !sv_cloud_provider_busy ( SV_CLOUD_GDRIVE ) && !sv_cloud_provider_busy ( SV_CLOUD_ONEDRIVE ),
            "Google download reports two versions in one game and clears provider activity"
        );
        od->use_local_sync = false;
        CHECK (
            sv_onedrive_download_all ( &nested, nullptr, nullptr, &down, err, sizeof ( err ) ) == SV_ERR_AUTH
                && down == 0 && err[ 0 ],
            "Download-only explains missing authorization without opening a browser"
        );
    }

    // 4b. Google Drive OAuth API upload MD5 integrity verification + corrupt remote DELETE
    {
        // Create a dedicated 1-version game so the exact zip size & MD5 are deterministic
        char gd_bak_dir[ SV_MAX_PATH ];
        sv_path_join ( gd_bak_dir, sizeof ( gd_bak_dir ), root, "GDriveMockBackups" );
        sv_ensure_dir ( gd_bak_dir );

        SvConfig gcfg;
        sv_config_defaults ( &gcfg );
        sv_strlcpy ( gcfg.backup_dir, gd_bak_dir, sizeof ( gcfg.backup_dir ) );

        SvDetectedGame gdg = { 0 };
        sv_strlcpy ( gdg.entry.id, "custom:gd_test", sizeof ( gdg.entry.id ) );
        sv_strlcpy ( gdg.entry.title, "GD Integrity Game", sizeof ( gdg.entry.title ) );
        gdg.paths      = &rp;
        gdg.path_count = 1;
        char gv1[ 32 ] = "";
        bool gcr       = false;
        CHECK (
            sv_backup_game_ex2 (
                &gcfg,
                &gdg,
                gv1,
                sizeof ( gv1 ),
                nullptr,
                nullptr,
                0,
                1,
                &gcr,
                false,
                err,
                sizeof ( err )
            ) == SV_OK
                && gcr,
            "Created single-version backup for Google Drive OAuth integrity test"
        );

        // Pre-pack once via local sync folder to obtain exact cached zip size & MD5
        char pre_sync[ SV_MAX_PATH ], pre_zip[ SV_MAX_PATH ], pre_zname[ 64 ];
        sv_path_join ( pre_sync, sizeof ( pre_sync ), root, "GDrivePrePack" );
        sv_ensure_dir ( pre_sync );
        gcfg.gdrive.enabled        = true;
        gcfg.gdrive.use_local_sync = true;
        sv_strlcpy ( gcfg.gdrive.local_sync_dir, pre_sync, sizeof ( gcfg.gdrive.local_sync_dir ) );
        sv_strlcpy ( gcfg.gdrive.remote_folder, "GameSaver", sizeof ( gcfg.gdrive.remote_folder ) );
        int pup = 0, pdown = 0;
        sv_cloud_sync_game (
            &gcfg,
            SV_CLOUD_GDRIVE,
            SV_SYNC_INCREMENTAL,
            "custom:gd_test",
            &pup,
            &pdown,
            err,
            sizeof ( err )
        );
        snprintf ( pre_zname, sizeof ( pre_zname ), "GameSaver\\custom_gd_test\\%s.zip", gv1 );
        sv_path_join ( pre_zip, sizeof ( pre_zip ), pre_sync, pre_zname );

        char               actual_md5[ 33 ] = "";
        size_t             actual_zlen      = 0;
        BCRYPT_ALG_HANDLE  halg             = nullptr;
        BCRYPT_HASH_HANDLE hh               = nullptr;
        if ( BCryptOpenAlgorithmProvider ( &halg, BCRYPT_MD5_ALGORITHM, nullptr, 0 ) == 0 )
        {
            DWORD hobj_len = 0, rlen = 0;
            BCryptGetProperty ( halg, BCRYPT_OBJECT_LENGTH, (PUCHAR) &hobj_len, sizeof ( hobj_len ), &rlen, 0 );
            uint8_t* hobj = (uint8_t*) malloc ( hobj_len );
            char*    zb   = nullptr;
            if ( hobj && sv_read_entire_file ( pre_zip, &zb, &actual_zlen )
                 && BCryptCreateHash ( halg, &hh, hobj, hobj_len, nullptr, 0, 0 ) == 0 )
            {
                BCryptHashData ( hh, (PUCHAR) zb, (ULONG) actual_zlen, 0 );
                uint8_t dig[ 16 ];
                BCryptFinishHash ( hh, dig, 16, 0 );
                static const char hx[] = "0123456789abcdef";
                for ( int bi = 0; bi < 16; ++bi )
                {
                    actual_md5[ bi * 2 ]     = hx[ ( dig[ bi ] >> 4 ) & 0xF ];
                    actual_md5[ bi * 2 + 1 ] = hx[ dig[ bi ] & 0xF ];
                }
                actual_md5[ 32 ] = '\0';
                BCryptDestroyHash ( hh );
            }
            free ( zb );
            free ( hobj );
            BCryptCloseAlgorithmProvider ( halg, 0 );
        }

        WSADATA wsa_gd;
        WSAStartup ( MAKEWORD ( 2, 2 ), &wsa_gd );
        MockGDrive mg    = { 0 };
        mg.expected_size = actual_zlen;
        sv_strlcpy ( mg.expected_md5, actual_md5, sizeof ( mg.expected_md5 ) );
        mg.return_bad_md5 = 1;
        mg.srv            = socket ( AF_INET, SOCK_STREAM, IPPROTO_TCP );
        struct sockaddr_in gaddr =
            { .sin_family = AF_INET, .sin_addr.s_addr = htonl ( INADDR_LOOPBACK ), .sin_port = 0 };
        bind ( mg.srv, (struct sockaddr*) &gaddr, sizeof ( gaddr ) );
        listen ( mg.srv, 16 );
        int galen = sizeof ( gaddr );
        getsockname ( mg.srv, (struct sockaddr*) &gaddr, &galen );
        mg.port    = ntohs ( gaddr.sin_port );
        HANDLE hmg = CreateThread ( nullptr, 0, mock_gdrive_thread, &mg, 0, nullptr );

        char gbase[ 128 ];
        snprintf ( gbase, sizeof ( gbase ), "http://127.0.0.1:%d", mg.port );
        SetEnvironmentVariableA ( "GAMESAVER_GDRIVE_API_BASE", gbase );

        gcfg.gdrive.use_local_sync      = false;
        gcfg.gdrive.local_sync_dir[ 0 ] = '\0';
        gcfg.gdrive.force_api_mode      = true;
        sv_strlcpy ( gcfg.gdrive.access_token, "mock_token", sizeof ( gcfg.gdrive.access_token ) );
        gcfg.gdrive.expires_at_unix = sv_now_unix_sec () + 3600;

        int gup = 0, gdown = 0;
        err[ 0 ]        = '\0';
        SvStatus bad_st = sv_cloud_sync_game (
            &gcfg,
            SV_CLOUD_GDRIVE,
            SV_SYNC_INCREMENTAL,
            "custom:gd_test",
            &gup,
            &gdown,
            err,
            sizeof ( err )
        );
        CHECK (
            bad_st != SV_OK && mg.upload_count >= 1 && mg.delete_corrupt_count >= 1
                && strstr ( err, "已将远端损坏文件移入回收站" ) != nullptr,
            "Google Drive OAuth upload detects MD5 mismatch, moves corrupt remote file ID to Trash via PATCH, and "
            "fails cleanly"
        );

        // If trashing the corrupt remote upload also fails, error message must NOT claim it was cleaned
        InterlockedExchange ( &mg.fail_trash_requests, 1 );
        err[ 0 ]         = '\0';
        SvStatus bad_st2 = sv_cloud_sync_game (
            &gcfg,
            SV_CLOUD_GDRIVE,
            SV_SYNC_INCREMENTAL,
            "custom:gd_test",
            &gup,
            &gdown,
            err,
            sizeof ( err )
        );
        CHECK (
            bad_st2 != SV_OK && strstr ( err, "未确认" ) != nullptr
                && strstr ( err, "已将远端损坏文件移入回收站" ) == nullptr,
            "Failed Trash cleanup on corrupt upload reports unconfirmed status instead of claiming cleaned"
        );
        InterlockedExchange ( &mg.fail_trash_requests, 0 );

        InterlockedExchange ( &mg.return_bad_md5, 0 );
        LONG del_before = mg.delete_corrupt_count;
        gup             = 0;
        gdown           = 0;
        err[ 0 ]        = '\0';
        SvStatus ok_st  = sv_cloud_sync_game (
            &gcfg,
            SV_CLOUD_GDRIVE,
            SV_SYNC_INCREMENTAL,
            "custom:gd_test",
            &gup,
            &gdown,
            err,
            sizeof ( err )
        );
        CHECK (
            ok_st == SV_OK && gup >= 1 && mg.delete_corrupt_count == del_before,
            "Google Drive OAuth upload succeeds when server returns matching size and md5Checksum"
        );

        snprintf ( mg.existing_zip, sizeof ( mg.existing_zip ), "%s.zip", gv1 );
        LONG before_repack = mg.upload_count;
        CHECK (
            sv_cloud_sync_game (
                &gcfg,
                SV_CLOUD_GDRIVE,
                SV_SYNC_INCREMENTAL,
                "custom:gd_test",
                &gup,
                &gdown,
                err,
                sizeof ( err )
            ) == SV_OK
                && !gup && mg.upload_count == before_repack && mg.delete_corrupt_count == del_before,
            "Repacking to a different ZIP size must not delete or overwrite an existing Drive version"
        );

        // Same-name duplicate Drive archives & safe Trash dedup rules:
        // 1) SV_SYNC_DOWNLOAD_ONLY prefers non-empty copy #1 and skips all remote trashing.
        // 2) Mode 1 (0-byte placeholder listed before two identical size+md5 copies): PATCH trashed=true on 0-byte &
        // extra copy, 0 HTTP DELETEs. 3) Mode 2 (same name & size, different md5Checksum): BOTH kept, 0 trashed, 0
        // deleted. 4) Mode 3 (same name & size, missing checksum): BOTH kept, 0 trashed, 0 deleted. 5) Mode 4 (same
        // ver_id with .zip + .svb): BOTH kept, 0 trashed, 0 deleted. 6) cloud_delete_worker failure propagates error
        // via record_slot_error. 7) Multi-provider sync with second provider failing does NOT report "已是最新" / "Up
        // to date" and returns failure.
        snprintf ( mg.existing_svb, sizeof ( mg.existing_svb ), "%s.svb", gv1 );
        char*  dup_zbuf = nullptr;
        size_t dup_zlen = 0;
        if ( sv_read_entire_file ( pre_zip, &dup_zbuf, &dup_zlen ) )
        {
            mg.zip_payload     = (const uint8_t*) dup_zbuf;
            mg.zip_payload_len = dup_zlen;
            InterlockedExchange ( &mg.dup_listing_mode, 1 );

            SvConfig dl_only_cfg = gcfg;
            sv_path_join ( dl_only_cfg.backup_dir, sizeof ( dl_only_cfg.backup_dir ), root, "GDriveDupDownloadOnly" );
            sv_ensure_dir ( dl_only_cfg.backup_dir );
            int dl_cnt = 0;
            err[ 0 ]   = '\0';
            CHECK (
                sv_gdrive_download_all ( &dl_only_cfg, nullptr, nullptr, &dl_cnt, err, sizeof ( err ) ) == SV_OK
                    && dl_cnt == 1 && mg.download_keep_count == 1 && mg.download_zero_count == 0
                    && mg.delete_keep_count == 0 && mg.delete_extra_dup_count == 0 && mg.delete_zero_dup_count == 0
                    && mg.trash_keep_count == 0 && mg.trash_extra_dup_count == 0 && mg.trash_zero_dup_count == 0,
                "Drive download-only picks non-empty copy over 0-byte placeholder and skips duplicate trashing"
            );

            // Test cloud_delete_worker error propagation when PATCH trashed=true fails
            InterlockedExchange ( &mg.fail_trash_requests, 1 );
            gup      = 0;
            gdown    = 0;
            err[ 0 ] = '\0';
            CHECK (
                sv_cloud_sync_all ( &gcfg, SV_CLOUD_GDRIVE, SV_SYNC_BIDIRECTIONAL, &gup, &gdown, err, sizeof ( err ) )
                        != SV_OK
                    && err[ 0 ] != '\0',
                "cloud_delete_worker propagates remote trash failure via record_slot_error"
            );
            InterlockedExchange ( &mg.fail_trash_requests, 0 );

            gup                  = 0;
            gdown                = 0;
            err[ 0 ]             = '\0';
            LONG up_before_dedup = mg.upload_count;
            CHECK (
                sv_cloud_sync_all ( &gcfg, SV_CLOUD_GDRIVE, SV_SYNC_BIDIRECTIONAL, &gup, &gdown, err, sizeof ( err ) )
                        == SV_OK
                    && gup == 0 && gdown == 0 && mg.upload_count == up_before_dedup && mg.trash_keep_count == 0
                    && mg.trash_extra_dup_count == 1 && mg.trash_zero_dup_count == 1 && mg.delete_keep_count == 0
                    && mg.delete_extra_dup_count == 0 && mg.delete_zero_dup_count == 0,
                "Drive normal sync keeps copy #1 and moves identical duplicate & 0-byte placeholder to Trash via PATCH "
                "(no HTTP DELETE)"
            );

            // Mode 2: different md5Checksum -> keep both
            InterlockedExchange ( &mg.dup_listing_mode, 2 );
            mg.trash_keep_count = mg.trash_diff_dup_count = 0;
            CHECK (
                sv_cloud_sync_all ( &gcfg, SV_CLOUD_GDRIVE, SV_SYNC_BIDIRECTIONAL, &gup, &gdown, err, sizeof ( err ) )
                        == SV_OK
                    && mg.trash_keep_count == 0 && mg.trash_diff_dup_count == 0 && mg.delete_keep_count == 0,
                "Same-name Drive files with different md5Checksum are BOTH kept (0 trashed)"
            );

            // Mode 3: missing checksum -> keep both
            InterlockedExchange ( &mg.dup_listing_mode, 3 );
            mg.trash_keep_count = mg.trash_diff_dup_count = 0;
            CHECK (
                sv_cloud_sync_all ( &gcfg, SV_CLOUD_GDRIVE, SV_SYNC_BIDIRECTIONAL, &gup, &gdown, err, sizeof ( err ) )
                        == SV_OK
                    && mg.trash_keep_count == 0 && mg.trash_diff_dup_count == 0,
                "Same-name Drive files with missing checksum are BOTH kept (0 trashed)"
            );

            // Mode 4: same ver_id with .zip + .svb -> keep both
            InterlockedExchange ( &mg.dup_listing_mode, 4 );
            mg.trash_keep_count = mg.trash_svb_count = 0;
            CHECK (
                sv_cloud_sync_all ( &gcfg, SV_CLOUD_GDRIVE, SV_SYNC_BIDIRECTIONAL, &gup, &gdown, err, sizeof ( err ) )
                        == SV_OK
                    && mg.trash_keep_count == 0 && mg.trash_svb_count == 0,
                "Same ver_id with .zip and .svb on Drive are BOTH kept (0 trashed)"
            );

            // Multi-provider failure: slot 0 (GDrive) succeeds with 0 ops, slot 1 (OneDrive) fails (sync dir == backup
            // dir)
            SvConfig multi_fail                = gcfg;
            multi_fail.redundant_cloud_backup  = true;
            multi_fail.onedrive.enabled        = true;
            multi_fail.onedrive.use_local_sync = true;
            sv_strlcpy (
                multi_fail.onedrive.local_sync_dir,
                multi_fail.backup_dir,
                sizeof ( multi_fail.onedrive.local_sync_dir )
            );
            sv_strlcpy (
                multi_fail.onedrive.remote_folder,
                sv_path_basename ( multi_fail.backup_dir ),
                sizeof ( multi_fail.onedrive.remote_folder )
            );
            TestProgRec mf_prog = { 0 };
            err[ 0 ]            = '\0';
            SvStatus mf_st      = sv_cloud_sync_all_ex (
                &multi_fail,
                SV_CLOUD_NONE,
                SV_SYNC_BIDIRECTIONAL,
                test_progress_cb,
                &mf_prog,
                &gup,
                &gdown,
                err,
                sizeof ( err )
            );
            CHECK (
                mf_st != SV_OK && strcmp ( mf_prog.last.cur_game_title, "已是最新" ) != 0
                    && strcmp ( mf_prog.last.cur_game_title, "Up to date" ) != 0,
                "Second cloud provider failure fails overall sync and never emits Up to date"
            );

            InterlockedExchange ( &mg.dup_listing_mode, 0 );
            mg.zip_payload     = nullptr;
            mg.zip_payload_len = 0;
            free ( dup_zbuf );
        }
        mg.existing_zip[ 0 ] = 0;
        mg.existing_svb[ 0 ] = 0;

        // A 65 MiB incompressible save forces a second PUT through real WinHTTP.
        sv_path_join ( gcfg.backup_dir, sizeof ( gcfg.backup_dir ), root, "ResumableBackups" );
        sv_ensure_dir ( gcfg.backup_dir );
        mg.received           = malloc ( DRIVE_TEST_LIMIT );
        const size_t save_len = DRIVE_CHUNK + 1024 * 1024;
        bool         fixture  = mg.received && sv_random_bytes ( mg.received, save_len )
                             && sv_write_entire_file ( save_file, mg.received, save_len )
                             && sv_backup_game_ex2 (
                                    &gcfg,
                                    &gdg,
                                    gv1,
                                    sizeof ( gv1 ),
                                    nullptr,
                                    nullptr,
                                    0,
                                    1,
                                    &gcr,
                                    false,
                                    err,
                                    sizeof ( err )
                                ) == SV_OK
                             && gcr;
        CHECK ( fixture, "Prepare 65 MiB Google Drive resumable backup" );
        for ( int mode = ACK_FULL; fixture && mode <= ACK_STALLED; ++mode )
        {
            mg.ack_mode = (MockDriveAck) mode;
            mg.accepted = mg.puts = mg.probe_puts = mg.last_puts = mg.completed = 0;
            err[ 0 ]                                                            = 0;
            SvStatus st                                                         = sv_cloud_sync_game (
                &gcfg,
                SV_CLOUD_GDRIVE,
                SV_SYNC_INCREMENTAL,
                "custom:gd_test",
                &gup,
                &gdown,
                err,
                sizeof ( err )
            );
            bool pass = mode == ACK_STALLED ? st != SV_OK && gup == 0 && mg.last_puts > 0 && !mg.completed
                      : mode == ACK_PROBE_RESUME
                          ? st == SV_OK && gup == 1 && mg.probe_puts == 1 && mg.puts == 3 && mg.last_puts == 1
                                && mg.completed == 1
                          : st == SV_OK && gup == 1 && mg.puts == 2 && mg.last_puts == 1 && mg.completed == 1;
            if ( !pass )
                printf (
                    "Drive mode=%d status=%d puts=%d probes=%d completed=%d up=%d error=%s\n",
                    mode,
                    (int) st,
                    mg.puts,
                    mg.probe_puts,
                    mg.completed,
                    gup,
                    err
                );
            CHECK (
                pass,
                mode == ACK_FULL           ? "Drive 308 without Location resumes and finishes with verified MD5"
                : mode == ACK_PARTIAL      ? "Drive resumes from partial Range acknowledgment"
                : mode == ACK_PROBE_RESUME ? "Drive 503 recovery probes bytes */total and resumes from 308 Range"
                                           : "Drive final stalled 308 cannot count as a successful upload"
            );
        }

        SetEnvironmentVariableA ( "GAMESAVER_GDRIVE_API_BASE", nullptr );
        InterlockedExchange ( &mg.stop, 1 );
        WaitForSingleObject ( hmg, 3000 );
        free ( mg.received );
        CloseHandle ( hmg );
        closesocket ( mg.srv );
        WSACleanup ();
    }

    // 5. 6-language i18n coverage check
    bool all_lang_ok = true;
    for ( int l = 0; l < SV_LANG_COUNT; ++l )
    {
        sv_i18n_set_lang ( (SvLang) l );
        for ( int s = 0; s < STR_COUNT; ++s )
        {
            const char* txt = sv_tr ( (SvStrId) s );
            if ( !txt || !txt[ 0 ] )
            {
                all_lang_ok = false;
                break;
            }
        }
    }
    sv_i18n_set_lang ( SV_LANG_ZH_CN );
    CHECK ( all_lang_ok, "All 6 languages (zh-CN, en, ja, ko, es, ru) have non-empty strings for every SvStrId" );
}

static void test_userdata_bilingual_installed_and_3cloud_parallel ( const char* root )
{
    printf ( "--- test_userdata_bilingual_installed_and_3cloud_parallel ---\n" );
    char uroot[ SV_MAX_PATH ], fake_steam[ SV_MAX_PATH ], remote_dir[ SV_MAX_PATH ], sav_file[ SV_MAX_PATH ];
    sv_path_join ( uroot, sizeof ( uroot ), root, "UserdataTest" );
    sv_path_join ( fake_steam, sizeof ( fake_steam ), uroot, "Steam" );
    sv_path_join ( remote_dir, sizeof ( remote_dir ), fake_steam, "userdata\\12345\\2407270\\remote" );
    sv_ensure_dir ( remote_dir );
    sv_path_join ( sav_file, sizeof ( sav_file ), remote_dir, "slot0.sav" );
    sv_write_entire_file ( sav_file, "AI_LIMIT_SAVE", 13 );
    char online_dir[ SV_MAX_PATH ], online_file[ SV_MAX_PATH ];
    sv_path_join ( online_dir, sizeof ( online_dir ), fake_steam, "userdata\\12345\\730\\remote\\cfg" );
    sv_ensure_dir ( online_dir );
    sv_path_join ( online_file, sizeof ( online_file ), online_dir, "cs2_preferred_items.txt" );
    CHECK ( sv_write_entire_file ( online_file, "preference", 10 ), "Set up a Steam preferences-only directory" );

    SvLauncherInfo li;
    sv_launcher_init ( &li );
    sv_strlcpy ( li.steam_path, fake_steam, sizeof ( li.steam_path ) );
    sv_strlcpy ( li.steam_account_id, "12345", sizeof ( li.steam_account_id ) );

    SvGameDb empty_db;
    sv_gamedb_init ( &empty_db );

    SvConfig cfg;
    sv_config_defaults ( &cfg );
    sv_path_join ( cfg.backup_dir, sizeof ( cfg.backup_dir ), uroot, "Backups" );
    cfg.installed_only         = true;
    cfg.scheduled_sync_enabled = true;
    char cfg_path[ SV_MAX_PATH ];
    sv_path_join ( cfg_path, sizeof ( cfg_path ), uroot, "cfg.json" );
    CHECK ( sv_config_save ( &cfg, cfg_path ), "Save config with installed_only & scheduled_sync_enabled" );
    SvConfig cfg_reloaded;
    CHECK (
        sv_config_load ( &cfg_reloaded, cfg_path ) && cfg_reloaded.installed_only
            && cfg_reloaded.scheduled_sync_enabled,
        "Reload config preserves installed_only=true and scheduled_sync_enabled=true"
    );

    SvDetectedGame* det     = nullptr;
    size_t          det_cnt = 0;
    sv_scan_games ( &empty_db, &li, &cfg, nullptr, 0, false, &det, &det_cnt );
    CHECK (
        det_cnt == 1 && strcmp ( det[ 0 ].entry.id, "steam_2407270" ) == 0 && !det[ 0 ].entry.is_installed
            && det[ 0 ].save_size == 13,
        "Steam userdata picks up an uninstalled game save but ignores online-only preferences with an empty DB"
    );

    if ( det_cnt == 1 )
    {
        // Test systemic language-aware display (Chinese-only in zh-CN, English-only in en & other langs)
        sv_strlcpy ( det[ 0 ].entry.title, "AI Limit", sizeof ( det[ 0 ].entry.title ) );
        sv_strlcpy ( det[ 0 ].entry.zh_cn, "无限机兵", sizeof ( det[ 0 ].entry.zh_cn ) );
        sv_i18n_set_lang ( SV_LANG_ZH_CN );
        CHECK (
            strcmp ( sv_game_display_name ( &det[ 0 ].entry ), "无限机兵" ) == 0,
            "Game name follows zh-CN -> Chinese (无限机兵)"
        );
        sv_i18n_set_lang ( SV_LANG_EN );
        CHECK (
            strcmp ( sv_game_display_name ( &det[ 0 ].entry ), "AI Limit" ) == 0,
            "Game name follows en -> English (AI Limit)"
        );
        sv_i18n_set_lang ( SV_LANG_JA );
        CHECK (
            strcmp ( sv_game_display_name ( &det[ 0 ].entry ), "AI Limit" ) == 0,
            "Game name under non-Chinese UI (ja) stays English only (AI Limit)"
        );

        // Test systemic official title cleaners (no hardcoded per-game table)
        char cbuf[ SV_MAX_NAME ] = "";
        sv_names_clean_zh ( "AI LIMIT 无限机兵", "AI LIMIT", cbuf, sizeof ( cbuf ) );
        CHECK ( strcmp ( cbuf, "无限机兵" ) == 0, "Prefix bilingual Steam schinese strips English to Chinese-only" );
        sv_names_clean_zh ( "Dispatch 超英派遣中心", "Dispatch", cbuf, sizeof ( cbuf ) );
        CHECK ( strcmp ( cbuf, "超英派遣中心" ) == 0, "Dispatch bilingual title strips to 超英派遣中心" );
        sv_names_clean_zh ( "<i>小丑牌</i> (电子游戏)", "Balatro", cbuf, sizeof ( cbuf ) );
        CHECK ( strcmp ( cbuf, "小丑牌" ) == 0, "Wikipedia HTML + disambiguation suffix strips to 小丑牌" );
        sv_names_clean_en ( "F1® 24™", cbuf, sizeof ( cbuf ) );
        CHECK ( strcmp ( cbuf, "F1 24" ) == 0, "sv_names_clean_en strips ® and ™ trademark symbols" );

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

        // Test systemic Steam online-only / non-game taxonomy classifier
        {
            const int mp_only[]    = { 1, 36, 49 }; // Dota 2 / CS2 / Battlefield 2042
            const int mmo_cats[]   = { 1, 20, 38 }; // MMO
            const int sp_and_mp[]  = { 2, 1, 36 };  // Single-player + multiplayer (e.g. Battlefield 6, Elden Ring)
            const int local_coop[] = { 1, 24, 39 }; // Local split-screen co-op
            const int f2p_live_p[] = { 2, 36 };     // F2P live-service online with IAP & no cloud
            const int f2p_live_f[] = { 35 };
            const int cloud_f[]    = { 23, 35 };
            CHECK (
                sv_names_classify_steam_excluded ( 1, false, sp_and_mp, 3, cloud_f, 2 ),
                "Steam classifier excludes non-game apps (type != 0)"
            );
            CHECK (
                sv_names_classify_steam_excluded ( 0, false, mp_only, 3, nullptr, 0 ),
                "Steam classifier excludes pure online multiplayer games without single-player"
            );
            CHECK (
                sv_names_classify_steam_excluded ( 0, false, mmo_cats, 3, nullptr, 0 ),
                "Steam classifier excludes MMO games"
            );
            CHECK (
                sv_names_classify_steam_excluded ( 0, true, f2p_live_p, 2, f2p_live_f, 1 ),
                "Steam classifier excludes F2P live-service online games without Steam Cloud"
            );
            CHECK (
                !sv_names_classify_steam_excluded ( 0, false, sp_and_mp, 3, cloud_f, 2 ),
                "Steam classifier keeps single-player + multiplayer games"
            );
            CHECK (
                !sv_names_classify_steam_excluded ( 0, false, local_coop, 3, nullptr, 0 ),
                "Steam classifier keeps local split-screen / co-op games"
            );
        }

        // Verify sv_names_apply cleaning rules on generic entries
        SvDetectedGame pair[ 5 ] = { 0 };
        sv_strlcpy ( pair[ 0 ].entry.id, "steam_99999991", sizeof ( pair[ 0 ].entry.id ) );
        sv_strlcpy ( pair[ 0 ].entry.steam_id, "99999991", sizeof ( pair[ 0 ].entry.steam_id ) );
        sv_strlcpy ( pair[ 0 ].entry.title, "Example Quest", sizeof ( pair[ 0 ].entry.title ) );
        sv_strlcpy ( pair[ 0 ].entry.zh_cn, "《示例冒险》 Example Quest", sizeof ( pair[ 0 ].entry.zh_cn ) );
        sv_strlcpy ( pair[ 1 ].entry.id, "steam_2488620", sizeof ( pair[ 1 ].entry.id ) );
        sv_strlcpy ( pair[ 1 ].entry.steam_id, "2488620", sizeof ( pair[ 1 ].entry.steam_id ) );
        sv_strlcpy ( pair[ 1 ].entry.title, "F1® 24", sizeof ( pair[ 1 ].entry.title ) );
        sv_strlcpy ( pair[ 1 ].entry.zh_cn, "F1® 24", sizeof ( pair[ 1 ].entry.zh_cn ) );
        sv_strlcpy ( pair[ 2 ].entry.id, "steam_99999992", sizeof ( pair[ 2 ].entry.id ) );
        sv_strlcpy ( pair[ 2 ].entry.steam_id, "99999992", sizeof ( pair[ 2 ].entry.steam_id ) );
        sv_strlcpy ( pair[ 2 ].entry.title, "Manor Lords", sizeof ( pair[ 2 ].entry.title ) );
        sv_strlcpy ( pair[ 2 ].entry.zh_cn, "庄园领主（Manor Lords）", sizeof ( pair[ 2 ].entry.zh_cn ) );
        sv_strlcpy ( pair[ 3 ].entry.id, "steam_99999993", sizeof ( pair[ 3 ].entry.id ) );
        sv_strlcpy ( pair[ 3 ].entry.steam_id, "99999993", sizeof ( pair[ 3 ].entry.steam_id ) );
        sv_strlcpy ( pair[ 3 ].entry.title, "Example Quest", sizeof ( pair[ 3 ].entry.title ) );
        sv_strlcpy ( pair[ 3 ].entry.zh_cn, "Example Quest：示例冒险", sizeof ( pair[ 3 ].entry.zh_cn ) );
        sv_strlcpy ( pair[ 4 ].entry.id, "steam_99999994", sizeof ( pair[ 4 ].entry.id ) );
        sv_strlcpy ( pair[ 4 ].entry.steam_id, "99999994", sizeof ( pair[ 4 ].entry.steam_id ) );
        sv_strlcpy ( pair[ 4 ].entry.title, "Alpha and Beta", sizeof ( pair[ 4 ].entry.title ) );
        sv_strlcpy ( pair[ 4 ].entry.zh_cn, "《甲》与《乙》", sizeof ( pair[ 4 ].entry.zh_cn ) );
        sv_names_apply ( pair, 5 );

        sv_i18n_set_lang ( SV_LANG_ZH_CN );
        CHECK (
            strcmp ( sv_game_display_name ( &pair[ 0 ].entry ), "示例冒险" ) == 0,
            "Bilingual Steam schinese string strips duplicated English & brackets to Chinese-only"
        );
        CHECK (
            strcmp ( sv_game_display_name ( &pair[ 1 ].entry ), "F1 24" ) == 0,
            "F1 24 strips ® trademark symbol under zh-CN"
        );
        CHECK (
            strcmp ( sv_game_display_name ( &pair[ 2 ].entry ), "庄园领主" ) == 0,
            "Parenthesized bilingual suffix 庄园领主（Manor Lords） strips to Chinese-only"
        );
        CHECK (
            strcmp ( sv_game_display_name ( &pair[ 3 ].entry ), "示例冒险" ) == 0,
            "Full-width colon bilingual prefix strips to Chinese-only"
        );
        CHECK (
            strcmp ( sv_game_display_name ( &pair[ 4 ].entry ), "《甲》与《乙》" ) == 0,
            "Multi-bracket Chinese title 《甲》与《乙》 is not corrupted by outer bracket unwrapping"
        );
        sv_i18n_set_lang ( SV_LANG_EN );
        CHECK (
            strcmp ( sv_game_display_name ( &pair[ 1 ].entry ), "F1 24" ) == 0,
            "F1 24 strips ® trademark symbol under en"
        );
        sv_i18n_set_lang ( SV_LANG_ZH_CN );

        // Verify enriched data/games_db.svdb directly if present next to repo
        char repo_db[ SV_MAX_PATH ], exe_dir[ SV_MAX_PATH ];
        sv_get_exe_dir ( exe_dir, sizeof ( exe_dir ) );
        sv_path_join ( repo_db, sizeof ( repo_db ), exe_dir, "data\\games_db.svdb" );
        if ( sv_file_exists ( repo_db ) )
        {
            SvGameDb rdb;
            sv_gamedb_init ( &rdb );
            CHECK (
                sv_gamedb_load ( &rdb, repo_db ) && rdb.count > 10000,
                "Enriched games_db.svdb loads with >10k entries"
            );
            bool found_570 = false, found_730 = false, found_1517290 = false;
            bool ok_2407270 = false, ok_2592160 = false, ok_3357650 = false, ok_304430 = false;
            for ( size_t i = 0; i < rdb.count; ++i )
            {
                const SvGameEntry* ge = &rdb.entries[ i ];
                if ( strcmp ( ge->steam_id, "570" ) == 0 )
                    found_570 = true;
                if ( strcmp ( ge->steam_id, "730" ) == 0 )
                    found_730 = true;
                if ( strcmp ( ge->steam_id, "1517290" ) == 0 )
                    found_1517290 = true;
                if ( strcmp ( ge->steam_id, "2407270" ) == 0 && strcmp ( ge->zh_cn, "无限机兵" ) == 0 )
                    ok_2407270 = true;
                if ( strcmp ( ge->steam_id, "2592160" ) == 0 && strcmp ( ge->zh_cn, "超英派遣中心" ) == 0 )
                    ok_2592160 = true;
                if ( strcmp ( ge->steam_id, "3357650" ) == 0 && strcmp ( ge->zh_cn, "识质存在" ) == 0 )
                    ok_3357650 = true;
                if ( strcmp ( ge->steam_id, "304430" ) == 0 && ge->zh_cn[ 0 ] == '\0' )
                    ok_304430 = true;
            }
            CHECK (
                !found_570 && !found_730 && !found_1517290,
                "Enriched games_db.svdb excludes pure online games (Dota 2, CS2, Battlefield 2042)"
            );
            CHECK (
                ok_2407270 && ok_2592160 && ok_3357650 && ok_304430,
                "Enriched games_db.svdb contains official zh_cn titles and keeps INSIDE uncorrupted"
            );
            sv_gamedb_free ( &rdb );
        }
    }

    // Simultaneous 3-cloud parallel upload: Local OneDrive + Local Google Drive + Mock WebDAV
    if ( det_cnt == 1 )
    {
        char ver[ 32 ] = "", err[ 256 ] = "";
        bool created = false;
        CHECK (
            sv_backup_game_ex2 (
                &cfg,
                &det[ 0 ],
                ver,
                sizeof ( ver ),
                nullptr,
                nullptr,
                0,
                1,
                &created,
                true,
                err,
                sizeof ( err )
            ) == SV_OK
                && created,
            "Backup userdata-discovered game locally"
        );

        WSADATA wsa;
        WSAStartup ( MAKEWORD ( 2, 2 ), &wsa );
        MockDav md = { 0 };
        sv_path_join ( md.root_dir, sizeof ( md.root_dir ), uroot, "Dav3" );
        sv_ensure_dir ( md.root_dir );
        md.srv = socket ( AF_INET, SOCK_STREAM, IPPROTO_TCP );
        struct sockaddr_in addr =
            { .sin_family = AF_INET, .sin_addr.s_addr = htonl ( INADDR_LOOPBACK ), .sin_port = 0 };
        bind ( md.srv, (struct sockaddr*) &addr, sizeof ( addr ) );
        listen ( md.srv, 16 );
        int alen = sizeof ( addr );
        getsockname ( md.srv, (struct sockaddr*) &addr, &alen );
        md.port      = ntohs ( addr.sin_port );
        HANDLE h_dav = CreateThread ( nullptr, 0, mock_dav_thread, &md, 0, nullptr );

        char loc_od[ SV_MAX_PATH ], loc_gd[ SV_MAX_PATH ], msg[ 256 ] = "";
        sv_path_join ( loc_od, sizeof ( loc_od ), uroot, "OD3" );
        sv_path_join ( loc_gd, sizeof ( loc_gd ), uroot, "GD3" );
        sv_ensure_dir ( loc_od );
        sv_ensure_dir ( loc_gd );
        cfg.redundant_cloud_backup = true;
        cfg.webdav.enabled         = true;
        snprintf ( cfg.webdav.url, sizeof ( cfg.webdav.url ), "http://127.0.0.1:%d/GameSaver", md.port );
        sv_strlcpy ( cfg.webdav.username, "u", sizeof ( cfg.webdav.username ) );
        sv_strlcpy ( cfg.webdav.password, "p", sizeof ( cfg.webdav.password ) );
        sv_onedrive_bind_local_dir ( &cfg.onedrive, loc_od, msg, sizeof ( msg ) );
        sv_gdrive_bind_local_dir ( &cfg.gdrive, loc_gd, msg, sizeof ( msg ) );

        int up = 0, down = 0;
        CHECK (
            sv_cloud_sync_all ( &cfg, SV_CLOUD_NONE, SV_SYNC_INCREMENTAL, &up, &down, msg, sizeof ( msg ) ) == SV_OK
                && up == 3,
            "Simultaneous 3-cloud upload (OneDrive + Google Drive + WebDAV) uploads all 3 in one pass"
        );

        InterlockedExchange ( &md.stop, 1 );
        WaitForSingleObject ( h_dav, 2000 );
        CloseHandle ( h_dav );
        closesocket ( md.srv );
        WSACleanup ();
    }

    sv_detected_games_free ( det, det_cnt );
    sv_gamedb_free ( &empty_db );
    sv_launcher_free ( &li );
}

static void test_v120_pure_saves_smart_discovery_and_exact_restore ( const char* root )
{
    printf ( "--- test_v120_pure_saves_smart_discovery_and_exact_restore ---\n" );
    char troot[ SV_MAX_PATH ];
    sv_path_join ( troot, sizeof ( troot ), root, "V120Suite" );
    sv_ensure_dir ( troot );

    // 1. sv_gamedb_import_manifest_yaml: tags:[save] vs tags:[config], <root>/userdata/..., launch when store:steam,
    // helper filter
    const char* yaml_v120 = "---\n"
                            "\"007 First Light\":\n"
                            "  files:\n"
                            "    \"<root>/userdata/<storeUserId>/3768760\":\n"
                            "      tags:\n"
                            "        - config\n"
                            "        - save\n"
                            "      when:\n"
                            "        - store: steam\n"
                            "        - os: windows\n"
                            "          store: steam\n"
                            "    \"<winDocuments>/007 First Light/GameUserSettings.ini\":\n"
                            "      tags:\n"
                            "        - config\n"
                            "      when:\n"
                            "        - os: windows\n"
                            "    \"<winDocuments>/007 First Light/Saves\":\n"
                            "      tags:\n"
                            "        - save\n"
                            "      when:\n"
                            "        - os: windows\n"
                            "  installDir:\n"
                            "    007 First Light: {}\n"
                            "  launch:\n"
                            "    \"<base>/Retail/007FirstLight.exe\":\n"
                            "      - when:\n"
                            "          - store: steam\n"
                            "    \"<base>/crs-handler.exe\":\n"
                            "      - when:\n"
                            "          - os: windows\n"
                            "  registry:\n"
                            "    HKEY_CURRENT_USER/Software/IO Interactive/007 First Light/Settings:\n"
                            "      tags:\n"
                            "        - config\n"
                            "    HKEY_CURRENT_USER/Software/IO Interactive/007 First Light/Progress:\n"
                            "      tags:\n"
                            "        - save\n"
                            "  steam:\n"
                            "    id: 3768760\n";

    char ypath[ SV_MAX_PATH ], dbpath[ SV_MAX_PATH ];
    sv_path_join ( ypath, sizeof ( ypath ), troot, "v120.yaml" );
    sv_path_join ( dbpath, sizeof ( dbpath ), troot, "v120.svdb" );
    sv_write_entire_file ( ypath, yaml_v120, strlen ( yaml_v120 ) );

    SvGameDb ydb;
    sv_gamedb_init ( &ydb );
    CHECK ( sv_gamedb_import_manifest_yaml ( &ydb, ypath, dbpath ) && ydb.count == 1, "v1.2.0 YAML import succeeded" );
    if ( ydb.count == 1 )
    {
        const SvGameEntry* ge = &ydb.entries[ 0 ];
        CHECK (
            ge->win_templates.count == 2
                && strcmp ( ge->win_templates.items[ 0 ], "{{p|steam}}\\userdata\\{{p|uid}}\\3768760" ) == 0
                && strcmp ( ge->win_templates.items[ 1 ], "{{p|userprofile/documents}}\\007 First Light\\Saves" ) == 0,
            "YAML drops tags:[config], converts <root>/userdata -> {{p|steam}}, preserves / inside {{p|...}}"
        );
        CHECK (
            ge->reg_templates.count == 1 && strstr ( ge->reg_templates.items[ 0 ], "Progress" ) != nullptr,
            "YAML drops tags:[config] registry key and keeps tags:[save] registry key"
        );
        CHECK (
            ge->exe_names.count == 1 && strcmp ( ge->exe_names.items[ 0 ], "007FirstLight.exe" ) == 0,
            "YAML keeps launch .exe when when: has only store:steam and drops crs-handler.exe"
        );
    }
    sv_gamedb_free ( &ydb );

    // Verify real gameplay meta filenames are NOT excluded
    CHECK (
        !sv_is_ignored_helper_exe ( "BugSplatt.exe" ) && sv_is_ignored_helper_exe ( "BugSplat64.exe" ),
        "Bug Splatt is a game, BugSplat64 is a crash reporter"
    );
    CHECK (
        sv_is_non_save_filename ( "ServerManager_V2.sav" ) && !sv_is_non_save_filename ( "Factory.sav" ),
        "Skip server lists while retaining Satisfactory world saves"
    );
    CHECK (
        sv_is_non_save_filename ( "character0_2.char.save.upload" )
            && !sv_is_non_save_filename ( "character0_2.char.save" ),
        "Keep Far Cry character saves without their upload markers"
    );
    CHECK ( !sv_is_non_save_filename ( "SystemData.dat" ), "SystemData.dat kept" );
    CHECK ( !sv_is_non_save_filename ( "profile.jkr" ), "profile.jkr kept" );
    CHECK ( !sv_is_non_save_filename ( "ff7rebirthcommon.sav" ), "ff7rebirthcommon.sav kept" );
    CHECK ( !sv_is_non_save_filename ( "continue_game.json" ), "continue_game.json kept" );
    CHECK ( sv_is_non_save_filename ( "StellarBladeSetting.sav" ), "StellarBladeSetting.sav filtered" );
    CHECK ( sv_is_non_save_child ( "Config\\Windows\\GameUserSettings.ini" ), "Config subtree filtered" );

    // 2. Config-only directory -> NOT detected by sv_scan_games, rejected by sv_backup_game_ex2
    char cfg_only_dir[ SV_MAX_PATH ], f_ini[ SV_MAX_PATH ], f_vdf[ SV_MAX_PATH ];
    sv_path_join ( cfg_only_dir, sizeof ( cfg_only_dir ), troot, "CfgOnlyGame\\Saved" );
    sv_ensure_dir ( cfg_only_dir );
    sv_path_join ( f_ini, sizeof ( f_ini ), cfg_only_dir, "GameSetting.ini" );
    sv_path_join ( f_vdf, sizeof ( f_vdf ), cfg_only_dir, "steam_autocloud.vdf" );
    sv_write_entire_file ( f_ini, "[Scalability]\nRes=1080p\n", 24 );
    sv_write_entire_file ( f_vdf, "\"autocloud\" {}", 14 );

    SvConfig cfg;
    sv_config_defaults ( &cfg );
    sv_path_join ( cfg.backup_dir, sizeof ( cfg.backup_dir ), troot, "Backups" );
    cfg.max_backups = 1;

    SvLauncherInfo li;
    sv_launcher_init ( &li );
    sv_strlist_push ( &li.install_roots, troot );

    SvGameDb    cdb = { 0 };
    SvGameEntry ce  = { 0 };
    sv_strlist_init ( &ce.win_templates );
    sv_strlist_init ( &ce.reg_templates );
    sv_strlist_init ( &ce.exe_names );
    sv_strlcpy ( ce.id, "steam_777001", sizeof ( ce.id ) );
    sv_strlcpy ( ce.title, "Config Only Game", sizeof ( ce.title ) );
    sv_strlcpy ( ce.install_folder, "CfgOnlyGame", sizeof ( ce.install_folder ) );
    sv_strlcpy ( ce.steam_id, "777001", sizeof ( ce.steam_id ) );
    sv_strlist_push ( &ce.win_templates, "{{p|game}}\\Saved" );
    cdb.entries = &ce;
    cdb.count   = 1;

    SvDetectedGame* det     = nullptr;
    size_t          det_cnt = 0;
    sv_scan_games ( &cdb, &li, &cfg, nullptr, 0, false, &det, &det_cnt );
    CHECK (
        det_cnt == 0,
        "Config-only directory (GameSetting.ini + steam_autocloud.vdf) is NOT detected by sv_scan_games"
    );
    sv_detected_games_free ( det, det_cnt );

    SvDetectedGame manual_cfg_dg = { 0 };
    sv_strlcpy ( manual_cfg_dg.entry.id, "steam_777001", sizeof ( manual_cfg_dg.entry.id ) );
    sv_strlcpy ( manual_cfg_dg.entry.title, "Config Only Game", sizeof ( manual_cfg_dg.entry.title ) );
    SvResolvedPath cfg_rp = { 0 };
    sv_strlcpy ( cfg_rp.template_str, "{{p|game}}\\Saved", sizeof ( cfg_rp.template_str ) );
    sv_strlcpy ( cfg_rp.final_template, "{{p|game}}\\Saved", sizeof ( cfg_rp.final_template ) );
    sv_strlcpy ( cfg_rp.resolved, cfg_only_dir, sizeof ( cfg_rp.resolved ) );
    cfg_rp.type              = SV_PATH_DIR;
    manual_cfg_dg.paths      = &cfg_rp;
    manual_cfg_dg.path_count = 1;
    char     ver_buf[ 32 ] = "", err[ 256 ] = "";
    bool     created = false;
    SvStatus bst     = sv_backup_game_ex2 (
        &cfg,
        &manual_cfg_dg,
        ver_buf,
        sizeof ( ver_buf ),
        nullptr,
        nullptr,
        0,
        1,
        &created,
        true,
        err,
        sizeof ( err )
    );
    CHECK ( bst == SV_ERR_NOT_FOUND && !created, "sv_backup_game_ex2 rejects config-only game with SV_ERR_NOT_FOUND" );
    sv_game_entry_free ( &ce );

    // 3. Mixed directory (Slot1.sav + Graphic.ini): backup skips Graphic.ini, dedup ignores Graphic.ini edits,
    //    exact restore deletes newer saves, restores Slot1.sav byte-for-byte, preserves 4K Graphic.ini, creates
    //    PreRestore!
    char mix_game[ SV_MAX_PATH ], mix_save[ SV_MAX_PATH ], f_slot1[ SV_MAX_PATH ], f_gfx[ SV_MAX_PATH ];
    sv_path_join ( mix_game, sizeof ( mix_game ), troot, "MixedGame" );
    sv_path_join ( mix_save, sizeof ( mix_save ), mix_game, "SaveGames" );
    sv_ensure_dir ( mix_save );
    sv_path_join ( f_slot1, sizeof ( f_slot1 ), mix_save, "Slot1.sav" );
    sv_path_join ( f_gfx, sizeof ( f_gfx ), mix_save, "Graphic.ini" );
    sv_write_entire_file ( f_slot1, "CHAPTER_1_BOSS_CLEAR", 20 );
    sv_write_entire_file ( f_gfx, "Resolution=1920x1080", 20 );

    SvDetectedGame mix_dg = { 0 };
    sv_strlcpy ( mix_dg.entry.id, "steam_777002", sizeof ( mix_dg.entry.id ) );
    sv_strlcpy ( mix_dg.entry.title, "Mixed Save Game", sizeof ( mix_dg.entry.title ) );
    sv_strlcpy ( mix_dg.entry.install_folder, "MixedGame", sizeof ( mix_dg.entry.install_folder ) );
    sv_strlcpy ( mix_dg.entry.install_path, mix_game, sizeof ( mix_dg.entry.install_path ) );
    SvResolvedPath mix_rp = { 0 };
    sv_strlcpy ( mix_rp.template_str, "{{p|game}}\\SaveGames", sizeof ( mix_rp.template_str ) );
    sv_strlcpy ( mix_rp.final_template, "{{p|game}}\\SaveGames", sizeof ( mix_rp.final_template ) );
    sv_strlcpy ( mix_rp.resolved, mix_save, sizeof ( mix_rp.resolved ) );
    mix_rp.type       = SV_PATH_DIR;
    mix_dg.paths      = &mix_rp;
    mix_dg.path_count = 1;
    cfg.max_backups   = 5;

    mix_dg.running_now = true;
    CHECK (
        sv_backup_game ( &cfg, &mix_dg, nullptr, 0, err, sizeof ( err ) ) == SV_ERR_BUSY,
        "A running game cannot be backed up while it is writing saves"
    );
    mix_dg.running_now = false;
    char v1[ 32 ]      = "";
    created            = false;
    CHECK (
        sv_backup_game_ex2 (
            &cfg,
            &mix_dg,
            v1,
            sizeof ( v1 ),
            nullptr,
            nullptr,
            0,
            1,
            &created,
            true,
            err,
            sizeof ( err )
        ) == SV_OK
            && created,
        "Mixed directory backup v1 succeeded"
    );
    char backed_gfx[ SV_MAX_PATH ], backed_slot1[ SV_MAX_PATH ];
    char mix_dir[ SV_MAX_PATH ], mix_version[ SV_MAX_PATH ];
    sv_path_join ( mix_dir, sizeof ( mix_dir ), cfg.backup_dir, "steam_777002" );
    sv_path_join ( mix_version, sizeof ( mix_version ), mix_dir, v1 );
    sv_path_join ( backed_gfx, sizeof ( backed_gfx ), mix_version, "path1\\Graphic.ini" );
    sv_path_join ( backed_slot1, sizeof ( backed_slot1 ), mix_version, "path1\\Slot1.sav" );
    CHECK ( sv_file_exists ( backed_slot1 ) && !sv_file_exists ( backed_gfx ), "Backup v1 excludes Graphic.ini" );

    // Modifying ONLY Graphic.ini must trigger dedup skip
    sv_write_entire_file ( f_gfx, "Resolution=2560x1440", 20 );
    char v_dup[ 32 ] = "";
    created          = true;
    CHECK (
        sv_backup_game_ex2 (
            &cfg,
            &mix_dg,
            v_dup,
            sizeof ( v_dup ),
            nullptr,
            nullptr,
            0,
            1,
            &created,
            true,
            err,
            sizeof ( err )
        ) == SV_OK
            && !created,
        "Modifying only Graphic.ini triggers dedup skip"
    );

    // Mutate Slot1.sav, add Slot2_newer.sav + 1RealTime\20261226-new.sav, change Graphic.ini to 4K, then restore v1!
    char f_slot2[ SV_MAX_PATH ], rt_dir[ SV_MAX_PATH ], f_rt_new[ SV_MAX_PATH ];
    sv_path_join ( f_slot2, sizeof ( f_slot2 ), mix_save, "Slot2_newer.sav" );
    sv_path_join ( rt_dir, sizeof ( rt_dir ), mix_save, "1RealTime" );
    sv_ensure_dir ( rt_dir );
    sv_path_join ( f_rt_new, sizeof ( f_rt_new ), rt_dir, "20261226-new.sav" );
    sv_write_entire_file ( f_slot1, "CORRUPTED_LATER_SAVE", 20 );
    sv_write_entire_file ( f_slot2, "NEWER_EXTRA_SLOT2", 17 );
    sv_write_entire_file ( f_rt_new, "NEWER_REALTIME_AUTOSAVE", 23 );
    sv_write_entire_file ( f_gfx, "Resolution=3840x2160_4K", 23 );

    SvBackupGameGroup* groups = nullptr;
    size_t             gcnt   = 0;
    CHECK (
        sv_list_backups ( &cfg, &groups, &gcnt ) && gcnt == 1 && groups[ 0 ].version_count == 1,
        "Listed v1 backup"
    );
    if ( gcnt == 1 )
    {
        bool conflict = false;
        CHECK (
            sv_restore_game ( &cfg, &li, &groups[ 0 ].versions[ 0 ], true, &conflict, err, sizeof ( err ) ) == SV_OK,
            "Full-replacement restore of v1 succeeded"
        );
        CHECK (
            !sv_file_exists ( f_slot2 ) && !sv_file_exists ( f_rt_new ),
            "Full-replacement restore removed Slot2_newer.sav and 1RealTime\\20261226-new.sav"
        );
        char*  rbuf = nullptr;
        size_t rlen = 0;
        CHECK (
            sv_read_entire_file ( f_slot1, &rbuf, &rlen ) && rlen == 20
                && memcmp ( rbuf, "CHAPTER_1_BOSS_CLEAR", 20 ) == 0,
            "Slot1.sav restored byte-for-byte"
        );
        free ( rbuf );
        rbuf = nullptr;
        CHECK (
            sv_read_entire_file ( f_gfx, &rbuf, &rlen ) && rlen == 23
                && memcmp ( rbuf, "Resolution=3840x2160_4K", 23 ) == 0,
            "4K Graphic.ini preserved across full-replacement restore"
        );
        free ( rbuf );

        char appdata[ SV_MAX_PATH ], pre_game[ SV_MAX_PATH ];
        sv_get_appdata_dir ( appdata, sizeof ( appdata ) );
        sv_path_join ( pre_game, sizeof ( pre_game ), appdata, "PreRestore\\steam_777002" );
        uint64_t pre_sz = 0, pre_files = 0;
        sv_walk_stats ( pre_game, false, &pre_sz, nullptr, &pre_files );
        CHECK (
            sv_dir_exists ( pre_game ) && pre_files >= 3,
            "PreRestore snapshot captured live gameplay files before restore"
        );
    }
    sv_backup_groups_free ( groups, gcnt );

    // Wildcard SV_PATH_FILE full replacement (e.g. Manor Lords *.sav)
    char wc_dir[ SV_MAX_PATH ], wc_s1[ SV_MAX_PATH ], wc_s2[ SV_MAX_PATH ], wc_set[ SV_MAX_PATH ];
    sv_path_join ( wc_dir, sizeof ( wc_dir ), troot, "ManorSaves" );
    sv_ensure_dir ( wc_dir );
    sv_path_join ( wc_s1, sizeof ( wc_s1 ), wc_dir, "manor_1.sav" );
    sv_path_join ( wc_s2, sizeof ( wc_s2 ), wc_dir, "manor_2.sav" );
    sv_path_join ( wc_set, sizeof ( wc_set ), wc_dir, "StellarBladeSetting.sav" );
    sv_write_entire_file ( wc_s1, "MANOR_V1", 8 );
    sv_write_entire_file ( wc_set, "SETTINGS_KEEP", 13 );

    char wc_tpl[ SV_MAX_PATH ];
    sv_path_join ( wc_tpl, sizeof ( wc_tpl ), wc_dir, "*.sav" );
    SvResolvedPath* wc_rps = nullptr;
    size_t          wc_rc  = 0;
    sv_resolve_template_paths ( wc_tpl, false, "", &li, false, &wc_rps, &wc_rc );
    CHECK ( wc_rc == 1, "Wildcard *.sav resolve ignores StellarBladeSetting.sav and picks manor_1.sav" );
    if ( wc_rc == 1 )
    {
        SvDetectedGame wc_dg = { 0 };
        sv_strlcpy ( wc_dg.entry.id, "steam_1363080", sizeof ( wc_dg.entry.id ) );
        sv_strlcpy ( wc_dg.entry.title, "Manor Lords", sizeof ( wc_dg.entry.title ) );
        wc_dg.paths      = wc_rps;
        wc_dg.path_count = wc_rc;
        char wcv[ 32 ]   = "";
        CHECK (
            sv_backup_game_ex2 (
                &cfg,
                &wc_dg,
                wcv,
                sizeof ( wcv ),
                nullptr,
                nullptr,
                0,
                1,
                &created,
                true,
                err,
                sizeof ( err )
            ) == SV_OK,
            "Wildcard *.sav backup succeeded"
        );
        sv_write_entire_file ( wc_s2, "EXTRA_NEWER_SAVE", 16 );
        CHECK ( sv_list_backups ( &cfg, &groups, &gcnt ), "List backups for wildcard game" );
        for ( size_t g = 0; g < gcnt; ++g )
        {
            if ( strcmp ( groups[ g ].game_id, "steam_1363080" ) == 0 && groups[ g ].version_count > 0 )
            {
                bool conflict = false;
                CHECK (
                    sv_restore_game ( &cfg, &li, &groups[ g ].versions[ 0 ], true, &conflict, err, sizeof ( err ) )
                        == SV_OK,
                    "Wildcard *.sav restore succeeded"
                );
            }
        }
        sv_backup_groups_free ( groups, gcnt );
        CHECK (
            sv_file_exists ( wc_s1 ) && !sv_file_exists ( wc_s2 ) && sv_file_exists ( wc_set ),
            "Wildcard *.sav restore deleted extra manor_2.sav and preserved StellarBladeSetting.sav"
        );
    }
    free ( wc_rps );

    // 4. Renamed install folder (Phantom.Blade0 containing ProjectPBZ\Saved\SaveGames\... with DB
    // install_folder="Phantom Blade Zero" + stale override)
    char glib[ SV_MAX_PATH ], pbz_real[ SV_MAX_PATH ], pbz_stale[ SV_MAX_PATH ], pbz_save_dir[ SV_MAX_PATH ],
        pbz_sav[ SV_MAX_PATH ];
    sv_path_join ( glib, sizeof ( glib ), troot, "GamesLibrary" );
    sv_path_join ( pbz_real, sizeof ( pbz_real ), glib, "Phantom.Blade0" );
    sv_path_join ( pbz_stale, sizeof ( pbz_stale ), glib, "Phantom Blade Zero" );
    sv_path_join (
        pbz_save_dir,
        sizeof ( pbz_save_dir ),
        pbz_real,
        "ProjectPBZ\\Saved\\SaveGames\\Steam\\76561197960285355\\1RealTime"
    );
    sv_ensure_dir ( pbz_save_dir );
    sv_path_join ( pbz_sav, sizeof ( pbz_sav ), pbz_save_dir, "20261226-01.sav" );
    sv_write_entire_file ( pbz_sav, "PBZ_REAL_GAMEPLAY_SAVE_7MB", 26 );

    SvLauncherInfo pbz_li;
    sv_launcher_init ( &pbz_li );
    sv_strlist_push ( &pbz_li.install_roots, glib );
    sv_strlist_push ( &pbz_li.installed_folders, "Phantom.Blade0" );
    sv_strlist_push ( &pbz_li.installed_paths, pbz_real );

    // Put stale non-existent override in cfg to verify smart fallback
    sv_strlist_push ( &cfg.install_override_ids, "steam_4115450" );
    sv_strlist_push ( &cfg.install_override_paths, pbz_stale );

    SvGameEntry pbz_e = { 0 };
    sv_strlist_init ( &pbz_e.win_templates );
    sv_strlist_init ( &pbz_e.reg_templates );
    sv_strlist_init ( &pbz_e.exe_names );
    sv_strlcpy ( pbz_e.id, "steam_4115450", sizeof ( pbz_e.id ) );
    sv_strlcpy ( pbz_e.title, "Phantom Blade Zero", sizeof ( pbz_e.title ) );
    sv_strlcpy ( pbz_e.zh_cn, "影之刃零", sizeof ( pbz_e.zh_cn ) );
    sv_strlcpy ( pbz_e.install_folder, "Phantom Blade Zero", sizeof ( pbz_e.install_folder ) );
    sv_strlcpy ( pbz_e.steam_id, "4115450", sizeof ( pbz_e.steam_id ) );
    sv_strlist_push ( &pbz_e.win_templates, "{{p|game}}\\ProjectPBZ\\Saved\\SaveGames\\Steam\\{{p|uid}}" );
    SvGameDb pbz_db = { .entries = &pbz_e, .count = 1 };

    det     = nullptr;
    det_cnt = 0;
    sv_scan_games ( &pbz_db, &pbz_li, &cfg, nullptr, 0, false, &det, &det_cnt );
    CHECK (
        det_cnt == 1 && sv_strcasecmp ( det[ 0 ].entry.install_path, pbz_real ) == 0,
        "Renamed folder Phantom.Blade0 auto-resolved via {{p|game}}\\ProjectPBZ subpath probe despite stale override"
    );
    if ( det_cnt == 1 )
    {
        char pbz_ver[ 32 ] = "";
        CHECK (
            sv_backup_game_ex2 (
                &cfg,
                &det[ 0 ],
                pbz_ver,
                sizeof ( pbz_ver ),
                nullptr,
                nullptr,
                0,
                1,
                &created,
                true,
                err,
                sizeof ( err )
            ) == SV_OK
                && created,
            "Phantom.Blade0 backup succeeded"
        );
        char extra_pbz[ SV_MAX_PATH ];
        sv_path_join ( extra_pbz, sizeof ( extra_pbz ), pbz_save_dir, "20261226-02-newer.sav" );
        sv_write_entire_file ( extra_pbz, "NEWER_PBZ_SAVE", 14 );
        sv_write_entire_file ( pbz_sav, "OVERWRITTEN_PBZ", 15 );

        CHECK ( sv_list_backups ( &cfg, &groups, &gcnt ), "List backups for Phantom Blade Zero" );
        for ( size_t g = 0; g < gcnt; ++g )
        {
            if ( strcmp ( groups[ g ].game_id, "steam_4115450" ) == 0 && groups[ g ].version_count > 0 )
            {
                bool conflict = false;
                CHECK (
                    sv_restore_game ( &cfg, &pbz_li, &groups[ g ].versions[ 0 ], true, &conflict, err, sizeof ( err ) )
                        == SV_OK,
                    "Phantom.Blade0 restore auto-resolved renamed folder despite DB install_folder='Phantom Blade Zero'"
                );
            }
        }
        sv_backup_groups_free ( groups, gcnt );
        char*  rbuf = nullptr;
        size_t rlen = 0;
        CHECK (
            !sv_file_exists ( extra_pbz ) && sv_read_entire_file ( pbz_sav, &rbuf, &rlen ) && rlen == 26
                && memcmp ( rbuf, "PBZ_REAL_GAMEPLAY_SAVE_7MB", 26 ) == 0,
            "Phantom.Blade0 restore cleaned newer timestamped save and restored original .sav byte-for-byte"
        );
        free ( rbuf );
    }
    sv_detected_games_free ( det, det_cnt );
    sv_game_entry_free ( &pbz_e );
    sv_launcher_free ( &pbz_li );

    // 5. Legacy config-only backup (path1\GameUserSettings.ini) rejected on restore without touching live saves
    char leg_vdir[ SV_MAX_PATH ], leg_p1[ SV_MAX_PATH ], leg_ini[ SV_MAX_PATH ];
    sv_path_join ( leg_vdir, sizeof ( leg_vdir ), cfg.backup_dir, "steam_4115450\\2026-12-25_01-00-00" );
    sv_path_join ( leg_p1, sizeof ( leg_p1 ), leg_vdir, "path1" );
    sv_ensure_dir ( leg_p1 );
    sv_path_join ( leg_ini, sizeof ( leg_ini ), leg_p1, "GameUserSettings.ini" );
    sv_write_entire_file ( leg_ini, "[ScalabilityGroups]", 19 );

    SvBackupPathMeta leg_meta = { 0 };
    sv_strlcpy ( leg_meta.folder_name, "path1", sizeof ( leg_meta.folder_name ) );
    sv_strlcpy (
        leg_meta.template_str,
        "{{p|localappdata}}\\ProjectPBZ\\Saved\\Config\\Windows",
        sizeof ( leg_meta.template_str )
    );
    sv_strlcpy ( leg_meta.install_folder, "Phantom Blade Zero", sizeof ( leg_meta.install_folder ) );
    leg_meta.type           = SV_PATH_DIR;
    SvBackupVersion leg_ver = { 0 };
    sv_strlcpy ( leg_ver.game_id, "steam_4115450", sizeof ( leg_ver.game_id ) );
    sv_strlcpy ( leg_ver.game_title, "影之刃零", sizeof ( leg_ver.game_title ) );
    sv_strlcpy ( leg_ver.version_id, "2026-12-25_01-00-00", sizeof ( leg_ver.version_id ) );
    sv_strlcpy ( leg_ver.full_path, leg_vdir, sizeof ( leg_ver.full_path ) );
    leg_ver.paths      = &leg_meta;
    leg_ver.path_count = 1;

    bool     conflict = false;
    SvStatus rst      = sv_restore_game ( &cfg, &li, &leg_ver, true, &conflict, err, sizeof ( err ) );
    CHECK (
        rst != SV_OK && strstr ( err, "仅包含游戏设置文件" ) != nullptr && sv_file_exists ( pbz_sav ),
        "Legacy config-only backup (path1\\GameUserSettings.ini) is rejected on restore without touching live saves"
    );

    sv_strlist_free ( &cfg.install_override_ids );
    sv_strlist_free ( &cfg.install_override_paths );
    sv_launcher_free ( &li );
}

static bool set_test_file_unix_ms ( const char* path, uint64_t unix_ms )
{
    wchar_t* wp = sv_utf8_to_wide ( path );
    if ( !wp )
        return false;
    HANDLE h = CreateFileW (
        wp,
        FILE_WRITE_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        0,
        nullptr
    );
    free ( wp );
    if ( h == INVALID_HANDLE_VALUE )
        return false;
    uint64_t       ticks = unix_ms * 10000ULL + 116444736000000000ULL;
    ULARGE_INTEGER uli;
    uli.QuadPart = ticks;
    FILETIME ft  = { .dwLowDateTime = uli.LowPart, .dwHighDateTime = uli.HighPart };
    bool     ok  = SetFileTime ( h, nullptr, nullptr, &ft ) != 0;
    CloseHandle ( h );
    return ok;
}

static bool progress_test_file_equals ( const char* file, const char* data )
{
    char*  raw  = nullptr;
    size_t size = 0;
    bool   ok   = sv_read_entire_file ( file, &raw, &size ) && size == strlen ( data ) && !memcmp ( raw, data, size );
    free ( raw );
    return ok;
}

static bool zip_is_progress_only ( const char* path )
{
    char*  raw = nullptr;
    size_t len = 0;
    if ( !sv_read_entire_file ( path, &raw, &len ) )
        return false;
    mz_zip_archive zip   = { 0 };
    bool           ok    = mz_zip_reader_init_mem ( &zip, raw, len, 0 ) != MZ_FALSE;
    int            slots = 0, metadata = 0;
    if ( ok )
    {
        for ( mz_uint i = 0; ok && i < mz_zip_reader_get_num_files ( &zip ); ++i )
        {
            mz_zip_archive_file_stat st;
            ok = mz_zip_reader_file_stat ( &zip, i, &st ) != MZ_FALSE;
            if ( !ok )
                break;
            const char* name = sv_path_basename ( st.m_filename );
            if ( !strcmp ( name, "continue_game.json" ) )
            {
                char data[ 5 ];
                ok = st.m_uncomp_size == 5 && mz_zip_reader_extract_to_mem ( &zip, i, data, sizeof ( data ), 0 )
                  && !memcmp ( data, "LEVEL", 5 );
                ++slots;
            }
            else if ( !strcmp ( name, "savevault_meta.json" ) || !strcmp ( name, "backup_info.json" ) )
            {
                size_t size  = 0;
                char*  text  = mz_zip_reader_extract_to_heap ( &zip, i, &size, 0 );
                cJSON* obj   = text ? cJSON_ParseWithLength ( text, size ) : nullptr;
                cJSON* bytes = cJSON_GetObjectItemCaseSensitive ( obj, "backup_size" );
                ok           = bytes && bytes->valuedouble == 5
                            && cJSON_GetArraySize ( cJSON_GetObjectItemCaseSensitive ( obj, "backup_paths" ) ) == 1;
                cJSON_Delete ( obj );
                mz_free ( text );
                ++metadata;
            }
            else
                ok = false;
        }
        mz_zip_reader_end ( &zip );
    }
    free ( raw );
    return ok && slots == 1 && metadata == 2;
}

static void test_server_pairing ( const char* root )
{
    printf ( "--- test_server_pairing ---\n" );
    const char* token = "abcdefghijklmnop0123456789ABCDEFGHIJKLMNO_-";
    char        raw[ 640 ], base[ 512 ], msg[ 256 ], path[ SV_MAX_PATH ];
    snprintf ( raw, sizeof ( raw ), "https://saves.example.org:9443/game/#gamesaver-pair=%s", token );
    CHECK (
        sv_webdav_pair_base ( raw, base, sizeof ( base ) ) && !strcmp ( base, "https://saves.example.org:9443/game/" ),
        "Pair confirmation never shows the single-use code"
    );
    const char* invalid[] = {
        "http://saves.example.org/",
        "http://127.0.0.1.example.org:90/",
        "https://a@b/",
        "https://host:0/",
        "https://a/../b/",
        "https://a/?key=1",
        "https://a//p/",
        "https://host\\name/",
        "https://-invalid/",
        "https://test/%2f/",
        "https://a:65536/"
    };
    bool rejected = true;
    for ( size_t i = 0; i < sizeof ( invalid ) / sizeof ( invalid[ 0 ] ); i++ )
    {
        snprintf ( raw, sizeof ( raw ), "%s#gamesaver-pair=%s", invalid[ i ], token );
        rejected &= !sv_webdav_pair_base ( raw, base, sizeof ( base ) );
    }
    CHECK ( rejected, "Pair links reject unsafe address forms" );
    SvWebDavConfig wd = { .enabled = true };
    sv_strlcpy ( wd.url, "https://saves.example.org/game/dav/", sizeof ( wd.url ) );
    sv_strlcpy ( wd.username, "test-device", sizeof ( wd.username ) );
    sv_strlcpy ( wd.password, "test-secret-not-a-real-credential", sizeof ( wd.password ) );
    SvWebDavConfig original = wd;
    CHECK (
        sv_webdav_pair ( "https://saves.example.org/#gamesaver-pair=short", &wd, msg, sizeof ( msg ) ) == SV_ERR_INVALID
            && !memcmp ( &wd, &original, sizeof ( wd ) ),
        "Invalid invitation leaves the current DAV account unchanged"
    );
    SvConfig cfg = { 0 }, saved = { 0 };
    sv_config_defaults ( &cfg );
    cfg.redundant_cloud_backup = true;
    cfg.onedrive.enabled       = true;
    cfg.active_cloud           = SV_CLOUD_ONEDRIVE;
    cfg.auto_sync_after_backup = true;
    sv_path_join ( path, sizeof ( path ), root, "paired.json" );
    bool ok = sv_webdav_save_pair ( &cfg, &wd, path ) && sv_config_load_strict ( &saved, path );
    CHECK (
        ok && saved.webdav.enabled && saved.onedrive.enabled && saved.active_cloud == SV_CLOUD_ONEDRIVE
            && saved.auto_sync_after_backup && !strcmp ( saved.webdav.password, wd.password ),
        "Paired WebDAV joins multi-cloud without changing primary or automatic sync"
    );
    char* content = nullptr;
    CHECK (
        sv_read_entire_file ( path, &content, nullptr ) && content && strstr ( content, "password_dpapi" )
            && !strstr ( content, wd.password ) && !strstr ( content, "#gamesaver-pair" ),
        "Paired secret uses Windows DPAPI"
    );
    free ( content );
    cfg.redundant_cloud_backup = false;
    CHECK (
        sv_webdav_save_pair ( &cfg, &wd, path ) && cfg.active_cloud == SV_CLOUD_WEBDAV && !cfg.onedrive.enabled,
        "Single-cloud mode activates the paired WebDAV"
    );
}

static void test_data_only_backup ( const char* root )
{
    printf ( "--- test_data_only_backup ---\n" );
    SvConfig cfg;
    sv_config_defaults ( &cfg );
    sv_path_join ( cfg.backup_dir, sizeof ( cfg.backup_dir ), root, "DataOnlyHistory" );
    SvResolvedPath rp = { .type = SV_PATH_DIR };
    sv_path_join ( rp.resolved, sizeof ( rp.resolved ), root, "DataOnlyLive" );
    sv_ensure_dir ( rp.resolved );
    sv_strlcpy ( rp.template_str, rp.resolved, sizeof ( rp.template_str ) );
    sv_strlcpy ( rp.final_template, rp.resolved, sizeof ( rp.final_template ) );
    SvDetectedGame dg  = { .paths = &rp, .path_count = 1 };
    dg.entry.is_custom = true;
    sv_strlcpy ( dg.entry.id, "custom_data_only", sizeof ( dg.entry.id ) );
    sv_strlcpy ( dg.entry.title, "Data-only fixture", sizeof ( dg.entry.title ) );
    char slot[ SV_MAX_PATH ], opt[ SV_MAX_PATH ], dir[ SV_MAX_PATH ], sub[ SV_MAX_PATH ], zip[ SV_MAX_PATH ],
        cache[ SV_MAX_PATH ], v1[ 64 ] = "", v2[ 64 ] = "", err[ 512 ] = "";
    sv_path_join ( slot, sizeof ( slot ), rp.resolved, "continue_game.json" );
    sv_path_join ( opt, sizeof ( opt ), rp.resolved, "sETTINGS.JSON" );
    sv_path_join ( dir, sizeof ( dir ), rp.resolved, "Preferences" );
    sv_ensure_dir ( dir );
    sv_path_join ( sub, sizeof ( sub ), dir, "device.bin" );
    sv_write_entire_file ( opt, "LOW", 3 );
    sv_write_entire_file ( sub, "MOUSE", 5 );
    CHECK (
        sv_backup_game ( &cfg, &dg, v1, sizeof ( v1 ), err, sizeof ( err ) ) == SV_ERR_NOT_FOUND,
        "Custom settings without progress do not create an empty version"
    );
    sv_write_entire_file ( slot, "LEVEL", 5 );
    set_test_file_unix_ms ( slot, 1700000000000ULL );
    CHECK (
        sv_backup_game ( &cfg, &dg, v1, sizeof ( v1 ), err, sizeof ( err ) ) == SV_OK,
        "Custom progress in JSON survives the settings filter"
    );
    sv_write_entire_file ( opt, "ULTRA", 5 );
    CHECK (
        sv_backup_game ( &cfg, &dg, v2, sizeof ( v2 ), err, sizeof ( err ) ) == SV_OK && !strcmp ( v1, v2 ),
        "Custom graphics settings alone do not change the fingerprint"
    );
    SvBackupGameGroup* groups = nullptr;
    size_t             count  = 0;
    bool found = sv_list_backups ( &cfg, &groups, &count ) && count == 1 && groups[ 0 ].version_count == 1;
    CHECK ( found, "Only one custom backup exists after graphics changes" );
    if ( found )
    {
        SvBackupVersion* v = &groups[ 0 ].versions[ 0 ];
        char             saved[ SV_MAX_PATH ], legacy[ SV_MAX_PATH ], livezip[ SV_MAX_PATH ], history[ SV_MAX_PATH ],
            temp[ SV_MAX_PATH ];
        sv_path_join ( saved, sizeof ( saved ), v->full_path, "path1\\continue_game.json" );
        sv_path_join ( legacy, sizeof ( legacy ), v->full_path, "path1\\settings.json" );
        CHECK (
            v->size_bytes == 5 && v->latest_save_mtime_ms == 1700000000000ULL
                && progress_test_file_equals ( saved, "LEVEL" ) && !sv_file_exists ( legacy ),
            "Custom size, clock and payload use only progress"
        );
        sv_path_join ( livezip, sizeof ( livezip ), root, "live-only.zip" );
        CHECK (
            sv_export_live_game_zip ( &cfg, &dg, livezip, err, sizeof ( err ) ) == SV_OK
                && zip_is_progress_only ( livezip ),
            "Live ZIP contains a playable file and its two matching manifests"
        );
        // A historical archive can contain settings even if the save is real.
        sv_write_entire_file ( legacy, "LOW", 3 );
        sv_path_join ( cache, sizeof ( cache ), root, "TransferCache" );
        bool reused = true;
        CHECK (
            sv_pack_version_zip_cached ( v, cache, zip, sizeof ( zip ), nullptr, &reused ) && !reused
                && zip_is_progress_only ( zip ),
            "Cloud packing filters settings out of existing mixed directories"
        );
        CHECK (
            sv_pack_version_zip_cached ( v, cache, zip, sizeof ( zip ), nullptr, &reused ) && reused
                && zip_is_progress_only ( zip ),
            "Cache reuse cannot reintroduce settings"
        );
        sv_path_join ( history, sizeof ( history ), root, "filtered-history.zip" );
        CHECK (
            sv_export_archive ( &cfg, nullptr, 0, 0, false, false, history, err, sizeof ( err ) ) == SV_OK
                && zip_is_progress_only ( history ),
            "Archive export omits both game options and app configuration"
        );
        sv_path_join ( temp, sizeof ( temp ), root, "data-unpack" );
        CHECK (
            sv_unpack_version_zip ( zip, temp, v->game_id, v->version_id ),
            "Filtered cloud ZIP unpacks with its original version identity"
        );
        sv_write_entire_file ( slot, "LATER", 5 );
        SvLauncherInfo launcher;
        sv_launcher_init ( &launcher );
        CHECK (
            sv_restore_game ( &cfg, &launcher, v, true, nullptr, err, sizeof ( err ) ) == SV_OK
                && progress_test_file_equals ( slot, "LEVEL" ) && progress_test_file_equals ( opt, "ULTRA" )
                && progress_test_file_equals ( sub, "MOUSE" ) && progress_test_file_equals ( legacy, "LOW" ),
            "Restoring old custom data preserves current options and the original history"
        );
        sv_launcher_free ( &launcher );
        sv_remove_tree ( saved );
        sv_path_join ( zip, sizeof ( zip ), root, "config-only.zip" );
        CHECK (
            !sv_backup_has_progress ( v ) && !sv_pack_version_zip ( v, zip ) && !sv_file_exists ( zip )
                && sv_export_archive ( &cfg, nullptr, 0, 0, false, false, zip, err, sizeof ( err ) ) == SV_ERR_NOT_FOUND
                && !sv_file_exists ( zip ),
            "A settings-only old version is neither uploaded nor exported, including empty ZIPs"
        );
    }
    sv_backup_groups_free ( groups, count );
    sv_path_join ( dir, sizeof ( dir ), root, "OriginSlots" );
    sv_ensure_dir ( dir );
    sv_path_join ( sub, sizeof ( sub ), dir, "USER.dat" );
    sv_write_entire_file ( sub, "PROFILE", 7 );
    CHECK (
        !sv_gameplay_stats ( "steam_2384580", dir ).main_files,
        "Origins does not count a profile as a campaign slot"
    );
    sv_path_join ( sub, sizeof ( sub ), dir, "SLOT0001.dat" );
    sv_write_entire_file ( sub, "SLOT", 4 );
    SvGameplayStats stats = sv_gameplay_stats ( "steam_2384580", dir );
    CHECK (
        stats.main_files == 1 && stats.files == 2,
        "Origins keeps slot data and its profile together after first save"
    );
    CHECK (
        sv_is_non_save_child ( "Options.sav.bak" ) && sv_is_non_save_child ( "settings\\joypad.bin" )
            && sv_is_non_save_filename ( "graphics_settings.json" ) && sv_is_non_save_filename ( "key-bindings.ini" )
            && !sv_is_non_save_filename ( "quest_settings_01.sav" )
            && !sv_is_non_save_filename ( "machine_convars.vcfg" ),
        "Exact configuration names do not blacklist legitimate save formats"
    );
}

static void test_v131_progress_only ( const char* root )
{
    printf ( "--- test_v131_progress_only ---\n" );
    SvConfig cfg;
    sv_config_defaults ( &cfg );
    sv_path_join ( cfg.backup_dir, sizeof ( cfg.backup_dir ), root, "ProgressBackups" );
    cfg.max_backups = 2;
    SvLauncherInfo launcher;
    sv_launcher_init ( &launcher );
    SvResolvedPath rp = { .type = SV_PATH_DIR };
    sv_path_join ( rp.resolved, sizeof ( rp.resolved ), root, "ProgressLive" );
    sv_ensure_dir ( rp.resolved );
    sv_strlcpy ( rp.template_str, rp.resolved, sizeof ( rp.template_str ) );
    SvDetectedGame dg = { .paths = &rp, .path_count = 1, .latest_mtime_ms = 1950000000000ULL };
    sv_strlcpy ( dg.entry.id, "steam_524220", sizeof ( dg.entry.id ) );
    sv_strlcpy ( dg.entry.title, "Progress fixture", sizeof ( dg.entry.title ) );
    char main[ SV_MAX_PATH ], aux[ SV_MAX_PATH ], setting[ SV_MAX_PATH ], extra[ SV_MAX_PATH ],
        err[ 512 ] = "", v1[ 40 ] = "", v2[ 40 ] = "";
    sv_path_join ( main, sizeof ( main ), rp.resolved, "SlotData_0.dat" );
    sv_path_join ( aux, sizeof ( aux ), rp.resolved, "GameData.dat" );
    sv_path_join ( setting, sizeof ( setting ), rp.resolved, "SystemData.dat" );
    sv_path_join ( extra, sizeof ( extra ), rp.resolved, "other.dat" );
    sv_write_entire_file ( setting, "display", 7 );
    sv_write_entire_file ( extra, "private", 7 );
    sv_write_entire_file ( aux, "INDEX", 5 );
    sv_write_entire_file ( main, "", 0 );
    CHECK (
        sv_backup_game ( &cfg, &dg, v1, sizeof ( v1 ), err, sizeof ( err ) ) == SV_ERR_NOT_FOUND,
        "An empty slot, an index and settings cannot create a game version"
    );
    const uint64_t t = 1700000000000ULL;
    sv_write_entire_file ( main, "SLOT1", 5 );
    set_test_file_unix_ms ( main, t );
    SvGameplayStats stats = sv_gameplay_stats ( dg.entry.id, rp.resolved );
    CHECK (
        stats.files == 2 && stats.main_files == 1 && stats.size_bytes == 10 && stats.mtime_ms == t,
        "Only the playable slot sets the clock, while its companion counts towards size"
    );
    CHECK (
        sv_backup_game ( &cfg, &dg, v1, sizeof ( v1 ), err, sizeof ( err ) ) == SV_OK && v1[ 0 ],
        "First scoped backup succeeds"
    );
    sv_write_entire_file ( setting, "sound", 5 );
    sv_write_entire_file ( aux, "INDEX2", 6 );
    CHECK (
        sv_backup_game ( &cfg, &dg, v2, sizeof ( v2 ), err, sizeof ( err ) ) == SV_OK && !strcmp ( v1, v2 ),
        "An option or index change alone never advances history"
    );
    SvBackupGameGroup* groups = nullptr;
    size_t             n      = 0;
    bool               listed = sv_list_backups ( &cfg, &groups, &n ) && n == 1 && groups[ 0 ].version_count == 1;
    CHECK ( listed, "A single version remains after changing an option and index" );
    if ( listed )
    {
        SvBackupVersion* v = &groups[ 0 ].versions[ 0 ];
        CHECK (
            v->progress_schema == 1 && !v->mixed_progress && v->latest_save_mtime_ms == t
                && strlen ( v->content_sha256 ) == 64 && strcmp ( v->source_fingerprint, v->content_sha256 ),
            "Source and complete payload have distinct digests and use the actual save timestamp"
        );
        char archived[ SV_MAX_PATH ], bad[ SV_MAX_PATH ];
        sv_path_join ( archived, sizeof ( archived ), v->full_path, "path1\\GameData.dat" );
        sv_path_join ( bad, sizeof ( bad ), v->full_path, "path1\\SystemData.dat" );
        CHECK (
            progress_test_file_equals ( archived, "INDEX" ) && !sv_path_exists ( bad )
                && sv_set_backup_note ( v, "keep" ),
            "Archive stores the companion without copying options"
        );
        sv_write_entire_file ( main, "SLOT2", 5 );
        sv_write_entire_file ( archived, "WRONG", 5 );
        CHECK (
            sv_restore_game ( &cfg, &launcher, v, true, nullptr, err, sizeof ( err ) ) != SV_OK
                && progress_test_file_equals ( main, "SLOT2" ),
            "A damaged index blocks restore before any slot is touched"
        );
        sv_write_entire_file ( archived, "INDEX", 5 );
        CHECK (
            sv_restore_game ( &cfg, &launcher, v, true, nullptr, err, sizeof ( err ) ) == SV_OK
                && progress_test_file_equals ( main, "SLOT1" ) && progress_test_file_equals ( aux, "INDEX" )
                && progress_test_file_equals ( setting, "sound" ) && progress_test_file_equals ( extra, "private" ),
            "Restoring progress preserves the machine's settings and unknown files"
        );
        v->progress_schema = 0;
        sv_write_entire_file ( bad, "legacy", 6 );
        sv_write_entire_file ( main, "SLOT2", 5 );
        CHECK (
            sv_restore_synced_game ( &cfg, &launcher, v, &dg, err, sizeof ( err ) ) == SV_ERR_CONFLICT
                && progress_test_file_equals ( main, "SLOT2" ),
            "An old timestamp cannot automatically overwrite progress"
        );
        CHECK (
            sv_restore_game ( &cfg, &launcher, v, true, nullptr, err, sizeof ( err ) ) == SV_OK
                && progress_test_file_equals ( setting, "sound" ) && progress_test_file_equals ( main, "SLOT1" ),
            "Manual restore filters settings even out of an old archive"
        );
    }
    sv_backup_groups_free ( groups, n );
    // Both live export and backup must use the same file selection.
    char zip[ SV_MAX_PATH ];
    sv_path_join ( zip, sizeof ( zip ), root, "gameplay-export.zip" );
    SvConfig imported = cfg;
    sv_path_join ( imported.backup_dir, sizeof ( imported.backup_dir ), root, "ProgressImport" );
    int count = 0;
    CHECK (
        sv_export_live_game_zip ( &cfg, &dg, zip, err, sizeof ( err ) ) == SV_OK
            && sv_import_archive ( &imported, zip, false, &count, err, sizeof ( err ) ) == SV_OK && count == 1,
        "Live ZIP export and import work for a scoped game"
    );
    groups = nullptr;
    n      = 0;
    listed = sv_list_backups ( &imported, &groups, &n ) && n == 1 && groups[ 0 ].version_count == 1;
    CHECK (
        listed && groups[ 0 ].versions[ 0 ].size_bytes == 10 && groups[ 0 ].versions[ 0 ].progress_schema == 1,
        "Live export includes exactly the slot and index"
    );
    sv_backup_groups_free ( groups, n );

    // A real old entry with just an auxiliary file stays on disk, outside the upload queue.
    char orphan[ SV_MAX_PATH ], file[ SV_MAX_PATH ], cloud[ SV_MAX_PATH ];
    sv_path_join ( orphan, sizeof ( orphan ), cfg.backup_dir, "steam_2369390\\2026-01-01_12-00-00" );
    sv_path_join ( file, sizeof ( file ), orphan, "path1\\character0_2.char.save" );
    sv_write_entire_file ( file, "ACTOR", 5 );
    sv_path_join ( file, sizeof ( file ), orphan, "backup_info.json" );
    const char* old = "{\"game_id\":\"steam_2369390\",\"backup_paths\":[{\"folder_name\":\"path1\",\"type\":\"folder\","
                      "\"template\":\"Campaign\"}]}";
    sv_write_entire_file ( file, old, strlen ( old ) );
    sv_path_join ( cloud, sizeof ( cloud ), root, "ProgressCloud" );
    sv_ensure_dir ( cloud );
    cfg.onedrive.enabled = cfg.onedrive.use_local_sync = true;
    sv_strlcpy ( cfg.onedrive.local_sync_dir, cloud, sizeof ( cfg.onedrive.local_sync_dir ) );
    sv_strlcpy ( cfg.onedrive.remote_folder, "GameSaver", sizeof ( cfg.onedrive.remote_folder ) );
    int up = 0, down = 0;
    CHECK (
        sv_cloud_sync_game (
            &cfg,
            SV_CLOUD_ONEDRIVE,
            SV_SYNC_INCREMENTAL,
            "steam_2369390",
            &up,
            &down,
            err,
            sizeof ( err )
        ) == SV_OK
            && !up && !down && sv_file_exists ( file ),
        "No campaign slot means no upload and no deletion of old history"
    );

    sv_strlcpy ( dg.entry.id, "steam_3059520", sizeof ( dg.entry.id ) );
    sv_path_join ( main, sizeof ( main ), rp.resolved, "savegame@profile#NXDSMWW.BWW" );
    sv_path_join ( aux, sizeof ( aux ), rp.resolved, "savegame@profile#QKRHMYXE" );
    sv_write_entire_file ( main, "RACE1", 5 );
    sv_write_entire_file ( aux, "INDEX", 5 );
    CHECK (
        sv_game_has_mixed_progress ( &dg )
            && sv_backup_game ( &cfg, &dg, v1, sizeof ( v1 ), err, sizeof ( err ) ) == SV_OK,
        "F1 mixed records are still backed up"
    );
    sv_write_entire_file ( aux, "INDEX2", 6 );
    CHECK (
        sv_backup_game ( &cfg, &dg, v2, sizeof ( v2 ), err, sizeof ( err ) ) == SV_OK && !strcmp ( v2, v1 ),
        "F1's small index alone cannot trigger a version"
    );
    sv_write_entire_file ( main, "RACE2", 5 );
    CHECK (
        sv_backup_game ( &cfg, &dg, v2, sizeof ( v2 ), err, sizeof ( err ) ) == SV_OK && strcmp ( v2, v1 ),
        "A change inside the unsplittable payload creates a complete new version"
    );
    groups = nullptr;
    n      = 0;
    sv_list_backups ( &cfg, &groups, &n );
    bool found = false;
    for ( size_t i = 0; i < n; ++i )
    {
        if ( strcmp ( groups[ i ].game_id, dg.entry.id ) || groups[ i ].version_count != 2 )
            continue;
        found              = true;
        SvBackupVersion* v = &groups[ i ].versions[ 1 ];
        CHECK (
            v->mixed_progress
                && sv_restore_synced_game ( &cfg, &launcher, v, &dg, err, sizeof ( err ) ) == SV_ERR_CONFLICT
                && progress_test_file_equals ( main, "RACE2" ),
            "Mixed versions are labeled and never auto-restored"
        );
        v->mixed_progress = false;
        CHECK (
            sv_restore_synced_game ( &cfg, &launcher, v, &dg, err, sizeof ( err ) ) == SV_ERR_CONFLICT
                && progress_test_file_equals ( main, "RACE2" ),
            "Removing the metadata flag cannot enable automatic replacement"
        );
        CHECK (
            sv_restore_game ( &cfg, &launcher, v, true, nullptr, err, sizeof ( err ) ) == SV_OK
                && progress_test_file_equals ( main, "RACE1" ) && progress_test_file_equals ( aux, "INDEX" )
                && progress_test_file_equals ( setting, "sound" ),
            "Explicit F1 restore brings back the payload and matching index"
        );
    }
    CHECK ( found, "Both distinct F1 profiles appear in history" );
    sv_backup_groups_free ( groups, n );
    sv_launcher_free ( &launcher );
}

static void test_v130_download_only_and_bidir_newest_wins ( const char* root )
{
    printf ( "--- test_v130_download_only_and_bidir_newest_wins ---\n" );
    char base[ SV_MAX_PATH ], cloud_dir[ SV_MAX_PATH ];
    sv_path_join ( base, sizeof ( base ), root, "v130_sync" );
    sv_path_join ( cloud_dir, sizeof ( cloud_dir ), base, "bound_cloud" );
    sv_ensure_dir ( cloud_dir );

    // 1. SV_SYNC_DOWNLOAD_ONLY with SV_CLOUD_NONE (local bound dirs), single-game, and SV_SCHED_CLOUD_DOWNLOAD_ONLY
    char save_g1[ SV_MAX_PATH ], save_g2[ SV_MAX_PATH ], save_loc[ SV_MAX_PATH ], fpath[ SV_MAX_PATH ];
    sv_path_join ( save_g1, sizeof ( save_g1 ), base, "live_dl_g1" );
    sv_path_join ( save_g2, sizeof ( save_g2 ), base, "live_dl_g2" );
    sv_path_join ( save_loc, sizeof ( save_loc ), base, "live_local_only" );
    sv_ensure_dir ( save_g1 );
    sv_ensure_dir ( save_g2 );
    sv_ensure_dir ( save_loc );
    sv_path_join ( fpath, sizeof ( fpath ), save_g1, "save1.dat" );
    sv_write_entire_file ( fpath, "DL_G1_DATA", 10 );
    sv_path_join ( fpath, sizeof ( fpath ), save_g2, "save2.dat" );
    sv_write_entire_file ( fpath, "DL_G2_DATA", 10 );
    sv_path_join ( fpath, sizeof ( fpath ), save_loc, "local.dat" );
    sv_write_entire_file ( fpath, "LOCAL_ONLY_NO_UPLOAD", 20 );

    SvGameEntry cgs[ 3 ] = { 0 };
    sv_strlcpy ( cgs[ 0 ].id, "custom:v130_dl1", sizeof ( cgs[ 0 ].id ) );
    sv_strlcpy ( cgs[ 0 ].title, "V130 DL1", sizeof ( cgs[ 0 ].title ) );
    cgs[ 0 ].is_custom = true;
    sv_strlist_push ( &cgs[ 0 ].win_templates, save_g1 );

    sv_strlcpy ( cgs[ 1 ].id, "custom:v130_dl2", sizeof ( cgs[ 1 ].id ) );
    sv_strlcpy ( cgs[ 1 ].title, "V130 DL2", sizeof ( cgs[ 1 ].title ) );
    cgs[ 1 ].is_custom = true;
    sv_strlist_push ( &cgs[ 1 ].win_templates, save_g2 );

    sv_strlcpy ( cgs[ 2 ].id, "custom:v130_loc", sizeof ( cgs[ 2 ].id ) );
    sv_strlcpy ( cgs[ 2 ].title, "V130 Local", sizeof ( cgs[ 2 ].title ) );
    cgs[ 2 ].is_custom = true;
    sv_strlist_push ( &cgs[ 2 ].win_templates, save_loc );

    SvGameDb       empty_db;
    SvLauncherInfo empty_li;
    sv_gamedb_init ( &empty_db );
    sv_launcher_init ( &empty_li );

    SvConfig cfg_src;
    sv_config_defaults ( &cfg_src );
    sv_path_join ( cfg_src.backup_dir, sizeof ( cfg_src.backup_dir ), base, "src_backups" );
    cfg_src.onedrive.enabled        = true;
    cfg_src.onedrive.use_local_sync = true;
    sv_strlcpy ( cfg_src.onedrive.local_sync_dir, cloud_dir, sizeof ( cfg_src.onedrive.local_sync_dir ) );
    sv_strlcpy ( cfg_src.onedrive.remote_folder, "GameSaver", sizeof ( cfg_src.onedrive.remote_folder ) );

    SvDetectedGame* det     = nullptr;
    size_t          det_cnt = 0;
    sv_scan_games ( &empty_db, &empty_li, &cfg_src, cgs, 2, false, &det, &det_cnt );
    for ( size_t i = 0; i < det_cnt; ++i )
    {
        char vid[ 48 ] = "", berr[ 256 ] = "";
        sv_backup_game ( &cfg_src, &det[ i ], vid, sizeof ( vid ), berr, sizeof ( berr ) );
    }
    sv_detected_games_free ( det, det_cnt );

    int  up = 0, down = 0;
    char err[ 256 ] = "";
    CHECK (
        sv_cloud_sync_all ( &cfg_src, SV_CLOUD_NONE, SV_SYNC_INCREMENTAL, &up, &down, err, sizeof ( err ) ) == SV_OK
            && up == 2,
        "Seeded 2 games into local bound cloud dir"
    );

    SvConfig cfg_dst = cfg_src;
    sv_path_join ( cfg_dst.backup_dir, sizeof ( cfg_dst.backup_dir ), base, "dst_backups" );
    det     = nullptr;
    det_cnt = 0;
    sv_scan_games ( &empty_db, &empty_li, &cfg_dst, &cgs[ 2 ], 1, false, &det, &det_cnt );
    if ( det_cnt == 1 )
    {
        char vid[ 48 ] = "", berr[ 256 ] = "";
        sv_backup_game ( &cfg_dst, &det[ 0 ], vid, sizeof ( vid ), berr, sizeof ( berr ) );
    }
    sv_detected_games_free ( det, det_cnt );

    CHECK (
        sv_cloud_sync_game_ex (
            &cfg_dst,
            SV_CLOUD_NONE,
            SV_SYNC_DOWNLOAD_ONLY,
            "custom:v130_dl1",
            nullptr,
            nullptr,
            &up,
            &down,
            err,
            sizeof ( err )
        ) == SV_OK
            && up == 0 && down == 1,
        "Single-game SV_SYNC_DOWNLOAD_ONLY with SV_CLOUD_NONE downloads target game without uploading"
    );

    CHECK (
        sv_cloud_sync_all ( &cfg_dst, SV_CLOUD_NONE, SV_SYNC_DOWNLOAD_ONLY, &up, &down, err, sizeof ( err ) ) == SV_OK
            && up == 0 && down == 1,
        "All-games SV_SYNC_DOWNLOAD_ONLY with SV_CLOUD_NONE downloads remaining game without uploading local-only game"
    );

    char cloud_loc_dir[ SV_MAX_PATH ];
    sv_path_join ( cloud_loc_dir, sizeof ( cloud_loc_dir ), cloud_dir, "GameSaver\\custom_v130_loc" );
    CHECK ( !sv_dir_exists ( cloud_loc_dir ), "Download-only never uploaded local-only backup to cloud" );

    char dst_g2_dir[ SV_MAX_PATH ];
    sv_path_join ( dst_g2_dir, sizeof ( dst_g2_dir ), cfg_dst.backup_dir, "custom_v130_dl2" );
    sv_remove_tree ( dst_g2_dir );
    cfg_dst.scheduled_sync_enabled = true;
    cfg_dst.scheduled_action       = SV_SCHED_CLOUD_DOWNLOAD_ONLY;
    SvScheduleResult sres          = { 0 };
    CHECK (
        sv_run_scheduled_task ( &cfg_dst, &empty_db, &empty_li, cgs, 3, nullptr, nullptr, &sres, err, sizeof ( err ) )
                == SV_OK
            && sres.uploaded == 0 && sres.downloaded == 1 && sv_dir_exists ( dst_g2_dir ),
        "SV_SCHED_CLOUD_DOWNLOAD_ONLY downloads missing cloud backup without uploading"
    );

    // Old versions may have backed up client settings. Keep the history but leave it out of batch operations.
    SvConfig stale = cfg_src;
    sv_path_join ( stale.backup_dir, sizeof ( stale.backup_dir ), base, "legacy_online" );
    sv_path_join ( stale.onedrive.local_sync_dir, sizeof ( stale.onedrive.local_sync_dir ), base, "legacy_drive" );
    sv_ensure_dir ( stale.onedrive.local_sync_dir );
    stale.max_backups = 1;
    make_synthetic_backup_ver ( &stale, "steam_730", "Legacy", "2026-12-01_10-00-01", "PREFS1" );
    make_synthetic_backup_ver ( &stale, "steam_730", "Legacy", "2026-12-01_10-00-02", "PREFS2" );
    sv_prune_all_backups ( &stale );
    CHECK (
        sv_cloud_sync_all ( &stale, SV_CLOUD_NONE, SV_SYNC_INCREMENTAL, &up, &down, err, sizeof ( err ) ) == SV_OK
            && !up && !down,
        "Batch sync does not upload legacy online-only backups"
    );
    SvBackupGameGroup* history   = nullptr;
    size_t             old_count = 0;
    CHECK (
        sv_list_backups ( &stale, &history, &old_count ) && old_count == 1 && history[ 0 ].version_count == 2,
        "Automatic retention preserves existing online-only history"
    );
    sv_backup_groups_free ( history, old_count );
    CHECK (
        sv_cloud_sync_game (
            &stale,
            SV_CLOUD_ONEDRIVE,
            SV_SYNC_INCREMENTAL,
            "steam_730",
            &up,
            &down,
            err,
            sizeof ( err )
        ) == SV_OK
            && up > 0,
        "Explicit single-game sync still has access to legacy history"
    );
    sv_path_join ( stale.backup_dir, sizeof ( stale.backup_dir ), base, "legacy_download" );
    sv_ensure_dir ( stale.backup_dir );
    CHECK (
        sv_cloud_sync_all ( &stale, SV_CLOUD_ONEDRIVE, SV_SYNC_DOWNLOAD_ONLY, &up, &down, err, sizeof ( err ) ) == SV_OK
            && !up && !down,
        "Batch download ignores legacy online-only history on the remote"
    );

    // 2. SV_SYNC_BIDIRECTIONAL newest-wins Case 1 (cloud newer than local live save -> downloads & auto-restores +
    // PreRestore)
    char bidir_cloud[ SV_MAX_PATH ], bidir_live[ SV_MAX_PATH ], bidir_sav[ SV_MAX_PATH ];
    sv_path_join ( bidir_cloud, sizeof ( bidir_cloud ), base, "bidir_cloud" );
    sv_path_join ( bidir_live, sizeof ( bidir_live ), base, "bidir_live" );
    sv_ensure_dir ( bidir_cloud );
    sv_ensure_dir ( bidir_live );
    sv_path_join ( bidir_sav, sizeof ( bidir_sav ), bidir_live, "slot1.sav" );

    SvGameEntry bcg = { 0 };
    sv_strlcpy ( bcg.id, "custom:v130_bidir", sizeof ( bcg.id ) );
    sv_strlcpy ( bcg.title, "V130 Bidir", sizeof ( bcg.title ) );
    bcg.is_custom = true;
    sv_strlist_push ( &bcg.win_templates, bidir_live );

    uint64_t t_base = sv_now_unix_ms () - 120000ULL;
    sv_write_entire_file ( bidir_sav, "CLOUD_NEWER_LV99", 16 );
    set_test_file_unix_ms ( bidir_sav, t_base + 60000ULL );

    SvConfig cfg_peer_a;
    sv_config_defaults ( &cfg_peer_a );
    sv_path_join ( cfg_peer_a.backup_dir, sizeof ( cfg_peer_a.backup_dir ), base, "peer_a_backups" );
    cfg_peer_a.onedrive.enabled        = true;
    cfg_peer_a.onedrive.use_local_sync = true;
    sv_strlcpy ( cfg_peer_a.onedrive.local_sync_dir, bidir_cloud, sizeof ( cfg_peer_a.onedrive.local_sync_dir ) );
    sv_strlcpy ( cfg_peer_a.onedrive.remote_folder, "GameSaver", sizeof ( cfg_peer_a.onedrive.remote_folder ) );

    det     = nullptr;
    det_cnt = 0;
    sv_scan_games ( &empty_db, &empty_li, &cfg_peer_a, &bcg, 1, false, &det, &det_cnt );
    if ( det_cnt == 1 )
    {
        char vid[ 48 ] = "", berr[ 256 ] = "";
        sv_backup_game ( &cfg_peer_a, &det[ 0 ], vid, sizeof ( vid ), berr, sizeof ( berr ) );
    }
    sv_detected_games_free ( det, det_cnt );
    sv_cloud_sync_all ( &cfg_peer_a, SV_CLOUD_NONE, SV_SYNC_INCREMENTAL, &up, &down, err, sizeof ( err ) );

    // Overwrite live save on Peer B with an OLDER local save (t_base, 60s older than cloud's t_base + 60s)
    sv_write_entire_file ( bidir_sav, "LOCAL_OLDER_LV10", 16 );
    set_test_file_unix_ms ( bidir_sav, t_base );

    SvConfig cfg_peer_b = cfg_peer_a;
    sv_path_join ( cfg_peer_b.backup_dir, sizeof ( cfg_peer_b.backup_dir ), base, "peer_b_backups" );

    SvStatus bst1 = sv_cloud_sync_all_with_db (
        &cfg_peer_b,
        &empty_db,
        &empty_li,
        &bcg,
        1,
        SV_CLOUD_NONE,
        SV_SYNC_BIDIRECTIONAL,
        nullptr,
        nullptr,
        &up,
        &down,
        err,
        sizeof ( err )
    );
    char*  live_raw = nullptr;
    size_t live_len = 0;
    bool   got_live = sv_read_entire_file ( bidir_sav, &live_raw, &live_len );
    char   appdata_now[ SV_MAX_PATH ], pre_dir[ SV_MAX_PATH ];
    sv_get_appdata_dir ( appdata_now, sizeof ( appdata_now ) );
    sv_path_join ( pre_dir, sizeof ( pre_dir ), appdata_now, "PreRestore\\custom_v130_bidir" );
    uint64_t pre_files = 0;
    sv_walk_stats ( pre_dir, false, nullptr, nullptr, &pre_files );
    CHECK (
        bst1 == SV_OK && down == 1 && got_live && live_len == 16 && memcmp ( live_raw, "CLOUD_NEWER_LV99", 16 ) == 0
            && pre_files >= 1,
        "SV_SYNC_BIDIRECTIONAL Case 1: newer cloud save downloaded & auto-restored to live save with PreRestore "
        "snapshot"
    );
    free ( live_raw );

    // A previous download, or a skipped restore while the game was running, must be retryable.
    SvConfig cached = cfg_peer_a;
    sv_path_join ( cached.backup_dir, sizeof ( cached.backup_dir ), base, "cached_backups" );
    sv_write_entire_file ( bidir_sav, "LOCAL_OLDER_LV10", 16 );
    set_test_file_unix_ms ( bidir_sav, t_base );
    SvStatus cached_st = sv_cloud_sync_all_with_db (
        &cached,
        &empty_db,
        &empty_li,
        &bcg,
        1,
        SV_CLOUD_NONE,
        SV_SYNC_DOWNLOAD_ONLY,
        nullptr,
        nullptr,
        &up,
        &down,
        err,
        sizeof ( err )
    );
    live_raw = nullptr;
    CHECK (
        cached_st == SV_OK && up == 0 && down == 1 && sv_read_entire_file ( bidir_sav, &live_raw, &live_len )
            && live_len == 16 && memcmp ( live_raw, "LOCAL_OLDER_LV10", 16 ) == 0,
        "Download-only adds to the library and never overwrites the live save"
    );
    free ( live_raw );

    SvBackupGameGroup* cache_groups = nullptr;
    size_t             cache_count  = 0;
    bool               have_cache   = sv_list_backups ( &cached, &cache_groups, &cache_count ) && cache_count == 1
                                   && cache_groups[ 0 ].version_count == 1;
    if ( have_cache )
    {
        SvBackupVersion* remote      = &cache_groups[ 0 ].versions[ 0 ];
        uint64_t         saved_time  = remote->latest_save_mtime_ms;
        remote->latest_save_mtime_ms = 0;
        bool wrote                   = sv_set_backup_note ( remote, "legacy" );
        cached_st                    = sv_cloud_sync_game_with_db (
            &cached,
            &empty_db,
            &empty_li,
            &bcg,
            1,
            SV_CLOUD_NONE,
            SV_SYNC_BIDIRECTIONAL,
            bcg.id,
            nullptr,
            nullptr,
            &up,
            &down,
            err,
            sizeof ( err )
        );
        live_raw = nullptr;
        CHECK (
            wrote && cached_st == SV_OK && !up && !down && sv_read_entire_file ( bidir_sav, &live_raw, &live_len )
                && live_len == 16 && memcmp ( live_raw, "LOCAL_OLDER_LV10", 16 ) == 0,
            "A legacy backup without a gameplay timestamp cannot overwrite progress based on its packaging date"
        );
        free ( live_raw );
        remote->latest_save_mtime_ms = saved_time;
        sv_set_backup_note ( remote, "" );

        det     = nullptr;
        det_cnt = 0;
        sv_scan_games ( &empty_db, &empty_li, &cached, &bcg, 1, false, &det, &det_cnt );
        if ( det_cnt == 1 && det[ 0 ].path_count == 1 && remote->path_count == 1 )
        {
            det[ 0 ].running_now = true;
            CHECK (
                sv_restore_synced_game ( &cached, &empty_li, remote, det, err, sizeof ( err ) ) == SV_ERR_BUSY,
                "Automatic restore rechecks a running game before writing"
            );
            det[ 0 ].running_now = false;
            sv_strlcpy ( det[ 0 ].paths[ 0 ].resolved, save_loc, sizeof ( det[ 0 ].paths[ 0 ].resolved ) );
            CHECK (
                sv_restore_synced_game ( &cached, &empty_li, remote, det, err, sizeof ( err ) ) == SV_ERR_CONFLICT,
                "Automatic restore refuses destinations outside this machine's detected save paths"
            );
        }
        else
            CHECK ( false, "Resolve the local game and cloud path for restore checks" );
        sv_detected_games_free ( det, det_cnt );
    }
    else
        CHECK ( false, "Read the downloaded version for restore checks" );
    sv_backup_groups_free ( cache_groups, cache_count );

    // Block the snapshot path. Neither the sync nor restore should report success or replace the live save.
    char blocked_data[ SV_MAX_PATH ], blocked_root[ SV_MAX_PATH ];
    sv_path_join ( blocked_data, sizeof ( blocked_data ), base, "blocked_profile" );
    sv_ensure_dir ( blocked_data );
    sv_path_join ( blocked_root, sizeof ( blocked_root ), blocked_data, "PreRestore" );
    sv_write_entire_file ( blocked_root, "occupied", 8 );
    SetEnvironmentVariableA ( "GAMESAVER_APPDATA_DIR", blocked_data );
    cached_st = sv_cloud_sync_game_with_db (
        &cached,
        &empty_db,
        &empty_li,
        &bcg,
        1,
        SV_CLOUD_NONE,
        SV_SYNC_BIDIRECTIONAL,
        bcg.id,
        nullptr,
        nullptr,
        &up,
        &down,
        err,
        sizeof ( err )
    );
    SetEnvironmentVariableA ( "GAMESAVER_APPDATA_DIR", appdata_now );
    live_raw = nullptr;
    CHECK (
        cached_st == SV_ERR_IO && err[ 0 ] && sv_read_entire_file ( bidir_sav, &live_raw, &live_len ) && live_len == 16
            && memcmp ( live_raw, "LOCAL_OLDER_LV10", 16 ) == 0,
        "A failed pre-restore snapshot cancels the write and reports the sync error"
    );
    free ( live_raw );

    cached_st = sv_cloud_sync_game_with_db (
        &cached,
        &empty_db,
        &empty_li,
        &bcg,
        1,
        SV_CLOUD_NONE,
        SV_SYNC_BIDIRECTIONAL,
        bcg.id,
        nullptr,
        nullptr,
        &up,
        &down,
        err,
        sizeof ( err )
    );
    live_raw = nullptr;
    CHECK (
        cached_st == SV_OK && down == 0 && up == 0 && sv_read_entire_file ( bidir_sav, &live_raw, &live_len )
            && live_len == 16 && memcmp ( live_raw, "CLOUD_NEWER_LV99", 16 ) == 0,
        "Bidirectional sync applies the newer cloud version already in the library without a second download"
    );
    free ( live_raw );

    // 3. SV_SYNC_BIDIRECTIONAL newest-wins Case 2 (local live save newer than cloud backup -> auto-backups, keeps live
    // save, uploads)
    sv_write_entire_file ( bidir_sav, "LOCAL_NEWEST_LV120", 18 );
    set_test_file_unix_ms ( bidir_sav, t_base + 120000ULL );

    SvStatus bst2 = sv_cloud_sync_all_with_db (
        &cfg_peer_b,
        &empty_db,
        &empty_li,
        &bcg,
        1,
        SV_CLOUD_NONE,
        SV_SYNC_BIDIRECTIONAL,
        nullptr,
        nullptr,
        &up,
        &down,
        err,
        sizeof ( err )
    );
    live_raw = nullptr;
    live_len = 0;
    got_live = sv_read_entire_file ( bidir_sav, &live_raw, &live_len );

    SvConfig cfg_verify = cfg_peer_a;
    sv_path_join ( cfg_verify.backup_dir, sizeof ( cfg_verify.backup_dir ), base, "verify_backups" );
    int vup = 0, vdown = 0;
    sv_cloud_sync_all ( &cfg_verify, SV_CLOUD_NONE, SV_SYNC_DOWNLOAD_ONLY, &vup, &vdown, err, sizeof ( err ) );
    CHECK (
        bst2 == SV_OK && up >= 1 && got_live && live_len == 18 && memcmp ( live_raw, "LOCAL_NEWEST_LV120", 18 ) == 0
            && vdown >= 2,
        "SV_SYNC_BIDIRECTIONAL Case 2: newer local live save auto-backed up, kept intact, and uploaded to cloud"
    );
    free ( live_raw );

    for ( int i = 0; i < 3; ++i )
        sv_game_entry_free ( &cgs[ i ] );
    sv_game_entry_free ( &bcg );
    sv_gamedb_free ( &empty_db );
    sv_launcher_free ( &empty_li );
}

static void test_gamedb_deduplicate_and_scan_dedup ( const char* root )
{
    printf ( "--- test_gamedb_deduplicate_and_scan_dedup ---\n" );
    char base[ SV_MAX_PATH ];
    sv_path_join ( base, sizeof ( base ), root, "dedup_test" );
    sv_ensure_dir ( base );

    SvGameDb db;
    sv_gamedb_init ( &db );
    db.count   = 6;
    db.entries = (SvGameEntry*) calloc ( db.count, sizeof ( SvGameEntry ) );

    // 0: Ludusavi-style Steam entry lacking zh_cn, broad SaveGames dir
    sv_strlcpy ( db.entries[ 0 ].id, "steam_1016360", sizeof ( db.entries[ 0 ].id ) );
    sv_strlcpy ( db.entries[ 0 ].title, "Perish™", sizeof ( db.entries[ 0 ].title ) );
    sv_strlcpy ( db.entries[ 0 ].steam_id, "1016360", sizeof ( db.entries[ 0 ].steam_id ) );
    sv_strlcpy ( db.entries[ 0 ].install_folder, "Perish", sizeof ( db.entries[ 0 ].install_folder ) );
    sv_strlist_push ( &db.entries[ 0 ].win_templates, "{{p|localappdata}}\\PERISH\\Saved\\SaveGames" );
    sv_strlist_push ( &db.entries[ 0 ].exe_names, "Perish-Win64-Shipping.exe" );

    // 1: GSM-style duplicate by steam_id with zh_cn, gog_id, distinct install_folder, redundant child & config tpl
    sv_strlcpy ( db.entries[ 1 ].id, "pcgw_184894", sizeof ( db.entries[ 1 ].id ) );
    sv_strlcpy ( db.entries[ 1 ].title, "PERISH", sizeof ( db.entries[ 1 ].title ) );
    sv_strlcpy ( db.entries[ 1 ].zh_cn, "破灭", sizeof ( db.entries[ 1 ].zh_cn ) );
    sv_strlcpy ( db.entries[ 1 ].steam_id, "1016360", sizeof ( db.entries[ 1 ].steam_id ) );
    sv_strlcpy ( db.entries[ 1 ].gog_id, "2007261570", sizeof ( db.entries[ 1 ].gog_id ) );
    sv_strlcpy ( db.entries[ 1 ].install_folder, "PERISH_Game", sizeof ( db.entries[ 1 ].install_folder ) );
    sv_strlist_push ( &db.entries[ 1 ].win_templates, "{{p|localappdata}}\\PERISH\\Saved\\SaveGames\\slot1.sav" );
    sv_strlist_push ( &db.entries[ 1 ].win_templates, "{{p|localappdata}}\\PERISH\\Saved\\Config\\WindowsNoEditor" );
    sv_strlist_push ( &db.entries[ 1 ].win_templates, "{{p|userprofile}}\\Saved Games\\PerishExtra" );
    sv_strlist_push ( &db.entries[ 1 ].exe_names, "Perish_DX12.exe" );

    // 2: Duplicate by gog_id (no steam_id) -> merges into 0 as well
    sv_strlcpy ( db.entries[ 2 ].id, "gog_2007261570", sizeof ( db.entries[ 2 ].id ) );
    sv_strlcpy ( db.entries[ 2 ].title, "Perish GOG", sizeof ( db.entries[ 2 ].title ) );
    sv_strlcpy ( db.entries[ 2 ].gog_id, "2007261570", sizeof ( db.entries[ 2 ].gog_id ) );
    sv_strlist_push ( &db.entries[ 2 ].reg_templates, "HKEY_CURRENT_USER\\Software\\ITEM42\\Perish" );

    // 3: Duplicate by normalized title ("perish") without conflicting IDs -> merges into 0
    sv_strlcpy ( db.entries[ 3 ].id, "pcgw_999999", sizeof ( db.entries[ 3 ].id ) );
    sv_strlcpy ( db.entries[ 3 ].title, "P.E.R.I.S.H.®", sizeof ( db.entries[ 3 ].title ) );
    sv_strlist_push ( &db.entries[ 3 ].win_templates, "{{p|localappdata}}\\PERISH\\Saved\\SaveGames" );

    // 4 & 5: Same normalized title ("residentevil4") but DIFFERENT steam_ids -> MUST NOT merge!
    sv_strlcpy ( db.entries[ 4 ].id, "steam_254700", sizeof ( db.entries[ 4 ].id ) );
    sv_strlcpy ( db.entries[ 4 ].title, "Resident Evil 4", sizeof ( db.entries[ 4 ].title ) );
    sv_strlcpy ( db.entries[ 4 ].steam_id, "254700", sizeof ( db.entries[ 4 ].steam_id ) );
    sv_strlist_push ( &db.entries[ 4 ].win_templates, "{{p|steam}}\\userdata\\{{p|uid}}\\254700\\remote" );

    sv_strlcpy ( db.entries[ 5 ].id, "steam_2050650", sizeof ( db.entries[ 5 ].id ) );
    sv_strlcpy ( db.entries[ 5 ].title, "Resident Evil 4™", sizeof ( db.entries[ 5 ].title ) );
    sv_strlcpy ( db.entries[ 5 ].steam_id, "2050650", sizeof ( db.entries[ 5 ].steam_id ) );
    sv_strlist_push ( &db.entries[ 5 ].win_templates, "{{p|steam}}\\userdata\\{{p|uid}}\\2050650\\remote" );

    size_t merged = sv_gamedb_deduplicate ( &db );
    CHECK (
        merged == 3 && db.count == 3,
        "sv_gamedb_deduplicate merged steam_id/gog_id/normalized-title duplicates while keeping distinct remakes "
        "separate"
    );
    CHECK (
        strcmp ( db.entries[ 0 ].id, "steam_1016360" ) == 0 && strcmp ( db.entries[ 0 ].zh_cn, "破灭" ) == 0
            && strcmp ( db.entries[ 0 ].gog_id, "2007261570" ) == 0
            && strcmp ( db.entries[ 0 ].install_folder, "PERISH_Game" ) == 0 && db.entries[ 0 ].win_templates.count == 2
            && db.entries[ 0 ].reg_templates.count == 1 && db.entries[ 0 ].exe_names.count == 2,
        "sv_gamedb_deduplicate preserved zh_cn/gog_id/install_folder, stripped config tpl, and pruned redundant child "
        "tpl"
    );

    // Verify sv_scan_games deduplicates overlapping resolved save paths across non-custom entries
    char live_dir[ SV_MAX_PATH ], sav_file[ SV_MAX_PATH ];
    sv_path_join ( live_dir, sizeof ( live_dir ), base, "OverlapSaves" );
    sv_ensure_dir ( live_dir );
    sv_path_join ( sav_file, sizeof ( sav_file ), live_dir, "progress.sav" );
    sv_write_entire_file ( sav_file, "SAVE_DATA_123", 13 );

    SvGameDb scan_db;
    sv_gamedb_init ( &scan_db );
    scan_db.count   = 2;
    scan_db.entries = (SvGameEntry*) calloc ( 2, sizeof ( SvGameEntry ) );
    sv_strlcpy ( scan_db.entries[ 0 ].id, "steam_777001", sizeof ( scan_db.entries[ 0 ].id ) );
    sv_strlcpy ( scan_db.entries[ 0 ].title, "Overlap Hero", sizeof ( scan_db.entries[ 0 ].title ) );
    sv_strlcpy ( scan_db.entries[ 0 ].steam_id, "777001", sizeof ( scan_db.entries[ 0 ].steam_id ) );
    sv_strlist_push ( &scan_db.entries[ 0 ].win_templates, live_dir );

    sv_strlcpy ( scan_db.entries[ 1 ].id, "pcgw_overlap_alias", sizeof ( scan_db.entries[ 1 ].id ) );
    sv_strlcpy ( scan_db.entries[ 1 ].title, "Overlap Hero: Complete Edition", sizeof ( scan_db.entries[ 1 ].title ) );
    sv_strlcpy ( scan_db.entries[ 1 ].zh_cn, "重叠英雄", sizeof ( scan_db.entries[ 1 ].zh_cn ) );
    sv_strlist_push ( &scan_db.entries[ 1 ].win_templates, sav_file );

    SvConfig       cfg;
    SvLauncherInfo li;
    sv_config_defaults ( &cfg );
    sv_path_join ( cfg.backup_dir, sizeof ( cfg.backup_dir ), base, "backups" );
    sv_launcher_init ( &li );

    SvDetectedGame* det     = nullptr;
    size_t          det_cnt = 0;
    sv_scan_games ( &scan_db, &li, &cfg, nullptr, 0, false, &det, &det_cnt );
    CHECK (
        det_cnt == 1 && strcmp ( det[ 0 ].entry.id, "steam_777001" ) == 0
            && strcmp ( det[ 0 ].entry.zh_cn, "重叠英雄" ) == 0 && det[ 0 ].path_count == 1,
        "sv_scan_games deduplicates overlapping resolved save paths and merges metadata"
    );

    sv_detected_games_free ( det, det_cnt );
    sv_launcher_free ( &li );
    sv_gamedb_free ( &scan_db );
    sv_gamedb_free ( &db );
}

int main ( int argc, char** argv )
{
    setvbuf ( stdout, nullptr, _IONBF, 0 );
    if ( argc == 3 && strcmp ( argv[ 1 ], "--dummy-game" ) == 0 )
    {
        int ms = atoi ( argv[ 2 ] );
        Sleep ( (DWORD) ( ms > 0 ? ms : 1000 ) );
        return 0;
    }
    if ( argc == 4 && strcmp ( argv[ 1 ], "--build-db" ) == 0 )
    {
        SvGameDb db;
        sv_gamedb_init ( &db );
        bool ok = sv_gamedb_import_manifest_yaml ( &db, argv[ 2 ], argv[ 3 ] );
        printf ( "Imported %zu games -> %s (ok=%d)\n", db.count, argv[ 3 ], ok ? 1 : 0 );
        sv_gamedb_free ( &db );
        return ok ? 0 : 1;
    }
    char root[ SV_MAX_PATH ];
    make_temp_root ( root, sizeof ( root ) );
    char isolated_appdata[ SV_MAX_PATH ];
    sv_path_join ( isolated_appdata, sizeof ( isolated_appdata ), root, "IsolatedAppData" );
    sv_ensure_dir ( isolated_appdata );
    SetEnvironmentVariableA ( "GAMESAVER_APPDATA_DIR", isolated_appdata );
    /* Isolate the machine-wide cloud work-slot mutexes so a live GameSaver instance
       sleeping through a long cloud operation cannot block this suite. */
    char slot_ns[ 128 ];
    snprintf ( slot_ns, sizeof ( slot_ns ), "Local\\GameSaverTest.%lu", (unsigned long) GetTickCount () );
    SetEnvironmentVariableA ( "GAMESAVER_SLOT_NAMESPACE", slot_ns );
    printf ( "Game Saver C23 Test Suite (temp=%s)\n", root );

    test_util_and_dpapi ();
    test_config_roundtrip ( root );
    test_logging_and_multiplatform ( root );
    test_game_sorting ( root );
    test_placeholders_glob_and_reg ( root );
    test_backup_restore_pin_export ( root );
    test_backup_dedup_skips_unchanged ( root );
    test_manifest_yaml_parser ( root );
    test_poster_resolution ( root );
    test_webdav_sync_roundtrip ( root );
    test_agent_ipc_lifecycle ();
    test_agent_e2e_game_exit_backup ( root );
    test_scheduled_sync_and_progress ( root );
    test_uninstalled_save_equal_treatment ( root );
    test_retention_pruning_local_and_cloud ( root );
    test_pack_cache_zip_reuse ( root );
    test_backup_ex2_noise_and_cloud_auto_route ( root );
    test_v110_rclone_logs_sha256_integrity_i18n ( root );
    test_userdata_bilingual_installed_and_3cloud_parallel ( root );
    test_v120_pure_saves_smart_discovery_and_exact_restore ( root );
    test_v130_download_only_and_bidir_newest_wins ( root );
    test_v131_progress_only ( root );
    test_server_pairing ( root );
    test_data_only_backup ( root );
    test_gamedb_deduplicate_and_scan_dedup ( root );

    sv_remove_tree ( root );
    printf ( "\nResult: %d passed, %d failed\n", g_pass, g_fail );
    return g_fail == 0 ? 0 : 1;
}
