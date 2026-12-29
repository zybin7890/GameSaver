#include "sv_config.h"

#include "cJSON.h"
#include "sv_agent_ipc.h"
#include "sv_cloud.h"
#include "sv_i18n.h"
#include "sv_log.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <unistd.h>

static void get_default_config_path ( char* out, size_t cap )
{
    char cfgdir[ SV_MAX_PATH ];
    sv_get_config_dir ( cfgdir, sizeof ( cfgdir ) );
    sv_path_join ( out, cap, cfgdir, "config.json" );
}

static void get_default_custom_path ( char* out, size_t cap )
{
    char cfgdir[ SV_MAX_PATH ];
    sv_get_config_dir ( cfgdir, sizeof ( cfgdir ) );
    sv_path_join ( out, cap, cfgdir, "custom_games.json" );
}

static void get_default_monitor_prefs_path ( char* out, size_t cap )
{
    char cfgdir[ SV_MAX_PATH ];
    sv_get_config_dir ( cfgdir, sizeof ( cfgdir ) );
    sv_path_join ( out, cap, cfgdir, "monitor_prefs.json" );
}

void sv_config_defaults ( SvConfig* cfg )
{
    if ( !cfg )
        return;
    memset ( cfg, 0, sizeof ( *cfg ) );
    sv_strlist_init ( &cfg->install_override_ids );
    sv_strlist_init ( &cfg->install_override_paths );

    char datadir[ SV_MAX_PATH ];
    sv_get_data_dir ( datadir, sizeof ( datadir ) );
    sv_path_join ( cfg->backup_dir, sizeof ( cfg->backup_dir ), datadir, "backups" );
    sv_path_join ( cfg->export_dir, sizeof ( cfg->export_dir ), datadir, "exports" );

    const char* env_db = getenv ( "GAMESAVER_DB_PATH" );
    if ( env_db && env_db[ 0 ] )
    {
        sv_strlcpy ( cfg->db_path, env_db, sizeof ( cfg->db_path ) );
    }
    else
    {
        sv_path_join ( cfg->db_path, sizeof ( cfg->db_path ), datadir, "games_db.svdb" );
    }

    cfg->max_backups            = 5;
    cfg->backup_all_accounts    = false;
    cfg->include_uninstalled    = true;
    cfg->auto_sync_after_backup = true;
    cfg->monitor_enabled        = true;
    cfg->monitor_autostart      = false;
    cfg->monitor_notify         = true;
    cfg->monitor_poll_ms        = 2000;
    cfg->monitor_settle_ms      = 3500;
    cfg->theme                  = SV_THEME_DARK;
    cfg->sync_mode              = SV_SYNC_INCREMENTAL;
    cfg->view_mode              = SV_VIEW_GRID;
    cfg->sort_mode              = SV_SORT_NAME_ASC;
    sv_strlcpy ( cfg->language, "zh_CN", sizeof ( cfg->language ) );
    cfg->active_cloud               = SV_CLOUD_NONE;
    cfg->redundant_cloud_backup     = false;
    cfg->scheduled_sync_enabled     = false;
    cfg->scheduled_type             = SV_SCHED_TYPE_INTERVAL;
    cfg->scheduled_interval_min     = 60;
    cfg->scheduled_hour             = 22;
    cfg->scheduled_minute           = 0;
    cfg->scheduled_action           = SV_SCHED_BACKUP_AND_UPLOAD;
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
        sv_strlcpy ( out, it->valuestring, cap );
}

static void json_get_secret ( const cJSON* obj, const char* enc_key, const char* plain_key, char* out, size_t cap )
{
    const cJSON* enc = cJSON_GetObjectItemCaseSensitive ( obj, enc_key );
    if ( cJSON_IsString ( enc ) && enc->valuestring && enc->valuestring[ 0 ] )
    {
        char* dec = sv_secret_unprotect_str ( enc->valuestring );
        if ( dec )
        {
            sv_strlcpy ( out, dec, cap );
            sv_secure_zero ( dec, strlen ( dec ) );
            free ( dec );
            return;
        }
    }
    const cJSON* pl = cJSON_GetObjectItemCaseSensitive ( obj, plain_key );
    if ( cJSON_IsString ( pl ) && pl->valuestring )
        sv_strlcpy ( out, pl->valuestring, cap );
}

static void parse_oauth_cfg ( const cJSON* obj, SvOAuthCloudConfig* oc )
{
    if ( !cJSON_IsObject ( obj ) )
        return;
    const cJSON* it;
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( obj, "enabled" ) ) && cJSON_IsBool ( it ) )
        oc->enabled = cJSON_IsTrue ( it );
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( obj, "use_local_sync" ) ) && cJSON_IsBool ( it ) )
        oc->use_local_sync = cJSON_IsTrue ( it );
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( obj, "force_api_mode" ) ) && cJSON_IsBool ( it ) )
        oc->force_api_mode = cJSON_IsTrue ( it );
    json_get_str ( obj, "local_sync_dir", oc->local_sync_dir, sizeof ( oc->local_sync_dir ) );
    json_get_str ( obj, "client_id", oc->client_id, sizeof ( oc->client_id ) );
    json_get_str ( obj, "remote_folder", oc->remote_folder, sizeof ( oc->remote_folder ) );
    json_get_str ( obj, "account_email", oc->account_email, sizeof ( oc->account_email ) );
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( obj, "expires_at_unix" ) ) && cJSON_IsNumber ( it ) )
    {
        oc->expires_at_unix = (uint64_t) it->valuedouble;
    }
    json_get_secret ( obj, "client_secret_enc", "client_secret", oc->client_secret, sizeof ( oc->client_secret ) );
    json_get_secret ( obj, "access_token_enc", "access_token", oc->access_token, sizeof ( oc->access_token ) );
    json_get_secret ( obj, "refresh_token_enc", "refresh_token", oc->refresh_token, sizeof ( oc->refresh_token ) );
}

static bool config_from_cjson ( SvConfig* cfg, const cJSON* root )
{
    if ( !cfg || !cJSON_IsObject ( root ) )
        return false;
    json_get_str ( root, "backup_dir", cfg->backup_dir, sizeof ( cfg->backup_dir ) );
    json_get_str ( root, "export_dir", cfg->export_dir, sizeof ( cfg->export_dir ) );
    json_get_str ( root, "db_path", cfg->db_path, sizeof ( cfg->db_path ) );

    const cJSON* it = nullptr;
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "max_backups" ) ) && cJSON_IsNumber ( it ) )
        cfg->max_backups = it->valueint > 0 ? it->valueint : 5;
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "backup_all_accounts" ) ) && cJSON_IsBool ( it ) )
        cfg->backup_all_accounts = cJSON_IsTrue ( it );
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "include_uninstalled" ) ) && cJSON_IsBool ( it ) )
        cfg->include_uninstalled = cJSON_IsTrue ( it );
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "auto_sync_after_backup" ) ) && cJSON_IsBool ( it ) )
        cfg->auto_sync_after_backup = cJSON_IsTrue ( it );
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "monitor_enabled" ) ) && cJSON_IsBool ( it ) )
        cfg->monitor_enabled = cJSON_IsTrue ( it );
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "monitor_autostart" ) ) && cJSON_IsBool ( it ) )
        cfg->monitor_autostart = cJSON_IsTrue ( it );
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "monitor_notify" ) ) && cJSON_IsBool ( it ) )
        cfg->monitor_notify = cJSON_IsTrue ( it );
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "monitor_poll_ms" ) ) && cJSON_IsNumber ( it ) )
        cfg->monitor_poll_ms = it->valueint >= 500 ? it->valueint : 2000;
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "monitor_settle_ms" ) ) && cJSON_IsNumber ( it ) )
        cfg->monitor_settle_ms = it->valueint >= 200 ? it->valueint : 1500;
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "theme" ) ) && cJSON_IsNumber ( it ) )
        cfg->theme = (SvThemeMode) it->valueint;
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "sync_mode" ) ) && cJSON_IsNumber ( it ) )
    {
        int sm = it->valueint;
        if ( sm == SV_SYNC_DOWNLOAD_ONLY )
            cfg->sync_mode = SV_SYNC_DOWNLOAD_ONLY;
        else if ( sm == SV_SYNC_BIDIRECTIONAL )
            cfg->sync_mode = SV_SYNC_BIDIRECTIONAL;
        else
            cfg->sync_mode = SV_SYNC_INCREMENTAL;
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "view_mode" ) ) && cJSON_IsNumber ( it ) )
        cfg->view_mode = ( it->valueint == SV_VIEW_LIST ) ? SV_VIEW_LIST : SV_VIEW_GRID;
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "sort_mode" ) ) && cJSON_IsNumber ( it ) )
    {
        if ( it->valueint >= SV_SORT_NAME_ASC && it->valueint <= SV_SORT_SIZE_ASC )
            cfg->sort_mode = (SvSortMode) it->valueint;
    }
    json_get_str ( root, "language", cfg->language, sizeof ( cfg->language ) );
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "active_cloud" ) ) && cJSON_IsNumber ( it ) )
        cfg->active_cloud = (SvCloudProvider) it->valueint;
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "redundant_cloud_backup" ) ) && cJSON_IsBool ( it ) )
        cfg->redundant_cloud_backup = cJSON_IsTrue ( it );
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "installed_only" ) ) && cJSON_IsBool ( it ) )
        cfg->installed_only = cJSON_IsTrue ( it );
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "scheduled_sync_enabled" ) ) && cJSON_IsBool ( it ) )
        cfg->scheduled_sync_enabled = cJSON_IsTrue ( it );
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "scheduled_type" ) ) && cJSON_IsNumber ( it ) )
        cfg->scheduled_type =
            ( it->valueint == SV_SCHED_TYPE_DAILY_AT ) ? SV_SCHED_TYPE_DAILY_AT : SV_SCHED_TYPE_INTERVAL;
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
            cfg->scheduled_action = (SvScheduleAction) v;
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "scheduled_anchor_unix" ) ) && cJSON_IsNumber ( it )
         && it->valuedouble > 0 )
        cfg->scheduled_anchor_unix = (uint64_t) it->valuedouble;
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "last_scheduled_run_unix" ) ) && cJSON_IsNumber ( it )
         && it->valuedouble > 0 )
        cfg->last_scheduled_run_unix = (uint64_t) it->valuedouble;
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
            cfg->hash_algo = sv_hash_algo_from_id ( it->valuestring );
        else if ( cJSON_IsNumber ( it ) && it->valueint >= SV_HASH_NONE && it->valueint <= SV_HASH_SHA512 )
            cfg->hash_algo = (SvHashAlgo) it->valueint;
    }
    if ( ( it = cJSON_GetObjectItemCaseSensitive ( root, "verify_on_restore" ) ) && cJSON_IsBool ( it ) )
        cfg->verify_on_restore = cJSON_IsTrue ( it );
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
        json_get_secret ( wd, "password_enc", "password", cfg->webdav.password, sizeof ( cfg->webdav.password ) );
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

    parse_oauth_cfg ( cJSON_GetObjectItemCaseSensitive ( root, "onedrive" ), &cfg->onedrive );
    parse_oauth_cfg ( cJSON_GetObjectItemCaseSensitive ( root, "gdrive" ), &cfg->gdrive );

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
    sv_i18n_set_lang ( sv_i18n_from_code ( cfg->language ) );
    return true;
}

static void add_protected_secret ( cJSON* obj, const char* enc_key, const char* plain, bool include_secrets )
{
    if ( !include_secrets || !plain || !plain[ 0 ] )
        return;
    char* enc = sv_secret_protect_str ( plain );
    if ( enc && enc[ 0 ] )
    {
        cJSON_AddStringToObject ( obj, enc_key, enc );
    }
    free ( enc );
}

static void add_oauth_json ( cJSON* parent, const char* name, const SvOAuthCloudConfig* oc, bool include_secrets )
{
    cJSON* obj = cJSON_AddObjectToObject ( parent, name );
    cJSON_AddBoolToObject ( obj, "enabled", oc->enabled );
    cJSON_AddBoolToObject ( obj, "use_local_sync", oc->use_local_sync );
    cJSON_AddBoolToObject ( obj, "force_api_mode", oc->force_api_mode );
    cJSON_AddStringToObject ( obj, "local_sync_dir", oc->local_sync_dir );
    cJSON_AddStringToObject ( obj, "client_id", oc->client_id );
    cJSON_AddStringToObject ( obj, "remote_folder", oc->remote_folder );
    cJSON_AddStringToObject ( obj, "account_email", oc->account_email );
    cJSON_AddNumberToObject ( obj, "expires_at_unix", (double) oc->expires_at_unix );
    add_protected_secret ( obj, "client_secret_enc", oc->client_secret, include_secrets );
    add_protected_secret ( obj, "access_token_enc", oc->access_token, include_secrets );
    add_protected_secret ( obj, "refresh_token_enc", oc->refresh_token, include_secrets );
}

static cJSON* config_to_cjson ( const SvConfig* cfg, bool include_secrets )
{
    cJSON* root = cJSON_CreateObject ();
    cJSON_AddStringToObject ( root, "backup_dir", cfg->backup_dir );
    cJSON_AddStringToObject ( root, "export_dir", cfg->export_dir );
    cJSON_AddStringToObject ( root, "db_path", cfg->db_path );
    cJSON_AddNumberToObject ( root, "max_backups", cfg->max_backups );
    cJSON_AddBoolToObject ( root, "backup_all_accounts", cfg->backup_all_accounts );
    cJSON_AddBoolToObject ( root, "include_uninstalled", cfg->include_uninstalled );
    cJSON_AddBoolToObject ( root, "auto_sync_after_backup", cfg->auto_sync_after_backup );
    cJSON_AddBoolToObject ( root, "monitor_enabled", cfg->monitor_enabled );
    cJSON_AddBoolToObject ( root, "monitor_autostart", cfg->monitor_autostart );
    cJSON_AddBoolToObject ( root, "monitor_notify", cfg->monitor_notify );
    cJSON_AddNumberToObject ( root, "monitor_poll_ms", cfg->monitor_poll_ms );
    cJSON_AddNumberToObject ( root, "monitor_settle_ms", cfg->monitor_settle_ms );
    cJSON_AddNumberToObject ( root, "theme", (int) cfg->theme );
    cJSON_AddNumberToObject ( root, "sync_mode", (int) cfg->sync_mode );
    cJSON_AddNumberToObject ( root, "view_mode", (int) cfg->view_mode );
    cJSON_AddNumberToObject ( root, "sort_mode", (int) cfg->sort_mode );
    cJSON_AddStringToObject ( root, "language", cfg->language );
    cJSON_AddNumberToObject ( root, "active_cloud", (int) cfg->active_cloud );
    cJSON_AddBoolToObject ( root, "redundant_cloud_backup", cfg->redundant_cloud_backup );
    cJSON_AddBoolToObject ( root, "installed_only", cfg->installed_only );
    cJSON_AddBoolToObject ( root, "scheduled_sync_enabled", cfg->scheduled_sync_enabled );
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
    add_protected_secret ( wd, "password_enc", cfg->webdav.password, include_secrets );

    cJSON* rc = cJSON_AddObjectToObject ( root, "rclone" );
    cJSON_AddBoolToObject ( rc, "enabled", cfg->rclone.enabled );
    cJSON_AddStringToObject ( rc, "remote", cfg->rclone.remote );
    cJSON_AddStringToObject ( rc, "config_path", cfg->rclone.config_path );

    add_oauth_json ( root, "onedrive", &cfg->onedrive, include_secrets );
    add_oauth_json ( root, "gdrive", &cfg->gdrive, include_secrets );

    if ( cfg->install_override_ids.count > 0 && cfg->install_override_ids.count == cfg->install_override_paths.count )
    {
        cJSON* ov = cJSON_AddObjectToObject ( root, "install_path_overrides" );
        for ( size_t i = 0; i < cfg->install_override_ids.count; ++i )
        {
            cJSON_AddStringToObject (
                ov,
                cfg->install_override_ids.items[ i ],
                cfg->install_override_paths.items[ i ]
            );
        }
    }
    return root;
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
        sv_cloud_auto_resolve_modes ( cfg );
        return false;
    }
    cJSON* root = sv_json_parse ( text, 0 );
    free ( text );
    if ( !root )
    {
        sv_cloud_auto_resolve_modes ( cfg );
        return false;
    }
    bool ok = config_from_cjson ( cfg, root );
    cJSON_Delete ( root );
    return ok;
}

// The user may edit settings while the background service is still syncing.
// Update only the completion time of the same schedule, never a stale copy of the full config.
static bool save_config_locked ( const SvConfig* cfg, const char* path, bool completion )
{
    char*  text = nullptr;
    cJSON* old  = nullptr;
    if ( sv_read_entire_file ( path, &text, nullptr ) )
    {
        old = sv_json_parse ( text, 0 );
        sv_secure_zero ( text, strlen ( text ) );
        free ( text );
    }
    const cJSON* anchor = cJSON_GetObjectItemCaseSensitive ( old, "scheduled_anchor_unix" );
    bool same_anchor = ( cJSON_IsNumber ( anchor ) ? anchor->valuedouble : 0 ) == (double) cfg->scheduled_anchor_unix;
    if ( completion && ( !cJSON_IsObject ( old ) || !same_anchor ) )
    {
        bool changed = cJSON_IsObject ( old );
        cJSON_Delete ( old );
        return changed;
    }
    cJSON* root = completion ? old : config_to_cjson ( cfg, true );
    if ( !root )
    {
        cJSON_Delete ( old );
        return false;
    }
    const cJSON* last   = cJSON_GetObjectItemCaseSensitive ( old, "last_scheduled_run_unix" );
    double       latest = (double) cfg->last_scheduled_run_unix;
    if ( same_anchor && cJSON_IsNumber ( last ) && last->valuedouble > latest )
        latest = last->valuedouble;
    if ( !completion )
        cJSON_Delete ( old );
    cJSON_DeleteItemFromObjectCaseSensitive ( root, "last_scheduled_run_unix" );
    char* printed =
        cJSON_AddNumberToObject ( root, "last_scheduled_run_unix", latest ) ? cJSON_Print ( root ) : nullptr;
    cJSON_Delete ( root );
    if ( !printed )
        return false;
    bool ok = sv_write_entire_file_atomic ( path, printed, strlen ( printed ) );
    sv_secure_zero ( printed, strlen ( printed ) );
    free ( printed );
    return ok;
}

static bool save_config ( const SvConfig* cfg, const char* path_override, bool completion )
{
    if ( !cfg )
        return false;
    char path[ SV_MAX_PATH ], dir[ SV_MAX_PATH ];
    if ( path_override && path_override[ 0 ] )
        sv_strlcpy ( path, path_override, sizeof ( path ) );
    else
        get_default_config_path ( path, sizeof ( path ) );
    sv_path_dirname ( dir, sizeof ( dir ), path );
    if ( dir[ 0 ] && !sv_ensure_dir ( dir ) )
        return false;
    int lock = open ( dir[ 0 ] ? dir : ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC );
    if ( lock < 0 )
        return false;
    bool ok = flock ( lock, LOCK_EX ) == 0 && save_config_locked ( cfg, path, completion );
    close ( lock );
    return ok;
}

bool sv_config_save ( const SvConfig* cfg, const char* path_override )
{
    return save_config ( cfg, path_override, false );
}

bool sv_config_record_schedule_run ( const SvConfig* cfg )
{
    return save_config ( cfg, nullptr, true );
}

bool sv_config_export ( const SvConfig* cfg, const char* out_json_path, bool include_secrets )
{
    if ( !cfg || !out_json_path )
        return false;
    cJSON* root = config_to_cjson ( cfg, include_secrets );
    if ( !root )
        return false;
    char* printed = cJSON_Print ( root );
    cJSON_Delete ( root );
    if ( !printed )
        return false;
    bool ok = sv_write_entire_file_atomic ( out_json_path, printed, strlen ( printed ) );
    sv_secure_zero ( printed, strlen ( printed ) );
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
    cJSON* root = sv_json_parse ( text, 0 );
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
        sv_game_entry_free ( &entries[ i ] );
    free ( entries );
}

static void parse_str_array ( const cJSON* arr, SvStrList* out )
{
    if ( !cJSON_IsArray ( arr ) )
        return;
    const cJSON* it = nullptr;
    cJSON_ArrayForEach ( it, arr )
    {
        if ( cJSON_IsString ( it ) && it->valuestring && it->valuestring[ 0 ] )
        {
            sv_strlist_push_unique_ci ( out, it->valuestring );
        }
    }
}

bool sv_custom_games_load ( const char* path_override, SvGameEntry** out_games, size_t* out_count )
{
    *out_games = nullptr;
    *out_count = 0;
    char path[ SV_MAX_PATH ];
    if ( path_override && path_override[ 0 ] )
        sv_strlcpy ( path, path_override, sizeof ( path ) );
    else
        get_default_custom_path ( path, sizeof ( path ) );

    char* text = nullptr;
    if ( !sv_read_entire_file ( path, &text, nullptr ) )
        return false;
    cJSON* root = sv_json_parse ( text, 0 );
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
        SvGameEntry* e = &arr[ idx ];
        sv_strlist_init ( &e->win_templates );
        sv_strlist_init ( &e->reg_templates );
        sv_strlist_init ( &e->exe_names );
        json_get_str ( el, "id", e->id, sizeof ( e->id ) );
        json_get_str ( el, "title", e->title, sizeof ( e->title ) );
        json_get_str ( el, "zh_cn", e->zh_cn, sizeof ( e->zh_cn ) );
        json_get_str ( el, "install_folder", e->install_folder, sizeof ( e->install_folder ) );
        json_get_str ( el, "install_path", e->install_path, sizeof ( e->install_path ) );
        json_get_str ( el, "steam_id", e->steam_id, sizeof ( e->steam_id ) );
        json_get_str ( el, "platform", e->platform, sizeof ( e->platform ) );
        json_get_str ( el, "poster_path", e->poster_path, sizeof ( e->poster_path ) );
        if ( !e->platform[ 0 ] )
            sv_strlcpy ( e->platform, "Custom", sizeof ( e->platform ) );
        e->is_custom    = true;
        const cJSON* am = cJSON_GetObjectItemCaseSensitive ( el, "auto_monitor" );
        e->auto_monitor = cJSON_IsBool ( am ) ? cJSON_IsTrue ( am ) : true;
        parse_str_array ( cJSON_GetObjectItemCaseSensitive ( el, "win_templates" ), &e->win_templates );
        parse_str_array ( cJSON_GetObjectItemCaseSensitive ( el, "save_paths" ), &e->win_templates );
        parse_str_array ( cJSON_GetObjectItemCaseSensitive ( el, "reg_templates" ), &e->reg_templates );
        parse_str_array ( cJSON_GetObjectItemCaseSensitive ( el, "exe_names" ), &e->exe_names );
        if ( e->id[ 0 ] && e->title[ 0 ] )
            ++idx;
        else
            sv_game_entry_free ( e );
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
        const SvGameEntry* e   = &games[ i ];
        cJSON*             obj = cJSON_CreateObject ();
        cJSON_AddStringToObject ( obj, "id", e->id );
        cJSON_AddStringToObject ( obj, "title", e->title );
        cJSON_AddStringToObject ( obj, "zh_cn", e->zh_cn );
        cJSON_AddStringToObject ( obj, "install_folder", e->install_folder );
        cJSON_AddStringToObject ( obj, "install_path", e->install_path );
        cJSON_AddStringToObject ( obj, "steam_id", e->steam_id );
        cJSON_AddStringToObject ( obj, "platform", e->platform[ 0 ] ? e->platform : "Custom" );
        if ( e->poster_path[ 0 ] )
            cJSON_AddStringToObject ( obj, "poster_path", e->poster_path );
        cJSON_AddBoolToObject ( obj, "auto_monitor", e->auto_monitor );

        cJSON* wt = cJSON_AddArrayToObject ( obj, "win_templates" );
        for ( size_t j = 0; j < e->win_templates.count; ++j )
            cJSON_AddItemToArray ( wt, cJSON_CreateString ( e->win_templates.items[ j ] ) );
        cJSON* rt = cJSON_AddArrayToObject ( obj, "reg_templates" );
        for ( size_t j = 0; j < e->reg_templates.count; ++j )
            cJSON_AddItemToArray ( rt, cJSON_CreateString ( e->reg_templates.items[ j ] ) );
        cJSON* ex = cJSON_AddArrayToObject ( obj, "exe_names" );
        for ( size_t j = 0; j < e->exe_names.count; ++j )
            cJSON_AddItemToArray ( ex, cJSON_CreateString ( e->exe_names.items[ j ] ) );
        cJSON_AddItemToArray ( root, obj );
    }

    char* printed = cJSON_Print ( root );
    cJSON_Delete ( root );
    if ( !printed )
        return false;
    bool ok = sv_write_entire_file_atomic ( path, printed, strlen ( printed ) );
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
        return false;
    cJSON* root = sv_json_parse ( text, 0 );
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
    cJSON* dis  = cJSON_AddArrayToObject ( root, "disabled" );
    if ( enabled_ids )
    {
        for ( size_t i = 0; i < enabled_ids->count; ++i )
            cJSON_AddItemToArray ( en, cJSON_CreateString ( enabled_ids->items[ i ] ) );
    }
    if ( disabled_ids )
    {
        for ( size_t i = 0; i < disabled_ids->count; ++i )
            cJSON_AddItemToArray ( dis, cJSON_CreateString ( disabled_ids->items[ i ] ) );
    }
    char* printed = cJSON_Print ( root );
    cJSON_Delete ( root );
    if ( !printed )
        return false;
    bool ok = sv_write_entire_file_atomic ( path, printed, strlen ( printed ) );
    free ( printed );
    return ok;
}

static void get_autostart_desktop_path ( char* out, size_t cap )
{
    char home[ SV_MAX_PATH ];
    sv_get_home_dir ( home, sizeof ( home ) );
    sv_path_join ( out, cap, home, ".config/autostart/gs.desktop" );
}

static void get_legacy_autostart_desktop_path ( char* out, size_t cap )
{
    char home[ SV_MAX_PATH ];
    sv_get_home_dir ( home, sizeof ( home ) );
    sv_path_join ( out, cap, home, ".config/autostart/gamesaver-agent.desktop" );
}

bool sv_set_agent_autostart ( bool enable, const char* agent_exe_path )
{
    char desktop_path[ SV_MAX_PATH ], legacy_path[ SV_MAX_PATH ];
    get_autostart_desktop_path ( desktop_path, sizeof ( desktop_path ) );
    get_legacy_autostart_desktop_path ( legacy_path, sizeof ( legacy_path ) );
    if ( !enable )
    {
        unlink ( legacy_path );
        unlink ( desktop_path );
        const char* sc1[] = { "systemctl", "--user", "disable", "gs.service", nullptr };
        const char* sc2[] = { "systemctl", "--user", "disable", "gamesaver-agent.service", nullptr };
        sv_exec_capture ( sc1, nullptr, 0, 2000 );
        sv_exec_capture ( sc2, nullptr, 0, 2000 );
        return true;
    }

    char resolved_exe[ SV_MAX_PATH ] = "";
    if ( agent_exe_path && agent_exe_path[ 0 ] )
        sv_strlcpy ( resolved_exe, agent_exe_path, sizeof ( resolved_exe ) );
    else if ( !sv_agent_executable ( resolved_exe, sizeof ( resolved_exe ) ) )
        return false;

    if ( !agent_exe_path && sv_file_exists ( "/usr/lib/systemd/user/gs.service" ) )
    {
        const char* enable_service[] = { "systemctl", "--user", "enable", "gs.service", nullptr };
        if ( sv_exec_capture ( enable_service, nullptr, 0, 2000 ) == 0 )
        {
            unlink ( legacy_path );
            unlink ( desktop_path );
            return true;
        }
    }

    char content[ SV_MAX_PATH + 256 ];
    snprintf (
        content,
        sizeof ( content ),
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Name=GameSaver\n"
        "Comment=GameSaver automatic save backup daemon (gs)\n"
        "Exec=\"%s\"\n"
        "Terminal=false\n"
        "X-GNOME-Autostart-enabled=true\n",
        resolved_exe
    );
    bool ok = sv_write_entire_file_atomic ( desktop_path, content, strlen ( content ) );
    if ( ok )
        unlink ( legacy_path );
    return ok;
}

bool sv_is_agent_autostart_enabled ( void )
{
    char desktop_path[ SV_MAX_PATH ], legacy_path[ SV_MAX_PATH ];
    get_autostart_desktop_path ( desktop_path, sizeof ( desktop_path ) );
    get_legacy_autostart_desktop_path ( legacy_path, sizeof ( legacy_path ) );
    if ( sv_file_exists ( legacy_path ) || sv_file_exists ( desktop_path ) )
        return true;
    char        buf[ 128 ] = "";
    const char* sc1[]      = { "systemctl", "--user", "is-enabled", "gs.service", nullptr };
    if ( sv_exec_capture ( sc1, buf, sizeof ( buf ), 1500 ) == 0 && strncmp ( buf, "enabled", 7 ) == 0 )
    {
        return true;
    }
    buf[ 0 ]          = '\0';
    const char* sc2[] = { "systemctl", "--user", "is-enabled", "gamesaver-agent.service", nullptr };
    if ( sv_exec_capture ( sc2, buf, sizeof ( buf ), 1500 ) == 0 && strncmp ( buf, "enabled", 7 ) == 0 )
    {
        return true;
    }
    return false;
}

bool sv_config_set_install_override ( SvConfig* cfg, const char* game_id, const char* install_dir )
{
    if ( !cfg || !game_id || !game_id[ 0 ] )
        return false;
    if ( !install_dir || !install_dir[ 0 ] )
        return sv_config_clear_install_override ( cfg, game_id );

    char norm_dir[ SV_MAX_PATH ];
    sv_strlcpy ( norm_dir, install_dir, sizeof ( norm_dir ) );
    sv_path_normalize ( norm_dir );

    for ( size_t i = 0; i < cfg->install_override_ids.count && i < cfg->install_override_paths.count; ++i )
    {
        if ( sv_strcasecmp ( cfg->install_override_ids.items[ i ], game_id ) == 0 )
        {
            char* copy = strdup ( norm_dir );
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
