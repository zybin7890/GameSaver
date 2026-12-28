#pragma once

#include "sv_types.h"

// Language-aware game names (Chinese / English only).
// zh-CN UI -> Chinese name when known, otherwise the English title.
// Every other UI language -> English title.
const char* sv_game_display_name ( const SvGameEntry* e );

// Resolves a language-aware display name (Chinese / English only) by game_id (e.g. "steam_2407270").
// Falls back to fallback_title if not found in persistent cache.
void sv_names_resolve_id ( const char* game_id, const char* fallback_title, char* out, size_t cap );

// Cleans an English title (strips ™, ®, © and leading/trailing whitespace).
void sv_names_clean_en ( const char* src, char* out, size_t cap );

// Cleans an official Simplified Chinese title (strips HTML tags, ™, ®, ©, Wikipedia
// disambiguation suffixes, duplicated English prefix/suffix, and outer 《...》/(...)).
void sv_names_clean_zh ( const char* zh, const char* en, char* out, size_t cap );

// Pure Steam Store taxonomy classifier: returns true when a Steam app is a non-game
// (type != 0) or an online-only / MMO / F2P live-service multiplayer game without local saves.
bool sv_names_classify_steam_excluded (
    int        type,
    bool       is_free,
    const int* player_cats,
    size_t     player_cat_cnt,
    const int* feat_cats,
    size_t     feat_cat_cnt
);

// Returns true if the given Steam AppID is on the built-in or cached exclusion list.
bool sv_names_is_excluded ( const char* steam_id );
bool sv_names_is_excluded_game_id ( const char* game_id );

// Removes non-custom games whose Steam AppID is excluded. Returns new count.
size_t sv_names_prune_excluded ( SvDetectedGame* games, size_t count );

// Fills entry.zh_cn / placeholder titles from persistent cache and cleans names (no network).
void sv_names_apply ( SvDetectedGame* games, size_t count );

// Collects Steam app ids that still have no v2 metadata cached (names + online/offline classification).
size_t sv_names_missing ( const SvDetectedGame* games, size_t count, char ids[][ 32 ], size_t max_ids );

// Collects non-Steam game English titles that still have no Chinese name in entry or cache.
size_t sv_names_missing_titles (
    const SvDetectedGame* games,
    size_t                count,
    char                  titles[][ SV_MAX_NAME ],
    size_t                max_titles
);

// Batch-downloads zh + en official names & online/offline classification for Steam app ids
// via Steam IStoreBrowseService + Wikidata/zh.wikipedia (variant=zh-cn). Returns count updated.
size_t sv_names_fetch_batch ( const char ids[][ 32 ], size_t count );

// Fast Steam-only classification batch for headless/scheduled tasks: updates online-only
// exclusions via IStoreBrowseService without blocking on Wikidata/Wikipedia name lookups.
size_t sv_names_fetch_exclude_batch ( const char ids[][ 32 ], size_t count );

// Convenience wrapper: downloads metadata for a single Steam app id.
bool sv_names_fetch ( const char* steam_id );

// Downloads official Simplified Chinese title for a non-Steam game by English title
// via en.wikipedia langlinks -> zh.wikipedia (variant=zh-cn). Returns true when cached.
bool sv_names_fetch_title_zh ( const char* en_title );
