#include "sv_names.h"

#include "cJSON.h"
#include "sv_config.h"
#include "sv_i18n.h"

#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static pthread_mutex_t g_names_lock = PTHREAD_MUTEX_INITIALIZER;
static cJSON*          g_zh         = nullptr;
static cJSON*          g_en         = nullptr;
static cJSON*          g_exclude    = nullptr;
static cJSON*          g_title_zh   = nullptr;
static bool            g_loaded     = false;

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
        return 2;
    if ( c == 0xE3 && (unsigned char) p[ 1 ] == 0x80 && (unsigned char) p[ 2 ] == 0x80 )
        return 3;
    if ( c == 0xE2 && (unsigned char) p[ 1 ] == 0x80
         && ( (unsigned char) p[ 2 ] == 0x93 || (unsigned char) p[ 2 ] == 0x94 ) )
        return 3;
    if ( c == 0xEF && (unsigned char) p[ 1 ] == 0xBC
         && ( (unsigned char) p[ 2 ] == 0x9A || (unsigned char) p[ 2 ] == 0x8F ) )
        return 3;
    if ( c == 0xEF && (unsigned char) p[ 1 ] == 0xBD && (unsigned char) p[ 2 ] == 0x9C )
        return 3;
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
        "(\xE7\x94\xB5\xE5\xAD\x90\xE6\xB8\xB8\xE6\x88\x8F)",
        "(\xE9\x9B\xBB\xE5\xAD\x90\xE9\x81\x8A\xE6\x88\xB2)",
        "(\xE6\xB8\xB8\xE6\x88\x8F)",
        "(\xE9\x81\x8A\xE6\x88\xB2)",
        "(\xE8\xA7\x86\xE9\xA2\x91\xE6\xB8\xB8\xE6\x88\x8F)",
        "(\xE7\x94\xB5\xE8\x84\x91\xE6\xB8\xB8\xE6\x88\x8F)",
        "(\xE7\xB3\xBB\xE5\x88\x97)",
        "\xEF\xBC\x88\xE7\x94\xB5\xE5\xAD\x90\xE6\xB8\xB8\xE6\x88\x8F\xEF\xBC\x89",
        "\xEF\xBC\x88\xE6\xB8\xB8\xE6\x88\x8F\xEF\xBC\x89",
        "\xEF\xBC\x88\xE8\xA7\x86\xE9\xA2\x91\xE6\xB8\xB8\xE6\x88\x8F\xEF\xBC\x89",
        "\xEF\xBC\x88\xE7\x94\xB5\xE8\x84\x91\xE6\xB8\xB8\xE6\x88\x8F\xEF\xBC\x89",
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
        unwrap_matching_pair ( &s, &slen, "\xE3\x80\x8A", 3, "\xE3\x80\x8B", 3 );
        unwrap_matching_pair ( &s, &slen, "\xEF\xBC\x88", 3, "\xEF\xBC\x89", 3 );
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
        return true;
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
    if ( has_mp && !has_sp && !has_local )
        return true;
    if ( has_mmo && !has_local )
        return true;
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
    char cfgdir[ SV_MAX_PATH ];
    sv_get_config_dir ( cfgdir, sizeof ( cfgdir ) );
    sv_path_join ( out, cap, cfgdir, "names_cache.json" );
}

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
        root = sv_json_parse ( text, 0 );
        free ( text );
    }
    if ( root )
    {
        g_zh       = cJSON_DetachItemFromObjectCaseSensitive ( root, "zh" );
        g_en       = cJSON_DetachItemFromObjectCaseSensitive ( root, "en" );
        g_exclude  = cJSON_DetachItemFromObjectCaseSensitive ( root, "exclude" );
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
    cJSON_AddItemReferenceToObject ( root, "title_zh", g_title_zh );
    char* printed = cJSON_PrintUnformatted ( root );
    cJSON_Delete ( root );
    if ( !printed )
        return;
    char path[ SV_MAX_PATH ];
    names_path ( path, sizeof ( path ) );
    sv_write_entire_file_atomic ( path, printed, strlen ( printed ) );
    free ( printed );
}

void sv_names_reset_memory_cache ( void )
{
    pthread_mutex_lock ( &g_names_lock );
    cJSON_Delete ( g_zh );
    g_zh = nullptr;
    cJSON_Delete ( g_en );
    g_en = nullptr;
    cJSON_Delete ( g_exclude );
    g_exclude = nullptr;
    cJSON_Delete ( g_title_zh );
    g_title_zh = nullptr;
    g_loaded   = false;
    pthread_mutex_unlock ( &g_names_lock );
}

void sv_names_cache_set ( const char* steam_id, const char* zh_cn, const char* en_title, bool excluded )
{
    if ( !steam_id || !steam_id[ 0 ] )
        return;
    pthread_mutex_lock ( &g_names_lock );
    ensure_loaded ();
    if ( zh_cn && zh_cn[ 0 ] )
    {
        cJSON_DeleteItemFromObjectCaseSensitive ( g_zh, steam_id );
        cJSON_AddStringToObject ( g_zh, steam_id, zh_cn );
    }
    if ( en_title && en_title[ 0 ] )
    {
        cJSON_DeleteItemFromObjectCaseSensitive ( g_en, steam_id );
        cJSON_AddStringToObject ( g_en, steam_id, en_title );
    }
    cJSON_DeleteItemFromObjectCaseSensitive ( g_exclude, steam_id );
    if ( excluded )
        cJSON_AddTrueToObject ( g_exclude, steam_id );
    save_locked ();
    pthread_mutex_unlock ( &g_names_lock );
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
    pthread_mutex_lock ( &g_names_lock );
    ensure_loaded ();
    const cJSON* ex  = cJSON_GetObjectItemCaseSensitive ( g_exclude, steam_id );
    bool         res = cJSON_IsTrue ( ex );
    pthread_mutex_unlock ( &g_names_lock );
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
    pthread_mutex_lock ( &g_names_lock );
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
    pthread_mutex_unlock ( &g_names_lock );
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
    pthread_mutex_lock ( &g_names_lock );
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
            if ( cen )
            {
                sv_names_clean_en ( cen, e->title, sizeof ( e->title ) );
            }
            else if ( e->title[ 0 ] )
            {
                sv_names_clean_en ( e->title, e->title, sizeof ( e->title ) );
            }
            if ( czh && has_cjk ( czh ) )
            {
                sv_names_clean_zh ( czh, e->title, e->zh_cn, sizeof ( e->zh_cn ) );
            }
            else if ( e->zh_cn[ 0 ] )
            {
                sv_names_clean_zh ( e->zh_cn, e->title, e->zh_cn, sizeof ( e->zh_cn ) );
            }
        }
        else
        {
            if ( e->title[ 0 ] )
                sv_names_clean_en ( e->title, e->title, sizeof ( e->title ) );
            if ( e->zh_cn[ 0 ] )
                sv_names_clean_zh ( e->zh_cn, e->title, e->zh_cn, sizeof ( e->zh_cn ) );
        }
    }
    pthread_mutex_unlock ( &g_names_lock );
}
