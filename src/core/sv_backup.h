#pragma once

#include "sv_types.h"

SvStatus sv_backup_game(const SvConfig *cfg, const SvDetectedGame *game,
                        char *out_version_id, size_t version_cap,
                        char *err_buf, size_t err_cap);

SvStatus sv_backup_game_ex(const SvConfig *cfg, const SvDetectedGame *game,
                           char *out_version_id, size_t version_cap,
                           SvProgressFn prog_fn, void *prog_ctx,
                           int games_done_so_far, int games_total,
                           char *err_buf, size_t err_cap);

bool sv_list_backups(const SvConfig *cfg, SvBackupGameGroup **out_groups, size_t *out_count);
void sv_backup_groups_free(SvBackupGameGroup *groups, size_t count);

bool sv_set_backup_pin(SvBackupVersion *ver, bool is_permanent);
bool sv_set_backup_note(SvBackupVersion *ver, const char *note);
bool sv_delete_backup_version(const SvBackupVersion *ver);

bool sv_restore_check_conflict(const SvConfig *cfg, const SvLauncherInfo *launcher, const SvBackupVersion *ver);

SvStatus sv_restore_game(const SvConfig *cfg, const SvLauncherInfo *launcher,
                         const SvBackupVersion *ver, bool force_overwrite,
                         bool *out_local_newer_conflict,
                         char *err_buf, size_t err_cap);

// Export selected games (or all if game_ids == nullptr / count == 0) + custom_games.json + optional config.json into .zip / .svb
SvStatus sv_export_archive(const SvConfig *cfg, const char **game_ids, size_t game_id_count,
                           int max_per_game, bool include_config, bool include_secrets,
                           const char *out_zip_path, char *err_buf, size_t err_cap);

// Export a single saved backup version or live detected game saves directly into a standalone .zip archive
SvStatus sv_export_version_zip(const SvBackupVersion *ver, const char *out_zip_path, char *err_buf, size_t err_cap);
SvStatus sv_export_live_game_zip(const SvConfig *cfg, const SvDetectedGame *game, const char *out_zip_path, char *err_buf, size_t err_cap);

SvStatus sv_import_archive(SvConfig *cfg, const char *zip_path, bool import_config,
                           int *out_imported_versions, char *err_buf, size_t err_cap);

// Single-version ZIP packing/unpacking for cloud sync providers
bool sv_pack_version_zip(const SvBackupVersion *ver, const char *out_zip_path);
bool sv_unpack_version_zip(const char *zip_path, const char *backup_dir, const char *game_id, const char *version_id);

// Version ordering & retention pruning (keeps newest cfg->max_backups unpinned versions + any pinned)
bool sv_is_timestamp_version_id(const char *ver_id);
int sv_compare_version_ids_asc(const char *a, const char *b);
void sv_prune_all_backups(const SvConfig *cfg);
