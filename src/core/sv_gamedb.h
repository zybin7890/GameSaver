#pragma once

#include "sv_types.h"

typedef struct SvGameDb
{
    SvGameEntry* entries;
    size_t       count;
} SvGameDb;

void sv_gamedb_init ( SvGameDb* db );
void sv_gamedb_free ( SvGameDb* db );

// Loads binary games_db.svdb; if missing, populates built-in popular games database.
bool sv_gamedb_load ( SvGameDb* db, const char* svdb_path );
bool sv_gamedb_save ( const SvGameDb* db, const char* svdb_path );

// Parses Ludusavi/PCGamingWiki manifest.yaml into SvGameDb and saves svdb_path.
bool sv_gamedb_import_manifest_yaml ( SvGameDb* db, const char* yaml_path, const char* out_svdb_path );

// Canonically deduplicates entries in-place by steam_id -> gog_id -> normalized title,
// merging unique pure-save templates/exes and preserving zh_cn & install_folder. Returns merged count or SIZE_MAX on
// allocation failure.
size_t sv_gamedb_deduplicate ( SvGameDb* db );

// Updates SvGameDb by preserving existing svdb_path (verified zh_cn), fetching & merging
// Ludusavi manifest + Game-Save-Manager upstream DB (tolerating 1 source failure if >=1 succeeds),
// canonically deduplicating, and saving to out_svdb_path.
bool sv_gamedb_update_multi_source (
    SvGameDb*   db,
    const char* out_svdb_path,
    size_t*     out_sources_ok,
    size_t*     out_merged_dups,
    char*       err_buf,
    size_t      err_cap
);

// Pure gameplay save vs config/log/cache filtering helpers.
bool sv_is_pure_config_template ( const char* tpl_or_path );
bool sv_is_non_save_filename ( const char* filename );
bool sv_is_non_save_child ( const char* rel_path );
typedef struct SvGameplayStats
{
    uint64_t size_bytes;
    uint64_t mtime_ms;
    uint64_t files;
    uint64_t main_files;
} SvGameplayStats;

SvGameplayStats sv_gameplay_stats ( const char* game_id, const char* path );
bool            sv_copy_progress_tree (
    const char* game_id,
    const char* src_dir,
    const char* dst_dir,
    uint64_t*   out_copied_files
);
void sv_walk_stats_gameplay ( const char* path, uint64_t* out_size, uint64_t* out_mtime_ms, uint64_t* out_files );
bool sv_copy_tree_gameplay ( const char* src_dir, const char* dst_dir, uint64_t* out_copied_files );
bool sv_validate_game_install_dir ( const char* dir, const SvStrList* win_templates, const SvStrList* exe_names );

// Resolves a single template (file/dir or registry) into concrete existing paths on this machine.
void sv_resolve_template_paths (
    const char*           templated_path,
    bool                  is_registry,
    const char*           install_path,
    const SvLauncherInfo* launcher,
    bool                  backup_all_accounts,
    SvResolvedPath**      out_paths,
    size_t*               out_count
);

// Resolves a template for restore (even if target directory doesn't exist yet).
bool sv_resolve_restore_path (
    const char*           templated_path,
    const char*           install_folder,
    const SvLauncherInfo* launcher,
    char*                 out_path,
    size_t                out_cap
);

// Resolves a template for restore using a pre-resolved install_path (when non-empty).
bool sv_resolve_restore_path_with_install (
    const char*           templated_path,
    const char*           install_path,
    const SvLauncherInfo* launcher,
    char*                 out_path,
    size_t                out_cap
);

// Scans installed (or deep full DB) + custom games and populates SvDetectedGame array.
void sv_scan_games (
    const SvGameDb*       db,
    const SvLauncherInfo* launcher,
    const SvConfig*       cfg,
    const SvGameEntry*    custom_games,
    size_t                custom_count,
    bool                  deep_scan,
    SvDetectedGame**      out_games,
    size_t*               out_count
);

// Also watch pending first saves. The agent re-scans actual progress after exit.
void sv_scan_watch_targets (
    const SvGameDb*       db,
    const SvLauncherInfo* launcher,
    const SvConfig*       cfg,
    const SvGameEntry*    custom_games,
    size_t                custom_count,
    SvDetectedGame**      out_games,
    size_t*               out_count
);

bool sv_game_has_mixed_progress ( const SvDetectedGame* game );
void sv_detected_games_free ( SvDetectedGame* games, size_t count );
int  sv_compare_detected_games ( const SvDetectedGame* a, const SvDetectedGame* b, SvSortMode mode );
