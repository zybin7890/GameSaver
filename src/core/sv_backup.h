#pragma once

#include "sv_types.h"

SvStatus sv_backup_game (
    const SvConfig*       cfg,
    const SvDetectedGame* game,
    char*                 out_version_id,
    size_t                version_cap,
    char*                 err_buf,
    size_t                err_cap
);

SvStatus sv_backup_game_ex (
    const SvConfig*       cfg,
    const SvDetectedGame* game,
    char*                 out_version_id,
    size_t                version_cap,
    SvProgressFn          prog_fn,
    void*                 prog_ctx,
    int                   games_done_so_far,
    int                   games_total,
    char*                 err_buf,
    size_t                err_cap
);

SvStatus sv_backup_game_ex2 (
    const SvConfig*       cfg,
    const SvDetectedGame* game,
    char*                 out_version_id,
    size_t                version_cap,
    SvProgressFn          prog_fn,
    void*                 prog_ctx,
    int                   games_done_so_far,
    int                   games_total,
    bool*                 out_created,
    bool                  quiet_unchanged,
    char*                 err_buf,
    size_t                err_cap
);

bool     sv_dir_write_stable ( const char* path );
bool     sv_compute_live_fingerprint ( const SvDetectedGame* game, char* out_hex, size_t cap );
bool     sv_compute_backup_version_fingerprint ( const SvBackupVersion* ver, char* out_hex, size_t cap );
uint64_t sv_parse_version_id_ms ( const char* ver_id );

// Historical versions may contain settings or indices alone. Retain them
// locally, but only enqueue archives with a playable save for upload.
bool sv_backup_has_progress ( const SvBackupVersion* ver );
bool sv_list_backups ( const SvConfig* cfg, SvBackupGameGroup** out_groups, size_t* out_count );
void sv_backup_groups_free ( SvBackupGameGroup* groups, size_t count );

bool sv_set_backup_pin ( SvBackupVersion* ver, bool is_permanent );
bool sv_set_backup_note ( SvBackupVersion* ver, const char* note );
bool sv_delete_backup_version ( const SvBackupVersion* ver );

bool sv_detected_game_running ( const SvDetectedGame* game );
bool sv_is_game_running (
    const SvConfig*       cfg,
    const SvLauncherInfo* launcher,
    const char*           game_id,
    char*                 out_exe,
    size_t                out_cap
);

bool sv_restore_check_conflict ( const SvConfig* cfg, const SvLauncherInfo* launcher, const SvBackupVersion* ver );

SvStatus sv_restore_synced_game (
    const SvConfig*        cfg,
    const SvLauncherInfo*  launcher,
    const SvBackupVersion* ver,
    const SvDetectedGame*  game,
    char*                  err_buf,
    size_t                 err_cap
);

SvStatus sv_restore_game (
    const SvConfig*        cfg,
    const SvLauncherInfo*  launcher,
    const SvBackupVersion* ver,
    bool                   force_overwrite,
    bool*                  out_local_newer_conflict,
    char*                  err_buf,
    size_t                 err_cap
);

// Export playable versions. Application settings and custom game definitions
// are included only when the user explicitly requests configuration export.
SvStatus sv_export_archive (
    const SvConfig* cfg,
    const char**    game_ids,
    size_t          game_id_count,
    int             max_per_game,
    bool            include_config,
    bool            include_secrets,
    const char*     out_zip_path,
    char*           err_buf,
    size_t          err_cap
);

// Export a single saved backup version or live detected game saves directly into a standalone .zip archive
SvStatus sv_export_version_zip ( const SvBackupVersion* ver, const char* out_zip_path, char* err_buf, size_t err_cap );
SvStatus sv_export_live_game_zip (
    const SvConfig*       cfg,
    const SvDetectedGame* game,
    const char*           out_zip_path,
    char*                 err_buf,
    size_t                err_cap
);

SvStatus sv_import_archive (
    SvConfig*   cfg,
    const char* zip_path,
    bool        import_config,
    int*        out_imported_versions,
    char*       err_buf,
    size_t      err_cap
);

// Single-version ZIP packing/unpacking for cloud sync providers
bool sv_pack_version_zip ( const SvBackupVersion* ver, const char* out_zip_path );

// Re-usable version ZIP cache for cloud sync uploads. sv_pack_version_zip_cached packs
// into cache_dir and re-uses the previous archive when the source version tree is
// unchanged (matching size/mtime/file count). out_zip receives the archive path.
bool sv_pack_version_zip_cached (
    const SvBackupVersion* ver,
    const char*            cache_dir,
    char*                  out_zip,
    size_t                 out_cap,
    uint64_t*              out_zip_bytes,
    bool*                  out_reused
);
// Byte size of the cached archive for this version, if a valid cache entry exists.
bool sv_pack_cache_expected_zip_size ( const SvBackupVersion* ver, const char* cache_dir, uint64_t* out_zip_bytes );
// Delete oldest cache archives until the cache is at most max_bytes; returns bytes freed.
uint64_t sv_pack_cache_trim ( const char* cache_dir, uint64_t max_bytes );
bool     sv_unpack_version_zip (
    const char* zip_path,
    const char* backup_dir,
    const char* game_id,
    const char* version_id
);
bool sv_unpack_version_zip_ex (
    const char* zip_path,
    const char* backup_dir,
    const char* game_id,
    const char* version_id,
    bool        allow_replace
);

// Version ordering & retention pruning (keeps newest cfg->max_backups unpinned versions + any pinned)
bool sv_is_timestamp_version_id ( const char* ver_id );
int  sv_compare_version_ids_asc ( const char* a, const char* b );
void sv_prune_game_backups ( const SvConfig* cfg, const char* game_id );
void sv_prune_all_backups ( const SvConfig* cfg );
void sv_enforce_retention ( const SvConfig* cfg );
