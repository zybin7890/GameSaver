#include "sv_names.h"
#include "sv_http.h"
#include "sv_i18n.h"
#include "cJSON.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct BuiltinNamePair {
    const char *appid;
    const char *en;
    const char *zh;
} BuiltinNamePair;

// Offline fallback Chinese/English names for common Steam/cross-platform titles so
// Chinese/English switching works instantaneously even before Steam Store metadata arrives.
static const BuiltinNamePair k_builtin_names[] = {
    {"2407270", "AI Limit", "无限机兵"},
    {"582160",  "Assassin's Creed Origins", "刺客信条：起源"},
    {"805550",  "Assetto Corsa Competizione", "神力科莎：竞速"},
    {"3058630", "Assetto Corsa EVO", "神力科莎 EVO"},
    {"3768760", "007 First Light", "007 初露锋芒"},
    {"2369390", "Far Cry 6", "孤岛惊魂 6"},
    {"1517290", "Battlefield 2042", "战地风云 2042"},
    {"2807960", "Battlefield 6", "战地风云 6"},
    {"1363080", "Manor Lords", "庄园领主"},
    {"1366540", "Dyson Sphere Program", "戴森球计划"},
    {"1601580", "Frostpunk 2", "冰汽时代 2"},
    {"1903340", "Clair Obscur: Expedition 33", "光与影：33号远征队"},
    {"2277560", "Wuchang: Fallen Feathers", "明末：渊虚之羽"},
    {"2358720", "Black Myth: Wukong", "黑神话：悟空"},
    {"2375550", "Like a Dragon Gaiden: The Man Who Erased His Name", "人中之龙7外传 无名之龙"},
    {"2379780", "Balatro", "小丑牌"},
    {"2440510", "Forza Motorsport", "极限竞速"},
    {"2488620", "F1 24", "F1 24"},
    {"2515020", "Final Fantasy XVI", "最终幻想16"},
    {"2592160", "Dispatch", "超英派遣中心"},
    {"2909400", "Final Fantasy VII Rebirth", "最终幻想7 重生"},
    {"3489700", "Stellar Blade", "剑星"},
    {"359870",  "Final Fantasy X/X-2 HD Remaster", "最终幻想 X/X-2 HD 重制版"},
    {"4115450", "Phantom Blade Zero", "影之刃零"},
    {"524220",  "NieR:Automata", "尼尔：机械纪元"},
    {"526870",  "Satisfactory", "幸福工厂"},
    {"949230",  "Cities: Skylines II", "都市：天际线 2"},
    {"1174180", "Red Dead Redemption 2", "荒野大镖客：救赎 2"},
    {"1293830", "Forza Horizon 4", "极限竞速：地平线 4"},
    {"1551360", "Forza Horizon 5", "极限竞速：地平线 5"},
    {"391220",  "Rise of the Tomb Raider", "古墓丽影：崛起"},
    {"637650",  "FINAL FANTASY XV WINDOWS EDITION", "最终幻想15"},
    {"345350",  "LIGHTNING RETURNS: FINAL FANTASY XIII", "雷霆归来：最终幻想13"},
    {"1627720", "Lies of P", "匹诺曹的谎言"},
    {"1687950", "Persona 5 Royal", "女神异闻录5 皇家版"},
    {"570",     "Dota 2", "Dota 2"},
    {"730",     "Counter-Strike 2", "反恐精英 2"},
    {"3059520", "F1 25", "F1 25"},
    {"3357650", "PRAGMATA", "识质存在"},
    {nullptr, nullptr, nullptr},
};

static SRWLOCK g_names_lock = SRWLOCK_INIT;
static cJSON *g_zh = nullptr;
static cJSON *g_en = nullptr;
static bool g_loaded = false;

static bool has_cjk(const char *s) {
    if (!s) return false;
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
        if (*p >= 0xE4 && *p <= 0xE9 && p[1] && p[2]) return true;
    }
    return false;
}

static void strip_tm_symbols(const char *src, char *out, size_t cap) {
    size_t w = 0;
    for (size_t i = 0; src && src[i] && w + 1 < cap; ++i) {
        unsigned char c = (unsigned char)src[i];
        if (c == 0xE2 && (unsigned char)src[i + 1] == 0x84 && (unsigned char)src[i + 2] == 0xA2) { i += 2; continue; } // ™
        if (c == 0xC2 && ((unsigned char)src[i + 1] == 0xAE || (unsigned char)src[i + 1] == 0xA9)) { i += 1; continue; } // ® ©
        out[w++] = src[i];
    }
    out[w] = '\0';
}

static void clean_en_name(const char *src, char *out, size_t cap) {
    if (!out || cap == 0) return;
    if (!src || !src[0]) { out[0] = '\0'; return; }
    char buf[SV_MAX_NAME] = "";
    strip_tm_symbols(src, buf, sizeof(buf));
    char *s = buf;
    while (*s == ' ' || *s == '\t') ++s;
    size_t slen = strlen(s);
    while (slen > 0 && (s[slen - 1] == ' ' || s[slen - 1] == '\t')) s[--slen] = '\0';
    sv_strlcpy(out, s, cap);
}

static size_t match_sep_prefix(const char *p) {
    unsigned char c = (unsigned char)p[0];
    if (c == ' ' || c == '\t' || c == '-' || c == '/' || c == '|' || c == ':') return 1;
    if (c == 0xC2 && (unsigned char)p[1] == 0xB7) return 2; // ·
    if (c == 0xE3 && (unsigned char)p[1] == 0x80 && (unsigned char)p[2] == 0x80) return 3; // full-width space
    if (c == 0xE2 && (unsigned char)p[1] == 0x80 && ((unsigned char)p[2] == 0x93 || (unsigned char)p[2] == 0x94)) return 3; // – —
    if (c == 0xEF && (unsigned char)p[1] == 0xBC && ((unsigned char)p[2] == 0x9A || (unsigned char)p[2] == 0x8F)) return 3; // ： ／
    if (c == 0xEF && (unsigned char)p[1] == 0xBD && (unsigned char)p[2] == 0x9C) return 3; // ｜
    return 0;
}

static size_t match_sep_suffix(const char *s, size_t len) {
    if (len >= 1) {
        unsigned char c = (unsigned char)s[len - 1];
        if (c == ' ' || c == '\t' || c == '-' || c == '/' || c == '|' || c == ':') return 1;
    }
    if (len >= 2 && (unsigned char)s[len - 2] == 0xC2 && (unsigned char)s[len - 1] == 0xB7) return 2;
    if (len >= 3) {
        unsigned char a = (unsigned char)s[len - 3], b = (unsigned char)s[len - 2], c = (unsigned char)s[len - 1];
        if (a == 0xE3 && b == 0x80 && c == 0x80) return 3;
        if (a == 0xE2 && b == 0x80 && (c == 0x93 || c == 0x94)) return 3;
        if (a == 0xEF && b == 0xBC && (c == 0x9A || c == 0x8F)) return 3;
        if (a == 0xEF && b == 0xBD && c == 0x9C) return 3;
    }
    return 0;
}

static bool unwrap_matching_pair(char **ps, size_t *plen, const char *open_tok, size_t olen,
                                 const char *close_tok, size_t clen) {
    char *s = *ps;
    size_t slen = *plen;
    if (slen <= olen + clen) return false;
    if (memcmp(s, open_tok, olen) != 0) return false;
    if (memcmp(s + slen - clen, close_tok, clen) != 0) return false;
    // Ensure close_tok does not appear earlier inside (e.g. "《甲》与《乙》" must not be unwrapped)
    const char *inner = s + olen;
    size_t inner_len = slen - olen - clen;
    for (size_t i = 0; i + clen <= inner_len; ++i) {
        if (memcmp(inner + i, close_tok, clen) == 0) return false;
    }
    s[slen - clen] = '\0';
    *ps = s + olen;
    *plen = inner_len;
    return true;
}

// Many Steam schinese titles concatenate both languages (e.g. "Dispatch 超英派遣中心",
// "庄园领主 Manor Lords", "《神力科莎EVO》 Assetto Corsa EVO", "庄园领主 (Manor Lords)").
// Strip the duplicated English title, trademark symbols, and outer brackets so Chinese UI
// displays the official Chinese name only.
static void clean_zh_official_name(const char *zh, const char *en, char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!zh || !zh[0]) return;
    char zbuf[SV_MAX_NAME] = "", ebuf[SV_MAX_NAME] = "";
    strip_tm_symbols(zh, zbuf, sizeof(zbuf));
    if (en && en[0]) clean_en_name(en, ebuf, sizeof(ebuf));

    // Trim leading/trailing whitespace
    char *s = zbuf;
    while (*s == ' ' || *s == '\t') ++s;
    size_t slen = strlen(s);
    while (slen > 0 && (s[slen - 1] == ' ' || s[slen - 1] == '\t')) s[--slen] = '\0';

    if (ebuf[0] && has_cjk(s)) {
        size_t elen = strlen(ebuf);
        // Check prefix match: "<EN> <ZH>", "<EN>：<ZH>", "<EN> (<ZH>)", "<EN>（<ZH>）"
        if (slen > elen && sv_strncasecmp(s, ebuf, elen) == 0) {
            const char *rest = s + elen;
            size_t step;
            while ((step = match_sep_prefix(rest)) > 0) rest += step;
            if (has_cjk(rest)) {
                memmove(s, rest, strlen(rest) + 1);
                slen = strlen(s);
            }
        }
        // Check parenthesized suffix: "<ZH> (<EN>)" or "<ZH>（<EN>）"
        if (slen > elen + 2 && s[slen - 1] == ')' &&
            slen > elen + 1 && sv_strncasecmp(s + slen - 1 - elen, ebuf, elen) == 0 &&
            s[slen - 2 - elen] == '(') {
            size_t nlen = slen - 2 - elen;
            size_t step;
            while ((step = match_sep_suffix(s, nlen)) > 0) nlen -= step;
            char saved = s[nlen];
            s[nlen] = '\0';
            if (has_cjk(s)) slen = nlen;
            else s[nlen] = saved;
        } else if (slen > elen + 6 &&
                   (unsigned char)s[slen - 3] == 0xEF && (unsigned char)s[slen - 2] == 0xBC && (unsigned char)s[slen - 1] == 0x89 && // ）
                   sv_strncasecmp(s + slen - 3 - elen, ebuf, elen) == 0 &&
                   (unsigned char)s[slen - 6 - elen] == 0xEF && (unsigned char)s[slen - 5 - elen] == 0xBC && (unsigned char)s[slen - 4 - elen] == 0x88) { // （
            size_t nlen = slen - 6 - elen;
            size_t step;
            while ((step = match_sep_suffix(s, nlen)) > 0) nlen -= step;
            char saved = s[nlen];
            s[nlen] = '\0';
            if (has_cjk(s)) slen = nlen;
            else s[nlen] = saved;
        }
        // Check bare suffix match: "<ZH> <EN>" or "<ZH> - <EN>" or "<ZH>—<EN>"
        if (slen > elen && sv_strncasecmp(s + slen - elen, ebuf, elen) == 0) {
            size_t nlen = slen - elen;
            size_t step;
            while ((step = match_sep_suffix(s, nlen)) > 0) nlen -= step;
            char saved = s[nlen];
            s[nlen] = '\0';
            if (has_cjk(s)) {
                slen = nlen;
            } else {
                s[nlen] = saved;
            }
        }
    }

    // Unwrap outer matching 《...》, （...）, or (...) if wrapping the entire CJK title
    if (has_cjk(s)) {
        unwrap_matching_pair(&s, &slen, "\xE3\x80\x8A", 3, "\xE3\x80\x8B", 3); // 《》
        unwrap_matching_pair(&s, &slen, "\xEF\xBC\x88", 3, "\xEF\xBC\x89", 3); // （）
        unwrap_matching_pair(&s, &slen, "(", 1, ")", 1);
    }

    while (*s == ' ' || *s == '\t') { ++s; --slen; }
    while (slen > 0 && (s[slen - 1] == ' ' || s[slen - 1] == '\t')) s[--slen] = '\0';
    sv_strlcpy(out, s, cap);
}

static const BuiltinNamePair *find_builtin_pair(const char *appid) {
    if (!appid || !appid[0]) return nullptr;
    for (size_t i = 0; k_builtin_names[i].appid; ++i) {
        if (strcmp(k_builtin_names[i].appid, appid) == 0) return &k_builtin_names[i];
    }
    return nullptr;
}

static void names_path(char *out, size_t cap) {
    char appdata[SV_MAX_PATH];
    sv_get_appdata_dir(appdata, sizeof(appdata));
    sv_path_join(out, cap, appdata, "names_cache.json");
}

// Caller holds the exclusive lock.
static void ensure_loaded(void) {
    if (g_loaded) return;
    g_loaded = true;
    char path[SV_MAX_PATH];
    names_path(path, sizeof(path));
    char *text = nullptr;
    cJSON *root = nullptr;
    if (sv_read_entire_file(path, &text, nullptr)) {
        root = cJSON_Parse(text);
        free(text);
    }
    if (root) {
        g_zh = cJSON_DetachItemFromObjectCaseSensitive(root, "zh");
        g_en = cJSON_DetachItemFromObjectCaseSensitive(root, "en");
        cJSON_Delete(root);
    }
    if (!cJSON_IsObject(g_zh)) { cJSON_Delete(g_zh); g_zh = cJSON_CreateObject(); }
    if (!cJSON_IsObject(g_en)) { cJSON_Delete(g_en); g_en = cJSON_CreateObject(); }
}

static void save_locked(void) {
    cJSON *root = cJSON_CreateObject();
    cJSON_AddItemReferenceToObject(root, "zh", g_zh);
    cJSON_AddItemReferenceToObject(root, "en", g_en);
    char *printed = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!printed) return;
    char path[SV_MAX_PATH];
    names_path(path, sizeof(path));
    sv_write_entire_file(path, printed, strlen(printed));
    free(printed);
}

const char *sv_game_display_name(const SvGameEntry *e) {
    if (!e) return "";
    if (sv_i18n_get_lang() == SV_LANG_ZH_CN && e->zh_cn[0]) return e->zh_cn;
    return e->title[0] ? e->title : e->zh_cn;
}

static const char *extract_steam_appid_from_id(const char *game_id, char *buf, size_t cap) {
    if (!game_id || !game_id[0]) return nullptr;
    const char *num = nullptr;
    if (strncmp(game_id, "steam_", 6) == 0 && game_id[6]) num = game_id + 6;
    else if (strncmp(game_id, "steam:", 6) == 0 && game_id[6]) num = game_id + 6;
    if (!num) return nullptr;
    for (const char *p = num; *p; ++p) if (*p < '0' || *p > '9') return nullptr;
    sv_strlcpy(buf, num, cap);
    return buf;
}

static const char *effective_appid(const SvGameEntry *e, char *buf, size_t cap) {
    if (e->steam_id[0]) return e->steam_id;
    return extract_steam_appid_from_id(e->id, buf, cap);
}

void sv_names_resolve_id(const char *game_id, const char *fallback_title, char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    bool want_zh = (sv_i18n_get_lang() == SV_LANG_ZH_CN);
    char idbuf[32];
    const char *appid = extract_steam_appid_from_id(game_id, idbuf, sizeof(idbuf));
    if (appid) {
        AcquireSRWLockExclusive(&g_names_lock);
        ensure_loaded();
        const cJSON *zh = cJSON_GetObjectItemCaseSensitive(g_zh, appid);
        const cJSON *en = cJSON_GetObjectItemCaseSensitive(g_en, appid);
        const char *czh = (cJSON_IsString(zh) && zh->valuestring[0]) ? zh->valuestring : nullptr;
        const char *cen = (cJSON_IsString(en) && en->valuestring[0]) ? en->valuestring : nullptr;
        const BuiltinNamePair *bp = find_builtin_pair(appid);
        if (want_zh) {
            if (bp && bp->zh && bp->zh[0]) {
                sv_strlcpy(out, bp->zh, cap);
            } else if (czh && has_cjk(czh)) {
                clean_zh_official_name(czh, cen ? cen : (bp ? bp->en : nullptr), out, cap);
            } else if (czh) {
                clean_en_name(czh, out, cap);
            } else if (cen) {
                clean_en_name(cen, out, cap);
            } else if (bp && bp->en && bp->en[0]) {
                sv_strlcpy(out, bp->en, cap);
            }
        } else {
            if (bp && bp->en && bp->en[0]) sv_strlcpy(out, bp->en, cap);
            else if (cen) clean_en_name(cen, out, cap);
        }
        ReleaseSRWLockExclusive(&g_names_lock);
        if (out[0]) return;
    }
    sv_strlcpy(out, (fallback_title && fallback_title[0]) ? fallback_title : (game_id ? game_id : ""), cap);
}

void sv_names_apply(SvDetectedGame *games, size_t count) {
    if (!games) return;
    AcquireSRWLockExclusive(&g_names_lock);
    ensure_loaded();
    for (size_t i = 0; i < count; ++i) {
        SvGameEntry *e = &games[i].entry;
        char idbuf[32];
        const char *appid = effective_appid(e, idbuf, sizeof(idbuf));
        if (!appid) continue;
        const cJSON *zh = cJSON_GetObjectItemCaseSensitive(g_zh, appid);
        const cJSON *en = cJSON_GetObjectItemCaseSensitive(g_en, appid);
        const BuiltinNamePair *bp = find_builtin_pair(appid);

        const char *czh = (cJSON_IsString(zh) && zh->valuestring[0]) ? zh->valuestring : nullptr;
        const char *cen = (cJSON_IsString(en) && en->valuestring[0]) ? en->valuestring : nullptr;

        if (!e->is_custom && bp && bp->en && bp->en[0]) {
            sv_strlcpy(e->title, bp->en, sizeof(e->title));
        } else if (!e->title[0] || strncmp(e->title, "Steam App ", 10) == 0 || has_cjk(e->title)) {
            if (cen) {
                clean_en_name(cen, e->title, sizeof(e->title));
            } else if (bp && bp->en && bp->en[0]) {
                sv_strlcpy(e->title, bp->en, sizeof(e->title));
            }
        } else if (!e->is_custom && e->title[0]) {
            clean_en_name(e->title, e->title, sizeof(e->title));
        }

        if (!e->is_custom && bp && bp->zh && bp->zh[0]) {
            sv_strlcpy(e->zh_cn, bp->zh, sizeof(e->zh_cn));
        } else if (!e->zh_cn[0] || !has_cjk(e->zh_cn)) {
            if (czh && has_cjk(czh)) {
                clean_zh_official_name(czh, cen ? cen : e->title, e->zh_cn, sizeof(e->zh_cn));
            } else if (!e->zh_cn[0]) {
                if (czh) clean_en_name(czh, e->zh_cn, sizeof(e->zh_cn));
                else if (bp && bp->zh && bp->zh[0]) sv_strlcpy(e->zh_cn, bp->zh, sizeof(e->zh_cn));
            } else {
                clean_en_name(e->zh_cn, e->zh_cn, sizeof(e->zh_cn));
            }
        } else if (e->zh_cn[0] && has_cjk(e->zh_cn)) {
            char cleaned[SV_MAX_NAME];
            clean_zh_official_name(e->zh_cn, cen ? cen : e->title, cleaned, sizeof(cleaned));
            if (cleaned[0]) sv_strlcpy(e->zh_cn, cleaned, sizeof(e->zh_cn));
        }
    }
    ReleaseSRWLockExclusive(&g_names_lock);
}

size_t sv_names_missing(const SvDetectedGame *games, size_t count, char ids[][32], size_t max_ids) {
    size_t n = 0;
    if (!games) return 0;
    AcquireSRWLockExclusive(&g_names_lock);
    ensure_loaded();
    for (size_t i = 0; i < count && n < max_ids; ++i) {
        const SvGameEntry *e = &games[i].entry;
        if (e->is_custom) continue;
        char idbuf[32];
        const char *appid = effective_appid(e, idbuf, sizeof(idbuf));
        if (!appid) continue;
        if (cJSON_GetObjectItemCaseSensitive(g_zh, appid)) continue; // cached (even negative)
        bool dup = false;
        for (size_t k = 0; k < n && !dup; ++k) dup = strcmp(ids[k], appid) == 0;
        if (!dup) sv_strlcpy(ids[n++], appid, 32);
    }
    ReleaseSRWLockExclusive(&g_names_lock);
    return n;
}

static bool fetch_name(const char *appid, const char *lang, char *out, size_t cap, bool *definitive) {
    out[0] = '\0';
    *definitive = false;
    char url[256];
    snprintf(url, sizeof(url), "https://store.steampowered.com/api/appdetails?appids=%s&l=%s", appid, lang);
    SvHttpResponse resp;
    if (!sv_http_request("GET", url, nullptr, 0, nullptr, 0, &resp)) {
        sv_http_response_free(&resp);
        return false;
    }
    bool ok = false;
    if (resp.status_code == 200 && resp.body) {
        cJSON *j = cJSON_Parse(resp.body);
        if (j) {
            const cJSON *app = cJSON_GetObjectItemCaseSensitive(j, appid);
            if (app) {
                *definitive = true;
                const cJSON *data = cJSON_GetObjectItemCaseSensitive(app, "data");
                const cJSON *nm = data ? cJSON_GetObjectItemCaseSensitive(data, "name") : nullptr;
                if (cJSON_IsString(nm) && nm->valuestring[0]) {
                    sv_strlcpy(out, nm->valuestring, cap);
                    ok = true;
                }
            }
            cJSON_Delete(j);
        }
    }
    sv_http_response_free(&resp);
    return ok;
}

bool sv_names_fetch(const char *steam_id) {
    if (!steam_id || !steam_id[0]) return false;
    char zh[SV_MAX_NAME] = "", en[SV_MAX_NAME] = "";
    bool zh_def = false, en_def = false;
    bool zh_ok = fetch_name(steam_id, "schinese", zh, sizeof(zh), &zh_def);
    bool en_ok = fetch_name(steam_id, "english", en, sizeof(en), &en_def);
    if (!zh_def && !en_def) return false; // network/rate-limit failure: retry next time
    AcquireSRWLockExclusive(&g_names_lock);
    ensure_loaded();
    cJSON_DeleteItemFromObjectCaseSensitive(g_zh, steam_id);
    cJSON_AddStringToObject(g_zh, steam_id, zh_ok ? zh : "");
    cJSON_DeleteItemFromObjectCaseSensitive(g_en, steam_id);
    cJSON_AddStringToObject(g_en, steam_id, en_ok ? en : "");
    save_locked();
    ReleaseSRWLockExclusive(&g_names_lock);
    return zh_ok || en_ok;
}
