#pragma once

#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if !defined( __x86_64__ ) && !defined( _M_X64 ) && !defined( __amd64__ )
#error GameSaver requires an x86_64 target
#endif
static_assert ( sizeof ( void* ) == 8, "GameSaver requires 64-bit pointers" );

#ifndef SV_APP_VERSION
#define SV_APP_VERSION "1.3.1"
#endif
#ifndef SV_APP_VERSION_TAG
#define SV_APP_VERSION_TAG "v" SV_APP_VERSION
#endif
#ifndef SV_DATADIR
#define SV_DATADIR "/usr/share/gamesaver"
#endif

#define SV_MAX_PATH 1024
#define SV_MAX_NAME 256
#define SV_MAX_ID   64

typedef enum SvStatus
{
    SV_OK            = 0,
    SV_ERR_INVALID   = -1,
    SV_ERR_IO        = -2,
    SV_ERR_NET       = -3,
    SV_ERR_AUTH      = -4,
    SV_ERR_PARSE     = -5,
    SV_ERR_NOT_FOUND = -6,
    SV_ERR_CONFLICT  = -7,
    SV_ERR_CANCELLED = -8,
    SV_ERR_QUOTA     = -9,
    SV_ERR_BUSY      = -10,
} SvStatus;

typedef enum SvPathType
{
    SV_PATH_FILE = 0,
    SV_PATH_DIR  = 1,
    SV_PATH_REG  = 2,
} SvPathType;

typedef enum SvCloudProvider
{
    SV_CLOUD_NONE     = 0,
    SV_CLOUD_WEBDAV   = 1,
    SV_CLOUD_ONEDRIVE = 2,
    SV_CLOUD_GDRIVE   = 3,
    SV_CLOUD_RCLONE   = 4,
} SvCloudProvider;

typedef enum SvThemeMode
{
    SV_THEME_SYSTEM = 0,
    SV_THEME_DARK   = 1,
    SV_THEME_LIGHT  = 2,
} SvThemeMode;

typedef enum SvSyncMode
{
    SV_SYNC_INCREMENTAL   = 0,
    SV_SYNC_BIDIRECTIONAL = 1,
    SV_SYNC_DOWNLOAD_ONLY = 2,
} SvSyncMode;

typedef enum SvScheduleType
{
    SV_SCHED_TYPE_INTERVAL = 0,
    SV_SCHED_TYPE_DAILY_AT = 1,
} SvScheduleType;

typedef enum SvScheduleAction
{
    SV_SCHED_BACKUP_AND_UPLOAD   = 0,
    SV_SCHED_CLOUD_UPLOAD_ONLY   = 1,
    SV_SCHED_CLOUD_SYNC_BIDIR    = 2,
    SV_SCHED_CLOUD_DOWNLOAD_ONLY = 3,
} SvScheduleAction;

typedef enum SvProgressPhase
{
    SV_PROG_NONE           = 0,
    SV_PROG_LOCAL_BACKUP   = 1,
    SV_PROG_CLOUD_SCAN     = 2,
    SV_PROG_CLOUD_UPLOAD   = 3,
    SV_PROG_CLOUD_DOWNLOAD = 4,
} SvProgressPhase;

typedef struct SvProgressInfo
{
    SvProgressPhase phase;
    char            mode_label[ 64 ];
    char            cur_game_title[ SV_MAX_NAME ];
    char            cur_provider[ 32 ];
    int             cur_done;
    int             cur_total;
    int             overall_games_done;
    int             overall_games_total;
    int             overall_items_done;
    int             overall_items_total;
} SvProgressInfo;

typedef void ( *SvProgressFn ) ( void* ctx, const SvProgressInfo* info );

typedef enum SvViewMode
{
    SV_VIEW_GRID = 0,
    SV_VIEW_LIST = 1,
} SvViewMode;

typedef enum SvSortMode
{
    SV_SORT_NAME_ASC        = 0,
    SV_SORT_NAME_DESC       = 1,
    SV_SORT_SAVE_TIME       = 2,
    SV_SORT_BACKUP_TIME     = 3,
    SV_SORT_SAVE_TIME_ASC   = 4,
    SV_SORT_BACKUP_TIME_ASC = 5,
    SV_SORT_SIZE_DESC       = 6,
    SV_SORT_SIZE_ASC        = 7,
} SvSortMode;

typedef struct SvStrList
{
    char** items;
    size_t count;
    size_t cap;
} SvStrList;

typedef struct SvResolvedPath
{
    char       template_str[ SV_MAX_PATH ];
    char       prefix_key[ 65 ]; // Native or a known Wine prefix fingerprint. Empty for legacy backups.
    char       final_template[ SV_MAX_PATH ];
    char       resolved[ SV_MAX_PATH ];
    SvPathType type;
    uint64_t   size_bytes;
    uint64_t   mtime_ms;
} SvResolvedPath;

typedef struct SvGameEntry
{
    char      id[ SV_MAX_ID ];
    char      title[ SV_MAX_NAME ];
    char      zh_cn[ SV_MAX_NAME ];
    char      install_folder[ SV_MAX_NAME ];
    char      install_path[ SV_MAX_PATH ];
    char      steam_id[ 32 ];
    char      gog_id[ 32 ];
    char      platform[ 64 ];
    char      poster_path[ SV_MAX_PATH ];
    SvStrList win_templates;
    SvStrList reg_templates;
    SvStrList exe_names;
    bool      is_custom;
    bool      is_installed;
    bool      auto_monitor;
} SvGameEntry;

typedef struct SvDetectedGame
{
    SvGameEntry     entry;
    SvResolvedPath* paths;
    size_t          path_count;
    uint64_t        save_size;
    uint64_t        latest_mtime_ms;
    char            latest_backup_str[ 32 ];
    bool            running_now;
} SvDetectedGame;

typedef struct SvBackupPathMeta
{
    char       folder_name[ 64 ];
    char       template_str[ SV_MAX_PATH ];
    char       prefix_key[ 65 ]; // Native or a known Wine prefix fingerprint. Empty for legacy backups.
    char       install_folder[ SV_MAX_NAME ];
    SvPathType type;
} SvBackupPathMeta;

typedef enum SvHashAlgo
{
    SV_HASH_NONE   = 0,
    SV_HASH_CRC32  = 1,
    SV_HASH_XXH64  = 2,
    SV_HASH_MD5    = 3,
    SV_HASH_SHA1   = 4,
    SV_HASH_SHA256 = 5,
    SV_HASH_SHA512 = 6,
} SvHashAlgo;

typedef struct SvBackupVersion
{
    char              game_id[ SV_MAX_ID ];
    char              game_title[ SV_MAX_NAME ];
    char              version_id[ 32 ];
    char              full_path[ SV_MAX_PATH ];
    char              note[ 256 ];
    char              source_fingerprint[ 65 ];
    char              content_sha256[ 65 ];
    int               progress_schema;
    bool              mixed_progress;
    uint64_t          size_bytes;
    uint64_t          created_ms;
    uint64_t          latest_save_mtime_ms;
    bool              is_permanent;
    SvHashAlgo        hash_algo;
    char              checksum[ 132 ];
    int               verify_state;
    SvBackupPathMeta* paths;
    size_t            path_count;
} SvBackupVersion;

typedef struct SvBackupGameGroup
{
    char             game_id[ SV_MAX_ID ];
    char             game_title[ SV_MAX_NAME ];
    SvBackupVersion* versions;
    size_t           version_count;
    uint64_t         total_size;
} SvBackupGameGroup;

typedef struct SvLauncherInfo
{
    char steam_path[ SV_MAX_PATH ];
    char steam_id64[ 32 ];
    char steam_account_id[ 32 ];
    char steam_account_name[ 128 ];
    char steam_persona_name[ 128 ];

    SvStrList steam_roots;       // All detected Steam roots (~/.steam/steam, Flatpak, etc.)
    SvStrList steam_lib_roots;   // All Steam library roots (containing steamapps/)
    SvStrList install_roots;     // .../steamapps/common
    SvStrList installed_folders; // Folder basenames under install_roots
    SvStrList installed_paths;   // Full paths to installed game folders
    SvStrList steam_app_ids;     // Installed Steam AppIDs
    SvStrList steam_app_names;   // Parallel: Steam App names
    SvStrList steam_app_dirs;    // Parallel: full install dir path
    SvStrList steam_app_compat;  // Parallel: compatdata/<appid>/pfx path (if exists)

    // Non-Steam launchers: Heroic (GOG/Epic/Amazon/sideload), Lutris, Bottles, default Wine.
    SvStrList wine_prefixes;    // Detected Wine/Proton prefixes (dirs containing drive_c)
    SvStrList wine_prefix_srcs; // Parallel: "Wine" | "Heroic" | "Lutris" | "Bottles"
    SvStrList ext_ids;          // Launcher game ids (Heroic appName, Lutris slug, Bottles program id)
    SvStrList ext_names;        // Parallel: display title
    SvStrList ext_dirs;         // Parallel: install directory (may be empty)
    SvStrList ext_prefixes;     // Parallel: wine prefix dir (may be empty)
    SvStrList ext_srcs;         // Parallel: launcher name
} SvLauncherInfo;

typedef struct SvWebDavConfig
{
    bool enabled;
    char url[ 512 ];
    char username[ 128 ];
    char password[ 256 ];
} SvWebDavConfig;

typedef struct SvRcloneConfig
{
    bool enabled;
    char remote[ 512 ];
    char config_path[ SV_MAX_PATH ];
} SvRcloneConfig;

typedef struct SvOAuthCloudConfig
{
    bool     enabled;
    bool     use_local_sync;
    bool     force_api_mode;
    char     local_sync_dir[ SV_MAX_PATH ];
    char     client_id[ 256 ];
    char     client_secret[ 256 ];
    char     access_token[ 2048 ];
    char     refresh_token[ 1024 ];
    uint64_t expires_at_unix;
    char     account_email[ 128 ];
    char     remote_folder[ 256 ];
} SvOAuthCloudConfig;

typedef struct SvConfig
{
    char               backup_dir[ SV_MAX_PATH ];
    char               export_dir[ SV_MAX_PATH ];
    char               db_path[ SV_MAX_PATH ];
    int                max_backups;
    bool               backup_all_accounts;
    bool               include_uninstalled;
    bool               installed_only;
    bool               auto_sync_after_backup;
    bool               monitor_enabled;
    bool               monitor_autostart;
    bool               monitor_notify;
    int                monitor_poll_ms;
    int                monitor_settle_ms;
    SvThemeMode        theme;
    SvSyncMode         sync_mode;
    SvViewMode         view_mode;
    SvSortMode         sort_mode;
    char               language[ 16 ];
    SvCloudProvider    active_cloud;
    bool               redundant_cloud_backup;
    bool               scheduled_sync_enabled;
    SvScheduleType     scheduled_type;
    int                scheduled_interval_min;
    int                scheduled_hour;
    int                scheduled_minute;
    SvScheduleAction   scheduled_action;
    uint64_t           scheduled_anchor_unix;
    uint64_t           last_scheduled_run_unix;
    int                local_backup_concurrency;
    int                cloud_upload_concurrency;
    int                cloud_download_concurrency;
    SvHashAlgo         hash_algo;
    bool               verify_on_restore;
    int                log_max_days;
    int                log_max_total_mb;
    SvWebDavConfig     webdav;
    SvOAuthCloudConfig onedrive;
    SvOAuthCloudConfig gdrive;
    SvRcloneConfig     rclone;
    SvStrList          install_override_ids;
    SvStrList          install_override_paths;
} SvConfig;

struct cJSON* sv_json_parse ( const char* text, size_t length );
void sv_parallel_for ( size_t count, int limit, void ( *work ) ( void* context, size_t index ), void* context );

void sv_strlist_init ( SvStrList* list );
void sv_strlist_free ( SvStrList* list );
bool sv_strlist_push ( SvStrList* list, const char* s );
bool sv_strlist_push_unique_ci ( SvStrList* list, const char* s );
bool sv_strlist_contains_ci ( const SvStrList* list, const char* s );

void        sv_strlcpy ( char* dst, const char* src, size_t cap );
int         sv_strcasecmp ( const char* a, const char* b );
int         sv_strncasecmp ( const char* a, const char* b, size_t n );
const char* sv_strcasestr ( const char* haystack, const char* needle );
void        sv_path_normalize ( char* path );
void        sv_path_join ( char* out, size_t cap, const char* a, const char* b );
void        sv_path_dirname ( char* out, size_t cap, const char* path );
const char* sv_path_basename ( const char* path );

// XDG & environment-aware directories
void sv_get_home_dir ( char* out, size_t cap );
void sv_get_config_dir ( char* out, size_t cap );
void sv_get_data_dir ( char* out, size_t cap );
void sv_get_cache_dir ( char* out, size_t cap );
void sv_get_appdata_dir ( char* out, size_t cap ); // Compatibility alias -> sv_get_config_dir
void sv_get_runtime_dir ( char* out, size_t cap );
void sv_get_exe_dir ( char* out, size_t cap );

// Filesystem helpers
bool sv_file_exists ( const char* path );
bool sv_dir_exists ( const char* path );
bool sv_path_exists ( const char* path );
bool sv_ensure_dir ( const char* path );
bool sv_ensure_writable_tree ( const char* path );
bool sv_copy_file ( const char* src, const char* dst );
bool sv_copy_file_atomic_sync ( const char* src, const char* dst, char* out_sha256, size_t hex_cap );
bool sv_copy_tree ( const char* src_dir, const char* dst_dir );
bool sv_remove_tree ( const char* path );
void sv_walk_stats (
    const char* path,
    bool        ignore_backup_info,
    uint64_t*   out_size,
    uint64_t*   out_mtime_ms,
    uint64_t*   out_files
);
bool     sv_read_entire_file ( const char* path, char** out_buf, size_t* out_len );
bool     sv_write_entire_file ( const char* path, const void* data, size_t len );
bool     sv_write_entire_file_atomic ( const char* path, const void* data, size_t len );
void     sv_format_size ( uint64_t bytes, char* out, size_t cap );
void     sv_format_time_ms ( uint64_t unix_ms, char* out, size_t cap );
void     sv_format_version_now ( char* out, size_t cap );
void     sv_format_timestamp_id ( uint64_t unix_ms, char* out, size_t cap );
void     sv_format_version_display ( const char* ver_id, char* out, size_t cap );
uint64_t sv_now_unix_ms ( void );
uint64_t sv_now_unix_sec ( void );
uint64_t sv_file_mtime_ms ( const char* path );

// Glob matching (*, ?, **)
bool sv_glob_match_ci ( const char* pattern, const char* text );
void sv_glob_expand ( const char* pattern, SvStrList* out_paths );

// Crypto, Base64, URL, local secret protection
bool        sv_sha256_bytes ( const void* data, size_t len, uint8_t out_hash[ 32 ] );
void        sv_bytes_to_hex ( const uint8_t* bytes, size_t len, char* out_hex );
bool        sv_sha256_file_hex ( const char* path, char out_hex[ 65 ] );
const char* sv_hash_algo_id ( SvHashAlgo algo );
const char* sv_hash_algo_label ( SvHashAlgo algo );
SvHashAlgo  sv_hash_algo_from_id ( const char* id );
bool        sv_hash_bytes_hex ( SvHashAlgo algo, const void* data, size_t len, char* out_hex, size_t hex_cap );
bool        sv_hash_file_hex ( SvHashAlgo algo, const char* path, char* out_hex, size_t hex_cap );
char*       sv_base64_encode ( const uint8_t* data, size_t len, bool url_safe );
bool        sv_base64_decode ( const char* b64, uint8_t** out_data, size_t* out_len );
void        sv_url_encode ( const char* in, char* out, size_t cap );
bool        sv_random_bytes ( uint8_t* out, size_t len );
char*       sv_secret_protect_str ( const char* plain );
char*       sv_secret_unprotect_str ( const char* cipher );

// Safe subprocess execution (no shell)
int  sv_exec_capture ( const char* const argv[], char* out_buf, size_t out_cap, int timeout_ms );
bool sv_which_exe ( const char* name, char* out, size_t cap );
void sv_secure_zero ( void* ptr, size_t len );
