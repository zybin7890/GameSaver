#pragma once

#include "sv_types.h"

// WebDAV (rclone / curl)
SvStatus sv_webdav_test ( const SvWebDavConfig* wd, char* msg_buf, size_t msg_cap );
SvStatus sv_webdav_list_files (
    const SvWebDavConfig* wd,
    const char*           rel_dir,
    SvStrList*            out_names,
    char*                 err_buf,
    size_t                err_cap
);
SvStatus sv_webdav_upload_file (
    const SvWebDavConfig* wd,
    const char*           rel_path,
    const char*           local_file,
    char*                 err_buf,
    size_t                err_cap
);
SvStatus sv_webdav_download_file (
    const SvWebDavConfig* wd,
    const char*           rel_path,
    const char*           local_file,
    char*                 err_buf,
    size_t                err_cap
);

// rclone (any remote defined in rclone.conf)
SvStatus sv_rclone_list_remotes ( const char* config_path, SvStrList* out_remotes );
SvStatus sv_rclone_test ( const SvRcloneConfig* rc, char* msg_buf, size_t msg_cap );
SvStatus sv_rclone_list_files (
    const SvRcloneConfig* rc,
    const char*           rel_dir,
    SvStrList*            out_names,
    char*                 err_buf,
    size_t                err_cap
);
SvStatus sv_rclone_upload_file (
    const SvRcloneConfig* rc,
    const char*           rel_path,
    const char*           local_file,
    char*                 err_buf,
    size_t                err_cap
);
SvStatus sv_rclone_download_file (
    const SvRcloneConfig* rc,
    const char*           rel_path,
    const char*           local_file,
    char*                 err_buf,
    size_t                err_cap
);

// Local / GVFS / rclone mount detection
bool sv_detect_local_onedrive (
    char*  out_dir,
    size_t dir_cap,
    char*  out_email,
    size_t email_cap,
    bool*  out_app_installed
);
bool sv_detect_local_gdrive ( char* out_dir, size_t dir_cap, bool* out_app_installed );
void sv_cloud_auto_resolve_modes ( SvConfig* cfg );

SvStatus sv_onedrive_bind_local_dir ( SvOAuthCloudConfig* od, const char* dir, char* msg_buf, size_t msg_cap );
SvStatus sv_gdrive_bind_local_dir ( SvOAuthCloudConfig* gd, const char* dir, char* msg_buf, size_t msg_cap );

bool sv_obscure_reveal ( const char* obscured, char* out, size_t out_cap );
bool sv_obscure_encode ( const char* plain, char* out, size_t out_cap );
bool sv_find_rclone_exe ( char* out, size_t cap );

// Sync ordered Google Drive -> OneDrive -> WebDAV
SvStatus sv_cloud_sync_game (
    SvConfig*       cfg,
    SvCloudProvider provider_filter,
    SvSyncMode      mode,
    const char*     game_id,
    int*            out_uploaded,
    int*            out_downloaded,
    char*           err_buf,
    size_t          err_cap
);
SvStatus sv_cloud_sync_all (
    SvConfig*       cfg,
    SvCloudProvider provider_filter,
    SvSyncMode      mode,
    int*            out_uploaded,
    int*            out_downloaded,
    char*           err_buf,
    size_t          err_cap
);

SvStatus sv_cloud_sync_game_ex (
    SvConfig*       cfg,
    SvCloudProvider provider_filter,
    SvSyncMode      mode,
    const char*     game_id,
    SvProgressFn    prog_fn,
    void*           prog_ctx,
    int*            out_uploaded,
    int*            out_downloaded,
    char*           err_buf,
    size_t          err_cap
);
SvStatus sv_cloud_sync_all_ex (
    SvConfig*       cfg,
    SvCloudProvider provider_filter,
    SvSyncMode      mode,
    SvProgressFn    prog_fn,
    void*           prog_ctx,
    int*            out_uploaded,
    int*            out_downloaded,
    char*           err_buf,
    size_t          err_cap
);

typedef struct SvScheduleResult
{
    int  games_backed_up;
    int  games_created;
    int  uploaded;
    int  downloaded;
    bool cloud_skipped;
} SvScheduleResult;

bool     sv_schedule_is_due ( const SvConfig* cfg, uint64_t now_unix_sec );
uint64_t sv_schedule_next_run_unix ( const SvConfig* cfg, uint64_t now_unix_sec );

struct SvGameDb;

SvStatus sv_cloud_sync_game_with_db (
    SvConfig*              cfg,
    const struct SvGameDb* db,
    const SvLauncherInfo*  launcher,
    const SvGameEntry*     custom_games,
    size_t                 custom_count,
    SvCloudProvider        provider_filter,
    SvSyncMode             mode,
    const char*            game_id,
    SvProgressFn           prog_fn,
    void*                  prog_ctx,
    int*                   out_uploaded,
    int*                   out_downloaded,
    char*                  err_buf,
    size_t                 err_cap
);
SvStatus sv_cloud_sync_all_with_db (
    SvConfig*              cfg,
    const struct SvGameDb* db,
    const SvLauncherInfo*  launcher,
    const SvGameEntry*     custom_games,
    size_t                 custom_count,
    SvCloudProvider        provider_filter,
    SvSyncMode             mode,
    SvProgressFn           prog_fn,
    void*                  prog_ctx,
    int*                   out_uploaded,
    int*                   out_downloaded,
    char*                  err_buf,
    size_t                 err_cap
);

SvStatus sv_run_scheduled_task (
    SvConfig*              cfg,
    const struct SvGameDb* db,
    const SvLauncherInfo*  launcher,
    const SvGameEntry*     custom_games,
    size_t                 custom_count,
    SvProgressFn           prog_fn,
    void*                  prog_ctx,
    SvScheduleResult*      out_res,
    char*                  err_buf,
    size_t                 err_cap
);
