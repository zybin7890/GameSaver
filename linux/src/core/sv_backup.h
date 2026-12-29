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

void sv_backup_games (
    const SvConfig*       cfg,
    const SvDetectedGame* games,
    size_t                count,
    SvProgressFn          progress,
    void*                 ctx,
    int*                  out_ok,
    int*                  out_created
);
bool sv_dir_write_stable ( const char* path );

bool sv_list_backups ( const SvConfig* cfg, SvBackupGameGroup** out_groups, size_t* out_count );
void sv_backup_groups_free ( SvBackupGameGroup* groups, size_t count );

bool sv_set_backup_pin ( SvBackupVersion* ver, bool is_permanent );
bool sv_set_backup_note ( SvBackupVersion* ver, const char* note );
bool sv_delete_backup_version ( const SvBackupVersion* ver );

bool sv_verify_backup_version ( SvBackupVersion* ver, char* err_buf, size_t err_cap );

bool sv_restore_check_conflict ( const SvConfig* cfg, const SvLauncherInfo* launcher, const SvBackupVersion* ver );

SvStatus sv_restore_game (
    const SvConfig*        cfg,
    const SvLauncherInfo*  launcher,
    const SvBackupVersion* ver,
    bool                   force_overwrite,
    bool*                  out_local_newer_conflict,
    char*                  err_buf,
    size_t                 err_cap
);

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

bool sv_pack_version_zip ( const SvBackupVersion* ver, const char* out_zip_path );
bool sv_pack_version_zip_cached (
    const SvBackupVersion* ver,
    const char*            cache_dir,
    char*                  out_zip,
    size_t                 out_cap,
    uint64_t*              out_zip_bytes,
    bool*                  out_reused
);
bool     sv_pack_cache_expected_zip_size ( const SvBackupVersion* ver, const char* cache_dir, uint64_t* out_zip_bytes );
uint64_t sv_pack_cache_trim ( const char* cache_dir, uint64_t max_bytes );
bool     sv_unpack_version_zip (
    const char* zip_path,
    const char* backup_dir,
    const char* game_id,
    const char* version_id
);

bool sv_is_timestamp_version_id ( const char* ver_id );
int  sv_compare_version_ids_asc ( const char* a, const char* b );
void sv_prune_all_backups ( const SvConfig* cfg );

bool sv_compute_source_fingerprint ( const SvDetectedGame* game, char* out_hex, size_t cap );

bool sv_game_is_running ( const SvDetectedGame* game );
bool sv_restore_matches_game (
    const SvConfig*        cfg,
    const SvLauncherInfo*  launcher,
    const SvBackupVersion* ver,
    const SvDetectedGame*  game
);

bool sv_unpack_version_zip_ex (
    const char* zip_path,
    const char* backup_dir,
    const char* game_id,
    const char* version_id,
    bool        replace
);
bool sv_zip_progress ( const char* zip_path, const char* game_id, uint64_t* time, char fingerprint[ 65 ] );

bool sv_preserve_cloud_zip ( const char* game_id, const char* zip );
bool sv_backup_has_progress ( const SvBackupVersion* ver );
bool sv_has_progress_schema ( const SvBackupVersion* ver );
bool sv_legacy_has_main_save ( const SvBackupVersion* ver );
bool sv_verify_gameplay ( const SvBackupVersion* ver );
