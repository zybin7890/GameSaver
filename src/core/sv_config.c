#include "sv_config.h"

#include "cJSON.h"
#include "sv_cloud.h"
#include "sv_log.h"

#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void get_default_config_path ( char* out, size_t cap )
{
    char appdata[ SV_MAX_PATH ];
    sv_get_appdata_dir ( appdata, sizeof ( appdata ) );
    sv_path_join ( out, cap, appdata, "config.json" );
}

static void get_default_custom_path ( char* out, size_t cap )
{
    char appdata[ SV_MAX_PATH ];
    sv_get_appdata_dir ( appdata, sizeof ( appdata ) );
    sv_path_join ( out, cap, appdata, "custom_games.json" );
}

static void get_default_monitor_prefs_path ( char* out, size_t cap )
{
    char appdata[ SV_MAX_PATH ];
    sv_get_appdata_dir ( appdata, sizeof ( appdata ) );
    sv_path_join ( out, cap, appdata, "monitor_prefs.json" );
}

void sv_config_defaults ( SvConfig* cfg )
{
    if ( !cfg )
        return;
    memset ( cfg, 0, sizeof ( *cfg ) );
    sv_strlist_init ( &cfg->install_override_ids );
    sv_strlist_init ( &cfg->install_override_paths );
    char appdata[ SV_MAX_PATH ];
    sv_get_appdata_dir ( appdata, sizeof ( appdata ) );
    sv_path_join ( cfg->backup_dir, sizeof ( cfg->backup_dir ), appdata, "Backups" );
    wchar_t docs[ MAX_PATH ] = { 0 };
    if ( SUCCEEDED ( SHGetFolderPathW ( nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, docs ) ) )
    {
        char docs_u8[ SV_MAX_PATH ];
        sv_wide_to_utf8_buf ( docs, docs_u8, sizeof ( docs_u8 ) );
        sv_path_join ( cfg->export_dir, sizeof ( cfg->export_dir ), docs_u8, "GameSaver Exports" );
    }
    else
    {
        sv_path_join ( cfg->export_dir, sizeof ( cfg->export_dir ), appdata, "Exports" );
    }
    sv_path_join ( cfg->db_path, sizeof ( cfg->db_path ), appdata, "games_db.svdb" );
    cfg->max_backups            = 5;
    cfg->backup_all_accounts    = false;
    cfg->include_uninstalled    = true;
    cfg->auto_backup_enabled    = true;
    cfg->auto_backup_mode       = SV_AUTO_BACKUP_IMMEDIATE;
    cfg->auto_sync_after_backup = true;
    cfg->monitor_enabled        = true;
    cfg->monitor_autostart      = false;
    cfg->monitor_notify         = true;
    cfg->monitor_poll_ms        = 2000;
    cfg->monitor_settle_ms      = 1500;
    cfg->theme                  = SV_THEME_DARK;
    cfg->sync_mode              = SV_SYNC_INCREMENTAL;
    cfg->view_mode              = SV_VIEW_GRID;
    cfg->sort_mode              = SV_SORT_NAME_ASC;
    cfg->restore_sort_mode      = SV_RSORT_BACKUP_NEW;
    cfg->restore_view_mode      = SV_RVIEW_LIST;
    cfg->close_to_tray          = false;
    cfg->hide_tray_icon         = false;
    cfg->confirm_delete_version = true;
    cfg->guide_seen             = false;
    sv_strlcpy ( cfg->language, "zh_CN", sizeof ( cfg->language ) );
    cfg->active_cloud               = SV_CLOUD_NONE;
    cfg->redundant_cloud_backup     = false;
    cfg->scheduled_sync_enabled     = false;
    cfg->scheduled_type             = SV_SCHED_TYPE_INTERVAL;
    cfg->scheduled_interval_min     = 60;
    cfg->scheduled_hour             = 22;
    cfg->scheduled_minute           = 0;
    cfg->scheduled_action           = SV_SCHED_BACKUP_AND_UPLOAD;
    cfg->scheduled_anchor_unix      = 0;
    cfg->last_scheduled_run_unix    = 0;
    cfg->monitor_settle_ms          = 3500;
    cfg->local_backup_concurrency   = 12;
    cfg->cloud_upload_concurrency   = 12;
    cfg->cloud_download_concurrency = 12;
    cfg->hash_algo                  = SV_HASH_SHA256;
    cfg->verify_on_restore          = true;
    cfg->log_max_days               = 7;
    cfg->log_max_total_mb           = 10;
    sv_strlcpy ( cfg->onedrive.remote_folder, "game_saver", sizeof ( cfg->onedrive.remote_folder ) );
    sv_strlcpy ( cfg->gdrive.remote_folder, "game_saver", sizeof ( cfg->gdrive.remote_folder ) );
}

static void normalize_cfg_remote_folder ( SvOAuthCloudConfig* oc )
{
    char        tmp[ 256 ];
    const char* p = oc->remote_folder;
    while ( *p == '/' || *p == '\\' || *p == ' ' )
        ++p;
    sv_strlcpy ( tmp, p, sizeof ( tmp ) );
    size_t len = strlen ( tmp );
    while ( len > 0 && ( tmp[ len - 1 ] == '/' || tmp[ len - 1 ] == '\\' || tmp[ len - 1 ] == ' ' ) )
        tmp[ --len ] = '\0';
    for ( size_t i = 0; i < len; ++i )
        if ( tmp[ i ] == '\\' )
            tmp[ i ] = '/';
    if ( !tmp[ 0 ]
         || ( !oc->enabled && !oc->account_email[ 0 ]
              && ( sv_strcasecmp ( tmp, "SaveVault" ) == 0 || sv_strcasecmp ( tmp, "GameSaver" ) == 0 ) ) )
    {
        sv_strlcpy ( oc->remote_folder, "game_saver", sizeof ( oc->remote_folder ) );
    }
    else
    {
        sv_strlcpy ( oc->remote_folder, tmp, sizeof ( oc->remote_folder ) );
    }
}

static void json_get_str ( const cJSON* obj, const char* key, char* out, size_t cap )
{
    const cJSON* it = cJSON_GetObjectItemCaseSensitive ( obj, key );
    if ( cJSON_IsString ( it ) && it->valuestring )
    {
        sv_strlcpy ( out, it->valuestring, cap );
    }
}

static void json_get_secret ( const cJSON* obj, const char* enc_key, const char* plain_key, char* out, size_t cap )
{
    const cJSON* enc = cJSON_GetObjectItemCaseSensitive ( obj, enc_key );
    if ( cJSON_IsString ( enc ) && enc->valuestring && enc->valuestring[ 0 ] )
    {
        char* dec = sv_dpapi_unprotect_str ( enc->valuestring );
        if ( dec )
        {
            sv_strlcpy ( out, dec, cap );
            free ( dec );
            return;
        }
    }
    const cJSON* pl = cJSON_GetObjectItemCaseSensitive ( obj, plain_key );
    if ( cJSON_IsString ( pl ) && pl->valuestring )
    {
        sv_strlcpy ( out, pl->valuestring, cap );
    }
}

static bool config_from_cjson ( SvConfig* cfg, const cJSON* root )
{
    if ( !cfg || !cJSON_IsObject ( root ) )
        return false;
    json_get_str ( root, "backup_dir", cfg->backup_dir, sizeof ( cfg->backup_dir ) );
    json_get_str ( root, "export_dir", cfg->export_dir, sizeof ( cfg->export_dir ) );
    json_get_str ( root, "db_path", cfg->db_path, sizeof ( cfg->db_path ) );

    const cJSON* it = nullptr;
    // Profiles created before the guide was introduced are existing users.
    cfg->guide_seen = !cJSON_IsFalse ( cJSON_GetObjectItemCaseSensitive ( root, "guide_seen" ) );
    // Only an explicit JSON false opts out, including when importing older profiles.
    cfg->confirm_delete_version = !cJSON_IsFalse ( cJSON_GetObjectItemCaseSensitive ( root, "confirm_delete_version" ) );
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "max_backups" ) ) && cJSON_IsNumber ( it ) )
    {
        cfg->max_backups = it->valueint > 0 ? it->valueint : 5;
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "backup_all_accounts" ) ) && cJSON_IsBool ( it ) )
    {
        cfg->backup_all_accounts = cJSON_IsTrue ( it );
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "include_uninstalled" ) ) && cJSON_IsBool ( it ) )
    {
        cfg->include_uninstalled = cJSON_IsTrue ( it );
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "auto_sync_after_backup" ) ) && cJSON_IsBool ( it ) )
    {
        cfg->auto_sync_after_backup = cJSON_IsTrue ( it );
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "monitor_enabled" ) ) && cJSON_IsBool ( it ) )
    {
        cfg->monitor_enabled = cJSON_IsTrue ( it );
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "monitor_autostart" ) ) && cJSON_IsBool ( it ) )
    {
        cfg->monitor_autostart = cJSON_IsTrue ( it );
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "monitor_notify" ) ) && cJSON_IsBool ( it ) )
    {
        cfg->monitor_notify = cJSON_IsTrue ( it );
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "monitor_poll_ms" ) ) && cJSON_IsNumber ( it ) )
    {
        cfg->monitor_poll_ms = it->valueint >= 500 ? it->valueint : 2000;
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "monitor_settle_ms" ) ) && cJSON_IsNumber ( it ) )
    {
        cfg->monitor_settle_ms = it->valueint >= 200 ? it->valueint : 1500;
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "theme" ) ) && cJSON_IsNumber ( it ) )
    {
        cfg->theme = (SvThemeMode) it->valueint;
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "sync_mode" ) ) && cJSON_IsNumber ( it ) )
    {
        int mode = it->valueint;
        if ( mode >= SV_SYNC_INCREMENTAL && mode <= SV_SYNC_DOWNLOAD_ONLY )
            cfg->sync_mode = (SvSyncMode) mode;
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "view_mode" ) ) && cJSON_IsNumber ( it ) )
    {
        cfg->view_mode = ( it->valueint == SV_VIEW_LIST ) ? SV_VIEW_LIST : SV_VIEW_GRID;
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "sort_mode" ) ) && cJSON_IsNumber ( it ) )
    {
        if ( it->valueint >= SV_SORT_NAME_ASC && it->valueint <= SV_SORT_SIZE_ASC )
        {
            cfg->sort_mode = (SvSortMode) it->valueint;
        }
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "restore_sort_mode" ) ) && cJSON_IsNumber ( it ) )
    {
        if ( it->valueint >= SV_RSORT_BACKUP_NEW && it->valueint <= SV_RSORT_COUNT_ASC )
        {
            cfg->restore_sort_mode = (SvRestoreSortMode) it->valueint;
        }
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "restore_view_mode" ) ) && cJSON_IsNumber ( it ) )
    {
        if ( it->valueint >= SV_RVIEW_COMPACT_LIST && it->valueint <= SV_RVIEW_LARGE_GRID )
        {
            cfg->restore_view_mode = (SvRestoreViewMode) it->valueint;
        }
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "close_to_tray" ) ) && cJSON_IsBool ( it ) )
    {
        cfg->close_to_tray = cJSON_IsTrue ( it );
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "hide_tray_icon" ) ) && cJSON_IsBool ( it ) )
    {
        cfg->hide_tray_icon = cJSON_IsTrue ( it );
    }
    json_get_str ( root, "language", cfg->language, sizeof ( cfg->language ) );
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "active_cloud" ) ) && cJSON_IsNumber ( it ) )
    {
        cfg->active_cloud = (SvCloudProvider) it->valueint;
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "redundant_cloud_backup" ) ) && cJSON_IsBool ( it ) )
    {
        cfg->redundant_cloud_backup = cJSON_IsTrue ( it );
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "installed_only" ) ) && cJSON_IsBool ( it ) )
    {
        cfg->installed_only = cJSON_IsTrue ( it );
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "scheduled_sync_enabled" ) ) && cJSON_IsBool ( it ) )
    {
        cfg->scheduled_sync_enabled = cJSON_IsTrue ( it );
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "auto_backup_mode" ) ) && cJSON_IsNumber ( it ) )
    {
        cfg->auto_backup_mode =
            ( it->valueint == SV_AUTO_BACKUP_SCHEDULED ) ? SV_AUTO_BACKUP_SCHEDULED : SV_AUTO_BACKUP_IMMEDIATE;
    }
    else
    {
        cfg->auto_backup_mode = cfg->scheduled_sync_enabled ? SV_AUTO_BACKUP_SCHEDULED : SV_AUTO_BACKUP_IMMEDIATE;
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "auto_backup_enabled" ) ) && cJSON_IsBool ( it ) )
    {
        cfg->auto_backup_enabled = cJSON_IsTrue ( it );
    }
    else
    {
        cfg->auto_backup_enabled = cfg->scheduled_sync_enabled || cfg->monitor_enabled;
    }
    cfg->monitor_enabled        = cfg->auto_backup_enabled && ( cfg->auto_backup_mode == SV_AUTO_BACKUP_IMMEDIATE );
    cfg->scheduled_sync_enabled = cfg->auto_backup_enabled && ( cfg->auto_backup_mode == SV_AUTO_BACKUP_SCHEDULED );
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "scheduled_type" ) ) && cJSON_IsNumber ( it ) )
    {
        cfg->scheduled_type =
            ( it->valueint == SV_SCHED_TYPE_DAILY_AT ) ? SV_SCHED_TYPE_DAILY_AT : SV_SCHED_TYPE_INTERVAL;
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "scheduled_interval_min" ) ) && cJSON_IsNumber ( it ) )
    {
        int v                       = it->valueint;
        cfg->scheduled_interval_min = ( v < 1 ) ? 1 : ( v > 1440 ? 1440 : v );
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "scheduled_hour" ) ) && cJSON_IsNumber ( it ) )
    {
        int v               = it->valueint;
        cfg->scheduled_hour = ( v < 0 ) ? 0 : ( v > 23 ? 23 : v );
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "scheduled_minute" ) ) && cJSON_IsNumber ( it ) )
    {
        int v                 = it->valueint;
        cfg->scheduled_minute = ( v < 0 ) ? 0 : ( v > 59 ? 59 : v );
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "scheduled_action" ) ) && cJSON_IsNumber ( it ) )
    {
        int v = it->valueint;
        if ( v >= SV_SCHED_BACKUP_AND_UPLOAD && v <= SV_SCHED_CLOUD_DOWNLOAD_ONLY )
        {
            cfg->scheduled_action = (SvScheduleAction) v;
        }
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "scheduled_anchor_unix" ) ) && cJSON_IsNumber ( it ) )
    {
        if ( it->valuedouble > 0 )
            cfg->scheduled_anchor_unix = (uint64_t) it->valuedouble;
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "last_scheduled_run_unix" ) ) && cJSON_IsNumber ( it ) )
    {
        if ( it->valuedouble > 0 )
            cfg->last_scheduled_run_unix = (uint64_t) it->valuedouble;
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "local_backup_concurrency" ) ) && cJSON_IsNumber ( it ) )
    {
        int v                         = it->valueint;
        cfg->local_backup_concurrency = ( v < 1 ) ? 1 : ( v > 32 ? 32 : v );
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "cloud_upload_concurrency" ) ) && cJSON_IsNumber ( it ) )
    {
        int v                         = it->valueint;
        cfg->cloud_upload_concurrency = ( v < 1 ) ? 1 : ( v > 32 ? 32 : v );
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "cloud_download_concurrency" ) ) && cJSON_IsNumber ( it ) )
    {
        int v                           = it->valueint;
        cfg->cloud_download_concurrency = ( v < 1 ) ? 1 : ( v > 32 ? 32 : v );
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "hash_algo" ) ) )
    {
        if ( cJSON_IsString ( it ) && it->valuestring )
        {
            cfg->hash_algo = sv_hash_algo_from_id ( it->valuestring );
        }
        else if ( cJSON_IsNumber ( it ) && it->valueint >= SV_HASH_NONE && it->valueint <= SV_HASH_SHA512 )
        {
            cfg->hash_algo = (SvHashAlgo) it->valueint;
        }
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "verify_on_restore" ) ) && cJSON_IsBool ( it ) )
    {
        cfg->verify_on_restore = cJSON_IsTrue ( it );
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "log_max_days" ) ) && cJSON_IsNumber ( it ) )
    {
        int v             = it->valueint;
        cfg->log_max_days = ( v < 1 ) ? 1 : ( v > 90 ? 90 : v );
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "log_max_total_mb" ) ) && cJSON_IsNumber ( it ) )
    {
        int v                 = it->valueint;
        cfg->log_max_total_mb = ( v < 1 ) ? 1 : ( v > 100 ? 100 : v );
    }

    const cJSON* wd = cJSON_GetObjectItemCaseSensitive ( root, "webdav" );
    if ( cJSON_IsObject ( wd ) )
    {
        const cJSON* en = cJSON_GetObjectItemCaseSensitive ( wd, "enabled" );
        if ( cJSON_IsBool ( en ) )
            cfg->webdav.enabled = cJSON_IsTrue ( en );
        json_get_str ( wd, "url", cfg->webdav.url, sizeof ( cfg->webdav.url ) );
        json_get_str ( wd, "username", cfg->webdav.username, sizeof ( cfg->webdav.username ) );
        json_get_secret ( wd, "password_dpapi", "password", cfg->webdav.password, sizeof ( cfg->webdav.password ) );
    }

    const cJSON* rc = cJSON_GetObjectItemCaseSensitive ( root, "rclone" );
    if ( cJSON_IsObject ( rc ) )
    {
        const cJSON* en = cJSON_GetObjectItemCaseSensitive ( rc, "enabled" );
        if ( cJSON_IsBool ( en ) )
            cfg->rclone.enabled = cJSON_IsTrue ( en );
        json_get_str ( rc, "remote", cfg->rclone.remote, sizeof ( cfg->rclone.remote ) );
        json_get_str ( rc, "config_path", cfg->rclone.config_path, sizeof ( cfg->rclone.config_path ) );
    }

    const cJSON* od = cJSON_GetObjectItemCaseSensitive ( root, "onedrive" );
    if ( cJSON_IsObject ( od ) )
    {
        const cJSON* en = cJSON_GetObjectItemCaseSensitive ( od, "enabled" );
        if ( cJSON_IsBool ( en ) )
            cfg->onedrive.enabled = cJSON_IsTrue ( en );
        const cJSON* ul = cJSON_GetObjectItemCaseSensitive ( od, "use_local_sync" );
        if ( cJSON_IsBool ( ul ) )
            cfg->onedrive.use_local_sync = cJSON_IsTrue ( ul );
        const cJSON* fa = cJSON_GetObjectItemCaseSensitive ( od, "force_api_mode" );
        if ( cJSON_IsBool ( fa ) )
            cfg->onedrive.force_api_mode = cJSON_IsTrue ( fa );
        json_get_str ( od, "local_sync_dir", cfg->onedrive.local_sync_dir, sizeof ( cfg->onedrive.local_sync_dir ) );
        json_get_str ( od, "client_id", cfg->onedrive.client_id, sizeof ( cfg->onedrive.client_id ) );
        json_get_str ( od, "remote_folder", cfg->onedrive.remote_folder, sizeof ( cfg->onedrive.remote_folder ) );
        json_get_str ( od, "account_email", cfg->onedrive.account_email, sizeof ( cfg->onedrive.account_email ) );
        const cJSON* ex = cJSON_GetObjectItemCaseSensitive ( od, "expires_at_unix" );
        if ( cJSON_IsNumber ( ex ) )
            cfg->onedrive.expires_at_unix = (uint64_t) ex->valuedouble;
        json_get_secret (
            od,
            "client_secret_dpapi",
            "client_secret",
            cfg->onedrive.client_secret,
            sizeof ( cfg->onedrive.client_secret )
        );
        json_get_secret (
            od,
            "access_token_dpapi",
            "access_token",
            cfg->onedrive.access_token,
            sizeof ( cfg->onedrive.access_token )
        );
        json_get_secret (
            od,
            "refresh_token_dpapi",
            "refresh_token",
            cfg->onedrive.refresh_token,
            sizeof ( cfg->onedrive.refresh_token )
        );
    }

    const cJSON* gd = cJSON_GetObjectItemCaseSensitive ( root, "gdrive" );
    if ( cJSON_IsObject ( gd ) )
    {
        const cJSON* en = cJSON_GetObjectItemCaseSensitive ( gd, "enabled" );
        if ( cJSON_IsBool ( en ) )
            cfg->gdrive.enabled = cJSON_IsTrue ( en );
        const cJSON* ul = cJSON_GetObjectItemCaseSensitive ( gd, "use_local_sync" );
        if ( cJSON_IsBool ( ul ) )
            cfg->gdrive.use_local_sync = cJSON_IsTrue ( ul );
        const cJSON* fa = cJSON_GetObjectItemCaseSensitive ( gd, "force_api_mode" );
        if ( cJSON_IsBool ( fa ) )
            cfg->gdrive.force_api_mode = cJSON_IsTrue ( fa );
        json_get_str ( gd, "local_sync_dir", cfg->gdrive.local_sync_dir, sizeof ( cfg->gdrive.local_sync_dir ) );
        json_get_str ( gd, "client_id", cfg->gdrive.client_id, sizeof ( cfg->gdrive.client_id ) );
        json_get_str ( gd, "remote_folder", cfg->gdrive.remote_folder, sizeof ( cfg->gdrive.remote_folder ) );
        json_get_str ( gd, "account_email", cfg->gdrive.account_email, sizeof ( cfg->gdrive.account_email ) );
        const cJSON* ex = cJSON_GetObjectItemCaseSensitive ( gd, "expires_at_unix" );
        if ( cJSON_IsNumber ( ex ) )
            cfg->gdrive.expires_at_unix = (uint64_t) ex->valuedouble;
        json_get_secret (
            gd,
            "client_secret_dpapi",
            "client_secret",
            cfg->gdrive.client_secret,
            sizeof ( cfg->gdrive.client_secret )
        );
        json_get_secret (
            gd,
            "access_token_dpapi",
            "access_token",
            cfg->gdrive.access_token,
            sizeof ( cfg->gdrive.access_token )
        );
        json_get_secret (
            gd,
            "refresh_token_dpapi",
            "refresh_token",
            cfg->gdrive.refresh_token,
            sizeof ( cfg->gdrive.refresh_token )
        );
    }
    const cJSON* ov = cJSON_GetObjectItemCaseSensitive ( root, "install_path_overrides" );
    if ( cJSON_IsObject ( ov ) )
    {
        const cJSON* child = nullptr;
        cJSON_ArrayForEach ( child, ov )
        {
            if ( !child->string || !child->string[ 0 ] || !cJSON_IsString ( child ) || !child->valuestring[ 0 ] )
                continue;
            sv_strlist_push ( &cfg->install_override_ids, child->string );
            sv_strlist_push ( &cfg->install_override_paths, child->valuestring );
        }
    }

    normalize_cfg_remote_folder ( &cfg->onedrive );
    normalize_cfg_remote_folder ( &cfg->gdrive );
    cfg->include_uninstalled = true;
    sv_cloud_auto_resolve_modes ( cfg );
    sv_log_set_retention ( cfg->log_max_days, cfg->log_max_total_mb );
    return true;
}

static void add_secret_field (
    cJSON*      obj,
    const char* dpapi_key,
    const char* plain_key,
    const char* val,
    bool        dpapi,
    bool        include_secrets
)
{
    if ( !include_secrets || !val || !val[ 0 ] )
        return;
    if ( dpapi )
    {
        char* enc = sv_dpapi_protect_str ( val );
        if ( enc )
        {
            cJSON_AddStringToObject ( obj, dpapi_key, enc );
            free ( enc );
        }
    }
    else
    {
        cJSON_AddStringToObject ( obj, plain_key, val );
    }
}

static cJSON* config_to_cjson ( const SvConfig* cfg, bool use_dpapi, bool include_secrets )
{
    cJSON* root = cJSON_CreateObject ();
    if ( cfg->install_override_ids.count > 0 && cfg->install_override_ids.count == cfg->install_override_paths.count )
    {
        cJSON* ov = cJSON_AddObjectToObject ( root, "install_path_overrides" );
        for ( size_t i = 0; i < cfg->install_override_ids.count; ++i )
            cJSON_AddStringToObject (
                ov,
                cfg->install_override_ids.items[ i ],
                cfg->install_override_paths.items[ i ]
            );
    }
    cJSON_AddStringToObject ( root, "backup_dir", cfg->backup_dir );
    cJSON_AddStringToObject ( root, "export_dir", cfg->export_dir );
    cJSON_AddStringToObject ( root, "db_path", cfg->db_path );
    cJSON_AddNumberToObject ( root, "max_backups", cfg->max_backups );
    cJSON_AddBoolToObject ( root, "backup_all_accounts", cfg->backup_all_accounts );
    cJSON_AddBoolToObject ( root, "include_uninstalled", cfg->include_uninstalled );
    SvAutoBackupMode eff_mode = cfg->auto_backup_mode;
    bool             eff_en   = cfg->auto_backup_enabled;
    if ( cfg->scheduled_sync_enabled && eff_mode == SV_AUTO_BACKUP_IMMEDIATE && cfg->monitor_enabled )
    {
        eff_mode = SV_AUTO_BACKUP_SCHEDULED;
        eff_en   = true;
    }
    bool eff_mon = eff_en && ( eff_mode == SV_AUTO_BACKUP_IMMEDIATE );
    bool eff_sch = eff_en && ( eff_mode == SV_AUTO_BACKUP_SCHEDULED );

    cJSON_AddBoolToObject ( root, "installed_only", cfg->installed_only );
    cJSON_AddBoolToObject ( root, "auto_backup_enabled", eff_en );
    cJSON_AddNumberToObject ( root, "auto_backup_mode", (int) eff_mode );
    cJSON_AddBoolToObject ( root, "auto_sync_after_backup", cfg->auto_sync_after_backup );
    cJSON_AddBoolToObject ( root, "monitor_enabled", eff_mon );
    cJSON_AddBoolToObject ( root, "monitor_autostart", cfg->monitor_autostart );
    cJSON_AddBoolToObject ( root, "monitor_notify", cfg->monitor_notify );
    cJSON_AddNumberToObject ( root, "monitor_poll_ms", cfg->monitor_poll_ms );
    cJSON_AddNumberToObject ( root, "monitor_settle_ms", cfg->monitor_settle_ms );
    cJSON_AddNumberToObject ( root, "theme", (int) cfg->theme );
    cJSON_AddNumberToObject ( root, "sync_mode", (int) cfg->sync_mode );
    cJSON_AddNumberToObject ( root, "view_mode", (int) cfg->view_mode );
    cJSON_AddNumberToObject ( root, "sort_mode", (int) cfg->sort_mode );
    cJSON_AddNumberToObject ( root, "restore_sort_mode", (int) cfg->restore_sort_mode );
    cJSON_AddNumberToObject ( root, "restore_view_mode", (int) cfg->restore_view_mode );
    cJSON_AddBoolToObject ( root, "close_to_tray", cfg->close_to_tray );
    cJSON_AddBoolToObject ( root, "hide_tray_icon", cfg->hide_tray_icon );
    cJSON_AddBoolToObject ( root, "confirm_delete_version", cfg->confirm_delete_version );
    cJSON_AddBoolToObject ( root, "guide_seen", cfg->guide_seen );
    cJSON_AddStringToObject ( root, "language", cfg->language );
    cJSON_AddNumberToObject ( root, "active_cloud", (int) cfg->active_cloud );
    cJSON_AddBoolToObject ( root, "redundant_cloud_backup", cfg->redundant_cloud_backup );
    cJSON_AddBoolToObject ( root, "scheduled_sync_enabled", eff_sch );
    cJSON_AddNumberToObject ( root, "scheduled_type", (int) cfg->scheduled_type );
    cJSON_AddNumberToObject ( root, "scheduled_interval_min", cfg->scheduled_interval_min );
    cJSON_AddNumberToObject ( root, "scheduled_hour", cfg->scheduled_hour );
    cJSON_AddNumberToObject ( root, "scheduled_minute", cfg->scheduled_minute );
    cJSON_AddNumberToObject ( root, "scheduled_action", (int) cfg->scheduled_action );
    cJSON_AddNumberToObject ( root, "scheduled_anchor_unix", (double) cfg->scheduled_anchor_unix );
    cJSON_AddNumberToObject ( root, "last_scheduled_run_unix", (double) cfg->last_scheduled_run_unix );
    cJSON_AddNumberToObject ( root, "local_backup_concurrency", cfg->local_backup_concurrency );
    cJSON_AddNumberToObject ( root, "cloud_upload_concurrency", cfg->cloud_upload_concurrency );
    cJSON_AddNumberToObject ( root, "cloud_download_concurrency", cfg->cloud_download_concurrency );
    cJSON_AddStringToObject ( root, "hash_algo", sv_hash_algo_id ( cfg->hash_algo ) );
    cJSON_AddBoolToObject ( root, "verify_on_restore", cfg->verify_on_restore );
    cJSON_AddNumberToObject ( root, "log_max_days", cfg->log_max_days );
    cJSON_AddNumberToObject ( root, "log_max_total_mb", cfg->log_max_total_mb );

    cJSON* wd = cJSON_AddObjectToObject ( root, "webdav" );
    cJSON_AddBoolToObject ( wd, "enabled", cfg->webdav.enabled );
    cJSON_AddStringToObject ( wd, "url", cfg->webdav.url );
    cJSON_AddStringToObject ( wd, "username", cfg->webdav.username );
    add_secret_field ( wd, "password_dpapi", "password", cfg->webdav.password, use_dpapi, include_secrets );

    cJSON* rc = cJSON_AddObjectToObject ( root, "rclone" );
    cJSON_AddBoolToObject ( rc, "enabled", cfg->rclone.enabled );
    cJSON_AddStringToObject ( rc, "remote", cfg->rclone.remote );
    cJSON_AddStringToObject ( rc, "config_path", cfg->rclone.config_path );

    cJSON* od = cJSON_AddObjectToObject ( root, "onedrive" );
    cJSON_AddBoolToObject ( od, "enabled", cfg->onedrive.enabled );
    cJSON_AddBoolToObject ( od, "use_local_sync", cfg->onedrive.use_local_sync );
    cJSON_AddBoolToObject ( od, "force_api_mode", cfg->onedrive.force_api_mode );
    cJSON_AddStringToObject ( od, "local_sync_dir", cfg->onedrive.local_sync_dir );
    cJSON_AddStringToObject ( od, "client_id", cfg->onedrive.client_id );
    cJSON_AddStringToObject ( od, "remote_folder", cfg->onedrive.remote_folder );
    cJSON_AddStringToObject ( od, "account_email", cfg->onedrive.account_email );
    cJSON_AddNumberToObject ( od, "expires_at_unix", (double) cfg->onedrive.expires_at_unix );
    add_secret_field (
        od,
        "client_secret_dpapi",
        "client_secret",
        cfg->onedrive.client_secret,
        use_dpapi,
        include_secrets
    );
    add_secret_field (
        od,
        "access_token_dpapi",
        "access_token",
        cfg->onedrive.access_token,
        use_dpapi,
        include_secrets
    );
    add_secret_field (
        od,
        "refresh_token_dpapi",
        "refresh_token",
        cfg->onedrive.refresh_token,
        use_dpapi,
        include_secrets
    );

    cJSON* gd = cJSON_AddObjectToObject ( root, "gdrive" );
    cJSON_AddBoolToObject ( gd, "enabled", cfg->gdrive.enabled );
    cJSON_AddBoolToObject ( gd, "use_local_sync", cfg->gdrive.use_local_sync );
    cJSON_AddBoolToObject ( gd, "force_api_mode", cfg->gdrive.force_api_mode );
    cJSON_AddStringToObject ( gd, "local_sync_dir", cfg->gdrive.local_sync_dir );
    cJSON_AddStringToObject ( gd, "client_id", cfg->gdrive.client_id );
    cJSON_AddStringToObject ( gd, "remote_folder", cfg->gdrive.remote_folder );
    cJSON_AddStringToObject ( gd, "account_email", cfg->gdrive.account_email );
    cJSON_AddNumberToObject ( gd, "expires_at_unix", (double) cfg->gdrive.expires_at_unix );
    add_secret_field (
        gd,
        "client_secret_dpapi",
        "client_secret",
        cfg->gdrive.client_secret,
        use_dpapi,
        include_secrets
    );
    add_secret_field ( gd, "access_token_dpapi", "access_token", cfg->gdrive.access_token, use_dpapi, include_secrets );
    add_secret_field (
        gd,
        "refresh_token_dpapi",
        "refresh_token",
        cfg->gdrive.refresh_token,
        use_dpapi,
        include_secrets
    );

    return root;
}

bool sv_config_load_strict ( SvConfig* cfg, const char* path_override )
{
    if ( !cfg )
        return false;
    sv_config_defaults ( cfg );
    char path[ SV_MAX_PATH ];
    if ( path_override && path_override[ 0 ] )
        sv_strlcpy ( path, path_override, sizeof ( path ) );
    else
        get_default_config_path ( path, sizeof ( path ) );

    if ( !sv_file_exists ( path ) )
        return false;
    char* text = nullptr;
    if ( !sv_read_entire_file ( path, &text, nullptr ) )
        return false;
    cJSON* root = cJSON_Parse ( text );
    free ( text );
    if ( !root || !cJSON_IsObject ( root ) )
    {
        cJSON_Delete ( root );
        return false;
    }
    const cJSON* j_bdir = cJSON_GetObjectItemCaseSensitive ( root, "backup_dir" );
    const cJSON* j_max  = cJSON_GetObjectItemCaseSensitive ( root, "max_backups" );
    double       max_d  = cJSON_IsNumber ( j_max ) ? j_max->valuedouble : 0.0;
    int          max_i  = cJSON_IsNumber ( j_max ) ? j_max->valueint : 0;
    if ( !cJSON_IsString ( j_bdir ) || !j_bdir->valuestring || !j_bdir->valuestring[ 0 ] || !cJSON_IsNumber ( j_max )
         || max_i <= 0 || (double) max_i != max_d )
    {
        cJSON_Delete ( root );
        return false;
    }
    bool ok = config_from_cjson ( cfg, root );
    cJSON_Delete ( root );
    return ok && cfg->backup_dir[ 0 ] && cfg->max_backups > 0;
}

static void migrate_agent_autostart ( void )
{
    // A test profile or another portable install must never steal the user's startup entry.
    if ( GetEnvironmentVariableW ( L"GAMESAVER_APPDATA_DIR", nullptr, 0 )
         || GetEnvironmentVariableW ( L"SAVEVAULT_APPDATA_DIR", nullptr, 0 ) )
        return;
    char dir[ SV_MAX_PATH ], old_exe[ SV_MAX_PATH ], new_exe[ SV_MAX_PATH ], quoted[ SV_MAX_PATH + 4 ];
    sv_get_exe_dir ( dir, sizeof ( dir ) );
    sv_path_join ( old_exe, sizeof ( old_exe ), dir, "gamesaver_agent.exe" );
    sv_path_join ( new_exe, sizeof ( new_exe ), dir, "gs.exe" );
    if ( !sv_file_exists ( new_exe ) )
        return;
    snprintf ( quoted, sizeof ( quoted ), "\"%s\"", old_exe );
    const char* key                        = "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    char        current[ SV_MAX_PATH + 4 ] = "";
    if ( !sv_reg_read_str ( key, "GameSaver", current, sizeof ( current ) ) || !current[ 0 ] )
        sv_reg_read_str ( key, "GameSaverAgent", current, sizeof ( current ) );
    if ( sv_strcasecmp ( current, quoted ) == 0 || sv_strcasecmp ( current, old_exe ) == 0 )
        sv_set_agent_autostart ( true, new_exe );
}

bool sv_config_load ( SvConfig* cfg, const char* path_override )
{
    if ( !cfg )
        return false;
    sv_config_defaults ( cfg );
    char path[ SV_MAX_PATH ];
    if ( path_override && path_override[ 0 ] )
        sv_strlcpy ( path, path_override, sizeof ( path ) );
    else
        get_default_config_path ( path, sizeof ( path ) );

    char* text = nullptr;
    if ( !sv_read_entire_file ( path, &text, nullptr ) )
    {
        wchar_t* wpath = sv_utf8_to_wide ( path );
        DWORD    attr  = INVALID_FILE_ATTRIBUTES;
        DWORD    err   = ERROR_FILE_NOT_FOUND;
        if ( wpath )
        {
            attr = GetFileAttributesW ( wpath );
            err  = GetLastError ();
            free ( wpath );
        }
        if ( attr != INVALID_FILE_ATTRIBUTES || ( err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND ) )
        {
            return false;
        }
        sv_config_save ( cfg, path );
        return true;
    }
    cJSON* root = cJSON_Parse ( text );
    free ( text );
    if ( !root || !cJSON_IsObject ( root ) )
    {
        cJSON_Delete ( root );
        return false;
    }
    bool ok = config_from_cjson ( cfg, root );
    cJSON_Delete ( root );
    if ( ok && cfg->monitor_autostart && ( !path_override || !path_override[ 0 ] ) )
        migrate_agent_autostart ();
    return ok;
}

bool sv_config_save ( const SvConfig* cfg, const char* path_override )
{
    if ( !cfg )
        return false;
    sv_log_set_retention ( cfg->log_max_days, cfg->log_max_total_mb );
    char path[ SV_MAX_PATH ];
    if ( path_override && path_override[ 0 ] )
        sv_strlcpy ( path, path_override, sizeof ( path ) );
    else
        get_default_config_path ( path, sizeof ( path ) );

    cJSON*       root = config_to_cjson ( cfg, true, true );
    const cJSON* wd   = cJSON_GetObjectItemCaseSensitive ( root, "webdav" );
    const cJSON* od   = cJSON_GetObjectItemCaseSensitive ( root, "onedrive" );
    const cJSON* gd   = cJSON_GetObjectItemCaseSensitive ( root, "gdrive" );
    if ( !wd || ( cfg->webdav.password[ 0 ] && !cJSON_HasObjectItem ( wd, "password_dpapi" ) ) || !od
         || ( cfg->onedrive.client_secret[ 0 ] && !cJSON_HasObjectItem ( od, "client_secret_dpapi" ) )
         || ( cfg->onedrive.refresh_token[ 0 ] && !cJSON_HasObjectItem ( od, "refresh_token_dpapi" ) )
         || ( cfg->onedrive.access_token[ 0 ] && !cJSON_HasObjectItem ( od, "access_token_dpapi" ) ) || !gd
         || ( cfg->gdrive.client_secret[ 0 ] && !cJSON_HasObjectItem ( gd, "client_secret_dpapi" ) )
         || ( cfg->gdrive.refresh_token[ 0 ] && !cJSON_HasObjectItem ( gd, "refresh_token_dpapi" ) )
         || ( cfg->gdrive.access_token[ 0 ] && !cJSON_HasObjectItem ( gd, "access_token_dpapi" ) ) )
    {
        cJSON_Delete ( root );
        return false;
    }
    char* printed = cJSON_Print ( root );
    cJSON_Delete ( root );
    if ( !printed )
        return false;
    bool ok = sv_write_entire_file ( path, printed, strlen ( printed ) );
    free ( printed );
    return ok;
}

bool sv_config_export ( const SvConfig* cfg, const char* out_json_path, bool include_secrets )
{
    if ( !cfg || !out_json_path )
        return false;
    cJSON* root    = config_to_cjson ( cfg, false, include_secrets );
    char*  printed = cJSON_Print ( root );
    cJSON_Delete ( root );
    if ( !printed )
        return false;
    bool ok = sv_write_entire_file ( out_json_path, printed, strlen ( printed ) );
    free ( printed );
    return ok;
}

bool sv_config_import ( SvConfig* cfg, const char* in_json_path )
{
    if ( !cfg || !in_json_path )
        return false;
    char* text = nullptr;
    if ( !sv_read_entire_file ( in_json_path, &text, nullptr ) )
        return false;
    cJSON* root = cJSON_Parse ( text );
    free ( text );
    if ( !root )
        return false;
    bool ok = config_from_cjson ( cfg, root );
    cJSON_Delete ( root );
    return ok;
}

void sv_game_entry_free ( SvGameEntry* entry )
{
    if ( !entry )
        return;
    sv_strlist_free ( &entry->win_templates );
    sv_strlist_free ( &entry->reg_templates );
    sv_strlist_free ( &entry->exe_names );
}

void sv_game_entries_free ( SvGameEntry* entries, size_t count )
{
    if ( !entries )
        return;
    for ( size_t i = 0; i < count; ++i )
    {
        sv_game_entry_free ( &entries[ i ] );
    }
    free ( entries );
}

static void parse_str_array ( const cJSON* arr, SvStrList* list )
{
    if ( !cJSON_IsArray ( arr ) )
        return;
    const cJSON* el = nullptr;
    cJSON_ArrayForEach ( el, arr )
    {
        if ( cJSON_IsString ( el ) && el->valuestring && el->valuestring[ 0 ] )
        {
            sv_strlist_push_unique_ci ( list, el->valuestring );
        }
    }
}

bool sv_custom_games_load ( const char* path_override, SvGameEntry** out_games, size_t* out_count )
{
    if ( !out_games || !out_count )
        return false;
    *out_games = nullptr;
    *out_count = 0;

    char path[ SV_MAX_PATH ];
    if ( path_override && path_override[ 0 ] )
        sv_strlcpy ( path, path_override, sizeof ( path ) );
    else
        get_default_custom_path ( path, sizeof ( path ) );

    char* text = nullptr;
    if ( !sv_read_entire_file ( path, &text, nullptr ) )
        return true; // Empty is valid
    cJSON* root = cJSON_Parse ( text );
    free ( text );
    if ( !cJSON_IsArray ( root ) )
    {
        cJSON_Delete ( root );
        return false;
    }

    int n = cJSON_GetArraySize ( root );
    if ( n <= 0 )
    {
        cJSON_Delete ( root );
        return true;
    }
    SvGameEntry* arr = (SvGameEntry*) calloc ( (size_t) n, sizeof ( SvGameEntry ) );
    if ( !arr )
    {
        cJSON_Delete ( root );
        return false;
    }
    size_t       idx = 0;
    const cJSON* el  = nullptr;
    cJSON_ArrayForEach ( el, root )
    {
        if ( !cJSON_IsObject ( el ) )
            continue;
        SvGameEntry* g = &arr[ idx ];
        sv_strlist_init ( &g->win_templates );
        sv_strlist_init ( &g->reg_templates );
        sv_strlist_init ( &g->exe_names );
        json_get_str ( el, "id", g->id, sizeof ( g->id ) );
        json_get_str ( el, "title", g->title, sizeof ( g->title ) );
        json_get_str ( el, "zh_cn", g->zh_cn, sizeof ( g->zh_cn ) );
        json_get_str ( el, "install_folder", g->install_folder, sizeof ( g->install_folder ) );
        json_get_str ( el, "install_path", g->install_path, sizeof ( g->install_path ) );
        json_get_str ( el, "poster_path", g->poster_path, sizeof ( g->poster_path ) );
        sv_strlcpy ( g->platform, "Custom", sizeof ( g->platform ) );
        g->is_custom    = true;
        const cJSON* am = cJSON_GetObjectItemCaseSensitive ( el, "auto_monitor" );
        g->auto_monitor = cJSON_IsBool ( am ) ? cJSON_IsTrue ( am ) : true;
        parse_str_array ( cJSON_GetObjectItemCaseSensitive ( el, "win_templates" ), &g->win_templates );
        parse_str_array ( cJSON_GetObjectItemCaseSensitive ( el, "reg_templates" ), &g->reg_templates );
        parse_str_array ( cJSON_GetObjectItemCaseSensitive ( el, "exe_names" ), &g->exe_names );
        if ( g->title[ 0 ] && g->id[ 0 ] )
        {
            ++idx;
        }
        else
        {
            sv_game_entry_free ( g );
        }
    }
    cJSON_Delete ( root );
    *out_games = arr;
    *out_count = idx;
    return true;
}

bool sv_custom_games_save ( const char* path_override, const SvGameEntry* games, size_t count )
{
    char path[ SV_MAX_PATH ];
    if ( path_override && path_override[ 0 ] )
        sv_strlcpy ( path, path_override, sizeof ( path ) );
    else
        get_default_custom_path ( path, sizeof ( path ) );

    cJSON* root = cJSON_CreateArray ();
    for ( size_t i = 0; i < count; ++i )
    {
        const SvGameEntry* g   = &games[ i ];
        cJSON*             obj = cJSON_CreateObject ();
        cJSON_AddStringToObject ( obj, "id", g->id );
        cJSON_AddStringToObject ( obj, "title", g->title );
        if ( g->zh_cn[ 0 ] )
            cJSON_AddStringToObject ( obj, "zh_cn", g->zh_cn );
        if ( g->install_folder[ 0 ] )
            cJSON_AddStringToObject ( obj, "install_folder", g->install_folder );
        if ( g->install_path[ 0 ] )
            cJSON_AddStringToObject ( obj, "install_path", g->install_path );
        if ( g->poster_path[ 0 ] )
            cJSON_AddStringToObject ( obj, "poster_path", g->poster_path );
        cJSON_AddBoolToObject ( obj, "auto_monitor", g->auto_monitor );

        cJSON* wt = cJSON_AddArrayToObject ( obj, "win_templates" );
        for ( size_t j = 0; j < g->win_templates.count; ++j )
            cJSON_AddItemToArray ( wt, cJSON_CreateString ( g->win_templates.items[ j ] ) );

        cJSON* rt = cJSON_AddArrayToObject ( obj, "reg_templates" );
        for ( size_t j = 0; j < g->reg_templates.count; ++j )
            cJSON_AddItemToArray ( rt, cJSON_CreateString ( g->reg_templates.items[ j ] ) );

        cJSON* ex = cJSON_AddArrayToObject ( obj, "exe_names" );
        for ( size_t j = 0; j < g->exe_names.count; ++j )
            cJSON_AddItemToArray ( ex, cJSON_CreateString ( g->exe_names.items[ j ] ) );

        cJSON_AddItemToArray ( root, obj );
    }
    char* printed = cJSON_Print ( root );
    cJSON_Delete ( root );
    if ( !printed )
        return false;
    bool ok = sv_write_entire_file ( path, printed, strlen ( printed ) );
    free ( printed );
    return ok;
}

bool sv_monitor_prefs_load ( const char* path_override, SvStrList* out_enabled_ids, SvStrList* out_disabled_ids )
{
    if ( out_enabled_ids )
        sv_strlist_init ( out_enabled_ids );
    if ( out_disabled_ids )
        sv_strlist_init ( out_disabled_ids );
    char path[ SV_MAX_PATH ];
    if ( path_override && path_override[ 0 ] )
        sv_strlcpy ( path, path_override, sizeof ( path ) );
    else
        get_default_monitor_prefs_path ( path, sizeof ( path ) );

    char* text = nullptr;
    if ( !sv_read_entire_file ( path, &text, nullptr ) )
        return true;
    cJSON* root = cJSON_Parse ( text );
    free ( text );
    if ( !cJSON_IsObject ( root ) )
    {
        cJSON_Delete ( root );
        return false;
    }
    if ( out_enabled_ids )
        parse_str_array ( cJSON_GetObjectItemCaseSensitive ( root, "enabled" ), out_enabled_ids );
    if ( out_disabled_ids )
        parse_str_array ( cJSON_GetObjectItemCaseSensitive ( root, "disabled" ), out_disabled_ids );
    cJSON_Delete ( root );
    return true;
}

bool sv_monitor_prefs_save ( const char* path_override, const SvStrList* enabled_ids, const SvStrList* disabled_ids )
{
    char path[ SV_MAX_PATH ];
    if ( path_override && path_override[ 0 ] )
        sv_strlcpy ( path, path_override, sizeof ( path ) );
    else
        get_default_monitor_prefs_path ( path, sizeof ( path ) );

    cJSON* root = cJSON_CreateObject ();
    cJSON* en   = cJSON_AddArrayToObject ( root, "enabled" );
    if ( enabled_ids )
    {
        for ( size_t i = 0; i < enabled_ids->count; ++i )
            cJSON_AddItemToArray ( en, cJSON_CreateString ( enabled_ids->items[ i ] ) );
    }
    cJSON* dis = cJSON_AddArrayToObject ( root, "disabled" );
    if ( disabled_ids )
    {
        for ( size_t i = 0; i < disabled_ids->count; ++i )
            cJSON_AddItemToArray ( dis, cJSON_CreateString ( disabled_ids->items[ i ] ) );
    }
    char* printed = cJSON_Print ( root );
    cJSON_Delete ( root );
    if ( !printed )
        return false;
    bool ok = sv_write_entire_file ( path, printed, strlen ( printed ) );
    free ( printed );
    return ok;
}

bool sv_set_agent_autostart ( bool enable, const char* agent_exe_path )
{
    HKEY hk = nullptr;
    if ( RegOpenKeyExW (
             HKEY_CURRENT_USER,
             L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
             0,
             KEY_SET_VALUE,
             &hk
         )
         != ERROR_SUCCESS )
    {
        return false;
    }
    LONG rc = ERROR_SUCCESS;
    if ( enable )
    {
        char resolved_exe[ SV_MAX_PATH ] = "";
        if ( agent_exe_path && agent_exe_path[ 0 ]
             && sv_strcasecmp ( sv_path_basename ( agent_exe_path ), "gamesaver_agent.exe" ) != 0 )
        {
            sv_strlcpy ( resolved_exe, agent_exe_path, sizeof ( resolved_exe ) );
        }
        else
        {
            char exe_dir[ SV_MAX_PATH ];
            if ( agent_exe_path && agent_exe_path[ 0 ] )
                sv_path_dirname ( exe_dir, sizeof ( exe_dir ), agent_exe_path );
            else
                sv_get_exe_dir ( exe_dir, sizeof ( exe_dir ) );
            sv_path_join ( resolved_exe, sizeof ( resolved_exe ), exe_dir, "gs.exe" );
        }
        wchar_t* wp = sv_utf8_to_wide ( resolved_exe );
        if ( !wp )
        {
            RegCloseKey ( hk );
            return false;
        }
        wchar_t quoted[ SV_MAX_PATH + 16 ];
        _snwprintf ( quoted, SV_MAX_PATH + 16, L"\"%ls\"", wp );
        free ( wp );
        rc = RegSetValueExW (
            hk,
            L"GameSaver",
            0,
            REG_SZ,
            (const BYTE*) quoted,
            (DWORD) ( ( wcslen ( quoted ) + 1 ) * sizeof ( wchar_t ) )
        );
    }
    else
    {
        rc = RegDeleteValueW ( hk, L"GameSaver" );
        if ( rc == ERROR_FILE_NOT_FOUND )
            rc = ERROR_SUCCESS;
    }
    if ( rc == ERROR_SUCCESS )
    {
        RegDeleteValueW ( hk, L"SaveVaultAgent" );
        RegDeleteValueW ( hk, L"GameSaverAgent" );
    }
    RegCloseKey ( hk );
    return rc == ERROR_SUCCESS;
}

bool sv_is_agent_autostart_enabled ( void )
{
    char val[ SV_MAX_PATH ];
    if ( sv_reg_read_str (
             "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run",
             "GameSaver",
             val,
             sizeof ( val )
         )
         && val[ 0 ] != '\0' )
    {
        return true;
    }
    return sv_reg_read_str (
               "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run",
               "GameSaverAgent",
               val,
               sizeof ( val )
           )
        && val[ 0 ] != '\0';
}

bool sv_config_set_install_override ( SvConfig* cfg, const char* game_id, const char* install_dir )
{
    if ( !cfg || !game_id || !game_id[ 0 ] )
        return false;
    if ( !install_dir || !install_dir[ 0 ] )
        return sv_config_clear_install_override ( cfg, game_id );

    char norm_dir[ SV_MAX_PATH ];
    sv_strlcpy ( norm_dir, install_dir, sizeof ( norm_dir ) );
    sv_path_normalize_win ( norm_dir );

    for ( size_t i = 0; i < cfg->install_override_ids.count && i < cfg->install_override_paths.count; ++i )
    {
        if ( sv_strcasecmp ( cfg->install_override_ids.items[ i ], game_id ) == 0 )
        {
            char* copy = _strdup ( norm_dir );
            if ( !copy )
                return false;
            free ( cfg->install_override_paths.items[ i ] );
            cfg->install_override_paths.items[ i ] = copy;
            return true;
        }
    }
    return sv_strlist_push ( &cfg->install_override_ids, game_id )
        && sv_strlist_push ( &cfg->install_override_paths, norm_dir );
}

bool sv_config_clear_install_override ( SvConfig* cfg, const char* game_id )
{
    if ( !cfg || !game_id || !game_id[ 0 ] )
        return false;
    bool removed = false;
    for ( size_t i = 0; i < cfg->install_override_ids.count && i < cfg->install_override_paths.count; )
    {
        if ( sv_strcasecmp ( cfg->install_override_ids.items[ i ], game_id ) == 0 )
        {
            free ( cfg->install_override_ids.items[ i ] );
            free ( cfg->install_override_paths.items[ i ] );
            for ( size_t j = i + 1; j < cfg->install_override_ids.count; ++j )
                cfg->install_override_ids.items[ j - 1 ] = cfg->install_override_ids.items[ j ];
            for ( size_t j = i + 1; j < cfg->install_override_paths.count; ++j )
                cfg->install_override_paths.items[ j - 1 ] = cfg->install_override_paths.items[ j ];
            cfg->install_override_ids.count--;
            cfg->install_override_paths.count--;
            removed = true;
        }
        else
        {
            ++i;
        }
    }
    return removed;
}
