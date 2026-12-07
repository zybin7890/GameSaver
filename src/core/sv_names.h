#pragma once

#include "sv_types.h"

// Language-aware game names (Chinese / English only).
// zh-CN UI -> Chinese name when known, otherwise the English title.
// Every other UI language -> English title.
const char *sv_game_display_name(const SvGameEntry *e);

// Resolves a language-aware display name (Chinese / English only) by game_id (e.g. "steam_2407270").
// Falls back to fallback_title if not found in built-in map or persistent cache.
void sv_names_resolve_id(const char *game_id, const char *fallback_title, char *out, size_t cap);

// Fills entry.zh_cn / placeholder titles from built-in map & persistent Steam name cache (no network).
void sv_names_apply(SvDetectedGame *games, size_t count);

// Collects Steam app ids that still have no cached localized name.
size_t sv_names_missing(const SvDetectedGame *games, size_t count, char ids[][32], size_t max_ids);

// Downloads zh + en names for one Steam app id into the cache (network). Returns true when cached.
bool sv_names_fetch(const char *steam_id);
