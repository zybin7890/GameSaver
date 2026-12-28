#pragma once

#include "sv_types.h"

typedef struct SvGameDb
{
    SvGameEntry* entries;
    size_t       count;
} SvGameDb;

void sv_gamedb_init ( SvGameDb* db );
void sv_gamedb_free ( SvGameDb* db );

bool sv_gamedb_load ( SvGameDb* db, const char* svdb_path );
bool sv_gamedb_save ( const SvGameDb* db, const char* svdb_path );

bool   sv_gamedb_import_manifest_yaml ( SvGameDb* db, const char* yaml_path, const char* out_svdb_path );
size_t sv_gamedb_deduplicate ( SvGameDb* db );
bool   sv_gamedb_update_multi_source (
    SvGameDb*   db,
    const char* out_svdb_path,
    size_t*     out_sources_ok,
    size_t*     out_merged_dups,
    char*       err_buf,
    size_t      err_cap
);

bool sv_is_pure_config_template ( const char* tpl_or_path );
bool sv_is_non_save_filename ( const char* filename );
bool sv_is_non_save_child ( const char* rel_path );
// A pure companion path is retained only alongside another path with progress.
typedef struct SvGameplayStats
{
    uint64_t size;
    uint64_t mtime;
    uint64_t files;
    uint64_t selected;
} SvGameplayStats;
const char*     sv_game_progress_id ( const SvGameEntry* entry );
bool            sv_game_has_mixed_progress ( const SvDetectedGame* game );
SvGameplayStats sv_walk_progress_stats ( const char* game_id, const char* path, const char* logical_path );
void            sv_walk_gameplay_stats ( const char* path, uint64_t* size, uint64_t* mtime, uint64_t* files );
bool sv_validate_game_install_dir ( const char* dir, const SvStrList* win_templates, const SvStrList* exe_names );

// Resolves a template (including %USERPROFILE%, %APPDATA%, %LOCALAPPDATA%, <Steam-folder>,
// <winDocuments>, {{p|...}}, Ludusavi tokens) into native Linux AND Proton compatdata paths.
void sv_resolve_template_paths_ex (
    const char*           templated_path,
    bool                  is_registry,
    const char*           install_path,
    const char*           compat_pfx,
    const SvLauncherInfo* launcher,
    bool                  backup_all_accounts,
    SvResolvedPath**      out_paths,
    size_t*               out_count
);

void sv_resolve_template_paths (
    const char*           templated_path,
    bool                  is_registry,
    const char*           install_path,
    const SvLauncherInfo* launcher,
    bool                  backup_all_accounts,
    SvResolvedPath**      out_paths,
    size_t*               out_count
);

bool sv_resolve_restore_path_ex (
    const char*           templated_path,
    const char*           install_folder,
    const char*           compat_pfx,
    const SvLauncherInfo* launcher,
    char*                 out_path,
    size_t                out_cap
);

bool sv_resolve_restore_path (
    const char*           templated_path,
    const char*           install_folder,
    const SvLauncherInfo* launcher,
    char*                 out_path,
    size_t                out_cap
);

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

void sv_detected_games_free ( SvDetectedGame* games, size_t count );
int  sv_compare_detected_games ( const SvDetectedGame* a, const SvDetectedGame* b, SvSortMode mode );
