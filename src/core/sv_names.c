#include "sv_names.h"

#include "cJSON.h"
#include "sv_config.h"
#include "sv_http.h"
#include "sv_i18n.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static SRWLOCK g_names_lock = SRWLOCK_INIT;
static cJSON*  g_zh         = nullptr;
static cJSON*  g_en         = nullptr;
static cJSON*  g_exclude    = nullptr;
static cJSON*  g_meta_v2    = nullptr;
static cJSON*  g_title_zh   = nullptr;
static bool    g_loaded     = false;

static bool has_cjk ( const char* s )
{
    if ( !s )
        return false;
    for ( const unsigned char* p = (const unsigned char*) s; *p; ++p )
    {
        if ( *p >= 0xE4 && *p <= 0xE9 && p[ 1 ] && p[ 2 ] )
            return true;
    }
    return false;
}

static void strip_html_and_tm ( const char* src, char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    size_t w      = 0;
    bool   in_tag = false;
    for ( size_t i = 0; src && src[ i ] && w + 1 < cap; ++i )
    {
        if ( src[ i ] == '<' )
        {
            in_tag = true;
            continue;
        }
        if ( src[ i ] == '>' )
        {
            in_tag = false;
            continue;
        }
        if ( in_tag )
            continue;

        if ( src[ i ] == '&' )
        {
            if ( strncmp ( src + i, "&amp;", 5 ) == 0 )
            {
                out[ w++ ] = '&';
                i += 4;
                continue;
            }
            if ( strncmp ( src + i, "&quot;", 6 ) == 0 )
            {
                out[ w++ ] = '"';
                i += 5;
                continue;
            }
            if ( strncmp ( src + i, "&apos;", 6 ) == 0 )
            {
                out[ w++ ] = '\'';
                i += 5;
                continue;
            }
            if ( strncmp ( src + i, "&#39;", 5 ) == 0 )
            {
                out[ w++ ] = '\'';
                i += 4;
                continue;
            }
            if ( strncmp ( src + i, "&nbsp;", 6 ) == 0 )
            {
                out[ w++ ] = ' ';
                i += 5;
                continue;
            }
        }

        unsigned char c = (unsigned char) src[ i ];
        if ( c == 0xE2 && (unsigned char) src[ i + 1 ] == 0x84 && (unsigned char) src[ i + 2 ] == 0xA2 )
        {
            i += 2;
            continue;
        } // ™
        if ( c == 0xC2 && ( (unsigned char) src[ i + 1 ] == 0xAE || (unsigned char) src[ i + 1 ] == 0xA9 ) )
        {
            i += 1;
            continue;
        } // ® ©
        out[ w++ ] = src[ i ];
    }
    out[ w ] = '\0';
}

void sv_names_clean_en ( const char* src, char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    if ( !src || !src[ 0 ] )
    {
        out[ 0 ] = '\0';
        return;
    }
    char buf[ SV_MAX_NAME ] = "";
    strip_html_and_tm ( src, buf, sizeof ( buf ) );
    char* s = buf;
    while ( *s == ' ' || *s == '\t' )
        ++s;
    size_t slen = strlen ( s );
    while ( slen > 0 && ( s[ slen - 1 ] == ' ' || s[ slen - 1 ] == '\t' ) )
        s[ --slen ] = '\0';
    sv_strlcpy ( out, s, cap );
}

static size_t match_sep_prefix ( const char* p )
{
    unsigned char c = (unsigned char) p[ 0 ];
    if ( c == ' ' || c == '\t' || c == '-' || c == '/' || c == '|' || c == ':' )
        return 1;
    if ( c == 0xC2 && (unsigned char) p[ 1 ] == 0xB7 )
        return 2; // ·
    if ( c == 0xE3 && (unsigned char) p[ 1 ] == 0x80 && (unsigned char) p[ 2 ] == 0x80 )
        return 3; // full-width space
    if ( c == 0xE2 && (unsigned char) p[ 1 ] == 0x80
         && ( (unsigned char) p[ 2 ] == 0x93 || (unsigned char) p[ 2 ] == 0x94 ) )
        return 3; // – —
    if ( c == 0xEF && (unsigned char) p[ 1 ] == 0xBC
         && ( (unsigned char) p[ 2 ] == 0x9A || (unsigned char) p[ 2 ] == 0x8F ) )
        return 3; // ： ／
    if ( c == 0xEF && (unsigned char) p[ 1 ] == 0xBD && (unsigned char) p[ 2 ] == 0x9C )
        return 3; // ｜
    return 0;
}

static size_t match_sep_suffix ( const char* s, size_t len )
{
    if ( len >= 1 )
    {
        unsigned char c = (unsigned char) s[ len - 1 ];
        if ( c == ' ' || c == '\t' || c == '-' || c == '/' || c == '|' || c == ':' )
            return 1;
    }
    if ( len >= 2 && (unsigned char) s[ len - 2 ] == 0xC2 && (unsigned char) s[ len - 1 ] == 0xB7 )
        return 2;
    if ( len >= 3 )
    {
        unsigned char a = (unsigned char) s[ len - 3 ], b = (unsigned char) s[ len - 2 ],
                      c = (unsigned char) s[ len - 1 ];
        if ( a == 0xE3 && b == 0x80 && c == 0x80 )
            return 3;
        if ( a == 0xE2 && b == 0x80 && ( c == 0x93 || c == 0x94 ) )
            return 3;
        if ( a == 0xEF && b == 0xBC && ( c == 0x9A || c == 0x8F ) )
            return 3;
        if ( a == 0xEF && b == 0xBD && c == 0x9C )
            return 3;
    }
    return 0;
}

static bool unwrap_matching_pair (
    char**      ps,
    size_t*     plen,
    const char* open_tok,
    size_t      olen,
    const char* close_tok,
    size_t      clen
)
{
    char*  s    = *ps;
    size_t slen = *plen;
    if ( slen <= olen + clen )
        return false;
    if ( memcmp ( s, open_tok, olen ) != 0 )
        return false;
    if ( memcmp ( s + slen - clen, close_tok, clen ) != 0 )
        return false;
    const char* inner     = s + olen;
    size_t      inner_len = slen - olen - clen;
    for ( size_t i = 0; i + clen <= inner_len; ++i )
    {
        if ( memcmp ( inner + i, close_tok, clen ) == 0 )
            return false;
    }
    s[ slen - clen ] = '\0';
    *ps              = s + olen;
    *plen            = inner_len;
    return true;
}

static void strip_wiki_disambig_suffix ( char* s, size_t* plen )
{
    static const char* const suffixes[] = {
        "(\xE7\x94\xB5\xE5\xAD\x90\xE6\xB8\xB8\xE6\x88\x8F)",                       // (电子游戏)
        "(\xE9\x9B\xBB\xE5\xAD\x90\xE9\x81\x8A\xE6\x88\xB2)",                       // (電子遊戲)
        "(\xE6\xB8\xB8\xE6\x88\x8F)",                                               // (游戏)
        "(\xE9\x81\x8A\xE6\x88\xB2)",                                               // (遊戲)
        "(\xE8\xA7\x86\xE9\xA2\x91\xE6\xB8\xB8\xE6\x88\x8F)",                       // (视频游戏)
        "(\xE7\x94\xB5\xE8\x84\x91\xE6\xB8\xB8\xE6\x88\x8F)",                       // (电脑游戏)
        "(\xE7\xB3\xBB\xE5\x88\x97)",                                               // (系列)
        "\xEF\xBC\x88\xE7\x94\xB5\xE5\xAD\x90\xE6\xB8\xB8\xE6\x88\x8F\xEF\xBC\x89", // （电子游戏）
        "\xEF\xBC\x88\xE6\xB8\xB8\xE6\x88\x8F\xEF\xBC\x89",                         // （游戏）
        "\xEF\xBC\x88\xE8\xA7\x86\xE9\xA2\x91\xE6\xB8\xB8\xE6\x88\x8F\xEF\xBC\x89", // （视频游戏）
        "\xEF\xBC\x88\xE7\x94\xB5\xE8\x84\x91\xE6\xB8\xB8\xE6\x88\x8F\xEF\xBC\x89", // （电脑游戏）
        nullptr,
    };
    size_t slen = *plen;
    for ( size_t i = 0; suffixes[ i ]; ++i )
    {
        size_t suflen = strlen ( suffixes[ i ] );
        if ( slen > suflen && memcmp ( s + slen - suflen, suffixes[ i ], suflen ) == 0 )
        {
            size_t nlen = slen - suflen;
            while ( nlen > 0 && ( s[ nlen - 1 ] == ' ' || s[ nlen - 1 ] == '\t' ) )
                --nlen;
            if ( nlen > 0 )
            {
                s[ nlen ] = '\0';
                *plen     = nlen;
                return;
            }
        }
    }
}

void sv_names_clean_zh ( const char* zh, const char* en, char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    out[ 0 ] = '\0';
    if ( !zh || !zh[ 0 ] )
        return;
    char zbuf[ SV_MAX_NAME ] = "", ebuf[ SV_MAX_NAME ] = "";
    strip_html_and_tm ( zh, zbuf, sizeof ( zbuf ) );
    if ( en && en[ 0 ] )
        sv_names_clean_en ( en, ebuf, sizeof ( ebuf ) );

    char* s = zbuf;
    while ( *s == ' ' || *s == '\t' )
        ++s;
    size_t slen = strlen ( s );
    while ( slen > 0 && ( s[ slen - 1 ] == ' ' || s[ slen - 1 ] == '\t' ) )
        s[ --slen ] = '\0';

    strip_wiki_disambig_suffix ( s, &slen );

    if ( ebuf[ 0 ] && has_cjk ( s ) )
    {
        size_t elen = strlen ( ebuf );
        // Prefix: "<EN> <ZH>", "<EN>：<ZH>", "<EN> (<ZH>)"
        if ( slen > elen && sv_strncasecmp ( s, ebuf, elen ) == 0 )
        {
            const char* rest = s + elen;
            size_t      step;
            while ( ( step = match_sep_prefix ( rest ) ) > 0 )
                rest += step;
            if ( has_cjk ( rest ) )
            {
                memmove ( s, rest, strlen ( rest ) + 1 );
                slen = strlen ( s );
            }
        }
        // Parenthesized suffix: "<ZH> (<EN>)" or "<ZH>（<EN>）"
        if ( slen > elen + 2 && s[ slen - 1 ] == ')' && sv_strncasecmp ( s + slen - 1 - elen, ebuf, elen ) == 0
             && s[ slen - 2 - elen ] == '(' )
        {
            size_t nlen = slen - 2 - elen;
            size_t step;
            while ( ( step = match_sep_suffix ( s, nlen ) ) > 0 )
                nlen -= step;
            char saved = s[ nlen ];
            s[ nlen ]  = '\0';
            if ( has_cjk ( s ) )
                slen = nlen;
            else
                s[ nlen ] = saved;
        }
        else if (
            slen > elen + 6 && (unsigned char) s[ slen - 3 ] == 0xEF && (unsigned char) s[ slen - 2 ] == 0xBC
            && (unsigned char) s[ slen - 1 ] == 0x89 && sv_strncasecmp ( s + slen - 3 - elen, ebuf, elen ) == 0
            && (unsigned char) s[ slen - 6 - elen ] == 0xEF && (unsigned char) s[ slen - 5 - elen ] == 0xBC
            && (unsigned char) s[ slen - 4 - elen ] == 0x88
        )
        {
            size_t nlen = slen - 6 - elen;
            size_t step;
            while ( ( step = match_sep_suffix ( s, nlen ) ) > 0 )
                nlen -= step;
            char saved = s[ nlen ];
            s[ nlen ]  = '\0';
            if ( has_cjk ( s ) )
                slen = nlen;
            else
                s[ nlen ] = saved;
        }
        // Bare suffix: "<ZH> <EN>" or "<ZH> - <EN>" or "<ZH>—<EN>"
        if ( slen > elen && sv_strncasecmp ( s + slen - elen, ebuf, elen ) == 0 )
        {
            size_t nlen = slen - elen;
            size_t step;
            while ( ( step = match_sep_suffix ( s, nlen ) ) > 0 )
                nlen -= step;
            char saved = s[ nlen ];
            s[ nlen ]  = '\0';
            if ( has_cjk ( s ) )
                slen = nlen;
            else
                s[ nlen ] = saved;
        }
    }

    if ( has_cjk ( s ) )
    {
        unwrap_matching_pair ( &s, &slen, "\xE3\x80\x8A", 3, "\xE3\x80\x8B", 3 ); // 《》
        unwrap_matching_pair ( &s, &slen, "\xEF\xBC\x88", 3, "\xEF\xBC\x89", 3 ); // （）
        unwrap_matching_pair ( &s, &slen, "(", 1, ")", 1 );
    }

    while ( *s == ' ' || *s == '\t' )
    {
        ++s;
        --slen;
    }
    while ( slen > 0 && ( s[ slen - 1 ] == ' ' || s[ slen - 1 ] == '\t' ) )
        s[ --slen ] = '\0';
    sv_strlcpy ( out, s, cap );
}

bool sv_names_classify_steam_excluded (
    int        type,
    bool       is_free,
    const int* player_cats,
    size_t     player_cat_cnt,
    const int* feat_cats,
    size_t     feat_cat_cnt
)
{
    if ( type != 0 )
        return true; // Non-game (software, tool, DLC, video, soundtrack, demo)
    bool has_sp = false, has_local = false, has_mmo = false, has_mp = false, has_online_mp = false;
    for ( size_t i = 0; i < player_cat_cnt; ++i )
    {
        int c = player_cats[ i ];
        if ( c == 2 )
            has_sp = true;
        if ( c == 24 || c == 37 || c == 39 || c == 48 )
            has_local = true;
        if ( c == 20 )
            has_mmo = true;
        if ( c == 1 || c == 20 || c == 36 || c == 38 || c == 49 )
            has_mp = true;
        if ( c == 36 || c == 38 )
            has_online_mp = true;
    }
    bool has_cloud = false, has_iap = false;
    for ( size_t i = 0; i < feat_cat_cnt; ++i )
    {
        int c = feat_cats[ i ];
        if ( c == 23 )
            has_cloud = true;
        if ( c == 35 )
            has_iap = true;
    }
    // 1. Pure online multiplayer (no single-player, no local/split-screen)
    if ( has_mp && !has_sp && !has_local )
        return true;
    // 2. Massively Multiplayer Online (server-side character/world progression)
    if ( has_mmo && !has_local )
        return true;
    // 3. Free-to-play live-service online game with IAP + online MP + no Steam Cloud
    if ( is_free && has_online_mp && has_iap && !has_cloud && !has_local )
        return true;
    return false;
}

static void normalize_title_key ( const char* src, char* out, size_t cap )
{
    char cleaned[ SV_MAX_NAME ];
    sv_names_clean_en ( src, cleaned, sizeof ( cleaned ) );
    size_t w = 0;
    for ( size_t i = 0; cleaned[ i ] && w + 1 < cap; ++i )
    {
        out[ w++ ] = (char) tolower ( (unsigned char) cleaned[ i ] );
    }
    out[ w ] = '\0';
}

static void names_path ( char* out, size_t cap )
{
    char appdata[ SV_MAX_PATH ];
    sv_get_appdata_dir ( appdata, sizeof ( appdata ) );
    sv_path_join ( out, cap, appdata, "names_cache.json" );
}

// Caller holds exclusive lock.
static void ensure_loaded ( void )
{
    if ( g_loaded )
        return;
    g_loaded = true;
    char path[ SV_MAX_PATH ];
    names_path ( path, sizeof ( path ) );
    char*  text = nullptr;
    cJSON* root = nullptr;
    if ( sv_read_entire_file ( path, &text, nullptr ) )
    {
        root = cJSON_Parse ( text );
        free ( text );
    }
    if ( root )
    {
        g_zh       = cJSON_DetachItemFromObjectCaseSensitive ( root, "zh" );
        g_en       = cJSON_DetachItemFromObjectCaseSensitive ( root, "en" );
        g_exclude  = cJSON_DetachItemFromObjectCaseSensitive ( root, "exclude" );
        g_meta_v2  = cJSON_DetachItemFromObjectCaseSensitive ( root, "meta_v2" );
        g_title_zh = cJSON_DetachItemFromObjectCaseSensitive ( root, "title_zh" );
        cJSON_Delete ( root );
    }
    if ( !cJSON_IsObject ( g_zh ) )
    {
        cJSON_Delete ( g_zh );
        g_zh = cJSON_CreateObject ();
    }
    if ( !cJSON_IsObject ( g_en ) )
    {
        cJSON_Delete ( g_en );
        g_en = cJSON_CreateObject ();
    }
    if ( !cJSON_IsObject ( g_exclude ) )
    {
        cJSON_Delete ( g_exclude );
        g_exclude = cJSON_CreateObject ();
    }
    if ( !cJSON_IsObject ( g_meta_v2 ) )
    {
        cJSON_Delete ( g_meta_v2 );
        g_meta_v2 = cJSON_CreateObject ();
    }
    if ( !cJSON_IsObject ( g_title_zh ) )
    {
        cJSON_Delete ( g_title_zh );
        g_title_zh = cJSON_CreateObject ();
    }
}

static void save_locked ( void )
{
    cJSON* root = cJSON_CreateObject ();
    cJSON_AddNumberToObject ( root, "v", 2 );
    cJSON_AddItemReferenceToObject ( root, "zh", g_zh );
    cJSON_AddItemReferenceToObject ( root, "en", g_en );
    cJSON_AddItemReferenceToObject ( root, "exclude", g_exclude );
    cJSON_AddItemReferenceToObject ( root, "meta_v2", g_meta_v2 );
    cJSON_AddItemReferenceToObject ( root, "title_zh", g_title_zh );
    char* printed = cJSON_PrintUnformatted ( root );
    cJSON_Delete ( root );
    if ( !printed )
        return;
    char path[ SV_MAX_PATH ];
    names_path ( path, sizeof ( path ) );
    sv_write_entire_file ( path, printed, strlen ( printed ) );
    free ( printed );
}

const char* sv_game_display_name ( const SvGameEntry* e )
{
    if ( !e )
        return "";
    if ( sv_i18n_get_lang () == SV_LANG_ZH_CN && e->zh_cn[ 0 ] )
        return e->zh_cn;
    return e->title[ 0 ] ? e->title : e->zh_cn;
}

static const char* extract_steam_appid_from_id ( const char* game_id, char* buf, size_t cap )
{
    if ( !game_id || !game_id[ 0 ] )
        return nullptr;
    const char* num = nullptr;
    if ( strncmp ( game_id, "steam_", 6 ) == 0 && game_id[ 6 ] )
        num = game_id + 6;
    else if ( strncmp ( game_id, "steam:", 6 ) == 0 && game_id[ 6 ] )
        num = game_id + 6;
    if ( !num )
        return nullptr;
    for ( const char* p = num; *p; ++p )
        if ( *p < '0' || *p > '9' )
            return nullptr;
    sv_strlcpy ( buf, num, cap );
    return buf;
}

static const char* effective_appid ( const SvGameEntry* e, char* buf, size_t cap )
{
    if ( e->steam_id[ 0 ] )
        return e->steam_id;
    return extract_steam_appid_from_id ( e->id, buf, cap );
}

bool sv_names_is_excluded ( const char* steam_id )
{
    if ( !steam_id || !steam_id[ 0 ] )
        return false;
    // A clean or offline profile must not rediscover excluded games through userdata/remote.
    static const char* const excluded[] = {
#include "steam_excluded.inc"
    };
    size_t lo = 0, hi = sizeof ( excluded ) / sizeof ( excluded[ 0 ] );
    while ( lo < hi )
    {
        size_t mid = lo + ( hi - lo ) / 2;
        int    cmp = strcmp ( steam_id, excluded[ mid ] );
        if ( cmp == 0 )
            return true;
        if ( cmp < 0 )
            hi = mid;
        else
            lo = mid + 1;
    }
    AcquireSRWLockExclusive ( &g_names_lock );
    ensure_loaded ();
    const cJSON* ex  = cJSON_GetObjectItemCaseSensitive ( g_exclude, steam_id );
    bool         res = cJSON_IsTrue ( ex );
    ReleaseSRWLockExclusive ( &g_names_lock );
    return res;
}

bool sv_names_is_excluded_game_id ( const char* game_id )
{
    char appid[ 32 ];
    return sv_names_is_excluded ( extract_steam_appid_from_id ( game_id, appid, sizeof ( appid ) ) );
}

size_t sv_names_prune_excluded ( SvDetectedGame* games, size_t count )
{
    if ( !games || count == 0 )
        return count;
    size_t kept = 0;
    for ( size_t i = 0; i < count; ++i )
    {
        SvGameEntry* e = &games[ i ].entry;
        char         idbuf[ 32 ];
        const char*  appid = effective_appid ( e, idbuf, sizeof ( idbuf ) );
        if ( !e->is_custom && appid && sv_names_is_excluded ( appid ) )
        {
            sv_game_entry_free ( &games[ i ].entry );
            free ( games[ i ].paths );
            continue;
        }
        if ( kept != i )
            games[ kept ] = games[ i ];
        ++kept;
    }
    return kept;
}

void sv_names_resolve_id ( const char* game_id, const char* fallback_title, char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    out[ 0 ]            = '\0';
    bool        want_zh = ( sv_i18n_get_lang () == SV_LANG_ZH_CN );
    char        idbuf[ 32 ];
    const char* appid = extract_steam_appid_from_id ( game_id, idbuf, sizeof ( idbuf ) );
    AcquireSRWLockExclusive ( &g_names_lock );
    ensure_loaded ();
    if ( appid )
    {
        const cJSON* zh  = cJSON_GetObjectItemCaseSensitive ( g_zh, appid );
        const cJSON* en  = cJSON_GetObjectItemCaseSensitive ( g_en, appid );
        const char*  czh = ( cJSON_IsString ( zh ) && zh->valuestring[ 0 ] ) ? zh->valuestring : nullptr;
        const char*  cen = ( cJSON_IsString ( en ) && en->valuestring[ 0 ] ) ? en->valuestring : nullptr;
        if ( want_zh )
        {
            if ( czh && has_cjk ( czh ) )
                sv_names_clean_zh ( czh, cen ? cen : fallback_title, out, cap );
            else if ( czh )
                sv_names_clean_en ( czh, out, cap );
            else if ( cen )
                sv_names_clean_en ( cen, out, cap );
        }
        else
        {
            if ( cen )
                sv_names_clean_en ( cen, out, cap );
        }
    }
    else if ( want_zh && fallback_title && fallback_title[ 0 ] )
    {
        char key[ SV_MAX_NAME ];
        normalize_title_key ( fallback_title, key, sizeof ( key ) );
        const cJSON* tzh = key[ 0 ] ? cJSON_GetObjectItemCaseSensitive ( g_title_zh, key ) : nullptr;
        if ( cJSON_IsString ( tzh ) && tzh->valuestring[ 0 ] && has_cjk ( tzh->valuestring ) )
        {
            sv_names_clean_zh ( tzh->valuestring, fallback_title, out, cap );
        }
    }
    ReleaseSRWLockExclusive ( &g_names_lock );
    if ( out[ 0 ] )
        return;
    if ( fallback_title && fallback_title[ 0 ] )
    {
        if ( want_zh && has_cjk ( fallback_title ) )
            sv_names_clean_zh ( fallback_title, nullptr, out, cap );
        else
            sv_names_clean_en ( fallback_title, out, cap );
    }
    else
    {
        sv_strlcpy ( out, game_id ? game_id : "", cap );
    }
}

void sv_names_apply ( SvDetectedGame* games, size_t count )
{
    if ( !games )
        return;
    AcquireSRWLockExclusive ( &g_names_lock );
    ensure_loaded ();
    for ( size_t i = 0; i < count; ++i )
    {
        SvGameEntry* e = &games[ i ].entry;
        char         idbuf[ 32 ];
        const char*  appid = effective_appid ( e, idbuf, sizeof ( idbuf ) );
        if ( appid )
        {
            const cJSON* zh  = cJSON_GetObjectItemCaseSensitive ( g_zh, appid );
            const cJSON* en  = cJSON_GetObjectItemCaseSensitive ( g_en, appid );
            const char*  czh = ( cJSON_IsString ( zh ) && zh->valuestring[ 0 ] ) ? zh->valuestring : nullptr;
            const char*  cen = ( cJSON_IsString ( en ) && en->valuestring[ 0 ] ) ? en->valuestring : nullptr;

            if ( !e->title[ 0 ] || strncmp ( e->title, "Steam App ", 10 ) == 0 || has_cjk ( e->title ) )
            {
                if ( cen )
                    sv_names_clean_en ( cen, e->title, sizeof ( e->title ) );
            }
            else if ( !e->is_custom && e->title[ 0 ] )
            {
                sv_names_clean_en ( e->title, e->title, sizeof ( e->title ) );
            }

            if ( !e->is_custom && czh && has_cjk ( czh ) )
            {
                // Prefer cached official CJK if entry lacks CJK or to keep both cleaned
                if ( !e->zh_cn[ 0 ] || !has_cjk ( e->zh_cn ) )
                {
                    sv_names_clean_zh ( czh, cen ? cen : e->title, e->zh_cn, sizeof ( e->zh_cn ) );
                }
            }
            if ( e->zh_cn[ 0 ] && has_cjk ( e->zh_cn ) )
            {
                char cleaned[ SV_MAX_NAME ];
                sv_names_clean_zh ( e->zh_cn, cen ? cen : e->title, cleaned, sizeof ( cleaned ) );
                if ( cleaned[ 0 ] )
                    sv_strlcpy ( e->zh_cn, cleaned, sizeof ( e->zh_cn ) );
            }
            else if ( e->zh_cn[ 0 ] )
            {
                sv_names_clean_en ( e->zh_cn, e->zh_cn, sizeof ( e->zh_cn ) );
            }
            else if ( czh )
            {
                sv_names_clean_en ( czh, e->zh_cn, sizeof ( e->zh_cn ) );
            }
        }
        else
        {
            if ( !e->is_custom && e->title[ 0 ] )
            {
                sv_names_clean_en ( e->title, e->title, sizeof ( e->title ) );
            }
            if ( !e->is_custom && ( !e->zh_cn[ 0 ] || !has_cjk ( e->zh_cn ) ) && e->title[ 0 ] )
            {
                char key[ SV_MAX_NAME ];
                normalize_title_key ( e->title, key, sizeof ( key ) );
                const cJSON* tzh = key[ 0 ] ? cJSON_GetObjectItemCaseSensitive ( g_title_zh, key ) : nullptr;
                if ( cJSON_IsString ( tzh ) && tzh->valuestring[ 0 ] && has_cjk ( tzh->valuestring ) )
                {
                    sv_names_clean_zh ( tzh->valuestring, e->title, e->zh_cn, sizeof ( e->zh_cn ) );
                }
            }
            if ( e->zh_cn[ 0 ] && has_cjk ( e->zh_cn ) )
            {
                char cleaned[ SV_MAX_NAME ];
                sv_names_clean_zh ( e->zh_cn, e->title, cleaned, sizeof ( cleaned ) );
                if ( cleaned[ 0 ] )
                    sv_strlcpy ( e->zh_cn, cleaned, sizeof ( e->zh_cn ) );
            }
            else if ( e->zh_cn[ 0 ] )
            {
                sv_names_clean_en ( e->zh_cn, e->zh_cn, sizeof ( e->zh_cn ) );
            }
        }
    }
    ReleaseSRWLockExclusive ( &g_names_lock );
}

size_t sv_names_missing ( const SvDetectedGame* games, size_t count, char ids[][ 32 ], size_t max_ids )
{
    size_t n = 0;
    if ( !games )
        return 0;
    AcquireSRWLockExclusive ( &g_names_lock );
    ensure_loaded ();
    for ( size_t i = 0; i < count && n < max_ids; ++i )
    {
        const SvGameEntry* e = &games[ i ].entry;
        if ( e->is_custom )
            continue;
        char        idbuf[ 32 ];
        const char* appid = effective_appid ( e, idbuf, sizeof ( idbuf ) );
        if ( !appid )
            continue;
        if ( cJSON_GetObjectItemCaseSensitive ( g_meta_v2, appid ) )
            continue;
        bool dup = false;
        for ( size_t k = 0; k < n && !dup; ++k )
            dup = strcmp ( ids[ k ], appid ) == 0;
        if ( !dup )
            sv_strlcpy ( ids[ n++ ], appid, 32 );
    }
    ReleaseSRWLockExclusive ( &g_names_lock );
    return n;
}

size_t sv_names_missing_titles (
    const SvDetectedGame* games,
    size_t                count,
    char                  titles[][ SV_MAX_NAME ],
    size_t                max_titles
)
{
    size_t n = 0;
    if ( !games )
        return 0;
    AcquireSRWLockExclusive ( &g_names_lock );
    ensure_loaded ();
    for ( size_t i = 0; i < count && n < max_titles; ++i )
    {
        const SvGameEntry* e = &games[ i ].entry;
        if ( e->is_custom || !e->title[ 0 ] )
            continue;
        char idbuf[ 32 ];
        if ( effective_appid ( e, idbuf, sizeof ( idbuf ) ) )
            continue; // Steam games handled by Steam batch
        if ( e->zh_cn[ 0 ] && has_cjk ( e->zh_cn ) )
            continue;
        char key[ SV_MAX_NAME ];
        normalize_title_key ( e->title, key, sizeof ( key ) );
        if ( !key[ 0 ] || cJSON_GetObjectItemCaseSensitive ( g_title_zh, key ) )
            continue;
        bool dup = false;
        for ( size_t k = 0; k < n && !dup; ++k )
            dup = sv_strcasecmp ( titles[ k ], e->title ) == 0;
        if ( !dup )
            sv_strlcpy ( titles[ n++ ], e->title, SV_MAX_NAME );
    }
    ReleaseSRWLockExclusive ( &g_names_lock );
    return n;
}

// ======================================================================
// Official Network Metadata Pipeline:
//   1. Steam IStoreBrowseService/GetItems/v1 (batch schinese + english + categories)
//   2. Wikidata SPARQL (P1733) + zh.wikipedia (action=parse&prop=displaytitle&variant=zh-cn)
//   3. en.wikipedia (langlinks=zh) -> zh.wikipedia (variant=zh-cn) for non-Steam titles
// ======================================================================

typedef struct SteamBatchMeta
{
    char appid[ 32 ];
    char zh[ SV_MAX_NAME ];
    char en[ SV_MAX_NAME ];
    bool excluded;
    bool resolved;
} SteamBatchMeta;

static size_t json_int_array ( const cJSON* arr, int* out, size_t cap )
{
    if ( !cJSON_IsArray ( arr ) )
        return 0;
    size_t       n  = 0;
    const cJSON* el = nullptr;
    cJSON_ArrayForEach ( el, arr )
    {
        if ( n >= cap )
            break;
        if ( cJSON_IsNumber ( el ) )
            out[ n++ ] = (int) el->valuedouble;
    }
    return n;
}

static bool fetch_steam_browse_chunk (
    SteamBatchMeta* items,
    size_t          count,
    const char*     lang,
    const char*     cc,
    bool            parse_class
)
{
    if ( !items || count == 0 )
        return false;
    // Build input_json:
    // {"ids":[{"appid":...},...],"context":{"language":"...","country_code":"..."},"data_request":{"include_basic_info":true}}
    size_t jcap = 256 + count * 24;
    char*  jbuf = (char*) malloc ( jcap );
    if ( !jbuf )
        return false;
    size_t pos = (size_t) snprintf ( jbuf, jcap, "{\"ids\":[" );
    for ( size_t i = 0; i < count; ++i )
    {
        pos += (size_t) snprintf ( jbuf + pos, jcap - pos, "%s{\"appid\":%s}", i ? "," : "", items[ i ].appid );
    }
    snprintf (
        jbuf + pos,
        jcap - pos,
        "],\"context\":{\"language\":\"%s\",\"country_code\":\"%s\"},\"data_request\":{\"include_basic_info\":true}}",
        lang,
        cc
    );

    size_t enc_cap = strlen ( jbuf ) * 3 + 16;
    char*  enc     = (char*) malloc ( enc_cap );
    char*  url     = (char*) malloc ( enc_cap + 128 );
    if ( !enc || !url )
    {
        free ( jbuf );
        free ( enc );
        free ( url );
        return false;
    }
    sv_url_encode ( jbuf, enc, enc_cap );
    snprintf ( url, enc_cap + 128, "https://api.steampowered.com/IStoreBrowseService/GetItems/v1/?input_json=%s", enc );
    free ( jbuf );
    free ( enc );

    SvHttpResponse resp;
    bool           ok = false;
    if ( sv_http_request ( "GET", url, nullptr, 0, nullptr, 0, &resp ) && resp.status_code == 200 && resp.body )
    {
        cJSON* root = cJSON_Parse ( resp.body );
        if ( root )
        {
            const cJSON* r   = cJSON_GetObjectItemCaseSensitive ( root, "response" );
            const cJSON* arr = r ? cJSON_GetObjectItemCaseSensitive ( r, "store_items" ) : nullptr;
            if ( cJSON_IsArray ( arr ) )
            {
                ok              = true;
                const cJSON* it = nullptr;
                cJSON_ArrayForEach ( it, arr )
                {
                    const cJSON* aid_j = cJSON_GetObjectItemCaseSensitive ( it, "appid" );
                    if ( !cJSON_IsNumber ( aid_j ) )
                        continue;
                    char aid_s[ 32 ];
                    snprintf ( aid_s, sizeof ( aid_s ), "%llu", (unsigned long long) aid_j->valuedouble );
                    SteamBatchMeta* slot = nullptr;
                    for ( size_t k = 0; k < count; ++k )
                    {
                        if ( strcmp ( items[ k ].appid, aid_s ) == 0 )
                        {
                            slot = &items[ k ];
                            break;
                        }
                    }
                    if ( !slot )
                        continue;
                    slot->resolved = true;

                    const cJSON* nm = cJSON_GetObjectItemCaseSensitive ( it, "name" );
                    if ( cJSON_IsString ( nm ) && nm->valuestring[ 0 ] )
                    {
                        if ( strcmp ( lang, "schinese" ) == 0 )
                            sv_strlcpy ( slot->zh, nm->valuestring, sizeof ( slot->zh ) );
                        else
                            sv_strlcpy ( slot->en, nm->valuestring, sizeof ( slot->en ) );
                    }
                    if ( parse_class )
                    {
                        const cJSON* tp_j    = cJSON_GetObjectItemCaseSensitive ( it, "type" );
                        const cJSON* fr_j    = cJSON_GetObjectItemCaseSensitive ( it, "is_free" );
                        const cJSON* cats    = cJSON_GetObjectItemCaseSensitive ( it, "categories" );
                        int          tp      = cJSON_IsNumber ( tp_j ) ? (int) tp_j->valuedouble : 0;
                        bool         is_free = cJSON_IsTrue ( fr_j );
                        int          pc[ 64 ], fc[ 64 ];
                        size_t       pcn = cats
                                             ? json_int_array (
                                                   cJSON_GetObjectItemCaseSensitive ( cats, "supported_player_categoryids" ),
                                                   pc,
                                                   64
                                               )
                                             : 0;
                        size_t       fcn = cats ? json_int_array (
                                                      cJSON_GetObjectItemCaseSensitive ( cats, "feature_categoryids" ),
                                                      fc,
                                                      64
                                                  )
                                                : 0;
                        slot->excluded   = sv_names_classify_steam_excluded ( tp, is_free, pc, pcn, fc, fcn );
                    }
                }
            }
            cJSON_Delete ( root );
        }
    }
    sv_http_response_free ( &resp );
    free ( url );
    return ok;
}

static bool fetch_zhwiki_displaytitle ( const char* page_title, char* out, size_t cap )
{
    if ( !page_title || !page_title[ 0 ] || !out || cap == 0 )
        return false;
    out[ 0 ] = '\0';
    char enc[ 768 ], url[ 1024 ];
    sv_url_encode ( page_title, enc, sizeof ( enc ) );
    snprintf (
        url,
        sizeof ( url ),
        "https://zh.wikipedia.org/w/api.php?action=parse&format=json&prop=displaytitle&variant=zh-cn&page=%s",
        enc
    );
    const SvHttpHeader hdrs[] = { { "User-Agent", "SaveVault/1.1.0" } };
    SvHttpResponse     resp;
    bool               ok = false;
    if ( sv_http_request ( "GET", url, hdrs, 1, nullptr, 0, &resp ) && resp.status_code == 200 && resp.body )
    {
        cJSON* root = cJSON_Parse ( resp.body );
        if ( root )
        {
            const cJSON* p  = cJSON_GetObjectItemCaseSensitive ( root, "parse" );
            const cJSON* dt = p ? cJSON_GetObjectItemCaseSensitive ( p, "displaytitle" ) : nullptr;
            if ( cJSON_IsString ( dt ) && dt->valuestring[ 0 ] )
            {
                sv_names_clean_zh ( dt->valuestring, nullptr, out, cap );
                ok = out[ 0 ] != '\0';
            }
            cJSON_Delete ( root );
        }
    }
    sv_http_response_free ( &resp );
    return ok;
}

static void fetch_wikidata_zh_for_chunk ( SteamBatchMeta* items, size_t count )
{
    // Collect indices of non-excluded items whose Steam schinese name lacks CJK
    size_t idx[ 32 ];
    size_t n = 0;
    for ( size_t i = 0; i < count && n < 32; ++i )
    {
        if ( !items[ i ].resolved || items[ i ].excluded )
            continue;
        if ( !has_cjk ( items[ i ].zh ) )
            idx[ n++ ] = i;
    }
    if ( n == 0 )
        return;

    char   query[ 2048 ];
    size_t pos =
        (size_t) snprintf ( query, sizeof ( query ), "SELECT ?appid ?zhcn ?zhhans ?zhwiki WHERE { VALUES ?appid {" );
    for ( size_t k = 0; k < n; ++k )
    {
        pos += (size_t) snprintf ( query + pos, sizeof ( query ) - pos, " \"%s\"", items[ idx[ k ] ].appid );
    }
    snprintf (
        query + pos,
        sizeof ( query ) - pos,
        " } ?item wdt:P1733 ?appid . "
        "OPTIONAL { ?item rdfs:label ?zhcn FILTER(LANG(?zhcn)=\"zh-cn\") } "
        "OPTIONAL { ?item rdfs:label ?zhhans FILTER(LANG(?zhhans)=\"zh-hans\") } "
        "OPTIONAL { ?sitelink schema:about ?item ; schema:isPartOf <https://zh.wikipedia.org/> ; schema:name ?zhwiki } "
        "}"
    );

    char enc[ 4096 ], url[ 4352 ];
    sv_url_encode ( query, enc, sizeof ( enc ) );
    snprintf ( url, sizeof ( url ), "https://query.wikidata.org/sparql?format=json&query=%s", enc );

    const SvHttpHeader hdrs[] = {
        { "User-Agent", "SaveVault/1.1.0" },
        { "Accept", "application/sparql-results+json" }
    };
    SvHttpResponse resp;
    if ( !sv_http_request ( "GET", url, hdrs, 2, nullptr, 0, &resp ) || resp.status_code != 200 || !resp.body )
    {
        sv_http_response_free ( &resp );
        return;
    }

    char zhcn_arr[ 32 ][ SV_MAX_NAME ];
    char zhhans_arr[ 32 ][ SV_MAX_NAME ];
    char zhwiki_arr[ 32 ][ SV_MAX_NAME ];
    memset ( zhcn_arr, 0, sizeof ( zhcn_arr ) );
    memset ( zhhans_arr, 0, sizeof ( zhhans_arr ) );
    memset ( zhwiki_arr, 0, sizeof ( zhwiki_arr ) );

    cJSON* root = cJSON_Parse ( resp.body );
    sv_http_response_free ( &resp );
    if ( !root )
        return;

    const cJSON* res      = cJSON_GetObjectItemCaseSensitive ( root, "results" );
    const cJSON* bindings = res ? cJSON_GetObjectItemCaseSensitive ( res, "bindings" ) : nullptr;
    const cJSON* b        = nullptr;
    cJSON_ArrayForEach ( b, bindings )
    {
        const cJSON* aid_o = cJSON_GetObjectItemCaseSensitive ( b, "appid" );
        const cJSON* aid_v = aid_o ? cJSON_GetObjectItemCaseSensitive ( aid_o, "value" ) : nullptr;
        if ( !cJSON_IsString ( aid_v ) || !aid_v->valuestring[ 0 ] )
            continue;
        size_t match = (size_t) -1;
        for ( size_t k = 0; k < n; ++k )
        {
            if ( strcmp ( items[ idx[ k ] ].appid, aid_v->valuestring ) == 0 )
            {
                match = k;
                break;
            }
        }
        if ( match == (size_t) -1 )
            continue;
        const cJSON* o;
        if ( !zhcn_arr[ match ][ 0 ] && ( o = cJSON_GetObjectItemCaseSensitive ( b, "zhcn" ) ) )
        {
            const cJSON* v = cJSON_GetObjectItemCaseSensitive ( o, "value" );
            if ( cJSON_IsString ( v ) && v->valuestring[ 0 ] )
                sv_strlcpy ( zhcn_arr[ match ], v->valuestring, SV_MAX_NAME );
        }
        if ( !zhhans_arr[ match ][ 0 ] && ( o = cJSON_GetObjectItemCaseSensitive ( b, "zhhans" ) ) )
        {
            const cJSON* v = cJSON_GetObjectItemCaseSensitive ( o, "value" );
            if ( cJSON_IsString ( v ) && v->valuestring[ 0 ] )
                sv_strlcpy ( zhhans_arr[ match ], v->valuestring, SV_MAX_NAME );
        }
        if ( !zhwiki_arr[ match ][ 0 ] && ( o = cJSON_GetObjectItemCaseSensitive ( b, "zhwiki" ) ) )
        {
            const cJSON* v = cJSON_GetObjectItemCaseSensitive ( o, "value" );
            if ( cJSON_IsString ( v ) && v->valuestring[ 0 ] )
                sv_strlcpy ( zhwiki_arr[ match ], v->valuestring, SV_MAX_NAME );
        }
    }
    cJSON_Delete ( root );

    for ( size_t k = 0; k < n; ++k )
    {
        SteamBatchMeta* it                  = &items[ idx[ k ] ];
        char            cand[ SV_MAX_NAME ] = "";
        bool            wiki_answered       = false;
        if ( zhwiki_arr[ k ][ 0 ] )
        {
            char wt[ SV_MAX_NAME ] = "";
            if ( fetch_zhwiki_displaytitle ( zhwiki_arr[ k ], wt, sizeof ( wt ) ) )
            {
                wiki_answered = true;
                if ( has_cjk ( wt ) )
                {
                    sv_names_clean_zh ( wt, it->en, cand, sizeof ( cand ) );
                }
            }
        }
        // Only fall back to raw Wikidata labels when zh.wikipedia did not answer.
        // If zh.wikipedia answered with a non-CJK displaytitle (e.g. "Inside"), respect it.
        if ( !wiki_answered && !has_cjk ( cand ) && has_cjk ( zhcn_arr[ k ] ) )
        {
            sv_names_clean_zh ( zhcn_arr[ k ], it->en, cand, sizeof ( cand ) );
        }
        if ( !wiki_answered && !has_cjk ( cand ) && has_cjk ( zhhans_arr[ k ] ) )
        {
            sv_names_clean_zh ( zhhans_arr[ k ], it->en, cand, sizeof ( cand ) );
        }
        if ( has_cjk ( cand ) )
        {
            sv_strlcpy ( it->zh, cand, sizeof ( it->zh ) );
        }
    }
}

size_t sv_names_fetch_batch ( const char ids[][ 32 ], size_t count )
{
    if ( !ids || count == 0 )
        return 0;
    size_t       updated = 0;
    const size_t CHUNK   = 25;
    for ( size_t off = 0; off < count; off += CHUNK )
    {
        size_t         n = ( count - off > CHUNK ) ? CHUNK : ( count - off );
        SteamBatchMeta batch[ 25 ];
        memset ( batch, 0, sizeof ( batch ) );
        size_t valid = 0;
        for ( size_t i = 0; i < n; ++i )
        {
            const char* s = ids[ off + i ];
            if ( !s[ 0 ] )
                continue;
            bool digits = true;
            for ( const char* p = s; *p; ++p )
                if ( *p < '0' || *p > '9' )
                {
                    digits = false;
                    break;
                }
            if ( !digits )
                continue;
            sv_strlcpy ( batch[ valid++ ].appid, s, sizeof ( batch[ 0 ].appid ) );
        }
        if ( valid == 0 )
            continue;

        bool ok_zh = fetch_steam_browse_chunk ( batch, valid, "schinese", "CN", true );
        bool ok_en = fetch_steam_browse_chunk ( batch, valid, "english", "US", !ok_zh );
        if ( !ok_zh && !ok_en )
            continue; // Network failure: do not cache negative

        // Clean Steam titles first
        for ( size_t i = 0; i < valid; ++i )
        {
            if ( batch[ i ].en[ 0 ] )
                sv_names_clean_en ( batch[ i ].en, batch[ i ].en, sizeof ( batch[ i ].en ) );
            if ( batch[ i ].zh[ 0 ] )
            {
                if ( has_cjk ( batch[ i ].zh ) )
                {
                    char cleaned[ SV_MAX_NAME ];
                    sv_names_clean_zh ( batch[ i ].zh, batch[ i ].en, cleaned, sizeof ( cleaned ) );
                    sv_strlcpy ( batch[ i ].zh, cleaned, sizeof ( batch[ i ].zh ) );
                }
                else
                {
                    sv_names_clean_en ( batch[ i ].zh, batch[ i ].zh, sizeof ( batch[ i ].zh ) );
                }
            }
        }

        // For non-excluded Steam games whose store title is English-only, query Wikidata + zh.wikipedia (variant=zh-cn)
        fetch_wikidata_zh_for_chunk ( batch, valid );

        AcquireSRWLockExclusive ( &g_names_lock );
        ensure_loaded ();
        for ( size_t i = 0; i < valid; ++i )
        {
            const char* aid = batch[ i ].appid;
            cJSON_DeleteItemFromObjectCaseSensitive ( g_meta_v2, aid );
            cJSON_AddBoolToObject ( g_meta_v2, aid, true );

            cJSON_DeleteItemFromObjectCaseSensitive ( g_exclude, aid );
            if ( batch[ i ].excluded )
                cJSON_AddBoolToObject ( g_exclude, aid, true );

            if ( batch[ i ].zh[ 0 ] )
            {
                cJSON_DeleteItemFromObjectCaseSensitive ( g_zh, aid );
                cJSON_AddStringToObject ( g_zh, aid, batch[ i ].zh );
            }
            if ( batch[ i ].en[ 0 ] )
            {
                cJSON_DeleteItemFromObjectCaseSensitive ( g_en, aid );
                cJSON_AddStringToObject ( g_en, aid, batch[ i ].en );
            }
            ++updated;
        }
        save_locked ();
        ReleaseSRWLockExclusive ( &g_names_lock );
    }
    return updated;
}

size_t sv_names_fetch_exclude_batch ( const char ids[][ 32 ], size_t count )
{
    if ( !ids || count == 0 )
        return 0;
    size_t       updated = 0;
    const size_t CHUNK   = 25;
    for ( size_t off = 0; off < count; off += CHUNK )
    {
        size_t         n = ( count - off > CHUNK ) ? CHUNK : ( count - off );
        SteamBatchMeta batch[ 25 ];
        memset ( batch, 0, sizeof ( batch ) );
        size_t valid = 0;
        for ( size_t i = 0; i < n; ++i )
        {
            const char* s = ids[ off + i ];
            if ( !s[ 0 ] )
                continue;
            bool digits = true;
            for ( const char* p = s; *p; ++p )
                if ( *p < '0' || *p > '9' )
                {
                    digits = false;
                    break;
                }
            if ( !digits )
                continue;
            sv_strlcpy ( batch[ valid++ ].appid, s, sizeof ( batch[ 0 ].appid ) );
        }
        if ( valid == 0 )
            continue;
        if ( !fetch_steam_browse_chunk ( batch, valid, "schinese", "CN", true ) )
            continue;

        AcquireSRWLockExclusive ( &g_names_lock );
        ensure_loaded ();
        for ( size_t i = 0; i < valid; ++i )
        {
            const char* aid = batch[ i ].appid;
            cJSON_DeleteItemFromObjectCaseSensitive ( g_exclude, aid );
            if ( batch[ i ].excluded )
                cJSON_AddBoolToObject ( g_exclude, aid, true );
            ++updated;
        }
        save_locked ();
        ReleaseSRWLockExclusive ( &g_names_lock );
    }
    return updated;
}

bool sv_names_fetch ( const char* steam_id )
{
    if ( !steam_id || !steam_id[ 0 ] )
        return false;
    char ids[ 1 ][ 32 ];
    sv_strlcpy ( ids[ 0 ], steam_id, sizeof ( ids[ 0 ] ) );
    return sv_names_fetch_batch ( ids, 1 ) > 0;
}

bool sv_names_fetch_title_zh ( const char* en_title )
{
    if ( !en_title || !en_title[ 0 ] )
        return false;
    char cleaned_en[ SV_MAX_NAME ], key[ SV_MAX_NAME ];
    sv_names_clean_en ( en_title, cleaned_en, sizeof ( cleaned_en ) );
    normalize_title_key ( cleaned_en, key, sizeof ( key ) );
    if ( !cleaned_en[ 0 ] || !key[ 0 ] )
        return false;

    char enc[ 768 ], url[ 1024 ];
    sv_url_encode ( cleaned_en, enc, sizeof ( enc ) );
    snprintf (
        url,
        sizeof ( url ),
        "https://en.wikipedia.org/w/api.php?action=query&format=json&redirects=1&prop=langlinks&lllang=zh&titles=%s",
        enc
    );
    const SvHttpHeader hdrs[] = { { "User-Agent", "SaveVault/1.1.0" } };
    SvHttpResponse     resp;
    if ( !sv_http_request ( "GET", url, hdrs, 1, nullptr, 0, &resp ) || resp.status_code != 200 || !resp.body )
    {
        sv_http_response_free ( &resp );
        return false;
    }

    char   zh_page[ SV_MAX_NAME ] = "";
    cJSON* root                   = cJSON_Parse ( resp.body );
    sv_http_response_free ( &resp );
    if ( root )
    {
        const cJSON* q     = cJSON_GetObjectItemCaseSensitive ( root, "query" );
        const cJSON* pages = q ? cJSON_GetObjectItemCaseSensitive ( q, "pages" ) : nullptr;
        const cJSON* page  = pages ? pages->child : nullptr;
        if ( page )
        {
            const cJSON* lls  = cJSON_GetObjectItemCaseSensitive ( page, "langlinks" );
            const cJSON* ll0  = cJSON_GetArrayItem ( lls, 0 );
            const cJSON* star = ll0 ? cJSON_GetObjectItemCaseSensitive ( ll0, "*" ) : nullptr;
            if ( cJSON_IsString ( star ) && star->valuestring[ 0 ] )
            {
                sv_strlcpy ( zh_page, star->valuestring, sizeof ( zh_page ) );
            }
        }
        cJSON_Delete ( root );
    }

    char zh_cn[ SV_MAX_NAME ] = "";
    if ( zh_page[ 0 ] )
    {
        fetch_zhwiki_displaytitle ( zh_page, zh_cn, sizeof ( zh_cn ) );
        if ( has_cjk ( zh_cn ) )
        {
            char tmp[ SV_MAX_NAME ];
            sv_names_clean_zh ( zh_cn, cleaned_en, tmp, sizeof ( tmp ) );
            sv_strlcpy ( zh_cn, tmp, sizeof ( zh_cn ) );
        }
    }

    AcquireSRWLockExclusive ( &g_names_lock );
    ensure_loaded ();
    cJSON_DeleteItemFromObjectCaseSensitive ( g_title_zh, key );
    cJSON_AddStringToObject ( g_title_zh, key, has_cjk ( zh_cn ) ? zh_cn : "" );
    save_locked ();
    ReleaseSRWLockExclusive ( &g_names_lock );
    return has_cjk ( zh_cn );
}
