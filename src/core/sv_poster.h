#pragma once

#include "sv_types.h"

void sv_poster_cache_dir ( char* out, size_t cap );

// Resolves local cover/poster image path from custom path, cache, backup dir, Steam librarycache, or game dir.
bool sv_poster_find_local (
    const SvGameEntry*    entry,
    const SvLauncherInfo* launcher,
    const SvConfig*       cfg,
    char*                 out_path,
    size_t                cap
);

// Downloads Steam library box art (600x900, or capsule/header fallback) into
// %APPDATA%\SaveVault\posters\steam_<steam_id>.jpg.
bool sv_poster_download_steam ( const char* steam_id, char* out_path, size_t cap );

// Searches Steam store metadata by game title for non-Steam / custom / PCGW games and caches poster under
// posters/<game_id>.jpg.
bool sv_poster_download_by_title ( const char* game_id, const char* title, char* out_path, size_t cap );
