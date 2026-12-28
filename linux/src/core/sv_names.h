#pragma once

#include "sv_types.h"

const char* sv_game_display_name ( const SvGameEntry* e );
void        sv_names_resolve_id ( const char* game_id, const char* fallback_title, char* out, size_t cap );

void sv_names_clean_en ( const char* src, char* out, size_t cap );
void sv_names_clean_zh ( const char* zh, const char* en, char* out, size_t cap );

bool sv_names_classify_steam_excluded (
    int        type,
    bool       is_free,
    const int* player_cats,
    size_t     player_cat_cnt,
    const int* feat_cats,
    size_t     feat_cat_cnt
);

bool   sv_names_is_excluded ( const char* steam_id );
bool   sv_names_is_excluded_game_id ( const char* game_id );
size_t sv_names_prune_excluded ( SvDetectedGame* games, size_t count );
void   sv_names_apply ( SvDetectedGame* games, size_t count );

// Updates persistent cache entry (and marks excluded if classified as online-only/non-game).
void sv_names_cache_set ( const char* steam_id, const char* zh_cn, const char* en_title, bool excluded );
void sv_names_reset_memory_cache ( void );
