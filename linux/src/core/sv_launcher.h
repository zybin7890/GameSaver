#pragma once

#include "sv_types.h"

void sv_launcher_init(SvLauncherInfo *info);
void sv_launcher_free(SvLauncherInfo *info);
void sv_launcher_detect(SvLauncherInfo *info);

bool sv_launcher_find_install(const SvLauncherInfo *info, const char *install_folder, const char *steam_id,
                              char *out_path, size_t out_cap);

bool sv_launcher_find_compat_pfx(const SvLauncherInfo *info, const char *steam_id,
                                 char *out_pfx, size_t out_cap);

void sv_discover_game_exes(const char *install_dir, SvStrList *out_exes);

const char *sv_launcher_detect_platform(const SvLauncherInfo *info, const char *install_path,
                                        const SvResolvedPath *paths, size_t path_count,
                                        const char *fallback_platform);
