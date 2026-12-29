#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if !defined( __x86_64__ ) && !defined( _M_X64 )
#error SaveVault requires an x64 target
#endif
static_assert ( sizeof ( void* ) == 8, "SaveVault requires 64-bit pointers" );

#ifdef _WIN32
// clang-format off
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// clang-format on
#endif

#ifndef SV_APP_VERSION
#define SV_APP_VERSION "1.5.2"
#endif
#ifndef SV_APP_VERSION_TAG
#define SV_APP_VERSION_TAG "v1.5.2"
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
    SV_SYNC_DOWNLOAD_ONLY = 2, // Never upload, prune, or replace live files.
} SvSyncMode;

typedef enum SvScheduleType
{
    SV_SCHED_TYPE_INTERVAL = 0, // Every N minutes
    SV_SCHED_TYPE_DAILY_AT = 1, // Specific daily local clock time (HH:MM)
} SvScheduleType;

typedef enum SvScheduleAction
{
    SV_SCHED_BACKUP_AND_UPLOAD   = 0, // Local backup + upload only
    SV_SCHED_CLOUD_UPLOAD_ONLY   = 1, // Upload existing local backups only
    SV_SCHED_CLOUD_SYNC_BIDIR    = 2, // Bidirectional cloud sync
    SV_SCHED_CLOUD_DOWNLOAD_ONLY = 3, // Download-only cloud sync
} SvScheduleAction;

typedef enum SvAutoBackupMode
{
    SV_AUTO_BACKUP_IMMEDIATE = 0,
    SV_AUTO_BACKUP_SCHEDULED = 1,
} SvAutoBackupMode;

typedef enum SvProgressPhase
{
    SV_PROG_NONE           = 0,
    SV_PROG_LOCAL_BACKUP   = 1,
    SV_PROG_CLOUD_SCAN     = 2,
    SV_PROG_CLOUD_UPLOAD   = 3,
    SV_PROG_CLOUD_DOWNLOAD = 4,
    SV_PROG_CLOUD_PRUNE    = 5,
} SvProgressPhase;

typedef struct SvProgressInfo
{
    SvProgressPhase phase;
    char            mode_label[ 64 ];
    char            cur_game_title[ SV_MAX_NAME ];
    char            cur_provider[ 32 ];
    SvCloudProvider provider;
    // Work completed on this provider only. Cross-cloud version counts stay separate.
    int  provider_done;
    int  provider_total;
    bool provider_active;
    bool remote_scan;
    bool up_to_date;
    int  cur_done;
    int  cur_total;
    int  overall_games_done;
    int  overall_games_total;
    int  overall_items_done;
    int  overall_items_total;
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

typedef enum SvRestoreSortMode
{
    SV_RSORT_BACKUP_NEW = 0,
    SV_RSORT_BACKUP_OLD = 1,
    SV_RSORT_NAME_ASC   = 2,
    SV_RSORT_NAME_DESC  = 3,
    SV_RSORT_SIZE_DESC  = 4,
    SV_RSORT_SIZE_ASC   = 5,
    SV_RSORT_COUNT_DESC = 6,
    SV_RSORT_COUNT_ASC  = 7,
} SvRestoreSortMode;

typedef enum
{
    SV_RVIEW_COMPACT_LIST = 0,
    SV_RVIEW_LIST         = 1,
    SV_RVIEW_SMALL_GRID   = 2,
    SV_RVIEW_LARGE_GRID   = 3,
} SvRestoreViewMode;

typedef struct SvStrList
{
    char** items;
    size_t count;
    size_t cap;
} SvStrList;

typedef struct SvResolvedPath
{
    char       template_str[ SV_MAX_PATH ];
    char       final_template[ SV_MAX_PATH ];
    char       resolved[ SV_MAX_PATH ];
    SvPathType type;
    uint64_t   size_bytes;
    uint64_t   mtime_ms;
    bool       support_only; // Can accompany a save in another path, but never establishes progress.
} SvResolvedPath;

typedef struct SvGameEntry
{
    char      id[ SV_MAX_ID ]; // e.g. "steam:1245620" or "pcgw:12345" or "custom:<uuid>"
    char      title[ SV_MAX_NAME ];
    char      zh_cn[ SV_MAX_NAME ];
    char      install_folder[ SV_MAX_NAME ];
    char      install_path[ SV_MAX_PATH ];
    char      steam_id[ 32 ];
    char      gog_id[ 32 ];
    char      platform[ 64 ];             // e.g. "Steam", "Epic", "Custom"
    char      poster_path[ SV_MAX_PATH ]; // Optional custom or cached poster image path
    SvStrList win_templates;
    SvStrList reg_templates;
    SvStrList exe_names; // Known executables for background monitor
    bool      is_custom;
    bool      is_installed;
    bool      auto_monitor; // Enabled in background monitor
} SvGameEntry;

typedef struct SvDetectedGame
{
    SvGameEntry     entry;
    SvResolvedPath* paths;
    size_t          path_count;
    uint64_t        save_size;
    uint64_t        latest_mtime_ms;
    char            latest_backup_str[ 32 ]; // "YYYY-MM-DD HH:mm:ss" or ""
    bool            running_now;
} SvDetectedGame;

typedef struct SvBackupPathMeta
{
    char       folder_name[ 64 ]; // "path1", "path2"
    char       template_str[ SV_MAX_PATH ];
    char       source_template[ SV_MAX_PATH ]; // Original template before wildcard expansion (optional)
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
    char              version_id[ 32 ]; // "YYYY-MM-DD_HH-mm-ss"
    char              full_path[ SV_MAX_PATH ];
    char              note[ 256 ];
    char              source_fingerprint[ 65 ]; // Hex fingerprint of source save content ("" for legacy backups)
    uint64_t          size_bytes;
    uint64_t          created_ms;
    uint64_t          latest_save_mtime_ms;
    bool              is_permanent;
    bool              present_on_cloud; // Session only: seen while listing this sync's remote versions.
    SvHashAlgo        hash_algo;        // SV_HASH_NONE for legacy backups without checksum
    char              checksum[ 132 ];  // Hex digest of the whole version tree
    int               verify_state;     // Session only: 0 = unchecked, 1 = OK, -1 = mismatch
    SvBackupPathMeta* paths;
    size_t            path_count;
    int               progress_schema; // 0 = legacy or generic, 1 = fingerprint and clock derived from primary saves.
    char              content_sha256[ 65 ]; // SHA-256 of the complete payload, including companions.
    bool              mixed_progress;       // Unsplittable primary save. Only restore on explicit request.
} SvBackupVersion;

typedef struct SvBackupGameGroup
{
    char             game_id[ SV_MAX_ID ];
    char             game_title[ SV_MAX_NAME ];
    SvBackupVersion* versions; // Sorted newest first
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

    char ubisoft_path[ SV_MAX_PATH ];
    char ubisoft_uid[ 64 ];

    char ea_path[ SV_MAX_PATH ];
    char ea_uid[ 64 ];

    char epic_uid[ 64 ];
    char gog_uid[ 32 ];
    char xbox_uid[ 64 ];
    char rockstar_uid[ 64 ];
    char battlenet_path[ SV_MAX_PATH ];

    SvStrList install_roots;     // e.g. D:\SteamLibrary\steamapps\common
    SvStrList installed_folders; // Pre-enumerated folder basenames under install_roots
    SvStrList installed_paths;   // Parallel: full path to each installed folder
    SvStrList install_subdirs;   // First-level directories for matching game-relative save paths
    SvStrList steam_app_ids;     // Installed Steam AppIDs
    SvStrList steam_app_names;   // Parallel: Steam App names
    SvStrList steam_app_dirs;    // Parallel: full install dir path
    SvStrList epic_app_names;
    SvStrList epic_app_titles;
    SvStrList epic_app_dirs;
    SvStrList ea_app_dirs;
    SvStrList ubisoft_app_dirs;
    SvStrList rockstar_app_dirs;
    SvStrList xbox_app_dirs;
    SvStrList xbox_packages; // Active UWP/GDK PackageFamilyNames with non-empty SystemAppData\wgs
    SvStrList gog_app_dirs;
} SvLauncherInfo;

typedef struct SvWebDavConfig
{
    bool enabled;
    char url[ 512 ]; // e.g. https://dav.jianguoyun.com/dav/SaveVault
    char username[ 128 ];
    char password[ 256 ]; // Stored DPAPI encrypted in JSON, plain in memory
} SvWebDavConfig;

typedef struct SvRcloneConfig
{
    bool enabled;
    char remote[ 512 ];              // e.g. "gsm-webdav:GameSaver"
    char config_path[ SV_MAX_PATH ]; // Optional custom rclone.conf path; empty = default
} SvRcloneConfig;

typedef struct SvOAuthCloudConfig
{
    bool     enabled;
    bool     use_local_sync; // Auto-delegated to installed OneDrive / Google Drive desktop folder
    bool     force_api_mode; // Explicit opt-out of local desktop folder delegation (force OAuth API)
    char     local_sync_dir[ SV_MAX_PATH ];
    char     client_id[ 256 ];
    char     client_secret[ 256 ]; // Optional (required for Google Drive Desktop OAuth, not needed for OneDrive PKCE)
    char     access_token[ 2048 ];
    char     refresh_token[ 1024 ];
    uint64_t expires_at_unix;
    char     account_email[ 128 ];
    char     remote_folder[ 256 ]; // Default "game_saver"
} SvOAuthCloudConfig;

typedef struct SvConfig
{
    char               backup_dir[ SV_MAX_PATH ];
    char               export_dir[ SV_MAX_PATH ];
    char               db_path[ SV_MAX_PATH ];
    int                max_backups;
    bool               backup_all_accounts;
    bool               include_uninstalled;
    bool               installed_only; // Library shows only truly installed games (one-click toggle)
    bool               auto_backup_enabled;
    SvAutoBackupMode   auto_backup_mode;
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
    SvRestoreSortMode  restore_sort_mode;      // History/Restore left panel sort (default SV_RSORT_BACKUP_NEW)
    SvRestoreViewMode  restore_view_mode;      // History/Restore left panel view mode (default SV_RVIEW_LIST)
    bool               close_to_tray;          // Hide main window to tray on close (default false)
    bool               hide_tray_icon;         // Hide system tray icon (default false)
    bool               confirm_delete_version; // Ask before removing one local backup version
    bool               guide_seen;             // Completed or skipped the first-run guide
    char               language[ 16 ];         // "zh_CN" or "en_US"
    SvCloudProvider    active_cloud;           // Primary auto-sync provider
    bool               redundant_cloud_backup; // Sync a copy to multiple enabled cloud drives (default false)
    bool               scheduled_sync_enabled; // Periodic scheduled backup/sync enabled (default false)
    SvScheduleType     scheduled_type;         // Default SV_SCHED_TYPE_INTERVAL
    int                scheduled_interval_min; // Interval in minutes: 1..1440 (default 60)
    int                scheduled_hour;         // 0..23 (default 22)
    int                scheduled_minute;       // 0..59 (default 0)
    SvScheduleAction   scheduled_action;
    uint64_t           scheduled_anchor_unix; // Unix sec when schedule was enabled/edited
    uint64_t           last_scheduled_run_unix;
    int                local_backup_concurrency;   // 1..32 (default 12)
    int                cloud_upload_concurrency;   // 1..32 (default 12)
    int                cloud_download_concurrency; // 1..32 (default 12)
    SvHashAlgo         hash_algo;                  // Checksum algorithm for new backups (default SHA-256)
    bool               verify_on_restore;          // Verify checksum before restoring (default true)
    int                log_max_days;               // Log retention in days: 1..90 (default 7)
    int                log_max_total_mb;           // Max total log volume in MB: 1..100 (default 10)
    SvWebDavConfig     webdav;
    SvOAuthCloudConfig onedrive;
    SvOAuthCloudConfig gdrive;
    SvRcloneConfig     rclone;
    SvStrList install_override_ids;   // game ids with user-specified install paths (custom/non-standard installs)
    SvStrList install_override_paths; // absolute install paths, parallel to install_override_ids
} SvConfig;

void sv_strlist_init ( SvStrList* list );
void sv_strlist_free ( SvStrList* list );
bool sv_strlist_push ( SvStrList* list, const char* s );
bool sv_strlist_push_unique_ci ( SvStrList* list, const char* s );
bool sv_strlist_contains_ci ( const SvStrList* list, const char* s );

// UTF-8 <-> UTF-16 helpers (caller frees returned buffer via free())
wchar_t* sv_utf8_to_wide ( const char* utf8 );
char*    sv_wide_to_utf8 ( const wchar_t* wide );
void     sv_utf8_to_wide_buf ( const char* utf8, wchar_t* out, size_t out_cch );
void     sv_wide_to_utf8_buf ( const wchar_t* wide, char* out, size_t out_cap );

// String & path utilities
void        sv_strlcpy ( char* dst, const char* src, size_t cap );
int         sv_strcasecmp ( const char* a, const char* b );
int         sv_strncasecmp ( const char* a, const char* b, size_t n );
const char* sv_strcasestr ( const char* haystack, const char* needle );
void        sv_path_normalize_win ( char* path );
void        sv_path_join ( char* out, size_t cap, const char* a, const char* b );
void        sv_path_dirname ( char* out, size_t cap, const char* path );
const char* sv_path_basename ( const char* path );

// Filesystem helpers
// Limit simultaneous work across the desktop UI and the automatic backup agent.
HANDLE sv_acquire_work_slot ( const char* operation, int limit );
void   sv_release_work_slot ( HANDLE slot );
bool   sv_file_exists ( const char* path );
bool   sv_dir_exists ( const char* path );
bool   sv_path_exists ( const char* path );
bool   sv_ensure_dir ( const char* path );
bool   sv_ensure_writable_tree ( const char* path );
bool   sv_copy_file ( const char* src, const char* dst );
bool   sv_copy_tree ( const char* src_dir, const char* dst_dir );
bool   sv_remove_tree ( const char* path );
void   sv_walk_stats (
    const char* path,
    bool        ignore_backup_info,
    uint64_t*   out_size,
    uint64_t*   out_mtime_ms,
    uint64_t*   out_files
);
bool     sv_read_entire_file ( const char* path, char** out_buf, size_t* out_len );
bool     sv_write_entire_file ( const char* path, const void* data, size_t len );
void     sv_format_size ( uint64_t bytes, char* out, size_t cap );
void     sv_format_time_ms ( uint64_t unix_ms, char* out, size_t cap );
void     sv_format_version_now ( char* out, size_t cap );
void     sv_format_timestamp_id ( uint64_t unix_ms, char* out, size_t cap );
void     sv_format_version_display ( const char* ver_id, char* out, size_t cap );
uint64_t sv_now_unix_ms ( void );
uint64_t sv_now_unix_sec ( void );

// Glob matching (*, ?, **)
bool sv_glob_match_ci ( const char* pattern, const char* text );
void sv_glob_expand ( const char* pattern, SvStrList* out_paths );

// Crypto, Base64, URL, DPAPI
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
char*       sv_dpapi_protect_str ( const char* plain );
char*       sv_dpapi_unprotect_str ( const char* b64_cipher );

// Registry helpers (full key paths like HKEY_CURRENT_USER\Software\...)
bool     sv_reg_parse_path ( const char* full_path, HKEY* out_root, char* out_subkey, size_t subkey_cap );
bool     sv_reg_key_exists ( const char* full_path );
bool     sv_reg_read_str ( const char* full_path, const char* value_name, char* out, size_t cap );
bool     sv_reg_read_str_wow64 ( const char* full_path, const char* value_name, bool wow64_32, char* out, size_t cap );
void     sv_reg_enum_subkeys ( const char* full_path, SvStrList* out_names );
uint64_t sv_reg_export_size ( const char* full_path );
bool     sv_reg_export_file ( const char* full_path, const char* reg_file_path );
bool     sv_reg_import_file ( const char* reg_file_path );

// App data directory (%APPDATA%\SaveVault)
void sv_get_appdata_dir ( char* out, size_t cap );
void sv_get_exe_dir ( char* out, size_t cap );
