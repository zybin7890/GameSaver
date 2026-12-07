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
    {"3768760", "007 First Light", "007：曙光"},
    {"2369390", "Far Cry 6", "孤岛惊魂 6"},
    {"1517290", "Battlefield 2042", "战地风云 2042"},
    {"2807960", "Battlefield 6", "战地风云 6"},
    {"1363080", "Manor Lords", "庄园领主"},
    {"1366540", "Dyson Sphere Program", "戴森球计划"},
    {"1601580", "Frostpunk 2", "冰汽时代 2"},
    {"1903340", "Clair Obscur: Expedition 33", "光与影：33号远征队"},
    {"2277560", "Wuchang: Fallen Feathers", "明末：渊虚之羽"},
    {"2358720", "Black Myth: Wukong", "黑神话：悟空"},
    {"2375550", "Like a Dragon Gaiden: The Man Who Erased His Name", "如龙7外传 无名之龙"},
    {"2379780", "Balatro", "小丑牌"},
    {"2440510", "Forza Motorsport", "极限竞速（仅本地设置，生涯进度由服务器保存）"},
    {"2488620", "F1 24", "F1 24"},
    {"2515020", "Final Fantasy XVI", "最终幻想16"},
    {"2592160", "Dispatch", "Dispatch"},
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
    {"3357650", "F1 26", "F1 26"},
    {nullptr, nullptr, nullptr},
};

static SRWLOCK g_names_lock = SRWLOCK_INIT;
static cJSON *g_zh = nullptr;
static cJSON *g_en = nullptr;
static bool g_loaded = false;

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
            if (czh) sv_strlcpy(out, czh, cap);
            else if (bp && bp->zh && bp->zh[0]) sv_strlcpy(out, bp->zh, cap);
            else if (cen) sv_strlcpy(out, cen, cap);
            else if (bp && bp->en && bp->en[0]) sv_strlcpy(out, bp->en, cap);
        } else {
            if (cen) sv_strlcpy(out, cen, cap);
            else if (bp && bp->en && bp->en[0]) sv_strlcpy(out, bp->en, cap);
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

        if (!e->zh_cn[0]) {
            if (cJSON_IsString(zh) && zh->valuestring[0]) {
                sv_strlcpy(e->zh_cn, zh->valuestring, sizeof(e->zh_cn));
            } else if (bp && bp->zh && bp->zh[0]) {
                sv_strlcpy(e->zh_cn, bp->zh, sizeof(e->zh_cn));
            }
        }
        if (!e->title[0] || strncmp(e->title, "Steam App ", 10) == 0) {
            if (cJSON_IsString(en) && en->valuestring[0]) {
                sv_strlcpy(e->title, en->valuestring, sizeof(e->title));
            } else if (bp && bp->en && bp->en[0]) {
                sv_strlcpy(e->title, bp->en, sizeof(e->title));
            }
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
