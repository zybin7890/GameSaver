#pragma once

#include "sv_types.h"

// Returns the XDG poster cache directory (~/.cache/GameSaver/posters) and ensures it exists.
void sv_poster_cache_dir ( char* out, size_t cap );

// Resolves a local cover/poster image path from:
// 1. entry->poster_path (if present)
// 2. XDG cache (~/.cache/GameSaver/posters/<appid>.jpg/.png, <game_id>.*, steam_<appid>.*)
// 3. Backup dir (<backup_dir>/<game_id>/poster.*)
// 4. Steam local librarycache 600x900 posters (appcache/librarycache/<appid>_library_600x900.jpg,
//    appcache/librarycache/<appid>/library_600x900.jpg, hashed subdirs, header fallback)
// 5. Game install dir (poster/cover.*)
bool sv_poster_find_local (
    const SvGameEntry*    entry,
    const SvLauncherInfo* launcher,
    const SvConfig*       cfg,
    char*                 out_path,
    size_t                cap
);

// Synchronous CLI/helper download via curl into ~/.cache/GameSaver/posters/<steam_id>.jpg.
bool sv_poster_fetch_steam ( const char* steam_id, char* out_path, size_t cap );

typedef void ( *SvPosterFetchCb ) ( void* ctx, const char* steam_id, const char* poster_path, bool ok );

// Asynchronous background fetch helper via curl when online (no-op if already cached or invalid ID).
bool sv_poster_fetch_steam_async ( const char* steam_id, SvPosterFetchCb cb, void* ctx );
