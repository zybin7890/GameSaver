#pragma once

#include "sv_types.h"

void sv_launcher_init ( SvLauncherInfo* info );
void sv_launcher_free ( SvLauncherInfo* info );
void sv_launcher_detect ( SvLauncherInfo* info );

bool sv_launcher_find_install (
    const SvLauncherInfo* info,
    const char*           install_folder,
    const char*           steam_id,
    char*                 out_path,
    size_t                out_cap
);

bool sv_launcher_find_compat_pfx ( const SvLauncherInfo* info, const char* steam_id, char* out_pfx, size_t out_cap );

bool sv_is_ignored_helper_exe ( const char* name );
void sv_discover_game_exes ( const char* install_dir, SvStrList* out_exes );

const char* sv_launcher_detect_platform (
    const SvLauncherInfo* info,
    const char*           install_path,
    const SvResolvedPath* paths,
    size_t                path_count,
    const char*           fallback_platform
);

// Wine/Proton prefix helpers (Heroic / Lutris / Bottles / ~/.wine).
// Returns the in-prefix Windows user dir name (steamuser, $USER, ...); falls back to "steamuser".
bool sv_wine_prefix_user ( const char* pfx, char* out, size_t cap );

// Returns index into info->ext_* of the launcher game matching install path / GOG id / title /
// install folder, or -1.
int sv_launcher_match_external (
    const SvLauncherInfo* info,
    const char*           title,
    const char*           install_folder,
    const char*           gog_id,
    const char*           install_path
);

void sv_wine_prefix_key ( const char* prefix, char out[ 65 ] );
