#pragma once

#include "sv_types.h"

void sv_launcher_init ( SvLauncherInfo* info );
void sv_launcher_free ( SvLauncherInfo* info );
void sv_launcher_detect ( SvLauncherInfo* info );

// Looks up an installed game folder across detected launcher install roots, Steam manifests, and Epic manifests.
bool sv_launcher_find_install (
    const SvLauncherInfo* info,
    const char*           install_folder,
    const char*           steam_id,
    char*                 out_path,
    size_t                out_cap
);

// Discovers likely game executables inside an install folder (ignoring crash handlers / uninstallers /
// redistributables).
void sv_discover_game_exes ( const char* install_dir, SvStrList* out_exes );

// Classifies accurate game platform ("Steam", "Epic", "EA", "Ubisoft", "Rockstar", "Xbox", "GOG", "Custom", etc.)
// from resolved save paths, install directory, and detected launchers.
const char* sv_launcher_detect_platform (
    const SvLauncherInfo* info,
    const char*           install_path,
    const SvResolvedPath* paths,
    size_t                path_count,
    const char*           fallback_platform
);
