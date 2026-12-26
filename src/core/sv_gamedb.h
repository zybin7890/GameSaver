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

void sv_detected_games_free ( SvDetectedGame* games, size_t count );
int  sv_compare_detected_games ( const SvDetectedGame* a, const SvDetectedGame* b, SvSortMode mode );
