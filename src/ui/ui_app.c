#include "ui_app.h"
#include "sv_backup.h"
#include "sv_cloud.h"
#include "sv_config.h"
#include "sv_http.h"
#include "sv_launcher.h"
#include "sv_log.h"
#include "sv_poster.h"

#include <imm.h>
#include <math.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern bool ui_pick_folder_dialog(HWND owner, const wchar_t *title, char *out_path, size_t cap);
extern bool ui_pick_file_dialog(HWND owner, bool save_mode, const wchar_t *filter, const wchar_t *def_ext,
                                const char *init_name, char *out_path, size_t cap);

#define TIMER_AGENT_POLL  1
#define TIMER_TOAST_HIDE  2
#define TIMER_CARET_BLINK 3
#define TIMER_PROG_HIDE   4
#define TIMER_SCHED_POLL  5

typedef enum EditId {
    EDIT_SEARCH = 2001,
    EDIT_CUSTOM_TITLE,
    EDIT_CUSTOM_EXE,
    EDIT_CUSTOM_PATH,
    EDIT_CUSTOM_REG,
    EDIT_CUSTOM_POSTER,
    EDIT_WD_URL,
    EDIT_WD_USER,
    EDIT_WD_PASS,
    EDIT_OD_CID,
    EDIT_OD_FOLDER,
    EDIT_GD_CID,
    EDIT_GD_SECRET,
    EDIT_GD_FOLDER,
    EDIT_BACKUP_DIR,
    EDIT_MAX_BACKUPS,
    EDIT_SCHED_INTERVAL,
    EDIT_SCHED_HOUR,
    EDIT_SCHED_MIN,
    EDIT_LOCAL_CONC,
    EDIT_UPLOAD_CONC,
    EDIT_DOWNLOAD_CONC,
    EDIT_COUNT_BASE
} EditId;

enum { EDIT_NUM = EDIT_COUNT_BASE - EDIT_SEARCH };

typedef enum DropdownId {
    DD_NONE = 0,
    DD_VIEW_MODE,
    DD_SORT_MODE,
    DD_PLATFORM_FILTER,
    DD_SYNC_MODE,
    DD_SCHED_ACTION,
    DD_SCHED_TYPE,
    DD_SCHED_PRESET,
    DD_SCHED_TIME_PRESET,
    DD_LOG_FILTER,
    DD_THEME_MODE,
} DropdownId;

typedef struct DropdownItem {
    const char *label;
    int value;
} DropdownItem;

typedef enum HitAction {
    ACT_NONE = 0,
    ACT_NAV_TAB,
    ACT_CAPTION_MIN,
    ACT_CAPTION_MAX,
    ACT_CAPTION_CLOSE,
    ACT_THEME_TOGGLE,
    ACT_SCAN_FAST,
    ACT_SCAN_DEEP,
    ACT_UPDATE_DB,
    ACT_BACKUP_ALL,
    ACT_BACKUP_ONE,
    ACT_EXPORT_LIVE_GAME_ZIP,
    ACT_OPEN_SAVE_DIR,
    ACT_JUMP_RESTORE_GAME,
    ACT_SELECT_RESTORE_GAME,
    ACT_SELECT_RESTORE_VER,
    ACT_RESTORE_VERSION,
    ACT_RESTORE_SELECTED,
    ACT_EXPORT_GAME_BACKUPS_ZIP,
    ACT_EXPORT_VERSION_ZIP,
    ACT_PIN_VERSION,
    ACT_DEL_VERSION,
    ACT_OPEN_BACKUP_DIR,
    ACT_SYNC_ONE_GAME,
    ACT_ADD_CUSTOM_GAME,
    ACT_DEL_CUSTOM_GAME,
    ACT_BROWSE_CUSTOM_DIR,
    ACT_BROWSE_CUSTOM_FILE,
    ACT_BROWSE_CUSTOM_POSTER,
    ACT_INSERT_PLACEHOLDER,
    ACT_EXPORT_ARCHIVE,
    ACT_IMPORT_ARCHIVE,
    ACT_TOGGLE_EXPORT_CFG,
    ACT_TOGGLE_EXPORT_SEC,
    ACT_TOGGLE_REDUNDANT_CLOUD,
    ACT_TOGGLE_SCHED_ENABLED,
    ACT_RUN_SCHED_NOW,
    ACT_SYNC_ALL_NOW,
    ACT_TOGGLE_WD,
    ACT_TEST_WD,
    ACT_SYNC_WD,
    ACT_TOGGLE_OD,
    ACT_QUICK_OD,
    ACT_PICK_OD_DIR,
    ACT_DISCONNECT_OD,
    ACT_AUTH_OD,
    ACT_TEST_OD,
    ACT_SYNC_OD,
    ACT_TOGGLE_OD_ADV,
    ACT_TOGGLE_GD,
    ACT_QUICK_GD,
    ACT_PICK_GD_DIR,
    ACT_DISCONNECT_GD,
    ACT_IMPORT_GD_JSON,
    ACT_AUTH_GD,
    ACT_TEST_GD,
    ACT_SYNC_GD,
    ACT_TOGGLE_GD_ADV,
    ACT_AGENT_START_STOP,
    ACT_AGENT_PAUSE_RESUME,
    ACT_TOGGLE_AUTOSTART,
    ACT_TOGGLE_AUTOSYNC,
    ACT_TOGGLE_NOTIFY,
    ACT_TOGGLE_ALL_ACCOUNTS,
    ACT_BROWSE_BACKUP_DIR,
    ACT_OPEN_GLOBAL_BACKUP_DIR,
    ACT_LOG_REFRESH,
    ACT_LOG_COPY_ALL,
    ACT_LOG_OPEN_FILE,
    ACT_LOG_CLEAR,
    ACT_FOCUS_EDIT,
    ACT_TOGGLE_DROPDOWN,
    ACT_SELECT_DROPDOWN,
    ACT_CLOSE_DROPDOWN,
} HitAction;

typedef struct HitBox {
    float x, y, w, h;
    HitAction act;
    int idx;
    char str_arg[64];
} HitBox;

typedef enum WorkerTask {
    WTASK_NONE = 0,
    WTASK_SCAN_FAST,
    WTASK_SCAN_DEEP,
    WTASK_UPDATE_DB,
    WTASK_BACKUP_ONE,
    WTASK_BACKUP_ALL,
    WTASK_RESTORE_ONE,
    WTASK_SYNC_ONE,
    WTASK_SYNC_ALL,
    WTASK_SCHEDULED_RUN,
    WTASK_EXPORT_ARCHIVE,
    WTASK_EXPORT_LIVE_ZIP,
    WTASK_EXPORT_GAME_ZIP,
    WTASK_EXPORT_VERSION_ZIP,
    WTASK_IMPORT_ARCHIVE,
    WTASK_QUICK_OD,
    WTASK_AUTH_OD,
    WTASK_TEST_OD,
    WTASK_QUICK_GD,
    WTASK_AUTH_GD,
    WTASK_TEST_GD,
    WTASK_TEST_WD,
    WTASK_AGENT_START,
    WTASK_AGENT_STOP,
    WTASK_AGENT_PAUSE_RESUME,
} WorkerTask;

typedef struct PosterSlot {
    char game_id[SV_MAX_ID];
    char img_path[SV_MAX_PATH];
    UiBitmap poster_bmp;
    UiBitmap icon_bmp;
    bool has_poster;
    bool has_icon;
    uint32_t hash_color;
} PosterSlot;

typedef struct PosterFetchJob {
    char game_id[SV_MAX_ID];
    char steam_id[32];
    char title[SV_MAX_NAME];
} PosterFetchJob;

typedef struct PosterReadyMsg {
    char game_id[SV_MAX_ID];
    char img_path[SV_MAX_PATH];
} PosterReadyMsg;

typedef struct AppState {
    HWND hwnd;
    UiRenderer ren;
    UiBitmap app_icon_bmp;
    bool has_app_icon;
    UiTab tab;
    float win_w;
    float win_h;
    float scroll_y[6];
    float scroll_restore_left;
    float content_h[6];
    float tab_viewport_h[6];
    float backup_viewport_h;
    int platform_filter;
    int log_filter;
    char *log_cache;
    float mouse_x;
    float mouse_y;
    bool mouse_down;

    HitBox hits[1536];
    int hit_count;

    int focused_edit; // -1 when unfocused, else 0..EDIT_NUM-1
    bool caret_visible;
    char edit_bufs[EDIT_NUM][SV_MAX_PATH];
    bool edit_vis[EDIT_NUM];
    D2D1_RECT_F edit_d2d_rect[EDIT_NUM];

    DropdownId open_dd;
    bool open_dd_seen;
    float open_dd_x, open_dd_y, open_dd_w, open_dd_h;
    DropdownItem open_dd_items[12];
    int open_dd_count;
    int open_dd_cur_val;

    SvConfig cfg;
    SvLauncherInfo launcher;
    SvGameDb db;
    SvGameEntry *custom_games;
    size_t custom_count;
    SvDetectedGame *detected;
    size_t detected_count;
    size_t *display_order;
    size_t display_order_count;
    PosterSlot *posters;
    size_t poster_count;
    SvBackupGameGroup *backups;
    size_t backup_group_count;
    int selected_restore_group;
    int selected_restore_version;
    SvAgentStatus agent_status;

    char search_query[128];
    char custom_title[SV_MAX_NAME];
    char custom_exe[SV_MAX_NAME];
    char custom_path[SV_MAX_PATH];
    char custom_reg[SV_MAX_PATH];
    char custom_poster[SV_MAX_PATH];
    bool export_include_cfg;
    bool export_include_sec;
    bool od_show_advanced;
    bool gd_show_advanced;
    bool local_od_available;
    bool local_od_installed;
    char local_od_dir[SV_MAX_PATH];
    char local_od_email[128];
    bool local_gd_available;
    bool local_gd_installed;
    char local_gd_dir[SV_MAX_PATH];

    volatile LONG active_workers;
    volatile LONG deep_scan_busy;
    volatile LONG update_db_busy;
    volatile LONG poster_gen;
    volatile LONG scan_seq;
    volatile LONG agent_poll_busy;
    volatile LONG sched_worker_busy;
    volatile LONG prog_task_active;
    LONG applied_scan_seq;
    SRWLOCK db_lock;
    SRWLOCK prog_lock;
    SvProgressInfo prog_live;
    bool prog_visible;
    char toast_msg[256];
    int toast_level; // 0=info, 1=success, 2=error
    bool toast_visible;
} AppState;

static AppState g_app;
static void sync_edits_from_state(void);
static void notify_agent_reload_async(void);
static void add_hit(float x, float y, float w, float h, HitAction act, int idx, const char *sarg);
static bool is_hovered(float x, float y, float w, float h);

// ======================================================================
// Deep-copy helpers for safe multi-threaded worker snapshots
// ======================================================================
static SvDetectedGame clone_detected_game(const SvDetectedGame *src) {
    SvDetectedGame d = *src;
    sv_strlist_init(&d.entry.win_templates);
    sv_strlist_init(&d.entry.reg_templates);
    sv_strlist_init(&d.entry.exe_names);
    for (size_t i = 0; i < src->entry.win_templates.count; ++i)
        sv_strlist_push(&d.entry.win_templates, src->entry.win_templates.items[i]);
    for (size_t i = 0; i < src->entry.reg_templates.count; ++i)
        sv_strlist_push(&d.entry.reg_templates, src->entry.reg_templates.items[i]);
    for (size_t i = 0; i < src->entry.exe_names.count; ++i)
        sv_strlist_push(&d.entry.exe_names, src->entry.exe_names.items[i]);
    if (src->path_count > 0 && src->paths) {
        d.paths = (SvResolvedPath *)calloc(src->path_count, sizeof(SvResolvedPath));
        if (d.paths) {
            memcpy(d.paths, src->paths, src->path_count * sizeof(SvResolvedPath));
            d.path_count = src->path_count;
        } else {
            d.path_count = 0;
        }
    } else {
        d.paths = nullptr;
        d.path_count = 0;
    }
    return d;
}

static void free_cloned_detected_game(SvDetectedGame *d) {
    if (!d) return;
    sv_game_entry_free(&d->entry);
    free(d->paths);
    d->paths = nullptr;
    d->path_count = 0;
}

static SvGameEntry *clone_game_entries(const SvGameEntry *src, size_t count) {
    if (!src || count == 0) return nullptr;
    SvGameEntry *arr = (SvGameEntry *)calloc(count, sizeof(SvGameEntry));
    if (!arr) return nullptr;
    for (size_t i = 0; i < count; ++i) {
        arr[i] = src[i];
        sv_strlist_init(&arr[i].win_templates);
        sv_strlist_init(&arr[i].reg_templates);
        sv_strlist_init(&arr[i].exe_names);
        for (size_t k = 0; k < src[i].win_templates.count; ++k)
            sv_strlist_push(&arr[i].win_templates, src[i].win_templates.items[k]);
        for (size_t k = 0; k < src[i].reg_templates.count; ++k)
            sv_strlist_push(&arr[i].reg_templates, src[i].reg_templates.items[k]);
        for (size_t k = 0; k < src[i].exe_names.count; ++k)
            sv_strlist_push(&arr[i].exe_names, src[i].exe_names.items[k]);
    }
    return arr;
}

static SvBackupVersion clone_backup_version(const SvBackupVersion *src) {
    SvBackupVersion v = *src;
    if (src->path_count > 0 && src->paths) {
        v.paths = (SvBackupPathMeta *)calloc(src->path_count, sizeof(SvBackupPathMeta));
        if (v.paths) memcpy(v.paths, src->paths, src->path_count * sizeof(SvBackupPathMeta));
        else v.path_count = 0;
    } else {
        v.paths = nullptr;
        v.path_count = 0;
    }
    return v;
}

static void clone_strlist(const SvStrList *src, SvStrList *dst) {
    sv_strlist_init(dst);
    for (size_t i = 0; i < src->count; ++i) sv_strlist_push(dst, src->items[i]);
}

static void clone_launcher_info(const SvLauncherInfo *src, SvLauncherInfo *dst) {
    *dst = *src;
    clone_strlist(&src->install_roots, &dst->install_roots);
    clone_strlist(&src->installed_folders, &dst->installed_folders);
    clone_strlist(&src->installed_paths, &dst->installed_paths);
    clone_strlist(&src->steam_app_ids, &dst->steam_app_ids);
    clone_strlist(&src->steam_app_names, &dst->steam_app_names);
    clone_strlist(&src->steam_app_dirs, &dst->steam_app_dirs);
    clone_strlist(&src->epic_app_names, &dst->epic_app_names);
    clone_strlist(&src->epic_app_dirs, &dst->epic_app_dirs);
    clone_strlist(&src->epic_app_titles, &dst->epic_app_titles);
    clone_strlist(&src->ea_app_dirs, &dst->ea_app_dirs);
    clone_strlist(&src->ubisoft_app_dirs, &dst->ubisoft_app_dirs);
    clone_strlist(&src->rockstar_app_dirs, &dst->rockstar_app_dirs);
    clone_strlist(&src->xbox_app_dirs, &dst->xbox_app_dirs);
    clone_strlist(&src->xbox_packages, &dst->xbox_packages);
    clone_strlist(&src->gog_app_dirs, &dst->gog_app_dirs);
}

// ======================================================================
// Helpers, Toast, Edits, Sorting
// ======================================================================
static uint32_t hash_str_u32(const char *s) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; s && s[i]; ++i) {
        h ^= (uint8_t)s[i];
        h *= 16777619u;
    }
    return h;
}

static void show_toast(int level, const char *msg) {
    g_app.toast_level = level;
    sv_strlcpy(g_app.toast_msg, msg ? msg : "", sizeof(g_app.toast_msg));
    g_app.toast_visible = true;
    SetTimer(g_app.hwnd, TIMER_TOAST_HIDE, 4500, nullptr);
    InvalidateRect(g_app.hwnd, nullptr, FALSE);
}

static void reload_log_cache(void) {
    free(g_app.log_cache);
    g_app.log_cache = sv_log_read_tail(65536);
}

static bool platform_matches_filter(const char *plat, int filter) {
    if (filter == 0) return true;
    const char *p = (plat && plat[0]) ? plat : "PC";
    switch (filter) {
        case 1: return sv_strcasecmp(p, "Steam") == 0;
        case 2: return sv_strcasecmp(p, "Epic") == 0;
        case 3: return sv_strcasecmp(p, "EA") == 0;
        case 4: return sv_strcasecmp(p, "Ubisoft") == 0;
        case 5: return sv_strcasecmp(p, "Rockstar") == 0;
        case 6: return sv_strcasecmp(p, "Xbox") == 0;
        case 7:
            return sv_strcasecmp(p, "Steam") != 0 &&
                   sv_strcasecmp(p, "Epic") != 0 &&
                   sv_strcasecmp(p, "EA") != 0 &&
                   sv_strcasecmp(p, "Ubisoft") != 0 &&
                   sv_strcasecmp(p, "Rockstar") != 0 &&
                   sv_strcasecmp(p, "Xbox") != 0;
        default: return true;
    }
}

bool ui_app_is_dark(void) {
    if (g_app.cfg.theme == SV_THEME_DARK) return true;
    if (g_app.cfg.theme == SV_THEME_LIGHT) return false;
    char val[16] = "0";
    sv_reg_read_str("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                    "AppsUseLightTheme", val, sizeof(val));
    return atoi(val) == 0;
}

static void set_edit_text_utf8(EditId id, const char *text) {
    int idx = (int)(id - EDIT_SEARCH);
    if (idx < 0 || idx >= EDIT_NUM) return;
    sv_strlcpy(g_app.edit_bufs[idx], text ? text : "", sizeof(g_app.edit_bufs[idx]));
}

static void get_edit_text_utf8(EditId id, char *out, size_t cap) {
    int idx = (int)(id - EDIT_SEARCH);
    if (idx < 0 || idx >= EDIT_NUM || !out || cap == 0) {
        if (out && cap > 0) out[0] = '\0';
        return;
    }
    sv_strlcpy(out, g_app.edit_bufs[idx], cap);
}

static int clamp_conc_ui(int v) {
    return (v < 1) ? 1 : (v > 16 ? 16 : v);
}

static bool is_numeric_edit(EditId id) {
    return id == EDIT_MAX_BACKUPS || id == EDIT_SCHED_INTERVAL ||
           id == EDIT_SCHED_HOUR || id == EDIT_SCHED_MIN ||
           id == EDIT_LOCAL_CONC || id == EDIT_UPLOAD_CONC || id == EDIT_DOWNLOAD_CONC;
}

static void format_numeric_edit_from_cfg(EditId id) {
    char buf[16];
    int v = 0;
    switch (id) {
        case EDIT_MAX_BACKUPS:    v = g_app.cfg.max_backups; break;
        case EDIT_SCHED_INTERVAL: v = g_app.cfg.scheduled_interval_min; break;
        case EDIT_SCHED_HOUR: {
            int hr = g_app.cfg.scheduled_hour;
            if (hr < 0) hr = 0;
            if (hr > 23) hr = 23;
            snprintf(buf, sizeof(buf), "%02d", hr);
            set_edit_text_utf8(id, buf);
            return;
        }
        case EDIT_SCHED_MIN: {
            int mn = g_app.cfg.scheduled_minute;
            if (mn < 0) mn = 0;
            if (mn > 59) mn = 59;
            snprintf(buf, sizeof(buf), "%02d", mn);
            set_edit_text_utf8(id, buf);
            return;
        }
        case EDIT_LOCAL_CONC:     v = clamp_conc_ui(g_app.cfg.local_backup_concurrency); break;
        case EDIT_UPLOAD_CONC:    v = clamp_conc_ui(g_app.cfg.cloud_upload_concurrency); break;
        case EDIT_DOWNLOAD_CONC:  v = clamp_conc_ui(g_app.cfg.cloud_download_concurrency); break;
        default: return;
    }
    snprintf(buf, sizeof(buf), "%d", v);
    set_edit_text_utf8(id, buf);
}

static void apply_edit_change(EditId id) {
    int idx = (int)(id - EDIT_SEARCH);
    if (idx < 0 || idx >= EDIT_NUM) return;
    const char *val = g_app.edit_bufs[idx];
    switch (id) {
        case EDIT_SEARCH:
            sv_strlcpy(g_app.search_query, val, sizeof(g_app.search_query));
            g_app.scroll_y[TAB_BACKUP] = 0;
            break;
        case EDIT_CUSTOM_TITLE:  sv_strlcpy(g_app.custom_title, val, sizeof(g_app.custom_title)); break;
        case EDIT_CUSTOM_EXE:    sv_strlcpy(g_app.custom_exe, val, sizeof(g_app.custom_exe)); break;
        case EDIT_CUSTOM_PATH:   sv_strlcpy(g_app.custom_path, val, sizeof(g_app.custom_path)); break;
        case EDIT_CUSTOM_REG:    sv_strlcpy(g_app.custom_reg, val, sizeof(g_app.custom_reg)); break;
        case EDIT_CUSTOM_POSTER: sv_strlcpy(g_app.custom_poster, val, sizeof(g_app.custom_poster)); break;
        case EDIT_WD_URL:        sv_strlcpy(g_app.cfg.webdav.url, val, sizeof(g_app.cfg.webdav.url)); break;
        case EDIT_WD_USER:       sv_strlcpy(g_app.cfg.webdav.username, val, sizeof(g_app.cfg.webdav.username)); break;
        case EDIT_WD_PASS:       sv_strlcpy(g_app.cfg.webdav.password, val, sizeof(g_app.cfg.webdav.password)); break;
        case EDIT_OD_CID:        sv_strlcpy(g_app.cfg.onedrive.client_id, val, sizeof(g_app.cfg.onedrive.client_id)); break;
        case EDIT_OD_FOLDER:     sv_strlcpy(g_app.cfg.onedrive.remote_folder, val, sizeof(g_app.cfg.onedrive.remote_folder)); break;
        case EDIT_GD_CID:        sv_strlcpy(g_app.cfg.gdrive.client_id, val, sizeof(g_app.cfg.gdrive.client_id)); break;
        case EDIT_GD_SECRET:     sv_strlcpy(g_app.cfg.gdrive.client_secret, val, sizeof(g_app.cfg.gdrive.client_secret)); break;
        case EDIT_GD_FOLDER:     sv_strlcpy(g_app.cfg.gdrive.remote_folder, val, sizeof(g_app.cfg.gdrive.remote_folder)); break;
        case EDIT_MAX_BACKUPS:
            if (val[0]) {
                int v = atoi(val);
                if (v < 1) v = 1;
                if (v > 999) v = 999;
                if (v != g_app.cfg.max_backups) {
                    g_app.cfg.max_backups = v;
                    sv_config_save(&g_app.cfg, nullptr);
                    notify_agent_reload_async();
                }
            }
            break;
        case EDIT_SCHED_INTERVAL:
            if (val[0]) {
                int v = atoi(val);
                if (v < 1) v = 1;
                if (v > 1440) v = 1440;
                if (v != g_app.cfg.scheduled_interval_min) {
                    g_app.cfg.scheduled_interval_min = v;
                    g_app.cfg.scheduled_anchor_unix = sv_now_unix_sec();
                    sv_config_save(&g_app.cfg, nullptr);
                    notify_agent_reload_async();
                }
            }
            break;
        case EDIT_SCHED_HOUR:
            if (val[0]) {
                int v = atoi(val);
                if (v < 0) v = 0;
                if (v > 23) v = 23;
                if (v != g_app.cfg.scheduled_hour) {
                    g_app.cfg.scheduled_hour = v;
                    g_app.cfg.scheduled_anchor_unix = sv_now_unix_sec();
                    sv_config_save(&g_app.cfg, nullptr);
                    notify_agent_reload_async();
                }
            }
            break;
        case EDIT_SCHED_MIN:
            if (val[0]) {
                int v = atoi(val);
                if (v < 0) v = 0;
                if (v > 59) v = 59;
                if (v != g_app.cfg.scheduled_minute) {
                    g_app.cfg.scheduled_minute = v;
                    g_app.cfg.scheduled_anchor_unix = sv_now_unix_sec();
                    sv_config_save(&g_app.cfg, nullptr);
                    notify_agent_reload_async();
                }
            }
            break;
        case EDIT_LOCAL_CONC:
        case EDIT_UPLOAD_CONC:
        case EDIT_DOWNLOAD_CONC:
            if (val[0]) {
                int v = clamp_conc_ui(atoi(val));
                int *target = (id == EDIT_LOCAL_CONC)
                                  ? &g_app.cfg.local_backup_concurrency
                                  : ((id == EDIT_UPLOAD_CONC)
                                         ? &g_app.cfg.cloud_upload_concurrency
                                         : &g_app.cfg.cloud_download_concurrency);
                if (v != *target) {
                    *target = v;
                    sv_config_save(&g_app.cfg, nullptr);
                    notify_agent_reload_async();
                }
            }
            break;
        default: break;
    }
}

static size_t edit_field_max_bytes(EditId id) {
    switch (id) {
        case EDIT_SEARCH:         return sizeof(g_app.search_query) - 1;
        case EDIT_CUSTOM_TITLE:
        case EDIT_CUSTOM_EXE:     return SV_MAX_NAME - 1;
        case EDIT_WD_URL:         return sizeof(g_app.cfg.webdav.url) - 1;
        case EDIT_WD_USER:        return sizeof(g_app.cfg.webdav.username) - 1;
        case EDIT_WD_PASS:        return sizeof(g_app.cfg.webdav.password) - 1;
        case EDIT_OD_CID:         return sizeof(g_app.cfg.onedrive.client_id) - 1;
        case EDIT_OD_FOLDER:      return sizeof(g_app.cfg.onedrive.remote_folder) - 1;
        case EDIT_GD_CID:         return sizeof(g_app.cfg.gdrive.client_id) - 1;
        case EDIT_GD_SECRET:      return sizeof(g_app.cfg.gdrive.client_secret) - 1;
        case EDIT_GD_FOLDER:      return sizeof(g_app.cfg.gdrive.remote_folder) - 1;
        case EDIT_MAX_BACKUPS:    return 3;
        case EDIT_SCHED_INTERVAL: return 4;
        case EDIT_SCHED_HOUR:
        case EDIT_SCHED_MIN:
        case EDIT_LOCAL_CONC:
        case EDIT_UPLOAD_CONC:
        case EDIT_DOWNLOAD_CONC:  return 2;
        default:                  return SV_MAX_PATH - 1;
    }
}

static void format_masked_utf8(const char *src, char *out, size_t cap) {
    size_t w = 0;
    const unsigned char *p = (const unsigned char *)src;
    while (*p && w + 4 < cap) {
        if ((*p & 0x80) == 0) ++p;
        else {
            ++p;
            while ((*p & 0xC0) == 0x80) ++p;
        }
        out[w++] = (char)0xE2;
        out[w++] = (char)0x97;
        out[w++] = (char)0x8F; // U+25CF black circle
    }
    out[w] = '\0';
}

static void draw_textbox(const UiPalette *pal, EditId id, float x, float y, float w, float h,
                         const char *placeholder, bool visible) {
    int idx = (int)(id - EDIT_SEARCH);
    if (idx < 0 || idx >= EDIT_NUM) return;
    if (!visible) return;

    g_app.edit_vis[idx] = true;
    g_app.edit_d2d_rect[idx] = (D2D1_RECT_F){ x, y, x + w, y + h };

    bool focused = (g_app.focused_edit == idx);
    bool hov = is_hovered(x, y, w, h);
    D2D1_COLOR_F bg = focused ? pal->card_hover : (hov ? pal->ctrl_hover : pal->ctrl_bg);
    ui_fill_round_rect(&g_app.ren, x, y, w, h, 5.0f, bg);
    ui_draw_round_rect(&g_app.ren, x, y, w, h, 5.0f, focused ? pal->accent : pal->ctrl_border, focused ? 1.2f : 1.0f);
    if (focused) {
        ui_fill_round_rect(&g_app.ren, x + 2.0f, y + h - 2.0f, w - 4.0f, 2.0f, 1.0f, pal->accent);
    }

    const char *raw = g_app.edit_bufs[idx];
    bool is_pwd = (id == EDIT_WD_PASS || id == EDIT_GD_SECRET);
    bool is_num = is_numeric_edit(id);
    DWRITE_TEXT_ALIGNMENT align = is_num ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_LEADING;
    IDWriteTextFormat *tf = is_num ? g_app.ren.tf_body_bold : g_app.ren.tf_body;
    float pad_x = is_num ? 4.0f : 10.0f;

    if (!raw[0] && !focused) {
        if (placeholder && placeholder[0]) {
            ui_draw_text(&g_app.ren, tf, placeholder, x + pad_x, y, w - pad_x * 2.0f, h,
                         pal->text_tertiary, align, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
    } else {
        char disp[SV_MAX_PATH * 2];
        if (is_pwd) {
            format_masked_utf8(raw, disp, sizeof(disp) - 4);
        } else {
            sv_strlcpy(disp, raw, sizeof(disp) - 4);
        }
        // Keep trailing chars visible in narrow inputs when focused and long
        const char *view = disp;
        size_t max_chars_est = (size_t)(w / 7.5f);
        size_t dlen = strlen(disp);
        if (focused && !is_num && max_chars_est > 8 && dlen > max_chars_est) {
            size_t tail = dlen - max_chars_est;
            while (tail < dlen && ((unsigned char)disp[tail] & 0xC0) == 0x80) ++tail;
            view = disp + tail;
        }
        char with_caret[SV_MAX_PATH * 2 + 2];
        if (focused && g_app.caret_visible) {
            snprintf(with_caret, sizeof(with_caret), "%s|", view);
            view = with_caret;
        }
        ui_draw_text(&g_app.ren, tf, view,
                     x + pad_x, y, w - pad_x * 2.0f, h,
                     pal->text_primary, align, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    add_hit(x, y, w, h, ACT_FOCUS_EDIT, (int)id, nullptr);
}

static void refresh_local_cloud_detection(void) {
    g_app.local_od_available = sv_detect_local_onedrive(g_app.local_od_dir, sizeof(g_app.local_od_dir),
                                                        g_app.local_od_email, sizeof(g_app.local_od_email),
                                                        &g_app.local_od_installed);
    g_app.local_gd_available = sv_detect_local_gdrive(g_app.local_gd_dir, sizeof(g_app.local_gd_dir),
                                                      &g_app.local_gd_installed);
}

static int cmp_display_indices(const void *a, const void *b) {
    size_t ia = *(const size_t *)a;
    size_t ib = *(const size_t *)b;
    const SvDetectedGame *ga = &g_app.detected[ia];
    const SvDetectedGame *gb = &g_app.detected[ib];
    return sv_compare_detected_games(ga, gb, g_app.cfg.sort_mode);
}

static void rebuild_display_order(void) {
    free(g_app.display_order);
    g_app.display_order = nullptr;
    g_app.display_order_count = 0;
    if (g_app.detected_count == 0) return;

    g_app.display_order = (size_t *)malloc(g_app.detected_count * sizeof(size_t));
    if (!g_app.display_order) return;
    for (size_t i = 0; i < g_app.detected_count; ++i) g_app.display_order[i] = i;
    g_app.display_order_count = g_app.detected_count;
    if (g_app.display_order_count > 1) {
        qsort(g_app.display_order, g_app.display_order_count, sizeof(size_t), cmp_display_indices);
    }
}

// ======================================================================
// Parallel Poster Cache & Fetching (4 concurrent workers)
// ======================================================================
static void free_poster_cache(void) {
    InterlockedIncrement(&g_app.poster_gen);
    if (g_app.posters) {
        for (size_t i = 0; i < g_app.poster_count; ++i) {
            ui_bitmap_free(&g_app.posters[i].poster_bmp);
            ui_bitmap_free(&g_app.posters[i].icon_bmp);
        }
        free(g_app.posters);
        g_app.posters = nullptr;
    }
    g_app.poster_count = 0;
}

typedef struct PosterBatchCtx {
    PosterFetchJob *jobs;
    size_t count;
    volatile LONG next_idx;
    LONG gen;
} PosterBatchCtx;

static DWORD WINAPI poster_worker_thread(LPVOID param) {
    PosterBatchCtx *ctx = (PosterBatchCtx *)param;
    for (;;) {
        if (InterlockedCompareExchange(&g_app.poster_gen, 0, 0) != ctx->gen) break;
        LONG idx = InterlockedIncrement(&ctx->next_idx) - 1;
        if (idx < 0 || (size_t)idx >= ctx->count) break;

        const PosterFetchJob *job = &ctx->jobs[idx];
        char path[SV_MAX_PATH] = "";
        bool got = false;
        if (job->steam_id[0]) {
            got = sv_poster_download_steam(job->steam_id, path, sizeof(path));
        }
        if (!got && job->title[0]) {
            got = sv_poster_download_by_title(job->game_id, job->title, path, sizeof(path));
        }
        if (got && InterlockedCompareExchange(&g_app.poster_gen, 0, 0) == ctx->gen && g_app.hwnd) {
            PosterReadyMsg *msg = (PosterReadyMsg *)calloc(1, sizeof(PosterReadyMsg));
            if (msg) {
                sv_strlcpy(msg->game_id, job->game_id, sizeof(msg->game_id));
                sv_strlcpy(msg->img_path, path, sizeof(msg->img_path));
                PostMessageW(g_app.hwnd, WM_APP_POSTER_READY, (WPARAM)ctx->gen, (LPARAM)msg);
            }
        }
    }
    return 0;
}

static DWORD WINAPI poster_coordinator_thread(LPVOID param) {
    PosterBatchCtx *ctx = (PosterBatchCtx *)param;
    if (!ctx) return 0;
    size_t nworkers = ctx->count < 4 ? ctx->count : 4;
    if (nworkers == 0) nworkers = 1;
    HANDLE hs[4] = {0};
    for (size_t i = 0; i < nworkers; ++i) {
        hs[i] = CreateThread(nullptr, 0, poster_worker_thread, ctx, 0, nullptr);
    }
    for (size_t i = 0; i < nworkers; ++i) {
        if (hs[i]) {
            WaitForSingleObject(hs[i], INFINITE);
            CloseHandle(hs[i]);
        }
    }
    free(ctx->jobs);
    free(ctx);
    return 0;
}

static bool find_any_exe_for_game(const SvGameEntry *e, char *out_exe, size_t cap) {
    if (!e || !e->install_path[0] || !sv_dir_exists(e->install_path)) return false;
    for (size_t k = 0; k < e->exe_names.count; ++k) {
        char cand[SV_MAX_PATH];
        sv_path_join(cand, sizeof(cand), e->install_path, e->exe_names.items[k]);
        if (sv_file_exists(cand)) {
            sv_strlcpy(out_exe, cand, cap);
            return true;
        }
    }
    SvStrList discovered;
    sv_strlist_init(&discovered);
    sv_discover_game_exes(e->install_path, &discovered);
    bool found = false;
    for (size_t k = 0; k < discovered.count && !found; ++k) {
        char cand[SV_MAX_PATH];
        sv_path_join(cand, sizeof(cand), e->install_path, discovered.items[k]);
        if (sv_file_exists(cand)) {
            sv_strlcpy(out_exe, cand, cap);
            found = true;
        }
    }
    sv_strlist_free(&discovered);
    return found;
}

static void normalize_poster_id(const char *id, char *out, size_t cap) {
    sv_strlcpy(out, id ? id : "", cap);
    for (char *p = out; *p; ++p) {
        if (*p == ':') *p = '_';
    }
}

static PosterSlot *find_poster_slot_mut_by_id(const char *game_id) {
    if (!game_id || !game_id[0]) return nullptr;
    char target_norm[SV_MAX_ID];
    normalize_poster_id(game_id, target_norm, sizeof(target_norm));
    for (size_t i = 0; i < g_app.poster_count; ++i) {
        if (sv_strcasecmp(g_app.posters[i].game_id, game_id) == 0) return &g_app.posters[i];
        char norm[SV_MAX_ID];
        normalize_poster_id(g_app.posters[i].game_id, norm, sizeof(norm));
        if (sv_strcasecmp(norm, target_norm) == 0) return &g_app.posters[i];
    }
    return nullptr;
}

static const PosterSlot *find_poster_slot_by_id(const char *game_id) {
    return find_poster_slot_mut_by_id(game_id);
}

static void build_entry_for_backup_group(const SvBackupGameGroup *g, SvGameEntry *out) {
    memset(out, 0, sizeof(*out));
    sv_strlist_init(&out->win_templates);
    sv_strlist_init(&out->reg_templates);
    sv_strlist_init(&out->exe_names);
    if (!g) return;

    sv_strlcpy(out->id, g->game_id, sizeof(out->id));
    sv_strlcpy(out->title, g->game_title, sizeof(out->title));

    char target_norm[SV_MAX_ID];
    normalize_poster_id(g->game_id, target_norm, sizeof(target_norm));

    for (size_t i = 0; i < g_app.custom_count; ++i) {
        char norm[SV_MAX_ID];
        normalize_poster_id(g_app.custom_games[i].id, norm, sizeof(norm));
        if (sv_strcasecmp(norm, target_norm) == 0) {
            sv_strlcpy(out->poster_path, g_app.custom_games[i].poster_path, sizeof(out->poster_path));
            sv_strlcpy(out->install_path, g_app.custom_games[i].install_path, sizeof(out->install_path));
            sv_strlcpy(out->steam_id, g_app.custom_games[i].steam_id, sizeof(out->steam_id));
            if (g_app.custom_games[i].title[0]) sv_strlcpy(out->title, g_app.custom_games[i].title, sizeof(out->title));
            return;
        }
    }

    AcquireSRWLockShared(&g_app.db_lock);
    for (size_t i = 0; i < g_app.db.count; ++i) {
        char norm[SV_MAX_ID];
        normalize_poster_id(g_app.db.entries[i].id, norm, sizeof(norm));
        if (sv_strcasecmp(norm, target_norm) == 0) {
            sv_strlcpy(out->steam_id, g_app.db.entries[i].steam_id, sizeof(out->steam_id));
            sv_strlcpy(out->gog_id, g_app.db.entries[i].gog_id, sizeof(out->gog_id));
            if (g_app.db.entries[i].title[0]) sv_strlcpy(out->title, g_app.db.entries[i].title, sizeof(out->title));
            if (!out->install_path[0]) {
                sv_launcher_find_install(&g_app.launcher, g_app.db.entries[i].install_folder,
                                         out->steam_id, out->install_path, sizeof(out->install_path));
            }
            break;
        }
    }
    ReleaseSRWLockShared(&g_app.db_lock);

    if (!out->steam_id[0] && sv_strncasecmp(target_norm, "steam_", 6) == 0 && target_norm[6] != '\0') {
        bool all_digits = true;
        for (const char *p = target_norm + 6; *p; ++p) {
            if (*p < '0' || *p > '9') { all_digits = false; break; }
        }
        if (all_digits) {
            sv_strlcpy(out->steam_id, target_norm + 6, sizeof(out->steam_id));
        }
    }
}

static void populate_poster_slot(PosterSlot *ps, const SvGameEntry *e,
                                 PosterFetchJob *jobs, size_t *job_cnt) {
    sv_strlcpy(ps->game_id, e->id, sizeof(ps->game_id));
    ps->hash_color = hash_str_u32(e->id[0] ? e->id : e->title);

    if (sv_poster_find_local(e, &g_app.launcher, &g_app.cfg, ps->img_path, sizeof(ps->img_path))) {
        ps->has_poster = ui_load_bitmap_file(&g_app.ren, ps->img_path, &ps->poster_bmp);
    }
    if (!ps->has_poster && jobs && job_cnt && (e->steam_id[0] || e->title[0])) {
        sv_strlcpy(jobs[*job_cnt].game_id, e->id, sizeof(jobs[*job_cnt].game_id));
        sv_strlcpy(jobs[*job_cnt].steam_id, e->steam_id, sizeof(jobs[*job_cnt].steam_id));
        sv_strlcpy(jobs[*job_cnt].title, e->title, sizeof(jobs[*job_cnt].title));
        ++(*job_cnt);
    }

    if (!ps->has_poster) {
        char exe_full[SV_MAX_PATH] = "";
        if (find_any_exe_for_game(e, exe_full, sizeof(exe_full))) {
            ps->has_icon = ui_load_exe_icon_bitmap(&g_app.ren, exe_full, &ps->icon_bmp);
        }
    }
}

static void start_poster_fetch_batch(PosterFetchJob *jobs, size_t job_cnt) {
    if (job_cnt > 0 && jobs) {
        PosterBatchCtx *ctx = (PosterBatchCtx *)calloc(1, sizeof(PosterBatchCtx));
        if (ctx) {
            ctx->jobs = jobs;
            ctx->count = job_cnt;
            ctx->next_idx = 0;
            ctx->gen = InterlockedCompareExchange(&g_app.poster_gen, 0, 0);
            HANDLE ht = CreateThread(nullptr, 0, poster_coordinator_thread, ctx, 0, nullptr);
            if (ht) {
                CloseHandle(ht);
                return;
            }
            free(ctx);
        }
    }
    free(jobs);
}

static void rebuild_poster_cache(void) {
    free_poster_cache();
    size_t max_slots = g_app.detected_count + g_app.backup_group_count;
    if (max_slots == 0) return;

    g_app.posters = (PosterSlot *)calloc(max_slots, sizeof(PosterSlot));
    if (!g_app.posters) return;

    PosterFetchJob *jobs = (PosterFetchJob *)calloc(max_slots, sizeof(PosterFetchJob));
    size_t job_cnt = 0;

    for (size_t i = 0; i < g_app.detected_count; ++i) {
        if (find_poster_slot_by_id(g_app.detected[i].entry.id)) continue;
        populate_poster_slot(&g_app.posters[g_app.poster_count++], &g_app.detected[i].entry, jobs, &job_cnt);
    }

    for (size_t i = 0; i < g_app.backup_group_count; ++i) {
        if (find_poster_slot_by_id(g_app.backups[i].game_id)) continue;
        SvGameEntry tmp;
        build_entry_for_backup_group(&g_app.backups[i], &tmp);
        populate_poster_slot(&g_app.posters[g_app.poster_count++], &tmp, jobs, &job_cnt);
        sv_game_entry_free(&tmp);
    }

    start_poster_fetch_batch(jobs, job_cnt);
}

static void ensure_backup_posters(bool allow_network) {
    if (g_app.backup_group_count == 0) return;
    size_t missing = 0;
    for (size_t i = 0; i < g_app.backup_group_count; ++i) {
        if (!find_poster_slot_by_id(g_app.backups[i].game_id)) ++missing;
    }
    if (missing == 0) return;

    size_t old_cnt = g_app.poster_count;
    PosterSlot *next = (PosterSlot *)realloc(g_app.posters, (old_cnt + missing) * sizeof(PosterSlot));
    if (!next) return;
    g_app.posters = next;
    memset(g_app.posters + old_cnt, 0, missing * sizeof(PosterSlot));

    PosterFetchJob *jobs = allow_network ? (PosterFetchJob *)calloc(missing, sizeof(PosterFetchJob)) : nullptr;
    size_t job_cnt = 0;
    for (size_t i = 0; i < g_app.backup_group_count; ++i) {
        if (find_poster_slot_by_id(g_app.backups[i].game_id)) continue;
        SvGameEntry tmp;
        build_entry_for_backup_group(&g_app.backups[i], &tmp);
        populate_poster_slot(&g_app.posters[g_app.poster_count++], &tmp, jobs, jobs ? &job_cnt : nullptr);
        sv_game_entry_free(&tmp);
    }
    start_poster_fetch_batch(jobs, job_cnt);
}

void ui_app_on_poster_ready(WPARAM wParam, LPARAM lParam) {
    PosterReadyMsg *msg = (PosterReadyMsg *)lParam;
    if (!msg) return;
    if ((LONG)wParam == InterlockedCompareExchange(&g_app.poster_gen, 0, 0)) {
        PosterSlot *ps = find_poster_slot_mut_by_id(msg->game_id);
        if (ps && !ps->has_poster) {
            sv_strlcpy(ps->img_path, msg->img_path, sizeof(ps->img_path));
            ps->has_poster = ui_load_bitmap_file(&g_app.ren, msg->img_path, &ps->poster_bmp);
            if (ps->has_poster) {
                InvalidateRect(g_app.hwnd, nullptr, FALSE);
            }
        }
    }
    free(msg);
}

static void reload_backups_and_sync_state_ex(bool allow_network_posters) {
    sv_backup_groups_free(g_app.backups, g_app.backup_group_count);
    g_app.backups = nullptr;
    g_app.backup_group_count = 0;
    sv_list_backups(&g_app.cfg, &g_app.backups, &g_app.backup_group_count);
    if (g_app.selected_restore_group >= (int)g_app.backup_group_count) {
        g_app.selected_restore_group = g_app.backup_group_count > 0 ? 0 : -1;
        g_app.selected_restore_version = 0;
    }
    if (g_app.selected_restore_group < 0 && g_app.backup_group_count > 0) {
        g_app.selected_restore_group = 0;
        g_app.selected_restore_version = 0;
    }
    if (g_app.selected_restore_group >= 0 && g_app.selected_restore_group < (int)g_app.backup_group_count) {
        int vc = (int)g_app.backups[g_app.selected_restore_group].version_count;
        if (g_app.selected_restore_version >= vc) g_app.selected_restore_version = vc > 0 ? 0 : -1;
        if (g_app.selected_restore_version < 0 && vc > 0) g_app.selected_restore_version = 0;
    } else {
        g_app.selected_restore_version = -1;
    }

    // Refresh latest_backup_str on currently detected games in memory (fast, no re-scan needed)
    for (size_t i = 0; i < g_app.detected_count; ++i) {
        g_app.detected[i].latest_backup_str[0] = '\0';
        char clean_id[SV_MAX_ID];
        sv_strlcpy(clean_id, g_app.detected[i].entry.id, sizeof(clean_id));
        for (char *p = clean_id; *p; ++p) if (*p == ':') *p = '_';
        for (size_t g = 0; g < g_app.backup_group_count; ++g) {
            if (sv_strcasecmp(g_app.backups[g].game_id, clean_id) == 0 && g_app.backups[g].version_count > 0) {
                sv_strlcpy(g_app.detected[i].latest_backup_str,
                           g_app.backups[g].versions[0].version_id,
                           sizeof(g_app.detected[i].latest_backup_str));
                break;
            }
        }
    }
    rebuild_display_order();
    ensure_backup_posters(allow_network_posters);
}

static void reload_backups_and_sync_state(void) {
    reload_backups_and_sync_state_ex(true);
}

static bool pick_folder_dialog(HWND owner, const wchar_t *title, char *out_path, size_t cap) {
    return ui_pick_folder_dialog(owner, title, out_path, cap);
}

static bool pick_file_dialog(HWND owner, bool save_mode, const wchar_t *filter, const wchar_t *def_ext,
                             const char *init_name, char *out_path, size_t cap) {
    return ui_pick_file_dialog(owner, save_mode, filter, def_ext, init_name, out_path, cap);
}

// ======================================================================
// Concurrent Async Task Workers (True Multi-Tasking, Never Freeze UI)
// ======================================================================
typedef struct WorkerJob {
    WorkerTask task;
    SvConfig cfg;
    SvSyncMode sync_mode;
    SvCloudProvider sync_provider;
    char str_arg[SV_MAX_PATH];
    char game_id_arg[SV_MAX_ID];
    bool bool_arg1;
    bool bool_arg2;
    SvDetectedGame single_game;
    bool has_single_game;
    SvDetectedGame *batch_games;
    size_t batch_count;
    SvBackupVersion restore_ver;
    bool has_restore_ver;
    SvLauncherInfo launcher_copy;
    bool has_launcher_copy;
    SvGameEntry *custom_copy;
    size_t custom_copy_cnt;
    LONG scan_seq;
    bool silent;
} WorkerJob;

typedef struct WorkerResult {
    WorkerTask task;
    bool ok;
    bool silent;
    char msg[256];
    SvDetectedGame *new_det;
    size_t new_det_cnt;
    SvLauncherInfo new_launcher;
    bool has_new_launcher;
    LONG scan_seq;
    SvGameDb new_db;
    bool has_new_db;
    SvOAuthCloudConfig updated_oauth;
    bool has_oauth;
    uint64_t updated_last_sched_unix;
    bool reload_custom_games;
    bool reload_backups;
    bool refresh_sort;
} WorkerResult;

static DWORD WINAPI agent_poll_thread(LPVOID param) {
    (void)param;
    SvAgentStatus *st = (SvAgentStatus *)calloc(1, sizeof(SvAgentStatus));
    if (st) {
        sv_agent_query_status(st);
        if (g_app.hwnd) {
            PostMessageW(g_app.hwnd, WM_APP_AGENT_STATUS, 0, (LPARAM)st);
        } else {
            free(st);
        }
    }
    InterlockedExchange(&g_app.agent_poll_busy, 0);
    return 0;
}

static void poll_agent_status_async(void) {
    if (InterlockedCompareExchange(&g_app.agent_poll_busy, 1, 0) != 0) return;
    HANDLE ht = CreateThread(nullptr, 0, agent_poll_thread, nullptr, 0, nullptr);
    if (ht) {
        CloseHandle(ht);
    } else {
        InterlockedExchange(&g_app.agent_poll_busy, 0);
    }
}

static DWORD WINAPI agent_reload_thread(LPVOID param) {
    (void)param;
    sv_agent_send_cmd("RELOAD", nullptr, 0);
    return 0;
}

static void notify_agent_reload_async(void) {
    HANDLE ht = CreateThread(nullptr, 0, agent_reload_thread, nullptr, 0, nullptr);
    if (ht) CloseHandle(ht);
}

static void commit_backup_directory(char *path) {
    sv_path_normalize_win(path);
    if (strcmp(path, g_app.cfg.backup_dir) == 0) return;
    bool drive = ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) &&
                 path[1] == ':' && path[2] == '\\';
    bool unc = path[0] == '\\' && path[1] == '\\' && path[2];
    if (!(drive || unc) || !sv_ensure_dir(path) || !sv_dir_exists(path)) {
        set_edit_text_utf8(EDIT_BACKUP_DIR, g_app.cfg.backup_dir);
        show_toast(2, "备份位置未更改。请输入可访问的完整文件夹路径。");
        return;
    }
    char previous[SV_MAX_PATH];
    sv_strlcpy(previous, g_app.cfg.backup_dir, sizeof(previous));
    sv_strlcpy(g_app.cfg.backup_dir, path, sizeof(g_app.cfg.backup_dir));
    if (!sv_config_save(&g_app.cfg, nullptr)) {
        sv_strlcpy(g_app.cfg.backup_dir, previous, sizeof(g_app.cfg.backup_dir));
        set_edit_text_utf8(EDIT_BACKUP_DIR, previous);
        show_toast(2, "无法保存设置，仍使用原备份位置。");
        return;
    }
    set_edit_text_utf8(EDIT_BACKUP_DIR, path);
    g_app.selected_restore_group = -1;
    reload_backups_and_sync_state();
    notify_agent_reload_async();
    show_toast(1, "已更改本机备份位置");
}

void ui_app_on_agent_status(WPARAM wParam, LPARAM lParam) {
    (void)wParam;
    SvAgentStatus *st = (SvAgentStatus *)lParam;
    if (!st) return;
    g_app.agent_status = *st;
    free(st);
    if (g_app.agent_status.last_scheduled_run_unix > g_app.cfg.last_scheduled_run_unix) {
        g_app.cfg.last_scheduled_run_unix = g_app.agent_status.last_scheduled_run_unix;
    }
    if (g_app.agent_status.connected && g_app.agent_status.ready) {
        SetTimer(g_app.hwnd, TIMER_AGENT_POLL, 2000, nullptr);
    }
    InvalidateRect(g_app.hwnd, nullptr, FALSE);
}

void ui_app_on_progress(WPARAM wParam, LPARAM lParam) {
    (void)wParam;
    (void)lParam;
    InvalidateRect(g_app.hwnd, nullptr, FALSE);
}

static void ui_worker_progress_cb(void *ctx, const SvProgressInfo *info) {
    (void)ctx;
    if (!info) return;
    AcquireSRWLockExclusive(&g_app.prog_lock);
    g_app.prog_live = *info;
    g_app.prog_visible = true;
    ReleaseSRWLockExclusive(&g_app.prog_lock);
    if (g_app.hwnd) {
        PostMessageW(g_app.hwnd, WM_APP_PROGRESS, 0, 0);
    }
}

typedef struct ParallelBackupCtx {
    const SvConfig *cfg;
    const SvDetectedGame *games;
    size_t count;
    volatile LONG next_idx;
    volatile LONG ok_count;
    volatile LONG done_count;
} ParallelBackupCtx;

static void parallel_backup_prog_adapter(void *raw_ctx, const SvProgressInfo *info) {
    ParallelBackupCtx *ctx = (ParallelBackupCtx *)raw_ctx;
    if (!ctx || !info) return;
    SvProgressInfo adj = *info;
    LONG live_done = InterlockedCompareExchange(&ctx->done_count, 0, 0);
    if (live_done > adj.overall_games_done) adj.overall_games_done = (int)live_done;
    if (adj.overall_games_done > (int)ctx->count) adj.overall_games_done = (int)ctx->count;
    adj.overall_games_total = (int)ctx->count;
    adj.overall_items_done = adj.overall_games_done;
    adj.overall_items_total = (int)ctx->count;
    sv_strlcpy(adj.mode_label, "本地并行备份", sizeof(adj.mode_label));
    ui_worker_progress_cb(nullptr, &adj);
}

static DWORD WINAPI parallel_backup_worker(LPVOID param) {
    ParallelBackupCtx *ctx = (ParallelBackupCtx *)param;
    for (;;) {
        LONG idx = InterlockedIncrement(&ctx->next_idx) - 1;
        if (idx < 0 || (size_t)idx >= ctx->count) break;
        LONG prev_done = InterlockedCompareExchange(&ctx->done_count, 0, 0);
        char ver[32] = "", err[256] = "";
        if (sv_backup_game_ex(ctx->cfg, &ctx->games[idx], ver, sizeof(ver),
                              parallel_backup_prog_adapter, ctx,
                              (int)prev_done, (int)ctx->count,
                              err, sizeof(err)) == SV_OK) {
            InterlockedIncrement(&ctx->ok_count);
        }
        LONG done = InterlockedIncrement(&ctx->done_count);
        const SvGameEntry *e = &ctx->games[idx].entry;
        SvProgressInfo pinfo = {0};
        pinfo.phase = SV_PROG_LOCAL_BACKUP;
        sv_strlcpy(pinfo.mode_label, "本地并行备份", sizeof(pinfo.mode_label));
        sv_strlcpy(pinfo.cur_game_title, e->zh_cn[0] ? e->zh_cn : e->title, sizeof(pinfo.cur_game_title));
        sv_strlcpy(pinfo.cur_provider, "本地存储", sizeof(pinfo.cur_provider));
        pinfo.cur_done = (int)ctx->games[idx].path_count;
        pinfo.cur_total = (int)ctx->games[idx].path_count;
        pinfo.overall_games_done = (int)done;
        pinfo.overall_games_total = (int)ctx->count;
        pinfo.overall_items_done = (int)done;
        pinfo.overall_items_total = (int)ctx->count;
        ui_worker_progress_cb(nullptr, &pinfo);
    }
    return 0;
}

static DWORD WINAPI async_worker_thread(LPVOID param) {
    WorkerJob *job = (WorkerJob *)param;
    WorkerResult *res = (WorkerResult *)calloc(1, sizeof(WorkerResult));
    if (!res) {
        if (job->has_single_game) free_cloned_detected_game(&job->single_game);
        if (job->batch_games) sv_detected_games_free(job->batch_games, job->batch_count);
        if (job->has_restore_ver) free(job->restore_ver.paths);
        if (job->has_launcher_copy) sv_launcher_free(&job->launcher_copy);
        if (job->custom_copy) sv_game_entries_free(job->custom_copy, job->custom_copy_cnt);
        free(job);
        InterlockedDecrement(&g_app.active_workers);
        return 0;
    }

    res->task = job->task;
    res->silent = job->silent;

    if (job->task == WTASK_SCAN_FAST || job->task == WTASK_SCAN_DEEP) {
        bool deep = (job->task == WTASK_SCAN_DEEP);
        sv_launcher_init(&res->new_launcher);
        sv_launcher_detect(&res->new_launcher);
        res->has_new_launcher = true;
        res->scan_seq = job->scan_seq;
        AcquireSRWLockShared(&g_app.db_lock);
        sv_scan_games(&g_app.db, &res->new_launcher, &job->cfg,
                      job->custom_copy, job->custom_copy_cnt, deep,
                      &res->new_det, &res->new_det_cnt);
        ReleaseSRWLockShared(&g_app.db_lock);
        // Pre-resolve local poster paths on worker thread so UI thread never stalls on disk I/O
        for (size_t i = 0; i < res->new_det_cnt; ++i) {
            SvGameEntry *e = &res->new_det[i].entry;
            if (!e->poster_path[0]) {
                char pbuf[SV_MAX_PATH] = "";
                if (sv_poster_find_local(e, &res->new_launcher, &job->cfg, pbuf, sizeof(pbuf))) {
                    sv_strlcpy(e->poster_path, pbuf, sizeof(e->poster_path));
                }
            }
        }
        res->ok = true;
        res->reload_backups = true;
        int n_steam = 0, n_epic = 0, n_ea = 0, n_ubi = 0, n_rsg = 0, n_xbox = 0, n_other = 0;
        for (size_t i = 0; i < res->new_det_cnt; ++i) {
            const char *pl = res->new_det[i].entry.platform;
            if (sv_strcasecmp(pl, "Steam") == 0) ++n_steam;
            else if (sv_strcasecmp(pl, "Epic") == 0) ++n_epic;
            else if (sv_strcasecmp(pl, "EA") == 0) ++n_ea;
            else if (sv_strcasecmp(pl, "Ubisoft") == 0) ++n_ubi;
            else if (sv_strcasecmp(pl, "Rockstar") == 0) ++n_rsg;
            else if (sv_strcasecmp(pl, "Xbox") == 0) ++n_xbox;
            else ++n_other;
        }
        SV_LOG_INFO("扫描", "%s完成: 检测到 %zu 款 (Steam=%d, Epic=%d, EA=%d, Ubisoft=%d, Rockstar=%d, Xbox=%d, 其他=%d)",
                    deep ? "全库深度扫描" : "快速扫描", res->new_det_cnt,
                    n_steam, n_epic, n_ea, n_ubi, n_rsg, n_xbox, n_other);
        snprintf(res->msg, sizeof(res->msg), "%s完成，检测到 %zu 款游戏存档",
                 deep ? "全库深度扫描" : "快速扫描", res->new_det_cnt);
    } else if (job->task == WTASK_UPDATE_DB) {
        char appdata[SV_MAX_PATH], yaml_path[SV_MAX_PATH];
        sv_get_appdata_dir(appdata, sizeof(appdata));
        sv_path_join(yaml_path, sizeof(yaml_path), appdata, "manifest.yaml");
        int sc = 0;
        char err[256] = "";
        const char *url = "https://raw.githubusercontent.com/mtkennerly/ludusavi-manifest/master/data/manifest.yaml";
        if (sv_http_download_to_file(url, nullptr, 0, yaml_path, &sc, err, sizeof(err))) {
            sv_gamedb_init(&res->new_db);
            if (sv_gamedb_import_manifest_yaml(&res->new_db, yaml_path, job->cfg.db_path)) {
                res->has_new_db = true;
                res->ok = true;
                snprintf(res->msg, sizeof(res->msg), "PCGamingWiki 游戏库更新成功，共收录 %zu 款游戏", res->new_db.count);
            } else {
                sv_strlcpy(res->msg, "游戏库解析失败", sizeof(res->msg));
            }
            sv_remove_tree(yaml_path);
        } else {
            snprintf(res->msg, sizeof(res->msg), "下载游戏库失败: %s", err);
        }
    } else if (job->task == WTASK_BACKUP_ONE && job->has_single_game) {
        char ver[32] = "", err[256] = "";
        SvStatus st = sv_backup_game_ex(&job->cfg, &job->single_game, ver, sizeof(ver),
                                        ui_worker_progress_cb, nullptr, 0, 1, err, sizeof(err));
        if (st == SV_OK) {
            int up = 0, down = 0;
            if (job->cfg.auto_sync_after_backup &&
                (job->cfg.webdav.enabled || job->cfg.onedrive.enabled || job->cfg.gdrive.enabled)) {
                sv_cloud_sync_game_ex(&job->cfg, SV_CLOUD_NONE, job->cfg.sync_mode,
                                      job->single_game.entry.id, ui_worker_progress_cb, nullptr,
                                      &up, &down, err, sizeof(err));
            }
            char disp_ver[32];
            sv_format_version_display(ver, disp_ver, sizeof(disp_ver));
            res->ok = true;
            res->reload_backups = true;
            if (up > 0) snprintf(res->msg, sizeof(res->msg), "备份完成 (%s) 并已同步云端", disp_ver);
            else snprintf(res->msg, sizeof(res->msg), "备份完成: %s", disp_ver);
        } else {
            sv_strlcpy(res->msg, err[0] ? err : "备份失败", sizeof(res->msg));
        }
    } else if (job->task == WTASK_BACKUP_ALL) {
        ParallelBackupCtx bctx = {
            .cfg = &job->cfg,
            .games = job->batch_games,
            .count = job->batch_count,
            .next_idx = 0,
            .ok_count = 0,
            .done_count = 0,
        };
        int conc = job->cfg.local_backup_concurrency;
        if (conc < 1) conc = 1;
        if (conc > 16) conc = 16;
        size_t nw = job->batch_count < (size_t)conc ? job->batch_count : (size_t)conc;
        if (nw == 1) {
            parallel_backup_worker(&bctx);
        } else if (nw > 1) {
            HANDLE hs[16] = {0};
            for (size_t i = 0; i < nw; ++i) hs[i] = CreateThread(nullptr, 0, parallel_backup_worker, &bctx, 0, nullptr);
            for (size_t i = 0; i < nw; ++i) {
                if (hs[i]) { WaitForSingleObject(hs[i], INFINITE); CloseHandle(hs[i]); }
            }
        }
        SV_LOG_INFO("备份", "批量本地备份完成: %ld/%zu 款成功 (并发=%zu)", bctx.ok_count, job->batch_count, nw);
        int up = 0, down = 0;
        SvStatus sync_st = SV_OK;
        char sync_err[256] = "";
        bool has_cloud = job->cfg.auto_sync_after_backup &&
                         (job->cfg.webdav.enabled || job->cfg.onedrive.enabled || job->cfg.gdrive.enabled);
        if (has_cloud) {
            sync_st = sv_cloud_sync_all_ex(&job->cfg, SV_CLOUD_NONE, job->cfg.sync_mode,
                                           ui_worker_progress_cb, nullptr,
                                           &up, &down, sync_err, sizeof(sync_err));
        }
        res->ok = bctx.ok_count > 0 && (!has_cloud || sync_st == SV_OK);
        res->reload_backups = true;
        if (has_cloud && sync_st != SV_OK) {
            snprintf(res->msg, sizeof(res->msg), "已备份 %ld 款，但云同步异常: %.120s", bctx.ok_count, sync_err[0] ? sync_err : "请检查云端设置");
        } else if (has_cloud) {
            snprintf(res->msg, sizeof(res->msg), "并行备份完成: %ld 款成功（云同步上传 %d, 下载 %d）", bctx.ok_count, up, down);
        } else {
            snprintf(res->msg, sizeof(res->msg), "并行备份完成: %ld 款成功（并发 %zu）", bctx.ok_count, nw);
        }
    } else if (job->task == WTASK_RESTORE_ONE && job->has_restore_ver) {
        bool conflict = false;
        char err[256] = "";
        SvStatus st = sv_restore_game(&job->cfg, &job->launcher_copy, &job->restore_ver,
                                      job->bool_arg1, &conflict, err, sizeof(err));
        res->ok = (st == SV_OK);
        if (res->ok) {
            char disp_ver[32];
            sv_format_version_display(job->restore_ver.version_id, disp_ver, sizeof(disp_ver));
            snprintf(res->msg, sizeof(res->msg), "已成功还原版本 %s", disp_ver);
        } else {
            sv_strlcpy(res->msg, err[0] ? err : "还原失败", sizeof(res->msg));
        }
    } else if (job->task == WTASK_SYNC_ONE) {
        int up = 0, down = 0;
        char err[256] = "";
        SvStatus st = sv_cloud_sync_game_ex(&job->cfg, SV_CLOUD_NONE, job->sync_mode, job->str_arg,
                                            ui_worker_progress_cb, nullptr, &up, &down, err, sizeof(err));
        res->ok = (st == SV_OK);
        res->reload_backups = true;
        if (res->ok) snprintf(res->msg, sizeof(res->msg), "云同步完成: 上传 %d, 下载 %d", up, down);
        else sv_strlcpy(res->msg, err[0] ? err : "同步失败，请先启用云同步", sizeof(res->msg));
    } else if (job->task == WTASK_SYNC_ALL) {
        int up = 0, down = 0;
        char err[256] = "";
        SvStatus st = sv_cloud_sync_all_ex(&job->cfg, job->sync_provider, job->sync_mode,
                                           ui_worker_progress_cb, nullptr, &up, &down, err, sizeof(err));
        res->ok = (st == SV_OK);
        res->reload_backups = true;
        const char *mname = (job->sync_mode == SV_SYNC_INCREMENTAL) ? "备份 (仅上传)" : "同步 (双向)";
        if (res->ok) snprintf(res->msg, sizeof(res->msg), "%s完成: 上传 %d 个，下载 %d 个", mname, up, down);
        else snprintf(res->msg, sizeof(res->msg), "%s提示: %s", mname, err[0] ? err : "请检查网络/凭证");
    } else if (job->task == WTASK_SCHEDULED_RUN) {
        SvScheduleResult sres = {0};
        char err[256] = "";
        SvStatus st = sv_run_scheduled_task(&job->cfg, nullptr,
                                            job->has_launcher_copy ? &job->launcher_copy : nullptr,
                                            job->custom_copy, job->custom_copy_cnt,
                                            ui_worker_progress_cb, nullptr,
                                            &sres, err, sizeof(err));
        res->ok = (st == SV_OK);
        res->reload_backups = true;
        res->updated_last_sched_unix = job->cfg.last_scheduled_run_unix;
        if (st == SV_OK) {
            if (job->cfg.scheduled_action == SV_SCHED_BACKUP_AND_UPLOAD) {
                snprintf(res->msg, sizeof(res->msg), "定时备份上传完成: 备份 %d 款，上传 %d 个%s",
                         sres.games_backed_up, sres.uploaded, sres.cloud_skipped ? "（未启用网盘）" : "");
            } else {
                snprintf(res->msg, sizeof(res->msg), "定时%s完成: 上传 %d 个，下载 %d 个",
                         job->cfg.scheduled_action == SV_SCHED_CLOUD_SYNC_BIDIR ? "双向同步" : "仅上传",
                         sres.uploaded, sres.downloaded);
            }
        } else {
            snprintf(res->msg, sizeof(res->msg), "定时任务提示: %s", err[0] ? err : "请检查云端设置");
        }
        InterlockedExchange(&g_app.sched_worker_busy, 0);
    } else if (job->task == WTASK_EXPORT_ARCHIVE) {
        char err[256] = "";
        SvStatus st = sv_export_archive(&job->cfg, nullptr, 0, job->cfg.max_backups,
                                        job->bool_arg1, job->bool_arg2, job->str_arg, err, sizeof(err));
        res->ok = (st == SV_OK);
        sv_strlcpy(res->msg, res->ok ? "全部存档压缩包导出成功" : (err[0] ? err : "导出失败"), sizeof(res->msg));
    } else if (job->task == WTASK_EXPORT_LIVE_ZIP && job->has_single_game) {
        char err[256] = "";
        SvStatus st = sv_export_live_game_zip(&job->cfg, &job->single_game, job->str_arg, err, sizeof(err));
        res->ok = (st == SV_OK);
        sv_strlcpy(res->msg, res->ok ? "游戏存档压缩包导出成功" : (err[0] ? err : "导出压缩包失败"), sizeof(res->msg));
    } else if (job->task == WTASK_EXPORT_GAME_ZIP) {
        char err[256] = "";
        const char *gid = job->game_id_arg;
        SvStatus st = sv_export_archive(&job->cfg, &gid, 1, 0, false, false, job->str_arg, err, sizeof(err));
        res->ok = (st == SV_OK);
        sv_strlcpy(res->msg, res->ok ? "该游戏历史备份压缩包导出成功" : (err[0] ? err : "导出失败"), sizeof(res->msg));
    } else if (job->task == WTASK_EXPORT_VERSION_ZIP && job->has_restore_ver) {
        char err[256] = "";
        SvStatus st = sv_export_version_zip(&job->restore_ver, job->str_arg, err, sizeof(err));
        res->ok = (st == SV_OK);
        sv_strlcpy(res->msg, res->ok ? "所选版本 ZIP 压缩包导出成功" : (err[0] ? err : "导出失败"), sizeof(res->msg));
    } else if (job->task == WTASK_IMPORT_ARCHIVE) {
        int cnt = 0;
        char err[256] = "";
        SvStatus st = sv_import_archive(&job->cfg, job->str_arg, true, &cnt, err, sizeof(err));
        res->ok = (st == SV_OK);
        res->reload_custom_games = res->ok;
        res->reload_backups = res->ok;
        if (res->ok) snprintf(res->msg, sizeof(res->msg), "导入完成: 新增 %d 个备份版本", cnt);
        else sv_strlcpy(res->msg, err[0] ? err : "导入失败", sizeof(res->msg));
    } else if (job->task == WTASK_TEST_WD) {
        res->ok = (sv_webdav_test(&job->cfg.webdav, res->msg, sizeof(res->msg)) == SV_OK);
    } else if (job->task == WTASK_QUICK_OD) {
        SvOAuthCloudConfig od = job->cfg.onedrive;
        res->ok = (sv_onedrive_quick_connect(&od, res->msg, sizeof(res->msg)) == SV_OK);
        res->updated_oauth = od;
        res->has_oauth = true;
    } else if (job->task == WTASK_AUTH_OD) {
        SvOAuthCloudConfig od = job->cfg.onedrive;
        res->ok = (sv_onedrive_authorize(&od, res->msg, sizeof(res->msg)) == SV_OK);
        res->updated_oauth = od;
        res->has_oauth = true;
    } else if (job->task == WTASK_TEST_OD) {
        SvOAuthCloudConfig od = job->cfg.onedrive;
        res->ok = (sv_onedrive_test(&od, res->msg, sizeof(res->msg)) == SV_OK);
        res->updated_oauth = od;
        res->has_oauth = true;
    } else if (job->task == WTASK_QUICK_GD) {
        SvOAuthCloudConfig gd = job->cfg.gdrive;
        res->ok = (sv_gdrive_quick_connect(&gd, res->msg, sizeof(res->msg)) == SV_OK);
        res->updated_oauth = gd;
        res->has_oauth = true;
    } else if (job->task == WTASK_AUTH_GD) {
        SvOAuthCloudConfig gd = job->cfg.gdrive;
        res->ok = (sv_gdrive_authorize(&gd, res->msg, sizeof(res->msg)) == SV_OK);
        res->updated_oauth = gd;
        res->has_oauth = true;
    } else if (job->task == WTASK_TEST_GD) {
        SvOAuthCloudConfig gd = job->cfg.gdrive;
        res->ok = (sv_gdrive_test(&gd, res->msg, sizeof(res->msg)) == SV_OK);
        res->updated_oauth = gd;
        res->has_oauth = true;
    } else if (job->task == WTASK_AGENT_START) {
        res->ok = sv_agent_launch_if_needed();
        if (res->ok) {
            for (int i = 0; i < 15; ++i) {
                SvAgentStatus tmp = {0};
                if (sv_agent_query_status(&tmp) && tmp.connected) break;
                Sleep(150);
            }
            poll_agent_status_async();
            sv_strlcpy(res->msg, "后台自动运行已启动", sizeof(res->msg));
        } else {
            sv_strlcpy(res->msg, "未找到 gamesaver_agent.exe", sizeof(res->msg));
        }
        res->silent = !res->ok;
    } else if (job->task == WTASK_AGENT_STOP) {
        res->ok = sv_agent_send_cmd("QUIT", nullptr, 0);
        Sleep(200);
        poll_agent_status_async();
        res->silent = true;
    } else if (job->task == WTASK_AGENT_PAUSE_RESUME) {
        res->ok = sv_agent_send_cmd(job->bool_arg1 ? "RESUME" : "PAUSE", nullptr, 0);
        poll_agent_status_async();
        res->silent = true;
    }

    if (job->task == WTASK_SCAN_DEEP) InterlockedExchange(&g_app.deep_scan_busy, 0);
    if (job->task == WTASK_UPDATE_DB) InterlockedExchange(&g_app.update_db_busy, 0);

    if (job->has_single_game) free_cloned_detected_game(&job->single_game);
    if (job->batch_games) sv_detected_games_free(job->batch_games, job->batch_count);
    if (job->has_restore_ver) free(job->restore_ver.paths);
    if (job->has_launcher_copy) sv_launcher_free(&job->launcher_copy);
    if (job->custom_copy) sv_game_entries_free(job->custom_copy, job->custom_copy_cnt);
    free(job);

    PostMessageW(g_app.hwnd, WM_APP_WORKER_DONE, 0, (LPARAM)res);
    return 0;
}

static bool is_progress_task(WorkerTask t) {
    return t == WTASK_BACKUP_ONE || t == WTASK_BACKUP_ALL ||
           t == WTASK_SYNC_ONE || t == WTASK_SYNC_ALL || t == WTASK_SCHEDULED_RUN;
}

static bool spawn_worker_job(WorkerJob *job, const char *toast_msg) {
    if (!job) return false;
    if (job->task == WTASK_SCAN_DEEP && InterlockedCompareExchange(&g_app.deep_scan_busy, 1, 0) != 0) {
        show_toast(0, "全库深度扫描正在进行中...");
        if (job->custom_copy) sv_game_entries_free(job->custom_copy, job->custom_copy_cnt);
        free(job);
        return false;
    }
    if (job->task == WTASK_UPDATE_DB && InterlockedCompareExchange(&g_app.update_db_busy, 1, 0) != 0) {
        show_toast(0, "游戏库更新正在进行中...");
        free(job);
        return false;
    }
    if (is_progress_task(job->task)) {
        InterlockedIncrement(&g_app.prog_task_active);
        KillTimer(g_app.hwnd, TIMER_PROG_HIDE);
        AcquireSRWLockExclusive(&g_app.prog_lock);
        memset(&g_app.prog_live, 0, sizeof(g_app.prog_live));
        g_app.prog_live.phase = (job->task == WTASK_BACKUP_ONE || job->task == WTASK_BACKUP_ALL)
                                    ? SV_PROG_LOCAL_BACKUP : SV_PROG_CLOUD_SCAN;
        const char *init_mode = "本地存档备份";
        if (job->task == WTASK_SCHEDULED_RUN) {
            init_mode = job->cfg.scheduled_action == SV_SCHED_BACKUP_AND_UPLOAD
                            ? "定时备份并上传"
                            : (job->cfg.scheduled_action == SV_SCHED_CLOUD_UPLOAD_ONLY ? "定时仅上传备份" : "定时双向同步");
        } else if (job->task != WTASK_BACKUP_ONE && job->task != WTASK_BACKUP_ALL) {
            init_mode = (job->sync_mode == SV_SYNC_INCREMENTAL) ? "云端备份 (仅上传)" : "云端同步 (双向)";
        }
        sv_strlcpy(g_app.prog_live.mode_label, init_mode, sizeof(g_app.prog_live.mode_label));
        sv_strlcpy(g_app.prog_live.cur_game_title, "正在准备任务...", sizeof(g_app.prog_live.cur_game_title));
        g_app.prog_live.overall_games_total = (job->task == WTASK_BACKUP_ALL) ? (int)job->batch_count : 1;
        g_app.prog_visible = true;
        ReleaseSRWLockExclusive(&g_app.prog_lock);
    }
    InterlockedIncrement(&g_app.active_workers);
    if (toast_msg && toast_msg[0]) show_toast(0, toast_msg);
    HANDLE ht = CreateThread(nullptr, 0, async_worker_thread, job, 0, nullptr);
    if (!ht) {
        if (is_progress_task(job->task)) {
            if (InterlockedDecrement(&g_app.prog_task_active) <= 0) {
                g_app.prog_visible = false;
            }
        }
        if (job->task == WTASK_SCHEDULED_RUN) InterlockedExchange(&g_app.sched_worker_busy, 0);
        if (job->task == WTASK_SCAN_DEEP) InterlockedExchange(&g_app.deep_scan_busy, 0);
        if (job->task == WTASK_UPDATE_DB) InterlockedExchange(&g_app.update_db_busy, 0);
        InterlockedDecrement(&g_app.active_workers);
        if (job->has_single_game) free_cloned_detected_game(&job->single_game);
        if (job->batch_games) sv_detected_games_free(job->batch_games, job->batch_count);
        if (job->has_restore_ver) free(job->restore_ver.paths);
        if (job->has_launcher_copy) sv_launcher_free(&job->launcher_copy);
        if (job->custom_copy) sv_game_entries_free(job->custom_copy, job->custom_copy_cnt);
        free(job);
        return false;
    }
    CloseHandle(ht);
    InvalidateRect(g_app.hwnd, nullptr, FALSE);
    return true;
}

static void start_async_scan(bool deep, bool silent, const char *toast_msg) {
    WorkerJob *job = (WorkerJob *)calloc(1, sizeof(WorkerJob));
    if (!job) return;
    job->task = deep ? WTASK_SCAN_DEEP : WTASK_SCAN_FAST;
    job->cfg = g_app.cfg;
    job->silent = silent;
    job->scan_seq = InterlockedIncrement(&g_app.scan_seq);
    job->custom_copy = clone_game_entries(g_app.custom_games, g_app.custom_count);
    job->custom_copy_cnt = g_app.custom_count;
    spawn_worker_job(job, toast_msg);
}

static void start_simple_task(WorkerTask task, const char *busy_msg) {
    WorkerJob *job = (WorkerJob *)calloc(1, sizeof(WorkerJob));
    if (!job) return;
    job->task = task;
    job->cfg = g_app.cfg;
    job->sync_mode = g_app.cfg.sync_mode;
    spawn_worker_job(job, busy_msg);
}

static const char *active_cloud_label(const SvConfig *cfg) {
    if (!cfg) return "未启用";
    static const SvCloudProvider kAll[3] = {SV_CLOUD_WEBDAV, SV_CLOUD_ONEDRIVE, SV_CLOUD_GDRIVE};
    SvCloudProvider chosen = SV_CLOUD_NONE;
    if (cfg->active_cloud == SV_CLOUD_WEBDAV && cfg->webdav.enabled) chosen = SV_CLOUD_WEBDAV;
    else if (cfg->active_cloud == SV_CLOUD_ONEDRIVE && cfg->onedrive.enabled) chosen = SV_CLOUD_ONEDRIVE;
    else if (cfg->active_cloud == SV_CLOUD_GDRIVE && cfg->gdrive.enabled) chosen = SV_CLOUD_GDRIVE;
    else {
        for (int i = 0; i < 3; ++i) {
            if ((kAll[i] == SV_CLOUD_WEBDAV && cfg->webdav.enabled) ||
                (kAll[i] == SV_CLOUD_ONEDRIVE && cfg->onedrive.enabled) ||
                (kAll[i] == SV_CLOUD_GDRIVE && cfg->gdrive.enabled)) {
                chosen = kAll[i];
                break;
            }
        }
    }
    switch (chosen) {
        case SV_CLOUD_WEBDAV:   return "WebDAV";
        case SV_CLOUD_ONEDRIVE: return "OneDrive";
        case SV_CLOUD_GDRIVE:   return "Google Drive";
        default:                return "未启用";
    }
}

static void sync_active_cloud_fallback(SvConfig *cfg) {
    if (!cfg) return;
    if ((cfg->active_cloud == SV_CLOUD_WEBDAV && cfg->webdav.enabled) ||
        (cfg->active_cloud == SV_CLOUD_ONEDRIVE && cfg->onedrive.enabled) ||
        (cfg->active_cloud == SV_CLOUD_GDRIVE && cfg->gdrive.enabled)) {
        return;
    }
    if (cfg->webdav.enabled) cfg->active_cloud = SV_CLOUD_WEBDAV;
    else if (cfg->onedrive.enabled) cfg->active_cloud = SV_CLOUD_ONEDRIVE;
    else if (cfg->gdrive.enabled) cfg->active_cloud = SV_CLOUD_GDRIVE;
    else cfg->active_cloud = SV_CLOUD_NONE;
}

static void set_cloud_provider_enabled(SvCloudProvider p, bool on) {
    if (on) {
        g_app.cfg.active_cloud = p;
        if (p == SV_CLOUD_WEBDAV) g_app.cfg.webdav.enabled = true;
        else if (p == SV_CLOUD_ONEDRIVE) g_app.cfg.onedrive.enabled = true;
        else if (p == SV_CLOUD_GDRIVE) g_app.cfg.gdrive.enabled = true;
        if (!g_app.cfg.redundant_cloud_backup) {
            if (p != SV_CLOUD_WEBDAV) g_app.cfg.webdav.enabled = false;
            if (p != SV_CLOUD_ONEDRIVE) g_app.cfg.onedrive.enabled = false;
            if (p != SV_CLOUD_GDRIVE) g_app.cfg.gdrive.enabled = false;
        }
    } else {
        if (p == SV_CLOUD_WEBDAV) g_app.cfg.webdav.enabled = false;
        else if (p == SV_CLOUD_ONEDRIVE) g_app.cfg.onedrive.enabled = false;
        else if (p == SV_CLOUD_GDRIVE) g_app.cfg.gdrive.enabled = false;
        sync_active_cloud_fallback(&g_app.cfg);
    }
}

void ui_app_on_worker_done(WPARAM wParam, LPARAM lParam) {
    (void)wParam;
    WorkerResult *res = (WorkerResult *)lParam;
    InterlockedDecrement(&g_app.active_workers);
    if (!res) return;

    if ((res->task == WTASK_SCAN_FAST || res->task == WTASK_SCAN_DEEP) && res->has_new_launcher) {
        if (res->scan_seq < g_app.applied_scan_seq) {
            sv_launcher_free(&res->new_launcher);
            sv_detected_games_free(res->new_det, res->new_det_cnt);
            res->silent = true;
        } else {
            g_app.applied_scan_seq = res->scan_seq;
            sv_launcher_free(&g_app.launcher);
            g_app.launcher = res->new_launcher;
            sv_detected_games_free(g_app.detected, g_app.detected_count);
            g_app.detected = res->new_det;
            g_app.detected_count = res->new_det_cnt;
            reload_backups_and_sync_state_ex(false);
            rebuild_poster_cache();
            res->reload_backups = false;
        }
    } else if (res->task == WTASK_UPDATE_DB && res->has_new_db) {
        AcquireSRWLockExclusive(&g_app.db_lock);
        sv_gamedb_free(&g_app.db);
        g_app.db = res->new_db;
        ReleaseSRWLockExclusive(&g_app.db_lock);
        start_async_scan(false, false, nullptr);
    } else if ((res->task == WTASK_QUICK_OD || res->task == WTASK_AUTH_OD || res->task == WTASK_TEST_OD) && res->has_oauth) {
        g_app.cfg.onedrive = res->updated_oauth;
        if (g_app.cfg.onedrive.enabled) set_cloud_provider_enabled(SV_CLOUD_ONEDRIVE, true);
        sv_config_save(&g_app.cfg, nullptr);
        notify_agent_reload_async();
        sync_edits_from_state();
        refresh_local_cloud_detection();
    } else if ((res->task == WTASK_QUICK_GD || res->task == WTASK_AUTH_GD || res->task == WTASK_TEST_GD) && res->has_oauth) {
        g_app.cfg.gdrive = res->updated_oauth;
        if (g_app.cfg.gdrive.enabled) set_cloud_provider_enabled(SV_CLOUD_GDRIVE, true);
        sv_config_save(&g_app.cfg, nullptr);
        notify_agent_reload_async();
        sync_edits_from_state();
        refresh_local_cloud_detection();
    }

    if (res->updated_last_sched_unix > g_app.cfg.last_scheduled_run_unix) {
        g_app.cfg.last_scheduled_run_unix = res->updated_last_sched_unix;
        sv_config_save(&g_app.cfg, nullptr);
        notify_agent_reload_async();
    }
    if (is_progress_task(res->task)) {
        if (InterlockedDecrement(&g_app.prog_task_active) <= 0) {
            InterlockedExchange(&g_app.prog_task_active, 0);
            AcquireSRWLockExclusive(&g_app.prog_lock);
            if (res->ok) {
                if (g_app.prog_live.overall_games_total > 0) {
                    g_app.prog_live.overall_games_done = g_app.prog_live.overall_games_total;
                }
                if (g_app.prog_live.overall_items_total > 0) {
                    g_app.prog_live.overall_items_done = g_app.prog_live.overall_items_total;
                }
                if (g_app.prog_live.cur_total > 0) {
                    g_app.prog_live.cur_done = g_app.prog_live.cur_total;
                }
            }
            ReleaseSRWLockExclusive(&g_app.prog_lock);
            SetTimer(g_app.hwnd, TIMER_PROG_HIDE, 2600, nullptr);
        }
    }

    if (res->reload_custom_games) {
        sv_game_entries_free(g_app.custom_games, g_app.custom_count);
        g_app.custom_games = nullptr;
        g_app.custom_count = 0;
        sv_custom_games_load(nullptr, &g_app.custom_games, &g_app.custom_count);
        start_async_scan(false, true, nullptr);
    }
    if (res->reload_backups) {
        reload_backups_and_sync_state();
    }
    if (g_app.tab == TAB_LOGS) {
        reload_log_cache();
    }

    if (!res->silent && res->msg[0]) {
        show_toast(res->ok ? 1 : 2, res->msg);
    }
    free(res);
    InvalidateRect(g_app.hwnd, nullptr, FALSE);
}

// ======================================================================
// UI Drawing Primitives & Controls
// ======================================================================
static void add_hit(float x, float y, float w, float h, HitAction act, int idx, const char *sarg) {
    if (g_app.hit_count >= 1536) return;
    HitBox *hb = &g_app.hits[g_app.hit_count++];
    hb->x = x; hb->y = y; hb->w = w; hb->h = h;
    hb->act = act; hb->idx = idx;
    sv_strlcpy(hb->str_arg, sarg ? sarg : "", sizeof(hb->str_arg));
}

static void clip_hits_range(int start_idx, float rx, float ry, float rw, float rh) {
    int write = start_idx;
    for (int i = start_idx; i < g_app.hit_count; ++i) {
        HitBox hb = g_app.hits[i];
        float left = fmaxf(hb.x, rx);
        float top = fmaxf(hb.y, ry);
        float right = fminf(hb.x + hb.w, rx + rw);
        float bottom = fminf(hb.y + hb.h, ry + rh);
        if (right > left && bottom > top) {
            hb.x = left;
            hb.y = top;
            hb.w = right - left;
            hb.h = bottom - top;
            g_app.hits[write++] = hb;
        }
    }
    g_app.hit_count = write;
}

static bool is_hovered(float x, float y, float w, float h) {
    return g_app.mouse_x >= x && g_app.mouse_x <= x + w && g_app.mouse_y >= y && g_app.mouse_y <= y + h;
}

static void draw_button(const UiPalette *pal, float x, float y, float w, float h, const char *label,
                        bool accent, bool danger, HitAction act, int idx, const char *sarg) {
    bool hov = is_hovered(x, y, w, h);
    D2D1_COLOR_F bg = accent ? (hov ? pal->accent_hover : pal->accent) : (hov ? pal->ctrl_hover : pal->ctrl_bg);
    D2D1_COLOR_F fg = accent ? pal->accent_text : (danger ? pal->danger : pal->text_primary);
    if (danger && !accent && hov) bg = (D2D1_COLOR_F){ pal->danger.r, pal->danger.g, pal->danger.b, 0.14f };

    ui_fill_round_rect(&g_app.ren, x, y, w, h, 5.0f, bg);
    if (!accent) ui_draw_round_rect(&g_app.ren, x, y, w, h, 5.0f, pal->ctrl_border, 1.0f);
    ui_draw_text(&g_app.ren, g_app.ren.tf_body_bold, label, x + 4, y, w - 8, h, fg,
                 DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    add_hit(x, y, w, h, act, idx, sarg);
}

static void draw_toggle(const UiPalette *pal, float x, float y, bool on, HitAction act, int idx, const char *sarg) {
    float w = 40.0f, h = 20.0f;
    D2D1_COLOR_F bg = on ? pal->accent : pal->ctrl_bg;
    ui_fill_round_rect(&g_app.ren, x, y, w, h, 10.0f, bg);
    if (!on) ui_draw_round_rect(&g_app.ren, x, y, w, h, 10.0f, pal->ctrl_border, 1.2f);
    float knob_x = on ? (x + w - 10.0f) : (x + 10.0f);
    D2D1_COLOR_F knob = on ? pal->accent_text : pal->text_secondary;
    ui_fill_circle(&g_app.ren, knob_x, y + 10.0f, 6.0f, knob);
    add_hit(x, y, w, h, act, idx, sarg);
}

static void draw_badge(const UiPalette *pal, float x, float y, float w, float h, const char *text, D2D1_COLOR_F fg, D2D1_COLOR_F bg) {
    (void)pal;
    ui_fill_round_rect(&g_app.ren, x, y, w, h, 4.0f, bg);
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, text, x + 4, y, w - 8, h, fg,
                 DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
}

static void draw_concurrency_input(const UiPalette *pal, float x, float y, const char *label, float label_w,
                                   EditId edit_id, bool visible) {
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, label, x, y, label_w, 26.0f,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_textbox(pal, edit_id, x + label_w, y, 52.0f, 26.0f, "2", visible);
}

static void draw_dropdown(const UiPalette *pal, DropdownId dd_id, float x, float y, float w, float h,
                          const char *cur_label, const DropdownItem *items, int item_count,
                          int cur_val, bool visible) {
    if (!visible) {
        if (g_app.open_dd == dd_id) g_app.open_dd = DD_NONE;
        return;
    }

    const char *disp = cur_label;
    if (!disp || !disp[0]) {
        for (int i = 0; i < item_count; ++i) {
            if (items[i].value == cur_val) { disp = items[i].label; break; }
        }
        if (!disp && item_count > 0) disp = items[0].label;
    }

    bool is_open = (g_app.open_dd == dd_id);
    bool hov = (g_app.open_dd == DD_NONE) && is_hovered(x, y, w, h);
    D2D1_COLOR_F bg = is_open ? pal->card_hover : (hov ? pal->ctrl_hover : pal->ctrl_bg);
    D2D1_COLOR_F brd = is_open ? pal->accent : pal->ctrl_border;

    ui_fill_round_rect(&g_app.ren, x, y, w, h, 5.0f, bg);
    ui_draw_round_rect(&g_app.ren, x, y, w, h, 5.0f, brd, is_open ? 1.2f : 1.0f);
    ui_draw_text(&g_app.ren, g_app.ren.tf_body_bold, disp ? disp : "",
                 x + 10.0f, y, w - 28.0f, h,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    // Crisp vector chevron ('v' when closed, '^' when open)
    float cx = x + w - 13.0f;
    float cy = y + h * 0.5f;
    D2D1_COLOR_F chev_col = is_open ? pal->accent : pal->text_secondary;
    if (is_open) {
        ui_draw_line(&g_app.ren, cx - 4.0f, cy + 2.0f, cx, cy - 2.5f, chev_col, 1.5f);
        ui_draw_line(&g_app.ren, cx, cy - 2.5f, cx + 4.0f, cy + 2.0f, chev_col, 1.5f);
    } else {
        ui_draw_line(&g_app.ren, cx - 4.0f, cy - 2.0f, cx, cy + 2.5f, chev_col, 1.5f);
        ui_draw_line(&g_app.ren, cx, cy + 2.5f, cx + 4.0f, cy - 2.0f, chev_col, 1.5f);
    }

    add_hit(x, y, w, h, ACT_TOGGLE_DROPDOWN, (int)dd_id, nullptr);

    if (is_open) {
        g_app.open_dd_seen = true;
        g_app.open_dd_x = x;
        g_app.open_dd_y = y;
        g_app.open_dd_w = w;
        g_app.open_dd_h = h;
        int n = item_count < 12 ? item_count : 12;
        g_app.open_dd_count = n;
        for (int i = 0; i < n; ++i) g_app.open_dd_items[i] = items[i];
        g_app.open_dd_cur_val = cur_val;
    }
}

static void draw_dropdown_overlay(const UiPalette *pal) {
    if (g_app.open_dd == DD_NONE || g_app.open_dd_count <= 0) return;

    float item_h = 30.0f;
    float pad = 4.0f;
    float pop_w = fmaxf(g_app.open_dd_w, 136.0f);
    float pop_h = pad * 2.0f + (float)g_app.open_dd_count * item_h;

    float pop_x = g_app.open_dd_x;
    if (pop_x + pop_w > g_app.win_w - 12.0f) pop_x = g_app.win_w - 12.0f - pop_w;
    if (pop_x < 12.0f) pop_x = 12.0f;

    float pop_y = g_app.open_dd_y + g_app.open_dd_h + 4.0f;
    if (pop_y + pop_h > g_app.win_h - 12.0f) {
        float above_y = g_app.open_dd_y - pop_h - 4.0f;
        if (above_y >= 42.0f) pop_y = above_y;
        else pop_y = g_app.win_h - 12.0f - pop_h;
    }

    // Full-window dismiss layer pushed first so item hits sit above it
    add_hit(0.0f, 0.0f, g_app.win_w, g_app.win_h, ACT_CLOSE_DROPDOWN, 0, nullptr);

    D2D1_COLOR_F sh_col = { 0.0f, 0.0f, 0.0f, pal->is_dark ? 0.42f : 0.16f };
    ui_fill_round_rect(&g_app.ren, pop_x + 2.0f, pop_y + 3.0f, pop_w, pop_h, 7.0f, sh_col);

    D2D1_COLOR_F pop_bg = pal->is_dark
                              ? (D2D1_COLOR_F){ 0.15f, 0.16f, 0.19f, 0.99f }
                              : (D2D1_COLOR_F){ 0.99f, 0.99f, 1.00f, 0.99f };
    ui_fill_round_rect(&g_app.ren, pop_x, pop_y, pop_w, pop_h, 7.0f, pop_bg);
    ui_draw_round_rect(&g_app.ren, pop_x, pop_y, pop_w, pop_h, 7.0f, pal->ctrl_border, 1.0f);

    for (int i = 0; i < g_app.open_dd_count; ++i) {
        float ix = pop_x + pad;
        float iy = pop_y + pad + (float)i * item_h;
        float iw = pop_w - pad * 2.0f;
        bool selected = (g_app.open_dd_items[i].value == g_app.open_dd_cur_val);
        bool hov = is_hovered(ix, iy, iw, item_h);

        if (hov || selected) {
            ui_fill_round_rect(&g_app.ren, ix, iy, iw, item_h, 5.0f,
                               hov ? pal->ctrl_hover : pal->nav_active);
        }
        if (selected) {
            ui_fill_round_rect(&g_app.ren, ix + 3.0f, iy + 7.0f, 3.0f, item_h - 14.0f, 1.5f, pal->accent);
        }
        ui_draw_text(&g_app.ren, selected ? g_app.ren.tf_body_bold : g_app.ren.tf_body,
                     g_app.open_dd_items[i].label ? g_app.open_dd_items[i].label : "",
                     ix + 12.0f, iy, iw - 18.0f, item_h,
                     selected ? pal->text_primary : pal->text_secondary,
                     DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        add_hit(ix, iy, iw, item_h, ACT_SELECT_DROPDOWN, g_app.open_dd_items[i].value, nullptr);
    }
}

static void draw_platform_badge(const UiPalette *pal, float x, float y, float w, float h, const char *plat, bool on_poster) {
    const char *label = (plat && plat[0]) ? plat : "PC";
    D2D1_COLOR_F bg = on_poster ? (D2D1_COLOR_F){0.08f, 0.10f, 0.14f, 0.78f} : pal->badge_bg;
    D2D1_COLOR_F fg = on_poster ? (D2D1_COLOR_F){1.0f, 1.0f, 1.0f, 0.96f} : pal->accent;
    if (sv_strcasecmp(label, "Steam") == 0) {
        bg = on_poster ? (D2D1_COLOR_F){0.09f, 0.34f, 0.56f, 0.88f} : (D2D1_COLOR_F){0.11f, 0.50f, 0.77f, 0.16f};
        if (!on_poster) fg = (D2D1_COLOR_F){0.26f, 0.67f, 0.95f, 1.0f};
    } else if (sv_strcasecmp(label, "Epic") == 0) {
        bg = on_poster ? (D2D1_COLOR_F){0.17f, 0.19f, 0.24f, 0.88f} : (D2D1_COLOR_F){0.42f, 0.45f, 0.52f, 0.18f};
        if (!on_poster) fg = pal->text_primary;
    } else if (sv_strcasecmp(label, "EA") == 0) {
        bg = on_poster ? (D2D1_COLOR_F){0.74f, 0.17f, 0.17f, 0.88f} : (D2D1_COLOR_F){0.82f, 0.22f, 0.22f, 0.16f};
        if (!on_poster) fg = (D2D1_COLOR_F){0.92f, 0.35f, 0.35f, 1.0f};
    } else if (sv_strcasecmp(label, "Ubisoft") == 0) {
        bg = on_poster ? (D2D1_COLOR_F){0.24f, 0.30f, 0.72f, 0.88f} : (D2D1_COLOR_F){0.30f, 0.38f, 0.85f, 0.16f};
        if (!on_poster) fg = (D2D1_COLOR_F){0.48f, 0.56f, 0.98f, 1.0f};
    } else if (sv_strcasecmp(label, "Rockstar") == 0) {
        bg = on_poster ? (D2D1_COLOR_F){0.70f, 0.46f, 0.06f, 0.90f} : (D2D1_COLOR_F){0.85f, 0.58f, 0.10f, 0.18f};
        if (!on_poster) fg = (D2D1_COLOR_F){0.95f, 0.68f, 0.16f, 1.0f};
    } else if (sv_strcasecmp(label, "Xbox") == 0) {
        bg = on_poster ? (D2D1_COLOR_F){0.06f, 0.49f, 0.06f, 0.88f} : (D2D1_COLOR_F){0.08f, 0.58f, 0.08f, 0.16f};
        if (!on_poster) fg = (D2D1_COLOR_F){0.24f, 0.78f, 0.24f, 1.0f};
    } else if (sv_strcasecmp(label, "GOG") == 0) {
        bg = on_poster ? (D2D1_COLOR_F){0.46f, 0.20f, 0.62f, 0.88f} : (D2D1_COLOR_F){0.56f, 0.28f, 0.74f, 0.16f};
        if (!on_poster) fg = (D2D1_COLOR_F){0.74f, 0.48f, 0.92f, 1.0f};
    } else if (sv_strcasecmp(label, "Custom") == 0) {
        bg = on_poster ? (D2D1_COLOR_F){0.05f, 0.48f, 0.44f, 0.88f} : (D2D1_COLOR_F){0.08f, 0.58f, 0.54f, 0.16f};
        if (!on_poster) fg = (D2D1_COLOR_F){0.22f, 0.80f, 0.74f, 1.0f};
    }
    draw_badge(pal, x, y, w, h, label, fg, bg);
}

static void draw_stylized_poster_fallback(const PosterSlot *ps, const char *title,
                                          float x, float y, float w, float h, float rad) {
    static const struct { D2D1_COLOR_F top; D2D1_COLOR_F bot; } palettes[6] = {
        {{0.14f, 0.24f, 0.44f, 1.0f}, {0.06f, 0.09f, 0.17f, 1.0f}},
        {{0.28f, 0.16f, 0.39f, 1.0f}, {0.09f, 0.06f, 0.15f, 1.0f}},
        {{0.11f, 0.30f, 0.29f, 1.0f}, {0.05f, 0.11f, 0.12f, 1.0f}},
        {{0.36f, 0.18f, 0.20f, 1.0f}, {0.13f, 0.07f, 0.09f, 1.0f}},
        {{0.24f, 0.24f, 0.32f, 1.0f}, {0.09f, 0.09f, 0.13f, 1.0f}},
        {{0.13f, 0.28f, 0.38f, 1.0f}, {0.06f, 0.11f, 0.16f, 1.0f}},
    };
    uint32_t idx = (ps ? ps->hash_color : 0u) % 6u;
    ui_fill_gradient_round_rect(&g_app.ren, x, y, w, h, rad, palettes[idx].top, palettes[idx].bot);

    D2D1_COLOR_F glow = {1.0f, 1.0f, 1.0f, 0.06f};
    ui_fill_circle(&g_app.ren, x + w * 0.5f, y + h * 0.42f, w * 0.30f, glow);

    if (ps && ps->has_icon && ps->icon_bmp.bmp) {
        float ico_sz = w < 64.0f ? w * 0.72f : 64.0f;
        ui_draw_bitmap_round(&g_app.ren, &ps->icon_bmp,
                             x + (w - ico_sz) * 0.5f, y + (w < 64.0f ? (h - ico_sz) * 0.5f : h * 0.38f - ico_sz * 0.5f),
                             ico_sz, ico_sz, 10.0f, 0.96f, false);
    } else {
        float gsz = w < 64.0f ? 20.0f : 40.0f;
        ui_draw_icon(&g_app.ren, 0xE7FC, x + (w - gsz) * 0.5f, y + (w < 64.0f ? (h - gsz) * 0.5f : h * 0.36f - 20.0f),
                     gsz, gsz, (D2D1_COLOR_F){1.0f, 1.0f, 1.0f, 0.78f});
    }

    if (w >= 80.0f) {
        ui_draw_text(&g_app.ren, g_app.ren.tf_heading, title, x + 12.0f, y + h * 0.58f, w - 24.0f, 46.0f,
                     (D2D1_COLOR_F){1.0f, 1.0f, 1.0f, 0.90f},
                     DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    }
}

static void draw_poster_artwork(const PosterSlot *ps, const char *title,
                                float x, float y, float w, float h, float rad) {
    if (ps && ps->has_poster && ps->poster_bmp.bmp) {
        bool wide_in_tall = (ps->poster_bmp.w > ps->poster_bmp.h * 1.35f) && (h > w * 1.05f);
        if (wide_in_tall) {
            float pad_x = w < 64.0f ? 2.0f : 4.0f;
            ui_fill_round_rect(&g_app.ren, x, y, w, h, rad, (D2D1_COLOR_F){0.08f, 0.09f, 0.12f, 1.0f});
            ui_draw_bitmap_round(&g_app.ren, &ps->poster_bmp, x, y, w, h, rad, 0.25f, true);
            ui_draw_bitmap_round(&g_app.ren, &ps->poster_bmp, x + pad_x, y, w - pad_x * 2.0f, h, rad, 1.0f, false);
        } else {
            ui_draw_bitmap_round(&g_app.ren, &ps->poster_bmp, x, y, w, h, rad, 1.0f, true);
        }
        if (w >= 80.0f) {
            ui_fill_gradient_round_rect(&g_app.ren, x, y + h * 0.58f, w, h * 0.42f, rad,
                                        (D2D1_COLOR_F){0.0f, 0.0f, 0.0f, 0.0f},
                                        (D2D1_COLOR_F){0.0f, 0.0f, 0.0f, 0.52f});
        }
    } else {
        draw_stylized_poster_fallback(ps, title, x, y, w, h, rad);
    }
}

// ======================================================================
// 5 Pages Rendering
// ======================================================================
static bool is_game_active_in_list(const char *active_list, const char *disp_name) {
    if (!active_list || !active_list[0] || !disp_name || !disp_name[0]) return false;
    size_t dlen = strlen(disp_name);
    const char *p = active_list;
    while (*p) {
        while (*p == ' ' || *p == ',') ++p;
        if (!*p) break;
        const char *comma = strchr(p, ',');
        size_t tlen = comma ? (size_t)(comma - p) : strlen(p);
        while (tlen > 0 && p[tlen - 1] == ' ') --tlen;
        if (tlen == dlen && sv_strncasecmp(p, disp_name, dlen) == 0) return true;
        if (!comma) break;
        p = comma + 1;
    }
    return false;
}

static void draw_tab_backup(const UiPalette *pal, float cx, float cy, float cw, float ch) {
    ui_draw_text(&g_app.ren, g_app.ren.tf_title, "游戏存档备份", cx, cy, 200, 32,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    float rx = cx + cw;
    char stat[128];
    snprintf(stat, sizeof(stat), "已收录 %zu 款 · 检测到 %zu 款有存档", g_app.db.count, g_app.detected_count);
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, stat, cx + 152, cy + 3, cw - 326, 28,
                 pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, "视图：", rx - 152, cy + 2, 44, 28,
                 pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    static const DropdownItem kViewItems[] = {
        {"海报视图", SV_VIEW_GRID},
        {"列表视图", SV_VIEW_LIST},
    };
    draw_dropdown(pal, DD_VIEW_MODE, rx - 106, cy + 2, 106, 28, nullptr,
                  kViewItems, (int)(sizeof(kViewItems) / sizeof(kViewItems[0])),
                  (int)g_app.cfg.view_mode, true);

    float ty = cy + 42.0f;
    float search_w = fminf(280.0f, cw - 346.0f);
    draw_textbox(pal, EDIT_SEARCH, cx, ty, search_w, 32, "搜索游戏名称...", true);
    float bx = cx + search_w + 10.0f;
    draw_button(pal, bx, ty, 96, 32, "扫描刷新", false, false, ACT_SCAN_FAST, 0, nullptr);
    draw_button(pal, bx + 104, ty, 102, 32, "更新游戏库", false, false, ACT_UPDATE_DB, 0, nullptr);
    draw_button(pal, rx - 116, ty, 116, 32, "一键全部备份", true, false, ACT_BACKUP_ALL, 0, nullptr);

    float path_y = ty + 42;
    ui_draw_text(&g_app.ren, g_app.ren.tf_body, "本机备份位置：", cx, path_y, 108, 32,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    float path_x = cx + 110, path_w = cw - 324;
    draw_textbox(pal, EDIT_BACKUP_DIR, path_x, path_y, path_w, 32, "输入或选择本机备份存储文件夹...", true);
    draw_button(pal, rx - 204, path_y, 98, 32, "选择文件夹", false, false, ACT_BROWSE_BACKUP_DIR, 0, nullptr);
    draw_button(pal, rx - 98, path_y, 98, 32, "打开备份夹", false, false, ACT_OPEN_GLOBAL_BACKUP_DIR, 0, nullptr);

    float filter_y = path_y + 42.0f;
    ui_draw_text(&g_app.ren, g_app.ren.tf_body, "排序方式：", cx, filter_y, 76, 28,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    static const DropdownItem kSortItems[] = {
        {"名称 A → Z", SV_SORT_NAME_ASC},
        {"名称 Z → A", SV_SORT_NAME_DESC},
        {"存档时间 (最新优先)", SV_SORT_SAVE_TIME},
        {"存档时间 (最早优先)", SV_SORT_SAVE_TIME_ASC},
        {"备份时间 (最新优先)", SV_SORT_BACKUP_TIME},
        {"备份时间 (最早优先)", SV_SORT_BACKUP_TIME_ASC},
        {"存档大小 (从大到小)", SV_SORT_SIZE_DESC},
        {"存档大小 (从小到大)", SV_SORT_SIZE_ASC},
    };
    draw_dropdown(pal, DD_SORT_MODE, cx + 78, filter_y, 178, 28, nullptr,
                  kSortItems, (int)(sizeof(kSortItems) / sizeof(kSortItems[0])),
                  (int)g_app.cfg.sort_mode, true);

    ui_draw_text(&g_app.ren, g_app.ren.tf_body, "平台筛选：", cx + 276, filter_y, 76, 28,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    static const DropdownItem kPlatItems[] = {
        {"全部平台", 0}, {"Steam", 1}, {"Epic", 2}, {"EA", 3},
        {"Ubisoft", 4}, {"Rockstar", 5}, {"Xbox", 6}, {"其他", 7},
    };
    draw_dropdown(pal, DD_PLATFORM_FILTER, cx + 354, filter_y, 148, 28, nullptr,
                  kPlatItems, (int)(sizeof(kPlatItems) / sizeof(kPlatItems[0])),
                  g_app.platform_filter, true);

    float list_y = filter_y + 38.0f;
    float list_h = ch - (list_y - cy);
    g_app.backup_viewport_h = list_h;
    g_app.tab_viewport_h[TAB_BACKUP] = list_h;
    int list_hit_start = g_app.hit_count;
    ui_push_clip(&g_app.ren, cx, list_y, cw, list_h);

    int shown = 0;
    size_t count = g_app.display_order_count;

    if (g_app.cfg.view_mode == SV_VIEW_LIST) {
        // List View Mode
        float row_h = 66.0f;
        float row_gap = 8.0f;
        float row_w = cw - 10.0f;

        for (size_t k = 0; k < count; ++k) {
            size_t i = g_app.display_order[k];
            const SvDetectedGame *dg = &g_app.detected[i];
            const char *disp_name = dg->entry.zh_cn[0] ? dg->entry.zh_cn : dg->entry.title;
            if (!platform_matches_filter(dg->entry.platform, g_app.platform_filter)) continue;
            if (g_app.search_query[0] &&
                !sv_strcasestr(disp_name, g_app.search_query) &&
                !sv_strcasestr(dg->entry.title, g_app.search_query)) {
                continue;
            }

            float y = list_y + 4.0f + (float)shown * (row_h + row_gap) - g_app.scroll_y[TAB_BACKUP];
            ++shown;
            if (y + row_h < list_y || y > list_y + list_h) continue;

            bool hov = is_hovered(cx, y, row_w, row_h);
            ui_fill_round_rect(&g_app.ren, cx, y, row_w, row_h, 8.0f, hov ? pal->card_hover : pal->card_bg);
            ui_draw_round_rect(&g_app.ren, cx, y, row_w, row_h, 8.0f, hov ? pal->accent : pal->card_border, hov ? 1.2f : 1.0f);

            const PosterSlot *ps = find_poster_slot_by_id(dg->entry.id);
            draw_poster_artwork(ps, disp_name, cx + 10, y + 7, 38, 52, 5.0f);

            float info_x = cx + 60.0f;
            float right_btns_w = 292.0f;
            float info_w = row_w - 60.0f - right_btns_w - 12.0f;

            ui_draw_text(&g_app.ren, g_app.ren.tf_body_bold, disp_name, info_x, y + 10, info_w - 72, 22,
                         pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

            draw_platform_badge(pal, info_x + info_w - 66, y + 11, 62, 20, dg->entry.platform, false);

            bool is_running = g_app.agent_status.connected &&
                              is_game_active_in_list(g_app.agent_status.active_list, disp_name);
            if (is_running) {
                draw_badge(pal, info_x + info_w - 126, y + 11, 54, 20, "运行中",
                           (D2D1_COLOR_F){1,1,1,1}, (D2D1_COLOR_F){0.12f, 0.62f, 0.28f, 0.90f});
            }

            char sz_str[32], mt_str[32], bak_disp[32], sub[160];
            sv_format_size(dg->save_size, sz_str, sizeof(sz_str));
            sv_format_time_ms(dg->latest_mtime_ms, mt_str, sizeof(mt_str));
            sv_format_version_display(dg->latest_backup_str, bak_disp, sizeof(bak_disp));
            snprintf(sub, sizeof(sub), "存档: %s · 更新于 %s   |   最新备份: %s",
                     sz_str, mt_str, bak_disp[0] ? bak_disp : "暂无");
            ui_draw_text(&g_app.ren, g_app.ren.tf_caption, sub, info_x, y + 36, info_w, 20,
                         pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

            float act_x = cx + row_w - right_btns_w;
            // Open folder icon button
            bool fhov = is_hovered(act_x, y + 18, 30, 30);
            ui_fill_round_rect(&g_app.ren, act_x, y + 18, 30, 30, 5.0f, fhov ? pal->ctrl_hover : pal->ctrl_bg);
            ui_draw_round_rect(&g_app.ren, act_x, y + 18, 30, 30, 5.0f, pal->ctrl_border, 1.0f);
            ui_draw_icon(&g_app.ren, 0xE8B7, act_x, y + 18, 30, 30, pal->text_primary);
            add_hit(act_x, y + 18, 30, 30, ACT_OPEN_SAVE_DIR, (int)i, nullptr);

            draw_button(pal, act_x + 36, y + 18, 70, 30, "导出.zip", false, false, ACT_EXPORT_LIVE_GAME_ZIP, (int)i, nullptr);
            draw_button(pal, act_x + 112, y + 18, 92, 30, "立即备份", true, false, ACT_BACKUP_ONE, (int)i, nullptr);
            draw_button(pal, act_x + 210, y + 18, 70, 30, "还原", false, false, ACT_JUMP_RESTORE_GAME, (int)i, dg->entry.id);
        }
        g_app.content_h[TAB_BACKUP] = (float)shown * (row_h + row_gap) + 24.0f;
    } else {
        // Poster Grid View Mode
        float avail_w = cw - 12.0f;
        float gap_x = 16.0f;
        float gap_y = 18.0f;
        int cols = (int)floorf((avail_w + gap_x) / (196.0f + gap_x));
        if (cols < 2) cols = 2;
        if (cols > 6) cols = 6;
        float card_w = (avail_w - gap_x * (float)(cols - 1)) / (float)cols;
        float poster_pad = 8.0f;
        float inner_w = card_w - poster_pad * 2.0f;
        float poster_h = floorf(inner_w * 1.36f);
        float text_area_h = 104.0f;
        float card_h = poster_pad + poster_h + text_area_h;

        for (size_t k = 0; k < count; ++k) {
            size_t i = g_app.display_order[k];
            const SvDetectedGame *dg = &g_app.detected[i];
            const char *disp_name = dg->entry.zh_cn[0] ? dg->entry.zh_cn : dg->entry.title;
            if (!platform_matches_filter(dg->entry.platform, g_app.platform_filter)) continue;
            if (g_app.search_query[0] &&
                !sv_strcasestr(disp_name, g_app.search_query) &&
                !sv_strcasestr(dg->entry.title, g_app.search_query)) {
                continue;
            }

            int col = shown % cols;
            int row = shown / cols;
            ++shown;

            float x = cx + (float)col * (card_w + gap_x);
            float y = list_y + 4.0f + (float)row * (card_h + gap_y) - g_app.scroll_y[TAB_BACKUP];
            if (y + card_h < list_y || y > list_y + list_h) continue;

            bool hov = is_hovered(x, y, card_w, card_h);
            ui_fill_round_rect(&g_app.ren, x, y, card_w, card_h, 10.0f, hov ? pal->card_hover : pal->card_bg);
            ui_draw_round_rect(&g_app.ren, x, y, card_w, card_h, 10.0f,
                               hov ? pal->accent : pal->card_border, hov ? 1.4f : 1.0f);

            float px = x + poster_pad;
            float py = y + poster_pad;
            const PosterSlot *ps = find_poster_slot_by_id(dg->entry.id);
            draw_poster_artwork(ps, disp_name, px, py, inner_w, poster_h, 7.0f);
            ui_draw_round_rect(&g_app.ren, px, py, inner_w, poster_h, 7.0f,
                               (D2D1_COLOR_F){1.0f, 1.0f, 1.0f, 0.10f}, 1.0f);

            // Top-left platform badge
            draw_platform_badge(pal, px + 8, py + 8, 62, 20, dg->entry.platform, true);

            // Top-right: show "运行中" ONLY when actively running (only active running badge)
            bool is_running = g_app.agent_status.connected &&
                              is_game_active_in_list(g_app.agent_status.active_list, disp_name);
            if (is_running) {
                draw_badge(pal, px + inner_w - 64, py + 8, 56, 20, "运行中",
                           (D2D1_COLOR_F){1.0f, 1.0f, 1.0f, 1.0f},
                           (D2D1_COLOR_F){0.12f, 0.62f, 0.28f, 0.90f});
            }

            // Bottom-right quick folder button on poster
            float fbx = px + inner_w - 32, fby = py + poster_h - 32;
            bool fhov = is_hovered(fbx, fby, 24, 24);
            ui_fill_round_rect(&g_app.ren, fbx, fby, 24, 24, 6.0f,
                               fhov ? (D2D1_COLOR_F){0.12f, 0.14f, 0.18f, 0.90f} : (D2D1_COLOR_F){0.08f, 0.09f, 0.12f, 0.65f});
            ui_draw_icon(&g_app.ren, 0xE8B7, fbx, fby, 24, 24, (D2D1_COLOR_F){1.0f, 1.0f, 1.0f, 0.92f});
            add_hit(fbx, fby, 24, 24, ACT_OPEN_SAVE_DIR, (int)i, nullptr);

            // Text Below Poster
            float tx = x + 10.0f;
            float tw = card_w - 20.0f;
            float ty0 = py + poster_h + 8.0f;

            ui_draw_text(&g_app.ren, g_app.ren.tf_body_bold, disp_name, tx, ty0, tw, 22,
                         pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

            char sz_str[32], mt_str[32], bak_disp[32], line1[96], line2[96];
            sv_format_size(dg->save_size, sz_str, sizeof(sz_str));
            sv_format_time_ms(dg->latest_mtime_ms, mt_str, sizeof(mt_str));
            snprintf(line1, sizeof(line1), "%s · %s", sz_str, mt_str);
            ui_draw_text(&g_app.ren, g_app.ren.tf_caption, line1, tx, ty0 + 22, tw, 18,
                         pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

            sv_format_version_display(dg->latest_backup_str, bak_disp, sizeof(bak_disp));
            snprintf(line2, sizeof(line2), "备份: %s", bak_disp[0] ? bak_disp : "暂无");
            ui_draw_text(&g_app.ren, g_app.ren.tf_caption, line2, tx, ty0 + 40, tw, 18,
                         bak_disp[0] ? pal->accent : pal->text_tertiary,
                         DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

            float by = ty0 + 62.0f;
            float export_w = 46.0f;
            float sec_w = 46.0f;
            float pri_w = tw - export_w - sec_w - 8.0f;
            draw_button(pal, tx, by, pri_w, 28, "立即备份", true, false, ACT_BACKUP_ONE, (int)i, nullptr);
            draw_button(pal, tx + pri_w + 4.0f, by, export_w, 28, "导出", false, false, ACT_EXPORT_LIVE_GAME_ZIP, (int)i, nullptr);
            draw_button(pal, tx + pri_w + export_w + 8.0f, by, sec_w, 28, "还原", false, false,
                        ACT_JUMP_RESTORE_GAME, (int)i, dg->entry.id);
        }
        int rows = (shown + cols - 1) / cols;
        g_app.content_h[TAB_BACKUP] = (float)rows * (card_h + gap_y) + 24.0f;
    }

    if (shown == 0) {
        const char *empty_msg = (InterlockedCompareExchange(&g_app.active_workers, 0, 0) > 0 && g_app.detected_count == 0)
                                    ? "正在扫描本机游戏存档，请稍候..."
                                    : "未检测到匹配游戏存档。可点击「全库深度扫描」或在「自定义与导出」中手动添加游戏路径。";
        ui_draw_text(&g_app.ren, g_app.ren.tf_body, empty_msg,
                     cx, list_y + 40, cw, 40, pal->text_secondary,
                     DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    ui_pop_clip(&g_app.ren);
    // Keep partially scrolled cards from intercepting the fixed toolbar.
    clip_hits_range(list_hit_start, cx, list_y, cw, list_h);
}

static void draw_tab_restore(const UiPalette *pal, float cx, float cy, float cw, float ch) {
    ui_draw_text(&g_app.ren, g_app.ren.tf_title, "备份时间线与还原", cx, cy, 300, 32,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    float top_y = cy + 44.0f;
    float left_w = 274.0f;
    float right_x = cx + left_w + 16.0f;
    float right_w = cw - left_w - 16.0f;
    float body_h = ch - 44.0f;

    ui_fill_round_rect(&g_app.ren, cx, top_y, left_w, body_h, 8.0f, pal->card_bg);
    ui_draw_round_rect(&g_app.ren, cx, top_y, left_w, body_h, 8.0f, pal->card_border, 1.0f);

    if (g_app.backup_group_count == 0) {
        ui_draw_text(&g_app.ren, g_app.ren.tf_body, "暂无本地备份记录", cx + 12, top_y + 30, left_w - 24, 30,
                     pal->text_secondary, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        return;
    }

    int left_hit_start = g_app.hit_count;
    ui_push_clip(&g_app.ren, cx + 2, top_y + 4, left_w - 4, body_h - 8);
    float gy = top_y + 8.0f - g_app.scroll_restore_left;
    for (size_t i = 0; i < g_app.backup_group_count; ++i) {
        const SvBackupGameGroup *g = &g_app.backups[i];
        if (gy + 54 >= top_y && gy <= top_y + body_h) {
            bool sel = ((int)i == g_app.selected_restore_group);
            bool hov = is_hovered(cx + 6, gy, left_w - 12, 54);
            if (sel || hov) {
                ui_fill_round_rect(&g_app.ren, cx + 6, gy, left_w - 12, 54, 6.0f, sel ? pal->nav_active : pal->nav_hover);
            }
            if (sel) {
                ui_fill_round_rect(&g_app.ren, cx + 8, gy + 13, 3.0f, 28, 1.5f, pal->accent);
            }

            const PosterSlot *ps = find_poster_slot_by_id(g->game_id);
            draw_poster_artwork(ps, g->game_title, cx + 16, gy + 5, 32, 44, 4.0f);

            ui_draw_text(&g_app.ren, g_app.ren.tf_body_bold, g->game_title, cx + 56, gy + 7, left_w - 68, 20,
                         pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            char meta[64], sz[32];
            sv_format_size(g->total_size, sz, sizeof(sz));
            snprintf(meta, sizeof(meta), "%zu 个版本 · %s", g->version_count, sz);
            ui_draw_text(&g_app.ren, g_app.ren.tf_caption, meta, cx + 56, gy + 29, left_w - 68, 18,
                         pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            add_hit(cx + 6, gy, left_w - 12, 54, ACT_SELECT_RESTORE_GAME, (int)i, nullptr);
        }
        gy += 58.0f;
    }
    ui_pop_clip(&g_app.ren);
    clip_hits_range(left_hit_start, cx + 2, top_y + 4, left_w - 4, body_h - 8);

    if (g_app.selected_restore_group >= 0 && g_app.selected_restore_group < (int)g_app.backup_group_count) {
        const SvBackupGameGroup *g = &g_app.backups[g_app.selected_restore_group];
        ui_draw_text(&g_app.ren, g_app.ren.tf_heading, g->game_title, right_x, top_y, right_w - 376, 28,
                     pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

        draw_button(pal, right_x + right_w - 368, top_y, 104, 28, "导出游戏 .zip", false, false, ACT_EXPORT_GAME_BACKUPS_ZIP, g_app.selected_restore_group, g->game_id);
        draw_button(pal, right_x + right_w - 258, top_y, 126, 28, "还原选中版本", true, false, ACT_RESTORE_SELECTED, 0, nullptr);
        draw_button(pal, right_x + right_w - 124, top_y, 124, 28, "同步此游戏到云", false, false, ACT_SYNC_ONE_GAME, 0, g->game_id);

        int ver_hit_start = g_app.hit_count;
        g_app.tab_viewport_h[TAB_RESTORE] = body_h - 38.0f;
        ui_push_clip(&g_app.ren, right_x, top_y + 38, right_w, body_h - 38);

        float vy = top_y + 40.0f - g_app.scroll_y[TAB_RESTORE];
        for (size_t j = 0; j < g->version_count; ++j) {
            const SvBackupVersion *v = &g->versions[j];
            if (vy + 76 >= top_y + 38 && vy <= top_y + body_h) {
                bool vsel = ((int)j == g_app.selected_restore_version);
                bool vhov = is_hovered(right_x, vy, right_w - 8, 70);
                ui_fill_round_rect(&g_app.ren, right_x, vy, right_w - 8, 70, 7.0f,
                                   vsel ? pal->nav_active : (vhov ? pal->card_hover : pal->card_bg));
                ui_draw_round_rect(&g_app.ren, right_x, vy, right_w - 8, 70, 7.0f,
                                   vsel ? pal->accent : pal->card_border, vsel ? 1.5f : 1.0f);
                add_hit(right_x, vy, right_w - 372, 70, ACT_SELECT_RESTORE_VER, (int)j, nullptr);

                char disp_time[32];
                sv_format_version_display(v->version_id, disp_time, sizeof(disp_time));
                ui_draw_text(&g_app.ren, g_app.ren.tf_body_bold, disp_time, right_x + 14, vy + 10, 190, 22,
                             pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                if (v->is_permanent) {
                    draw_badge(pal, right_x + 206, vy + 11, 68, 20, "永久保留", pal->warning,
                               (D2D1_COLOR_F){ pal->warning.r, pal->warning.g, pal->warning.b, 0.16f });
                } else if (vsel) {
                    draw_badge(pal, right_x + 206, vy + 11, 56, 20, "已选中", pal->accent, pal->badge_bg);
                }

                char sz[32], desc[256];
                sv_format_size(v->size_bytes, sz, sizeof(sz));
                const char *tpl0 = (v->path_count > 0 && v->paths) ? v->paths[0].template_str : "";
                snprintf(desc, sizeof(desc), "大小: %s  ·  %zu 组路径  ·  %.160s", sz, v->path_count, tpl0);
                ui_draw_text(&g_app.ren, g_app.ren.tf_caption, desc, right_x + 14, vy + 36, right_w - 384, 20,
                             pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

                float bx = right_x + right_w - 362;
                draw_button(pal, bx, vy + 20, 66, 30, v->is_permanent ? "取消固定" : "永久固定",
                            false, false, ACT_PIN_VERSION, (int)j, nullptr);
                draw_button(pal, bx + 72, vy + 20, 64, 30, "打开目录", false, false, ACT_OPEN_BACKUP_DIR, (int)j, nullptr);
                draw_button(pal, bx + 142, vy + 20, 64, 30, "导出ZIP", false, false, ACT_EXPORT_VERSION_ZIP, (int)j, nullptr);
                draw_button(pal, bx + 212, vy + 20, 82, 30, "还原此存档", true, false, ACT_RESTORE_VERSION, (int)j, nullptr);
                draw_button(pal, bx + 300, vy + 20, 52, 30, "删除", false, true, ACT_DEL_VERSION, (int)j, nullptr);
            }
            vy += 78.0f;
        }
        ui_pop_clip(&g_app.ren);
        clip_hits_range(ver_hit_start, right_x, top_y + 38, right_w, body_h - 38);
        g_app.content_h[TAB_RESTORE] = g->version_count * 78.0f + 20.0f;
    }
}

static void draw_tab_custom(const UiPalette *pal, float cx, float cy, float cw, float ch) {
    ui_draw_text(&g_app.ren, g_app.ren.tf_title, "自定义游戏与导出/导入", cx, cy, 340, 32,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    float y = cy + 44.0f - g_app.scroll_y[TAB_CUSTOM];
    float clip_top = cy + 38.0f;
    float clip_bot = cy + ch;
    g_app.tab_viewport_h[TAB_CUSTOM] = ch - 38.0f;
    int custom_hit_start = g_app.hit_count;
    ui_push_clip(&g_app.ren, cx, clip_top, cw, ch - 38.0f);

    // Card 1: Export & Import
    ui_fill_round_rect(&g_app.ren, cx, y, cw - 8, 118, 8.0f, pal->card_bg);
    ui_draw_round_rect(&g_app.ren, cx, y, cw - 8, 118, 8.0f, pal->card_border, 1.0f);
    ui_draw_text(&g_app.ren, g_app.ren.tf_heading, "导出 / 导入存档与配置 (.zip / .svb 标准压缩归档)", cx + 16, y + 12, 480, 24,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    ui_draw_text(&g_app.ren, g_app.ren.tf_body, "包含应用配置 config.json", cx + 16, y + 48, 180, 22,
                 pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_toggle(pal, cx + 200, y + 49, g_app.export_include_cfg, ACT_TOGGLE_EXPORT_CFG, 0, nullptr);

    ui_draw_text(&g_app.ren, g_app.ren.tf_body, "包含云盘账号凭证", cx + 265, y + 48, 150, 22,
                 pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_toggle(pal, cx + 415, y + 49, g_app.export_include_sec, ACT_TOGGLE_EXPORT_SEC, 0, nullptr);

    draw_button(pal, cx + 16, y + 78, 210, 30, "导出全部存档压缩包 (.zip)", true, false, ACT_EXPORT_ARCHIVE, 0, nullptr);
    draw_button(pal, cx + 236, y + 78, 200, 30, "导入存档压缩包 (.zip/.svb)", false, false, ACT_IMPORT_ARCHIVE, 0, nullptr);
    y += 134.0f;

    // Precompute wrapped quick-path chips height so card never clips
    static const struct { const char *label; const char *tpl; float w; } chips[] = {
        {"+ AppData", "{{p|appdata}}", 92.0f},
        {"+ LocalAppData", "{{p|localappdata}}", 116.0f},
        {"+ 我的文档", "{{p|userprofile/documents}}", 92.0f},
        {"+ LocalLow", "{{p|userprofile/appdata/locallow}}", 94.0f},
        {"+ Steam目录", "{{p|steam}}", 98.0f},
        {"+ 账号UID", "{{p|uid}}", 86.0f},
        {"+ 游戏目录", "{{p|game}}", 92.0f},
    };
    float chip_max_x = cx + cw - 24.0f;
    float test_cx = cx + 16.0f;
    int chip_rows = 1;
    for (int i = 0; i < 7; ++i) {
        if (test_cx + chips[i].w > chip_max_x && test_cx > cx + 16.0f) {
            test_cx = cx + 16.0f;
            ++chip_rows;
        }
        test_cx += chips[i].w + 6.0f;
    }
    float extra_chip_h = (float)(chip_rows - 1) * 30.0f;
    float card2_h = 304.0f + extra_chip_h;

    ui_fill_round_rect(&g_app.ren, cx, y, cw - 8, card2_h, 8.0f, pal->card_bg);
    ui_draw_round_rect(&g_app.ren, cx, y, cw - 8, card2_h, 8.0f, pal->card_border, 1.0f);
    ui_draw_text(&g_app.ren, g_app.ren.tf_heading, "添加自定义游戏存档规则 (支持常用目录快捷插入与自定义海报)", cx + 16, y + 12, 580, 24,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    float half_w = (cw - 56) * 0.5f;
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, "游戏名称", cx + 16, y + 42, 120, 18, pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_textbox(pal, EDIT_CUSTOM_TITLE, cx + 16, y + 62, half_w, 30, "例如：黑神话：悟空", y + 92 > clip_top && y + 62 < clip_bot);

    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, "进程名 (.exe，用于后台自动运行识别)", cx + 32 + half_w, y + 42, 260, 18, pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_textbox(pal, EDIT_CUSTOM_EXE, cx + 32 + half_w, y + 62, half_w, 30, "例如：b1-Win64-Shipping.exe", y + 92 > clip_top && y + 62 < clip_bot);

    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, "存档文件或目录路径 (可含通配符/快捷目录)", cx + 16, y + 100, 320, 18, pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_textbox(pal, EDIT_CUSTOM_PATH, cx + 16, y + 120, cw - 230, 30, "例如：{{p|appdata}}\\MyGame\\Saves", y + 150 > clip_top && y + 120 < clip_bot);
    draw_button(pal, cx + cw - 204, y + 120, 90, 30, "选文件夹", false, false, ACT_BROWSE_CUSTOM_DIR, 0, nullptr);
    draw_button(pal, cx + cw - 106, y + 120, 82, 30, "选文件", false, false, ACT_BROWSE_CUSTOM_FILE, 0, nullptr);

    float chip_x = cx + 16.0f;
    float chip_y = y + 158.0f;
    for (int i = 0; i < 7; ++i) {
        if (chip_x + chips[i].w > chip_max_x && chip_x > cx + 16.0f) {
            chip_x = cx + 16.0f;
            chip_y += 30.0f;
        }
        draw_button(pal, chip_x, chip_y, chips[i].w, 24, chips[i].label, false, false,
                    ACT_INSERT_PLACEHOLDER, i, chips[i].tpl);
        chip_x += chips[i].w + 6.0f;
    }

    float y2 = y + 190.0f + extra_chip_h;
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, "游戏海报图片路径 (可选, 支持 JPG/PNG/WebP/BMP)", cx + 16, y2, 360, 18, pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_textbox(pal, EDIT_CUSTOM_POSTER, cx + 16, y2 + 20, cw - 180, 30, "留空则自动匹配或在线下载封面", y2 + 50 > clip_top && y2 + 20 < clip_bot);
    draw_button(pal, cx + cw - 154, y2 + 20, 130, 30, "选择海报图片...", false, false, ACT_BROWSE_CUSTOM_POSTER, 0, nullptr);

    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, "注册表存档键 (可选, 如 HKEY_CURRENT_USER\\Software\\...)", cx + 16, y2 + 56, 380, 18, pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_textbox(pal, EDIT_CUSTOM_REG, cx + 16, y2 + 74, cw - 180, 30, "可选：HKEY_CURRENT_USER\\Software\\...", y2 + 104 > clip_top && y2 + 74 < clip_bot);
    draw_button(pal, cx + cw - 154, y2 + 74, 130, 30, "保存自定义游戏", true, false, ACT_ADD_CUSTOM_GAME, 0, nullptr);
    y += card2_h + 16.0f;

    ui_draw_text(&g_app.ren, g_app.ren.tf_heading, "已添加的自定义游戏", cx, y, 220, 24,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    y += 30.0f;
    for (size_t i = 0; i < g_app.custom_count; ++i) {
        const SvGameEntry *cg = &g_app.custom_games[i];
        ui_fill_round_rect(&g_app.ren, cx, y, cw - 8, 54, 7.0f, pal->card_bg);
        ui_draw_round_rect(&g_app.ren, cx, y, cw - 8, 54, 7.0f, pal->card_border, 1.0f);
        ui_draw_text(&g_app.ren, g_app.ren.tf_body_bold, cg->title, cx + 14, y + 6, 300, 20,
                     pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        const char *p0 = cg->win_templates.count > 0 ? cg->win_templates.items[0] : (cg->reg_templates.count > 0 ? cg->reg_templates.items[0] : "");
        ui_draw_text(&g_app.ren, g_app.ren.tf_caption, p0, cx + 14, y + 28, cw - 130, 18,
                     pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        draw_button(pal, cx + cw - 94, y + 12, 72, 28, "删除", false, true, ACT_DEL_CUSTOM_GAME, (int)i, nullptr);
        y += 62.0f;
    }

    ui_pop_clip(&g_app.ren);
    clip_hits_range(custom_hit_start, cx, clip_top, cw, ch - 38.0f);
    g_app.content_h[TAB_CUSTOM] = (y + g_app.scroll_y[TAB_CUSTOM]) - (cy + 44.0f) + 20.0f;
}

static void draw_tab_cloud(const UiPalette *pal, float cx, float cy, float cw, float ch) {
    ui_draw_text(&g_app.ren, g_app.ren.tf_title, "云端同步", cx, cy, 110, 32,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, "传输模式：", cx + 114, cy + 2, 68, 28,
                 pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    static const DropdownItem kSyncModeItems[] = {
        {"备份 (仅上传)", SV_SYNC_INCREMENTAL},
        {"同步 (双向)", SV_SYNC_BIDIRECTIONAL},
    };
    draw_dropdown(pal, DD_SYNC_MODE, cx + 184, cy + 2, 148, 28, nullptr,
                  kSyncModeItems, (int)(sizeof(kSyncModeItems) / sizeof(kSyncModeItems[0])),
                  (int)g_app.cfg.sync_mode, true);

    int enabled_clouds = (g_app.cfg.webdav.enabled ? 1 : 0) +
                         (g_app.cfg.onedrive.enabled ? 1 : 0) +
                         (g_app.cfg.gdrive.enabled ? 1 : 0);
    const char *top_act_lbl = (g_app.cfg.sync_mode == SV_SYNC_INCREMENTAL)
                                  ? ((g_app.cfg.redundant_cloud_backup && enabled_clouds >= 2) ? "立即多重备份" : "立即备份")
                                  : ((g_app.cfg.redundant_cloud_backup && enabled_clouds >= 2) ? "同时双向同步" : "立即同步");
    draw_button(pal, cx + cw - 124, cy, 116, 32, top_act_lbl,
                true, false, ACT_SYNC_ALL_NOW, 0, nullptr);

    int cloud_hit_start = g_app.hit_count;
    g_app.tab_viewport_h[TAB_CLOUD] = ch - 40.0f;
    ui_push_clip(&g_app.ren, cx, cy + 40.0f, cw, ch - 40.0f);

    float y = cy + 44.0f - g_app.scroll_y[TAB_CLOUD];
    float half_w = (cw - 56) * 0.5f;

    // 0A. Multi-Cloud Backup ("多重备份") & Cloud Concurrency Strip
    ui_fill_round_rect(&g_app.ren, cx, y, cw - 8, 72, 8.0f, pal->card_bg);
    ui_draw_round_rect(&g_app.ren, cx, y, cw - 8, 72, 8.0f, pal->card_border, 1.0f);

    ui_draw_text(&g_app.ren, g_app.ren.tf_body_bold, "多重备份", cx + 14, y + 10, 68, 26,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_toggle(pal, cx + 84, y + 13, g_app.cfg.redundant_cloud_backup, ACT_TOGGLE_REDUNDANT_CLOUD, 0, nullptr);
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, "备份到多个网盘（默认关）", cx + 132, y + 10, 210, 26,
                 pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    bool cloud_conc_vis = (y + 36.0f > cy + 40.0f && y + 10.0f < cy + ch);
    draw_concurrency_input(pal, cx + cw - 262.0f, y + 10.0f, "上传并发:", 62.0f, EDIT_UPLOAD_CONC, cloud_conc_vis);
    draw_concurrency_input(pal, cx + cw - 134.0f, y + 10.0f, "下载并发:", 62.0f, EDIT_DOWNLOAD_CONC, cloud_conc_vis);

    char mc_msg[256];
    if (g_app.cfg.redundant_cloud_backup) {
        snprintf(mc_msg, sizeof(mc_msg),
                 "多重备份已开启：当前已启用 %d/3 个网盘，每款游戏保留最新 %d 个备份（超出自动删除旧版）",
                 enabled_clouds, g_app.cfg.max_backups);
    } else {
        snprintf(mc_msg, sizeof(mc_msg),
                 "当前为单网盘模式（多重备份：关）：主网盘 [%s]，每款保留最新 %d 个备份；开启「多重备份」可同步至多网盘",
                 active_cloud_label(&g_app.cfg), g_app.cfg.max_backups);
    }
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, mc_msg, cx + 14, y + 40, cw - 36, 22,
                 g_app.cfg.redundant_cloud_backup ? pal->accent : pal->text_secondary,
                 DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    y += 84.0f;

    // 0B. Scheduled Sync & Upload Backup Card ("定时同步 / 上传备份")
    ui_fill_round_rect(&g_app.ren, cx, y, cw - 8, 114, 8.0f, pal->card_bg);
    ui_draw_round_rect(&g_app.ren, cx, y, cw - 8, 114, 8.0f, pal->card_border, 1.0f);

    ui_draw_text(&g_app.ren, g_app.ren.tf_body_bold, "定时同步 / 上传备份", cx + 14, y + 10, 146, 26,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_toggle(pal, cx + 162, y + 13, g_app.cfg.scheduled_sync_enabled, ACT_TOGGLE_SCHED_ENABLED, 0, nullptr);

    bool sched_running = (InterlockedCompareExchange(&g_app.sched_worker_busy, 0, 0) != 0) ||
                         (g_app.agent_status.connected && g_app.agent_status.sched_running);
    char sched_badge[64];
    if (sched_running) {
        sv_strlcpy(sched_badge, "定时执行中...", sizeof(sched_badge));
    } else if (g_app.cfg.scheduled_sync_enabled) {
        if (g_app.cfg.scheduled_type == SV_SCHED_TYPE_DAILY_AT) {
            snprintf(sched_badge, sizeof(sched_badge), "已开启 · 每日 %02d:%02d",
                     g_app.cfg.scheduled_hour, g_app.cfg.scheduled_minute);
        } else {
            snprintf(sched_badge, sizeof(sched_badge), "已开启 · 每 %d 分钟",
                     g_app.cfg.scheduled_interval_min);
        }
    } else {
        sv_strlcpy(sched_badge, "未开启", sizeof(sched_badge));
    }
    D2D1_COLOR_F sb_fg = sched_running ? pal->accent : (g_app.cfg.scheduled_sync_enabled ? pal->success : pal->text_tertiary);
    D2D1_COLOR_F sb_bg = sched_running
                             ? pal->badge_bg
                             : (g_app.cfg.scheduled_sync_enabled
                                    ? (D2D1_COLOR_F){ pal->success.r, pal->success.g, pal->success.b, 0.16f }
                                    : pal->ctrl_bg);
    draw_badge(pal, cx + 212, y + 12, 168, 22, sched_badge, sb_fg, sb_bg);
    draw_button(pal, cx + cw - 128, y + 10, 108, 26, "立即执行一次", false, false, ACT_RUN_SCHED_NOW, 0, nullptr);

    bool sched_row2_vis = (y + 70.0f > cy + 40.0f && y + 44.0f < cy + ch);
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, "定时模式:", cx + 14, y + 44, 62, 26,
                 pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    static const DropdownItem kSchedActionItems[] = {
        {"备份并上传", SV_SCHED_BACKUP_AND_UPLOAD},
        {"仅上传备份", SV_SCHED_CLOUD_UPLOAD_ONLY},
        {"双向同步", SV_SCHED_CLOUD_SYNC_BIDIR},
    };
    draw_dropdown(pal, DD_SCHED_ACTION, cx + 78, y + 44, 120, 26, nullptr,
                  kSchedActionItems, (int)(sizeof(kSchedActionItems) / sizeof(kSchedActionItems[0])),
                  (int)g_app.cfg.scheduled_action, sched_row2_vis);

    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, "触发方式:", cx + 208, y + 44, 62, 26,
                 pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    static const DropdownItem kSchedTypeItems[] = {
        {"按时间间隔", SV_SCHED_TYPE_INTERVAL},
        {"每日时间点", SV_SCHED_TYPE_DAILY_AT},
    };
    draw_dropdown(pal, DD_SCHED_TYPE, cx + 272, y + 44, 118, 26, nullptr,
                  kSchedTypeItems, (int)(sizeof(kSchedTypeItems) / sizeof(kSchedTypeItems[0])),
                  (int)g_app.cfg.scheduled_type, sched_row2_vis);

    float rx_card = cx + cw - 20.0f;
    if (g_app.cfg.scheduled_type == SV_SCHED_TYPE_DAILY_AT) {
        static const DropdownItem kTimePresetItems[] = {
            {"00:00", 0}, {"08:00", 480}, {"12:00", 720}, {"18:00", 1080},
            {"21:00", 1260}, {"22:00", 1320}, {"23:00", 1380},
        };
        int cur_hm = g_app.cfg.scheduled_hour * 60 + g_app.cfg.scheduled_minute;
        char tp_lbl[32] = "常用时间";
        for (int i = 0; i < (int)(sizeof(kTimePresetItems) / sizeof(kTimePresetItems[0])); ++i) {
            if (kTimePresetItems[i].value == cur_hm) {
                snprintf(tp_lbl, sizeof(tp_lbl), "预设 %s", kTimePresetItems[i].label);
                break;
            }
        }
        draw_dropdown(pal, DD_SCHED_TIME_PRESET, rx_card - 258.0f, y + 44.0f, 110.0f, 26.0f,
                      tp_lbl, kTimePresetItems, (int)(sizeof(kTimePresetItems) / sizeof(kTimePresetItems[0])),
                      cur_hm, sched_row2_vis);
        ui_draw_text(&g_app.ren, g_app.ren.tf_caption, "时间点:", rx_card - 138.0f, y + 44.0f, 48.0f, 26.0f,
                     pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        draw_textbox(pal, EDIT_SCHED_HOUR, rx_card - 88.0f, y + 44.0f, 38.0f, 26.0f, "22", sched_row2_vis);
        ui_draw_text(&g_app.ren, g_app.ren.tf_body_bold, ":", rx_card - 50.0f, y + 44.0f, 12.0f, 26.0f,
                     pal->text_primary, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        draw_textbox(pal, EDIT_SCHED_MIN, rx_card - 38.0f, y + 44.0f, 38.0f, 26.0f, "00", sched_row2_vis);
    } else {
        static const DropdownItem kIntervalPresetItems[] = {
            {"每 15 分钟", 15}, {"每 30 分钟", 30}, {"每 1 小时", 60},
            {"每 3 小时", 180}, {"每 6 小时", 360}, {"每 12 小时", 720}, {"每 24 小时", 1440},
        };
        const char *preset_lbl = "自定义间隔";
        for (int i = 0; i < (int)(sizeof(kIntervalPresetItems) / sizeof(kIntervalPresetItems[0])); ++i) {
            if (kIntervalPresetItems[i].value == g_app.cfg.scheduled_interval_min) {
                preset_lbl = kIntervalPresetItems[i].label;
                break;
            }
        }
        draw_dropdown(pal, DD_SCHED_PRESET, rx_card - 250.0f, y + 44.0f, 114.0f, 26.0f,
                      preset_lbl, kIntervalPresetItems, (int)(sizeof(kIntervalPresetItems) / sizeof(kIntervalPresetItems[0])),
                      g_app.cfg.scheduled_interval_min, sched_row2_vis);
        ui_draw_text(&g_app.ren, g_app.ren.tf_caption, "间隔(分):", rx_card - 126.0f, y + 44.0f, 62.0f, 26.0f,
                     pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        draw_textbox(pal, EDIT_SCHED_INTERVAL, rx_card - 62.0f, y + 44.0f, 62.0f, 26.0f, "60", sched_row2_vis);
    }

    const char *sched_hint = (g_app.cfg.scheduled_type == SV_SCHED_TYPE_DAILY_AT)
                                 ? "24小时制 (00:00 ~ 23:59)，到达设定时间点自动执行"
                                 : "可从下拉快选常用间隔，或直接输入分钟数 (1 ~ 1440)";
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, sched_hint, cx + 14.0f, y + 78.0f, 304.0f, 22.0f,
                 pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    char last_buf[32] = "", next_buf[32] = "", sched_time_str[160] = "";
    uint64_t next_u = g_app.cfg.scheduled_sync_enabled
                          ? sv_schedule_next_run_unix(&g_app.cfg, sv_now_unix_sec())
                          : 0;
    if (g_app.cfg.last_scheduled_run_unix > 0) {
        sv_format_time_ms(g_app.cfg.last_scheduled_run_unix * 1000ULL, last_buf, sizeof(last_buf));
        if (next_u > 0) {
            sv_format_time_ms(next_u * 1000ULL, next_buf, sizeof(next_buf));
            snprintf(sched_time_str, sizeof(sched_time_str), "上次: %s · 下次: %s", last_buf, next_buf);
        } else {
            snprintf(sched_time_str, sizeof(sched_time_str), "上次执行: %s", last_buf);
        }
    } else if (next_u > 0) {
        sv_format_time_ms(next_u * 1000ULL, next_buf, sizeof(next_buf));
        snprintf(sched_time_str, sizeof(sched_time_str), "尚未执行 · 下次: %s", next_buf);
    } else {
        sv_strlcpy(sched_time_str, "上次执行: 尚未执行", sizeof(sched_time_str));
    }
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, sched_time_str, cx + 320.0f, y + 78.0f, cw - 340.0f, 22.0f,
                 pal->text_secondary, DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    y += 126.0f;

    // 1. WebDAV Card
    ui_fill_round_rect(&g_app.ren, cx, y, cw - 8, 176, 8.0f, pal->card_bg);
    ui_draw_round_rect(&g_app.ren, cx, y, cw - 8, 176, 8.0f, pal->card_border, 1.0f);
    ui_draw_text(&g_app.ren, g_app.ren.tf_heading, "WebDAV (坚果云 / Nextcloud / Alist / NAS)", cx + 16, y + 12, 400, 24,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_toggle(pal, cx + cw - 68, y + 14, g_app.cfg.webdav.enabled, ACT_TOGGLE_WD, 0, nullptr);

    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, "服务器地址 (URL)", cx + 16, y + 44, 200, 18, pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_textbox(pal, EDIT_WD_URL, cx + 16, y + 64, cw - 40, 30, "例如：https://dav.jianguoyun.com/dav/game_saver", y + 94 > cy + 40 && y + 64 < cy + ch);

    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, "用户名", cx + 16, y + 102, 120, 18, pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_textbox(pal, EDIT_WD_USER, cx + 16, y + 122, half_w - 90, 30, "WebDAV 用户名 / 邮箱", y + 152 > cy + 40 && y + 122 < cy + ch);

    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, "密码 / 应用专用密码 (DPAPI 加密)", cx + half_w - 60, y + 102, 240, 18, pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_textbox(pal, EDIT_WD_PASS, cx + half_w - 60, y + 122, half_w - 100, 30, "输入密码或应用专用密码", y + 152 > cy + 40 && y + 122 < cy + ch);

    draw_button(pal, cx + cw - 196, y + 122, 84, 30, "测试连接", false, false, ACT_TEST_WD, 0, nullptr);
    draw_button(pal, cx + cw - 104, y + 122, 80, 30,
                g_app.cfg.sync_mode == SV_SYNC_INCREMENTAL ? "立即备份" : "立即同步",
                true, false, ACT_SYNC_WD, 0, nullptr);
    y += 192.0f;

    // 2. OneDrive Card (Browser 1-Click OAuth Login + Optional Local Dir / Custom Client)
    float od_h = g_app.od_show_advanced ? 188.0f : 122.0f;
    ui_fill_round_rect(&g_app.ren, cx, y, cw - 8, od_h, 8.0f, pal->card_bg);
    ui_draw_round_rect(&g_app.ren, cx, y, cw - 8, od_h, 8.0f, pal->card_border, 1.0f);
    ui_draw_text(&g_app.ren, g_app.ren.tf_heading, "OneDrive", cx + 16, y + 12, 120, 24,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    if (g_app.cfg.onedrive.account_email[0]) {
        draw_badge(pal, cx + 120, y + 14, 210, 20, g_app.cfg.onedrive.account_email, pal->success,
                   (D2D1_COLOR_F){ pal->success.r, pal->success.g, pal->success.b, 0.16f });
        draw_button(pal, cx + 338, y + 12, 52, 24, "解绑", false, true, ACT_DISCONNECT_OD, 0, nullptr);
    } else if (g_app.local_od_available) {
        char det[192];
        snprintf(det, sizeof(det), "已安装本机 OneDrive (%s)", g_app.local_od_email[0] ? g_app.local_od_email : "支持浏览器或本地同步");
        draw_badge(pal, cx + 120, y + 14, 290, 20, det, pal->accent, pal->badge_bg);
    }
    draw_toggle(pal, cx + cw - 68, y + 14, g_app.cfg.onedrive.enabled, ACT_TOGGLE_OD, 0, nullptr);

    const char *od_sub = g_app.cfg.onedrive.use_local_sync
                             ? "当前模式: 本机 OneDrive 目录同步；也可点击「浏览器一键登录 OneDrive」直接云端授权"
                             : "点击「浏览器一键登录 OneDrive」直接在浏览器中登录微软账号并授权，无需配置任何参数";
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, od_sub, cx + 16, y + 40, cw - 40, 18,
                 pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    draw_button(pal, cx + 16, y + 70, 174, 30, "浏览器一键登录 OneDrive", true, false, ACT_QUICK_OD, 0, nullptr);
    draw_button(pal, cx + 198, y + 70, 104, 30, "绑定本地目录", false, false, ACT_PICK_OD_DIR, 0, nullptr);
    draw_button(pal, cx + 310, y + 70, 78, 30, "测试连接", false, false, ACT_TEST_OD, 0, nullptr);
    draw_button(pal, cx + 396, y + 70, 78, 30,
                g_app.cfg.sync_mode == SV_SYNC_INCREMENTAL ? "立即备份" : "立即同步",
                false, false, ACT_SYNC_OD, 0, nullptr);
    draw_button(pal, cx + cw - 154, y + 70, 130, 30,
                g_app.od_show_advanced ? "收起高级 API ▲" : "高级 API 配置 ▼",
                false, false, ACT_TOGGLE_OD_ADV, 0, nullptr);

    if (g_app.od_show_advanced) {
        ui_draw_text(&g_app.ren, g_app.ren.tf_caption, "Azure 应用 Client ID (留空使用内置桌面 OAuth)", cx + 16, y + 114, 320, 18, pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        draw_textbox(pal, EDIT_OD_CID, cx + 16, y + 134, cw - 360, 30, "留空自动使用内置浏览器 OAuth 登录", y + 164 > cy + 40 && y + 134 < cy + ch);

        ui_draw_text(&g_app.ren, g_app.ren.tf_caption, "远程目录名", cx + cw - 330, y + 114, 120, 18, pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        draw_textbox(pal, EDIT_OD_FOLDER, cx + cw - 330, y + 134, 150, 30, "game_saver", y + 164 > cy + 40 && y + 134 < cy + ch);

        draw_button(pal, cx + cw - 170, y + 134, 146, 30, "浏览器 OAuth 授权", false, false, ACT_AUTH_OD, 0, nullptr);
    }
    y += od_h + 16.0f;

    // 3. Google Drive Card (Browser 1-Click OAuth Login + Optional Local Dir / Custom JSON)
    float gd_h = g_app.gd_show_advanced ? 188.0f : 122.0f;
    ui_fill_round_rect(&g_app.ren, cx, y, cw - 8, gd_h, 8.0f, pal->card_bg);
    ui_draw_round_rect(&g_app.ren, cx, y, cw - 8, gd_h, 8.0f, pal->card_border, 1.0f);
    ui_draw_text(&g_app.ren, g_app.ren.tf_heading, "Google Drive", cx + 16, y + 12, 150, 24,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    if (g_app.cfg.gdrive.account_email[0]) {
        draw_badge(pal, cx + 150, y + 14, 210, 20, g_app.cfg.gdrive.account_email, pal->success,
                   (D2D1_COLOR_F){ pal->success.r, pal->success.g, pal->success.b, 0.16f });
        draw_button(pal, cx + 368, y + 12, 52, 24, "解绑", false, true, ACT_DISCONNECT_GD, 0, nullptr);
    } else if (g_app.local_gd_available) {
        draw_badge(pal, cx + 150, y + 14, 250, 20, "已挂载本机 Google Drive", pal->accent, pal->badge_bg);
    }
    draw_toggle(pal, cx + cw - 68, y + 14, g_app.cfg.gdrive.enabled, ACT_TOGGLE_GD, 0, nullptr);

    const char *gd_sub = g_app.cfg.gdrive.use_local_sync
                             ? "当前模式: 本机 Google Drive 目录同步；也可点击「浏览器一键登录 Google Drive」"
                             : "点击「浏览器一键登录 Google Drive」直接在浏览器中登入 Google 账号授权同步，无需手动填写参数";
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, gd_sub, cx + 16, y + 40, cw - 40, 18,
                 pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    draw_button(pal, cx + 16, y + 70, 206, 30, "浏览器一键登录 Google Drive", true, false, ACT_QUICK_GD, 0, nullptr);
    draw_button(pal, cx + 228, y + 70, 96, 30, "绑定本地目录", false, false, ACT_PICK_GD_DIR, 0, nullptr);
    draw_button(pal, cx + 330, y + 70, 82, 30, "导入 JSON", false, false, ACT_IMPORT_GD_JSON, 0, nullptr);
    draw_button(pal, cx + 418, y + 70, 56, 30, "测试", false, false, ACT_TEST_GD, 0, nullptr);
    draw_button(pal, cx + 480, y + 70, 56, 30,
                g_app.cfg.sync_mode == SV_SYNC_INCREMENTAL ? "备份" : "同步",
                false, false, ACT_SYNC_GD, 0, nullptr);
    draw_button(pal, cx + cw - 134, y + 70, 110, 30,
                g_app.gd_show_advanced ? "收起高级 ▲" : "高级 API ▼",
                false, false, ACT_TOGGLE_GD_ADV, 0, nullptr);

    if (g_app.gd_show_advanced) {
        float gw1 = (cw - 320.0f) * 0.52f;
        float gw2 = (cw - 320.0f) * 0.48f;
        ui_draw_text(&g_app.ren, g_app.ren.tf_caption, "Google Client ID (留空使用内置桌面 OAuth)", cx + 16, y + 114, 280, 18, pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        draw_textbox(pal, EDIT_GD_CID, cx + 16, y + 134, gw1, 30, "留空使用内置浏览器登录", y + 164 > cy + 40 && y + 134 < cy + ch);

        ui_draw_text(&g_app.ren, g_app.ren.tf_caption, "Client Secret", cx + 24 + gw1, y + 114, 160, 18, pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        draw_textbox(pal, EDIT_GD_SECRET, cx + 24 + gw1, y + 134, gw2, 30, "留空使用内置配置", y + 164 > cy + 40 && y + 134 < cy + ch);

        ui_draw_text(&g_app.ren, g_app.ren.tf_caption, "远程目录名", cx + cw - 270, y + 114, 100, 18, pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        draw_textbox(pal, EDIT_GD_FOLDER, cx + cw - 270, y + 134, 100, 30, "game_saver", y + 164 > cy + 40 && y + 134 < cy + ch);

        draw_button(pal, cx + cw - 160, y + 134, 136, 30, "浏览器 OAuth 授权", false, false, ACT_AUTH_GD, 0, nullptr);
    }

    ui_pop_clip(&g_app.ren);
    clip_hits_range(cloud_hit_start, cx, cy + 40.0f, cw, ch - 40.0f);
    g_app.content_h[TAB_CLOUD] = (y + gd_h + g_app.scroll_y[TAB_CLOUD]) - (cy + 46.0f) + 24.0f;
}

static void draw_tab_logs(const UiPalette *pal, float cx, float cy, float cw, float ch) {
    ui_draw_text(&g_app.ren, g_app.ren.tf_title, "运行日志", cx, cy, 130, 32,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    char log_path[SV_MAX_PATH] = "";
    sv_log_get_path(log_path, sizeof(log_path));
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, log_path, cx + 118, cy + 3, cw - 124, 28,
                 pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    float bar_y = cy + 40.0f;
    ui_draw_text(&g_app.ren, g_app.ren.tf_body, "日志筛选：", cx, bar_y, 76, 28,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    static const DropdownItem kLogFilterItems[] = {
        {"全部日志", 0},
        {"仅警告 / 错误", 1},
    };
    draw_dropdown(pal, DD_LOG_FILTER, cx + 78, bar_y, 148, 28, nullptr,
                  kLogFilterItems, (int)(sizeof(kLogFilterItems) / sizeof(kLogFilterItems[0])),
                  g_app.log_filter, true);

    float rx = cx + cw;
    draw_button(pal, rx - 308, bar_y, 62, 28, "刷新", false, false, ACT_LOG_REFRESH, 0, nullptr);
    draw_button(pal, rx - 240, bar_y, 78, 28, "复制全部", false, false, ACT_LOG_COPY_ALL, 0, nullptr);
    draw_button(pal, rx - 156, bar_y, 92, 28, "打开日志文件", false, false, ACT_LOG_OPEN_FILE, 0, nullptr);
    draw_button(pal, rx - 58, bar_y, 58, 28, "清空", false, true, ACT_LOG_CLEAR, 0, nullptr);

    if (!g_app.log_cache) reload_log_cache();

    float box_y = bar_y + 38.0f;
    float box_h = ch - (box_y - cy);
    ui_fill_round_rect(&g_app.ren, cx, box_y, cw - 4, box_h, 8.0f, pal->card_bg);
    ui_draw_round_rect(&g_app.ren, cx, box_y, cw - 4, box_h, 8.0f, pal->card_border, 1.0f);

    ui_push_clip(&g_app.ren, cx + 10.0f, box_y + 8.0f, cw - 24.0f, box_h - 16.0f);

    int shown = 0;
    float y = box_y + 10.0f - g_app.scroll_y[TAB_LOGS];
    float total_h = 0.0f;
    const char *p = g_app.log_cache ? g_app.log_cache : "";
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        while (len > 0 && (p[len - 1] == '\r' || p[len - 1] == '\n')) --len;
        if (len > 0) {
            size_t cpy = len < 1023 ? len : 1023;
            char line[1024];
            memcpy(line, p, cpy);
            line[cpy] = '\0';

            bool is_err = strstr(line, "[ERROR]") != nullptr || strstr(line, "[ERR]") != nullptr;
            bool is_warn = strstr(line, "[WARN]") != nullptr;
            if (g_app.log_filter == 0 || is_err || is_warn) {
                size_t cols = 0;
                for (size_t k = 0; k < cpy; ++k) {
                    unsigned char lc = (unsigned char)line[k];
                    if (lc < 0x80) ++cols;
                    else if ((lc & 0xC0) != 0x80) cols += 2;
                }
                float rh = (cols > 180) ? 38.0f : 22.0f;
                if (y + rh >= box_y && y <= box_y + box_h) {
                    D2D1_COLOR_F fg = is_err ? pal->danger : (is_warn ? pal->warning : pal->text_primary);
                    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, line, cx + 14.0f, y, cw - 32.0f, rh,
                                 fg, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
                }
                y += rh;
                total_h += rh;
                ++shown;
            }
        }
        if (!nl) break;
        p = nl + 1;
    }

    if (shown == 0) {
        ui_draw_text(&g_app.ren, g_app.ren.tf_body,
                     "暂无运行日志。执行扫描、备份、还原、压缩包导出或云同步后，详细记录将显示在此处。",
                     cx + 16.0f, box_y + 36.0f, cw - 36.0f, 36.0f,
                     pal->text_secondary, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    ui_pop_clip(&g_app.ren);
    g_app.tab_viewport_h[TAB_LOGS] = box_h - 16.0f;
    g_app.content_h[TAB_LOGS] = total_h + 24.0f;
}

static void draw_tab_settings(const UiPalette *pal, float cx, float cy, float cw, float ch) {
    ui_draw_text(&g_app.ren, g_app.ren.tf_title, "后台自动运行与系统设置", cx, cy, 380, 32,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    int set_hit_start = g_app.hit_count;
    g_app.tab_viewport_h[TAB_SETTINGS] = ch - 40.0f;
    ui_push_clip(&g_app.ren, cx, cy + 40.0f, cw, ch - 40.0f);

    float y = cy + 46.0f - g_app.scroll_y[TAB_SETTINGS];

    // 1. Agent Status Card
    ui_fill_round_rect(&g_app.ren, cx, y, cw - 8, 186, 8.0f, pal->card_bg);
    ui_draw_round_rect(&g_app.ren, cx, y, cw - 8, 186, 8.0f, pal->card_border, 1.0f);
    ui_draw_text(&g_app.ren, g_app.ren.tf_heading, "超轻量后台自动运行进程 (gamesaver_agent.exe)", cx + 16, y + 12, 410, 24,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    const char *st_label = !g_app.agent_status.connected ? "未运行" : (g_app.agent_status.paused ? "已暂停" : "自动运行中");
    D2D1_COLOR_F st_col = !g_app.agent_status.connected ? pal->text_tertiary : (g_app.agent_status.paused ? pal->warning : pal->success);
    draw_badge(pal, cx + 430, y + 14, 92, 22, st_label, st_col, (D2D1_COLOR_F){ st_col.r, st_col.g, st_col.b, 0.16f });

    char info[512];
    if (g_app.agent_status.connected) {
        snprintf(info, sizeof(info), "PID: %u  ·  内存占用: %.2f MB  ·  已守护游戏: %d  ·  当前运行: %.180s",
                 g_app.agent_status.pid, (double)g_app.agent_status.working_set_kb / 1024.0,
                 g_app.agent_status.watched_games,
                 g_app.agent_status.active_list[0] ? g_app.agent_status.active_list : "无");
    } else {
        sv_strlcpy(info, "后台自动运行进程未启动。开启后将在游戏退出瞬间自动备份并同步到云端（仅占 ~1.5 MB 内存）。", sizeof(info));
    }
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, info, cx + 16, y + 40, cw - 40, 20,
                 pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    draw_button(pal, cx + 16, y + 66, 140, 30, g_app.agent_status.connected ? "停止后台自动运行" : "启动后台自动运行",
                !g_app.agent_status.connected, g_app.agent_status.connected, ACT_AGENT_START_STOP, 0, nullptr);
    if (g_app.agent_status.connected) {
        draw_button(pal, cx + 166, y + 66, 122, 30, g_app.agent_status.paused ? "恢复自动运行" : "暂停自动运行",
                    false, false, ACT_AGENT_PAUSE_RESUME, 0, nullptr);
    }

    ui_fill_round_rect(&g_app.ren, cx + 16, y + 104, cw - 40, 68, 5.0f, pal->ctrl_bg);
    const char *logs = (g_app.agent_status.connected && g_app.agent_status.recent_logs[0])
                           ? g_app.agent_status.recent_logs : "暂无后台活动日志";
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, logs, cx + 24, y + 108, cw - 56, 60,
                 pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    y += 202.0f;

    // 2. General & Theme Settings Card
    ui_fill_round_rect(&g_app.ren, cx, y, cw - 8, 254, 8.0f, pal->card_bg);
    ui_draw_round_rect(&g_app.ren, cx, y, cw - 8, 254, 8.0f, pal->card_border, 1.0f);
    ui_draw_text(&g_app.ren, g_app.ren.tf_heading, "备份策略与外观设置", cx + 16, y + 12, 300, 24,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, "本地备份存储目录", cx + 16, y + 42, 200, 18, pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_textbox(pal, EDIT_BACKUP_DIR, cx + 16, y + 62, cw - 140, 30, "输入或选择本机备份存储目录...", y + 92 > cy + 40 && y + 62 < cy + ch);
    draw_button(pal, cx + cw - 114, y + 62, 90, 30, "浏览...", false, false, ACT_BROWSE_BACKUP_DIR, 0, nullptr);

    ui_draw_text(&g_app.ren, g_app.ren.tf_body, "开机自启动后台自动运行", cx + 16, y + 108, 200, 22, pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_toggle(pal, cx + 220, y + 109, g_app.cfg.monitor_autostart, ACT_TOGGLE_AUTOSTART, 0, nullptr);

    ui_draw_text(&g_app.ren, g_app.ren.tf_body, "备份完成后自动同步云端", cx + 310, y + 108, 210, 22, pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_toggle(pal, cx + 520, y + 109, g_app.cfg.auto_sync_after_backup, ACT_TOGGLE_AUTOSYNC, 0, nullptr);

    ui_draw_text(&g_app.ren, g_app.ren.tf_body, "退出备份完成托盘提示", cx + 16, y + 144, 200, 22, pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_toggle(pal, cx + 220, y + 145, g_app.cfg.monitor_notify, ACT_TOGGLE_NOTIFY, 0, nullptr);

    ui_draw_text(&g_app.ren, g_app.ren.tf_body, "备份全部平台账号 UID", cx + 310, y + 144, 210, 22, pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_toggle(pal, cx + 520, y + 145, g_app.cfg.backup_all_accounts, ACT_TOGGLE_ALL_ACCOUNTS, 0, nullptr);

    ui_draw_text(&g_app.ren, g_app.ren.tf_body, "每款游戏保留存档数量:", cx + 16.0f, y + 188.0f, 170.0f, 28.0f,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_textbox(pal, EDIT_MAX_BACKUPS, cx + 188.0f, y + 188.0f, 64.0f, 28.0f, "5",
                 y + 216.0f > cy + 40.0f && y + 188.0f < cy + ch);

    ui_draw_text(&g_app.ren, g_app.ren.tf_body, "云母外观主题:", cx + 316, y + 188, 104, 28, pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    static const DropdownItem kThemeItems[] = {
        {"跟随系统", SV_THEME_SYSTEM},
        {"深色", SV_THEME_DARK},
        {"浅色", SV_THEME_LIGHT},
    };
    draw_dropdown(pal, DD_THEME_MODE, cx + 424, y + 188, 136, 28, nullptr,
                  kThemeItems, (int)(sizeof(kThemeItems) / sizeof(kThemeItems[0])),
                  (int)g_app.cfg.theme, y + 216 > cy + 40 && y + 188 < cy + ch);
    y += 270.0f;

    // 3. Concurrency Thread Settings Card (Multi-cloud lives in Cloud Sync tab)
    ui_fill_round_rect(&g_app.ren, cx, y, cw - 8, 84, 8.0f, pal->card_bg);
    ui_draw_round_rect(&g_app.ren, cx, y, cw - 8, 84, 8.0f, pal->card_border, 1.0f);
    ui_draw_text(&g_app.ren, g_app.ren.tf_heading, "并发线程设置 (1 ~ 16 并发)", cx + 16, y + 12, 360, 24,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    bool set_conc_vis = (y + 70.0f > cy + 40.0f && y + 44.0f < cy + ch);
    draw_concurrency_input(pal, cx + 16.0f, y + 44.0f, "本地备份并发:", 92.0f, EDIT_LOCAL_CONC, set_conc_vis);
    draw_concurrency_input(pal, cx + 206.0f, y + 44.0f, "云端上传并发:", 92.0f, EDIT_UPLOAD_CONC, set_conc_vis);
    draw_concurrency_input(pal, cx + 396.0f, y + 44.0f, "云端下载并发:", 92.0f, EDIT_DOWNLOAD_CONC, set_conc_vis);

    ui_pop_clip(&g_app.ren);
    clip_hits_range(set_hit_start, cx, cy + 40.0f, cw, ch - 40.0f);
    g_app.content_h[TAB_SETTINGS] = (y + 84.0f + g_app.scroll_y[TAB_SETTINGS]) - (cy + 46.0f) + 24.0f;
}

static void draw_progress_bar_line(const UiPalette *pal, float x, float y, float w, float h, float ratio, D2D1_COLOR_F fill_col) {
    if (ratio < 0.0f) ratio = 0.0f;
    if (ratio > 1.0f) ratio = 1.0f;
    float rad = h * 0.5f;
    ui_fill_round_rect(&g_app.ren, x, y, w, h, rad, pal->ctrl_bg);
    if (ratio > 0.0f) {
        float fw = w * ratio;
        if (fw < h) fw = h;
        ui_fill_round_rect(&g_app.ren, x, y, fw, h, rad, fill_col);
    }
}

static void draw_progress_banner(const UiPalette *pal, float x, float y, float w) {
    SvProgressInfo p;
    AcquireSRWLockShared(&g_app.prog_lock);
    p = g_app.prog_live;
    ReleaseSRWLockShared(&g_app.prog_lock);

    ui_fill_round_rect(&g_app.ren, x, y, w - 8.0f, 92.0f, 8.0f, pal->card_bg);
    ui_draw_round_rect(&g_app.ren, x, y, w - 8.0f, 92.0f, 8.0f, pal->accent, 1.2f);

    // Top row: per-game save progress ("每个游戏的存档进度")
    char top_left[384], top_right[96];
    float inner_w = w - 36.0f;
    float top_ratio = 0.0f;
    if (p.phase == SV_PROG_CLOUD_SCAN) {
        if (p.cur_provider[0]) {
            snprintf(top_left, sizeof(top_left), "每个游戏存档进度  ·  正在核对《%s》 (%s)",
                     p.cur_game_title[0] ? p.cur_game_title : "准备中", p.cur_provider);
        } else {
            snprintf(top_left, sizeof(top_left), "每个游戏存档进度  ·  正在核对《%s》",
                     p.cur_game_title[0] ? p.cur_game_title : "准备中");
        }
        snprintf(top_right, sizeof(top_right), "扫描网盘 %d / %d", p.cur_done, p.cur_total > 0 ? p.cur_total : 1);
        int scan_den = p.overall_items_total > 0 ? p.overall_items_total : p.overall_games_total;
        int scan_num = p.overall_items_total > 0 ? p.overall_items_done : p.overall_games_done;
        top_ratio = (scan_den > 0) ? (float)scan_num / (float)scan_den : 0.0f;
    } else {
        if (p.cur_provider[0]) {
            snprintf(top_left, sizeof(top_left), "每个游戏存档进度  ·  《%s》 (%s)",
                     p.cur_game_title[0] ? p.cur_game_title : "准备中", p.cur_provider);
        } else {
            snprintf(top_left, sizeof(top_left), "每个游戏存档进度  ·  《%s》",
                     p.cur_game_title[0] ? p.cur_game_title : "准备中");
        }
        int cur_pct = (p.cur_total > 0) ? (int)((p.cur_done * 100) / p.cur_total) : 0;
        if (cur_pct > 100) cur_pct = 100;
        snprintf(top_right, sizeof(top_right), "%d / %d 份 (%d%%)", p.cur_done, p.cur_total, cur_pct);
        top_ratio = p.cur_total > 0 ? (float)p.cur_done / (float)p.cur_total : 0.0f;
    }

    ui_draw_text(&g_app.ren, g_app.ren.tf_body_bold, top_left, x + 14.0f, y + 7.0f, inner_w - 150.0f, 20.0f,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, top_right, x + 14.0f + inner_w - 146.0f, y + 7.0f, 146.0f, 20.0f,
                 pal->accent, DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_progress_bar_line(pal, x + 14.0f, y + 31.0f, inner_w, 7.0f, top_ratio, pal->accent);

    // Bottom row: overall game backup/sync progress ("整个游戏的备份进度")
    char bot_left[192], bot_right[128];
    snprintf(bot_left, sizeof(bot_left), "整个游戏备份进度  ·  %s",
             p.mode_label[0] ? p.mode_label : "执行中");
    int ov_den = p.overall_items_total > 0 ? p.overall_items_total : p.overall_games_total;
    int ov_num = p.overall_items_total > 0 ? p.overall_items_done : p.overall_games_done;
    int ov_pct = (ov_den > 0) ? (int)((ov_num * 100) / ov_den) : 0;
    if (ov_pct > 100) ov_pct = 100;
    if (p.overall_items_total > 0 && p.overall_items_total != p.overall_games_total) {
        snprintf(bot_right, sizeof(bot_right), "%d / %d 款游戏 · %d / %d 份 (%d%%)",
                 p.overall_games_done, p.overall_games_total,
                 p.overall_items_done, p.overall_items_total, ov_pct);
    } else {
        snprintf(bot_right, sizeof(bot_right), "%d / %d 款游戏 (%d%%)",
                 p.overall_games_done, p.overall_games_total, ov_pct);
    }

    ui_draw_text(&g_app.ren, g_app.ren.tf_body_bold, bot_left, x + 14.0f, y + 48.0f, inner_w - 250.0f, 20.0f,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, bot_right, x + 14.0f + inner_w - 246.0f, y + 48.0f, 246.0f, 20.0f,
                 pal->success, DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_progress_bar_line(pal, x + 14.0f, y + 72.0f, inner_w, 7.0f,
                           ov_den > 0 ? (float)ov_num / (float)ov_den : 0.0f, pal->success);
}

void ui_app_on_paint(void) {
    if (!ui_renderer_begin(&g_app.ren)) return;

    g_app.hit_count = 0;
    memset(g_app.edit_vis, 0, sizeof(g_app.edit_vis));
    g_app.open_dd_seen = false;
    UiPalette pal = ui_get_palette(ui_app_is_dark());
    float w = g_app.win_w, h = g_app.win_h;

    // 1. Custom WinUI 3 TitleBar over Mica (40px height)
    if (g_app.has_app_icon && g_app.app_icon_bmp.bmp) {
        ui_draw_bitmap_hq(&g_app.ren, &g_app.app_icon_bmp, 13, 8, 24, 24);
    } else {
        ui_draw_icon(&g_app.ren, 0xE74E, 14, 10, 22, 22, pal.accent);
    }
    ui_draw_text(&g_app.ren, g_app.ren.tf_body_bold, "Game Saver  ·  游戏存档云端管家", 44, 0, 280, 40,
                 pal.text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    LONG active_cnt = InterlockedCompareExchange(&g_app.active_workers, 0, 0);
    if (active_cnt > 0) {
        char busy_lbl[48];
        snprintf(busy_lbl, sizeof(busy_lbl), "%ld 个任务并行中", active_cnt);
        draw_badge(&pal, w - 356, 9, 130, 22, busy_lbl, pal.accent, pal.badge_bg);
    }

    draw_button(&pal, w - 216, 7, 68, 26, ui_app_is_dark() ? "深色" : "浅色", false, false, ACT_THEME_TOGGLE, 0, nullptr);

    float cap_w = 46.0f;
    if (is_hovered(w - cap_w * 3, 0, cap_w, 36)) ui_fill_round_rect(&g_app.ren, w - cap_w * 3, 0, cap_w, 36, 0, pal.nav_hover);
    ui_draw_icon(&g_app.ren, 0xE921, w - cap_w * 3, 0, cap_w, 36, pal.text_primary);
    add_hit(w - cap_w * 3, 0, cap_w, 36, ACT_CAPTION_MIN, 0, nullptr);

    if (is_hovered(w - cap_w * 2, 0, cap_w, 36)) ui_fill_round_rect(&g_app.ren, w - cap_w * 2, 0, cap_w, 36, 0, pal.nav_hover);
    ui_draw_icon(&g_app.ren, IsZoomed(g_app.hwnd) ? 0xE923 : 0xE922, w - cap_w * 2, 0, cap_w, 36, pal.text_primary);
    add_hit(w - cap_w * 2, 0, cap_w, 36, ACT_CAPTION_MAX, 0, nullptr);

    if (is_hovered(w - cap_w, 0, cap_w, 36)) {
        D2D1_COLOR_F close_red = { 0.77f, 0.17f, 0.15f, 0.92f };
        ui_fill_round_rect(&g_app.ren, w - cap_w, 0, cap_w, 36, 0, close_red);
    }
    ui_draw_icon(&g_app.ren, 0xE8BB, w - cap_w, 0, cap_w, 36,
                 is_hovered(w - cap_w, 0, cap_w, 36) ? (D2D1_COLOR_F){1,1,1,1} : pal.text_primary);
    add_hit(w - cap_w, 0, cap_w, 36, ACT_CAPTION_CLOSE, 0, nullptr);

    // 2. NavigationView Left Pane (216px, transparent over Mica)
    float nav_w = 216.0f;
    static const struct { const char *label; wchar_t icon; } nav_items[6] = {
        {"游戏备份", 0xE7FC},
        {"备份还原", 0xE81C},
        {"自定义与导出", 0xE8EC},
        {"云端同步", 0xE753},
        {"运行日志", 0xE9F9},
        {"后台自动运行", 0xE713},
    };
    float ny = 52.0f;
    for (int i = 0; i < 6; ++i) {
        bool active = ((int)g_app.tab == i);
        bool hov = is_hovered(10, ny, nav_w - 20, 38);
        if (active || hov) {
            ui_fill_round_rect(&g_app.ren, 10, ny, nav_w - 20, 38, 6.0f, active ? pal.nav_active : pal.nav_hover);
        }
        if (active) {
            ui_fill_round_rect(&g_app.ren, 12, ny + 10, 3.0f, 18, 1.5f, pal.accent);
        }
        ui_draw_icon(&g_app.ren, nav_items[i].icon, 20, ny, 24, 38, active ? pal.accent : pal.text_primary);
        ui_draw_text(&g_app.ren, active ? g_app.ren.tf_body_bold : g_app.ren.tf_body,
                     nav_items[i].label, 52, ny, nav_w - 66, 38,
                     pal.text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        add_hit(10, ny, nav_w - 20, 38, ACT_NAV_TAB, i, nullptr);
        ny += 44.0f;
    }

    float pill_y = h - 66.0f;
    ui_fill_round_rect(&g_app.ren, 12, pill_y, nav_w - 24, 50, 7.0f, pal.card_bg);
    ui_draw_round_rect(&g_app.ren, 12, pill_y, nav_w - 24, 50, 7.0f, pal.card_border, 1.0f);
    D2D1_COLOR_F dot_col = !g_app.agent_status.connected ? pal.text_tertiary : (g_app.agent_status.paused ? pal.warning : pal.success);
    ui_fill_circle(&g_app.ren, 28, pill_y + 18, 4.5f, dot_col);
    ui_draw_text(&g_app.ren, g_app.ren.tf_body_bold,
                 g_app.agent_status.connected ? (g_app.agent_status.paused ? "后台自动运行已暂停" : "后台自动运行中") : "后台自动运行未启动",
                 40, pill_y + 7, nav_w - 56, 20, pal.text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    char sub_ag[64];
    if (g_app.agent_status.connected) snprintf(sub_ag, sizeof(sub_ag), "内存 %.1f MB · %d 游戏", (double)g_app.agent_status.working_set_kb / 1024.0, g_app.agent_status.watched_games);
    else sv_strlcpy(sub_ag, "点击前往后台设置", sizeof(sub_ag));
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, sub_ag, 40, pill_y + 26, nav_w - 56, 18,
                 pal.text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    add_hit(12, pill_y, nav_w - 24, 50, ACT_NAV_TAB, TAB_SETTINGS, nullptr);

    // 3. Elevated Content Layer Surface
    float lx = nav_w, ly = 42.0f, lw = w - nav_w - 8.0f, lh = h - 50.0f;
    ui_fill_round_rect(&g_app.ren, lx, ly, lw, lh, 10.0f, pal.layer_bg);
    ui_draw_round_rect(&g_app.ren, lx, ly, lw, lh, 10.0f, pal.card_border, 1.0f);

    float cx = lx + 22.0f, cy = ly + 18.0f, cw = lw - 44.0f, ch = lh - 36.0f;
    if (g_app.prog_visible) {
        draw_progress_banner(&pal, cx, cy, cw);
        cy += 102.0f;
        ch -= 102.0f;
    }
    switch (g_app.tab) {
        case TAB_BACKUP:   draw_tab_backup(&pal, cx, cy, cw, ch); break;
        case TAB_RESTORE:  draw_tab_restore(&pal, cx, cy, cw, ch); break;
        case TAB_CUSTOM:   draw_tab_custom(&pal, cx, cy, cw, ch); break;
        case TAB_CLOUD:    draw_tab_cloud(&pal, cx, cy, cw, ch); break;
        case TAB_LOGS:     draw_tab_logs(&pal, cx, cy, cw, ch); break;
        case TAB_SETTINGS: draw_tab_settings(&pal, cx, cy, cw, ch); break;
    }

    if (g_app.open_dd != DD_NONE) {
        if (!g_app.open_dd_seen) g_app.open_dd = DD_NONE;
        else draw_dropdown_overlay(&pal);
    }

    // 4. InfoBar Toast Notification
    if (g_app.toast_visible && g_app.toast_msg[0]) {
        float tw = 460.0f, th = 42.0f;
        float tx = w - tw - 24.0f, ty = h - th - 22.0f;
        D2D1_COLOR_F tbg = pal.is_dark ? (D2D1_COLOR_F){0.18f, 0.19f, 0.21f, 0.96f} : (D2D1_COLOR_F){0.98f, 0.98f, 0.99f, 0.96f};
        D2D1_COLOR_F accent = g_app.toast_level == 1 ? pal.success : (g_app.toast_level == 2 ? pal.danger : pal.accent);
        ui_fill_round_rect(&g_app.ren, tx, ty, tw, th, 8.0f, tbg);
        ui_draw_round_rect(&g_app.ren, tx, ty, tw, th, 8.0f, accent, 1.2f);
        ui_fill_circle(&g_app.ren, tx + 20, ty + th * 0.5f, 5.0f, accent);
        ui_draw_text(&g_app.ren, g_app.ren.tf_body, g_app.toast_msg, tx + 34, ty, tw - 48, th,
                     pal.text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    ui_renderer_end(&g_app.ren);
}

// ======================================================================
// Input & Lifecycle
// ======================================================================
static void sync_edits_from_state(void) {
    set_edit_text_utf8(EDIT_SEARCH, g_app.search_query);
    set_edit_text_utf8(EDIT_CUSTOM_TITLE, g_app.custom_title);
    set_edit_text_utf8(EDIT_CUSTOM_EXE, g_app.custom_exe);
    set_edit_text_utf8(EDIT_CUSTOM_PATH, g_app.custom_path);
    set_edit_text_utf8(EDIT_CUSTOM_REG, g_app.custom_reg);
    set_edit_text_utf8(EDIT_CUSTOM_POSTER, g_app.custom_poster);
    set_edit_text_utf8(EDIT_WD_URL, g_app.cfg.webdav.url);
    set_edit_text_utf8(EDIT_WD_USER, g_app.cfg.webdav.username);
    set_edit_text_utf8(EDIT_WD_PASS, g_app.cfg.webdav.password);
    set_edit_text_utf8(EDIT_OD_CID, g_app.cfg.onedrive.client_id);
    set_edit_text_utf8(EDIT_OD_FOLDER, g_app.cfg.onedrive.remote_folder);
    set_edit_text_utf8(EDIT_GD_CID, g_app.cfg.gdrive.client_id);
    set_edit_text_utf8(EDIT_GD_SECRET, g_app.cfg.gdrive.client_secret);
    set_edit_text_utf8(EDIT_GD_FOLDER, g_app.cfg.gdrive.remote_folder);
    if (g_app.focused_edit != (EDIT_BACKUP_DIR - EDIT_SEARCH))
        set_edit_text_utf8(EDIT_BACKUP_DIR, g_app.cfg.backup_dir);
    static const EditId kNumEdits[] = {
        EDIT_MAX_BACKUPS, EDIT_SCHED_INTERVAL, EDIT_SCHED_HOUR, EDIT_SCHED_MIN,
        EDIT_LOCAL_CONC, EDIT_UPLOAD_CONC, EDIT_DOWNLOAD_CONC
    };
    for (size_t i = 0; i < sizeof(kNumEdits) / sizeof(kNumEdits[0]); ++i) {
        if (g_app.focused_edit != (int)(kNumEdits[i] - EDIT_SEARCH)) {
            format_numeric_edit_from_cfg(kNumEdits[i]);
        }
    }
}

static void commit_edit_focus_loss(int prev_idx) {
    if (prev_idx < 0 || prev_idx >= EDIT_NUM) return;
    EditId id = (EditId)(EDIT_SEARCH + prev_idx);
    if (is_numeric_edit(id)) {
        format_numeric_edit_from_cfg(id);
        if (id == EDIT_MAX_BACKUPS) {
            sv_prune_all_backups(&g_app.cfg);
            reload_backups_and_sync_state();
        }
    } else if (id == EDIT_BACKUP_DIR) {
        char path[SV_MAX_PATH] = "";
        get_edit_text_utf8(EDIT_BACKUP_DIR, path, sizeof(path));
        commit_backup_directory(path);
    } else if (id >= EDIT_WD_URL && id <= EDIT_GD_FOLDER) {
        sv_config_save(&g_app.cfg, nullptr);
        notify_agent_reload_async();
    }
}

static void set_focused_edit(int next_idx) {
    if (next_idx >= 0) g_app.open_dd = DD_NONE;
    if (g_app.focused_edit == next_idx) {
        if (next_idx >= 0) {
            g_app.caret_visible = true;
            SetTimer(g_app.hwnd, TIMER_CARET_BLINK, 530, nullptr);
        }
        return;
    }
    int prev = g_app.focused_edit;
    g_app.focused_edit = next_idx;
    if (prev >= 0) commit_edit_focus_loss(prev);
    if (next_idx >= 0) {
        g_app.caret_visible = true;
        SetTimer(g_app.hwnd, TIMER_CARET_BLINK, 530, nullptr);
    } else {
        g_app.caret_visible = false;
        KillTimer(g_app.hwnd, TIMER_CARET_BLINK);
    }
}

static void apply_dropdown_selection(DropdownId dd, int val) {
    switch (dd) {
        case DD_VIEW_MODE:
            g_app.cfg.view_mode = (SvViewMode)val;
            g_app.scroll_y[TAB_BACKUP] = 0;
            sv_config_save(&g_app.cfg, nullptr);
            break;
        case DD_SORT_MODE:
            g_app.cfg.sort_mode = (SvSortMode)val;
            g_app.scroll_y[TAB_BACKUP] = 0;
            rebuild_display_order();
            sv_config_save(&g_app.cfg, nullptr);
            break;
        case DD_PLATFORM_FILTER:
            g_app.platform_filter = val;
            g_app.scroll_y[TAB_BACKUP] = 0;
            break;
        case DD_SYNC_MODE:
            g_app.cfg.sync_mode = (SvSyncMode)val;
            sv_config_save(&g_app.cfg, nullptr);
            notify_agent_reload_async();
            break;
        case DD_SCHED_ACTION:
            g_app.cfg.scheduled_action = (SvScheduleAction)val;
            sv_config_save(&g_app.cfg, nullptr);
            notify_agent_reload_async();
            break;
        case DD_SCHED_TYPE:
            g_app.cfg.scheduled_type = (val == SV_SCHED_TYPE_DAILY_AT)
                                           ? SV_SCHED_TYPE_DAILY_AT : SV_SCHED_TYPE_INTERVAL;
            g_app.cfg.scheduled_anchor_unix = sv_now_unix_sec();
            format_numeric_edit_from_cfg(EDIT_SCHED_INTERVAL);
            format_numeric_edit_from_cfg(EDIT_SCHED_HOUR);
            format_numeric_edit_from_cfg(EDIT_SCHED_MIN);
            sv_config_save(&g_app.cfg, nullptr);
            notify_agent_reload_async();
            break;
        case DD_SCHED_PRESET: {
            int next = (val < 1) ? 1 : (val > 1440 ? 1440 : val);
            g_app.cfg.scheduled_interval_min = next;
            g_app.cfg.scheduled_anchor_unix = sv_now_unix_sec();
            format_numeric_edit_from_cfg(EDIT_SCHED_INTERVAL);
            sv_config_save(&g_app.cfg, nullptr);
            notify_agent_reload_async();
            break;
        }
        case DD_SCHED_TIME_PRESET: {
            int hr = val / 60;
            int mn = val % 60;
            if (hr < 0) hr = 0;
            if (hr > 23) hr = 23;
            if (mn < 0) mn = 0;
            if (mn > 59) mn = 59;
            g_app.cfg.scheduled_hour = hr;
            g_app.cfg.scheduled_minute = mn;
            g_app.cfg.scheduled_anchor_unix = sv_now_unix_sec();
            format_numeric_edit_from_cfg(EDIT_SCHED_HOUR);
            format_numeric_edit_from_cfg(EDIT_SCHED_MIN);
            sv_config_save(&g_app.cfg, nullptr);
            notify_agent_reload_async();
            break;
        }
        case DD_LOG_FILTER:
            g_app.log_filter = val;
            g_app.scroll_y[TAB_LOGS] = 0;
            break;
        case DD_THEME_MODE:
            g_app.cfg.theme = (SvThemeMode)val;
            ui_renderer_apply_mica(g_app.hwnd, ui_app_is_dark());
            sv_config_save(&g_app.cfg, nullptr);
            break;
        default: break;
    }
}

static void launch_restore_for_version(const SvBackupVersion *ver) {
    if (!ver) return;
    bool force = false;
    if (sv_restore_check_conflict(&g_app.cfg, &g_app.launcher, ver)) {
        int ans = MessageBoxW(g_app.hwnd, L"检测到本地当前存档比此备份更新，确定要覆盖还原吗？",
                              L"Game Saver 还原冲突确认", MB_YESNO | MB_ICONWARNING);
        if (ans != IDYES) return;
        force = true;
    }
    WorkerJob *job = (WorkerJob *)calloc(1, sizeof(WorkerJob));
    if (!job) return;
    job->task = WTASK_RESTORE_ONE;
    job->cfg = g_app.cfg;
    job->bool_arg1 = force;
    job->restore_ver = clone_backup_version(ver);
    job->has_restore_ver = true;
    clone_launcher_info(&g_app.launcher, &job->launcher_copy);
    job->has_launcher_copy = true;
    spawn_worker_job(job, "正在后台还原存档...");
}

static void execute_hit(const HitBox *hb) {
    switch (hb->act) {
        case ACT_NAV_TAB:
            g_app.open_dd = DD_NONE;
            g_app.tab = (UiTab)hb->idx;
            if (g_app.tab == TAB_RESTORE) reload_backups_and_sync_state();
            if (g_app.tab == TAB_CLOUD) refresh_local_cloud_detection();
            if (g_app.tab == TAB_LOGS) reload_log_cache();
            if (g_app.tab == TAB_SETTINGS) poll_agent_status_async();
            break;
        case ACT_TOGGLE_DROPDOWN: {
            DropdownId clicked = (DropdownId)hb->idx;
            g_app.open_dd = (g_app.open_dd == clicked) ? DD_NONE : clicked;
            break;
        }
        case ACT_SELECT_DROPDOWN:
            apply_dropdown_selection(g_app.open_dd, hb->idx);
            g_app.open_dd = DD_NONE;
            break;
        case ACT_CLOSE_DROPDOWN:
            g_app.open_dd = DD_NONE;
            break;
        case ACT_CAPTION_MIN: ShowWindow(g_app.hwnd, SW_MINIMIZE); break;
        case ACT_CAPTION_MAX: ShowWindow(g_app.hwnd, IsZoomed(g_app.hwnd) ? SW_RESTORE : SW_MAXIMIZE); break;
        case ACT_CAPTION_CLOSE: PostMessageW(g_app.hwnd, WM_CLOSE, 0, 0); break;
        case ACT_THEME_TOGGLE:
            g_app.cfg.theme = ui_app_is_dark() ? SV_THEME_LIGHT : SV_THEME_DARK;
            ui_renderer_apply_mica(g_app.hwnd, ui_app_is_dark());
            sv_config_save(&g_app.cfg, nullptr);
            break;
        case ACT_FOCUS_EDIT:
            set_focused_edit(hb->idx - EDIT_SEARCH);
            break;
        case ACT_SCAN_FAST:
        case ACT_SCAN_DEEP:
            start_async_scan(true, false, "正在扫描本机全部游戏存档...");
            break;
        case ACT_UPDATE_DB:
            start_simple_task(WTASK_UPDATE_DB, "正在从 PCGamingWiki/Ludusavi 下载最新游戏库...");
            break;
        case ACT_BACKUP_ALL: {
            if (g_app.detected_count == 0) {
                show_toast(0, "暂无可备份的游戏");
                break;
            }
            WorkerJob *job = (WorkerJob *)calloc(1, sizeof(WorkerJob));
            if (!job) break;
            job->task = WTASK_BACKUP_ALL;
            job->cfg = g_app.cfg;
            job->batch_games = (SvDetectedGame *)calloc(g_app.detected_count, sizeof(SvDetectedGame));
            if (!job->batch_games) { free(job); break; }
            for (size_t i = 0; i < g_app.detected_count; ++i) {
                job->batch_games[i] = clone_detected_game(&g_app.detected[i]);
            }
            job->batch_count = g_app.detected_count;
            spawn_worker_job(job, "正在并行批量备份所有检测到存档的游戏...");
            break;
        }
        case ACT_BACKUP_ONE:
            if (hb->idx >= 0 && hb->idx < (int)g_app.detected_count) {
                WorkerJob *job = (WorkerJob *)calloc(1, sizeof(WorkerJob));
                if (!job) break;
                job->task = WTASK_BACKUP_ONE;
                job->cfg = g_app.cfg;
                job->single_game = clone_detected_game(&g_app.detected[hb->idx]);
                job->has_single_game = true;
                const char *nm = g_app.detected[hb->idx].entry.zh_cn[0]
                                     ? g_app.detected[hb->idx].entry.zh_cn
                                     : g_app.detected[hb->idx].entry.title;
                char msg[160];
                snprintf(msg, sizeof(msg), "正在后台备份《%.80s》...", nm);
                spawn_worker_job(job, msg);
            }
            break;
        case ACT_OPEN_SAVE_DIR:
            if (hb->idx >= 0 && hb->idx < (int)g_app.detected_count && g_app.detected[hb->idx].path_count > 0) {
                const char *p = g_app.detected[hb->idx].paths[0].resolved;
                char dir[SV_MAX_PATH];
                if (g_app.detected[hb->idx].paths[0].type == SV_PATH_FILE) sv_path_dirname(dir, sizeof(dir), p);
                else sv_strlcpy(dir, p, sizeof(dir));
                wchar_t *wd = sv_utf8_to_wide(dir);
                if (wd) { ShellExecuteW(nullptr, L"open", wd, nullptr, nullptr, SW_SHOWNORMAL); free(wd); }
            }
            break;
        case ACT_JUMP_RESTORE_GAME: {
            reload_backups_and_sync_state();
            char clean_id[SV_MAX_ID];
            sv_strlcpy(clean_id, hb->str_arg, sizeof(clean_id));
            for (char *p = clean_id; *p; ++p) if (*p == ':') *p = '_';
            int found_gi = -1;
            for (size_t gi = 0; gi < g_app.backup_group_count; ++gi) {
                if (sv_strcasecmp(g_app.backups[gi].game_id, clean_id) == 0) {
                    found_gi = (int)gi;
                    break;
                }
            }
            g_app.tab = TAB_RESTORE;
            g_app.scroll_y[TAB_RESTORE] = 0;
            if (found_gi >= 0) {
                g_app.selected_restore_group = found_gi;
                g_app.selected_restore_version = 0;
            } else {
                show_toast(0, "该游戏暂无本地备份记录，请先点击「立即备份」");
            }
            break;
        }
        case ACT_SELECT_RESTORE_GAME:
            g_app.selected_restore_group = hb->idx;
            g_app.selected_restore_version = (hb->idx >= 0 && hb->idx < (int)g_app.backup_group_count &&
                                              g_app.backups[hb->idx].version_count > 0) ? 0 : -1;
            g_app.scroll_y[TAB_RESTORE] = 0;
            break;
        case ACT_SELECT_RESTORE_VER:
            g_app.selected_restore_version = hb->idx;
            break;
        case ACT_PIN_VERSION:
            if (g_app.selected_restore_group >= 0 && g_app.selected_restore_group < (int)g_app.backup_group_count) {
                SvBackupGameGroup *g = &g_app.backups[g_app.selected_restore_group];
                if (hb->idx >= 0 && hb->idx < (int)g->version_count) {
                    sv_set_backup_pin(&g->versions[hb->idx], !g->versions[hb->idx].is_permanent);
                }
            }
            break;
        case ACT_OPEN_BACKUP_DIR:
            if (g_app.selected_restore_group >= 0 && g_app.selected_restore_group < (int)g_app.backup_group_count) {
                const SvBackupGameGroup *g = &g_app.backups[g_app.selected_restore_group];
                if (hb->idx >= 0 && hb->idx < (int)g->version_count) {
                    wchar_t *wd = sv_utf8_to_wide(g->versions[hb->idx].full_path);
                    if (wd) { ShellExecuteW(nullptr, L"open", wd, nullptr, nullptr, SW_SHOWNORMAL); free(wd); }
                }
            }
            break;
        case ACT_RESTORE_VERSION:
            if (g_app.selected_restore_group >= 0 && g_app.selected_restore_group < (int)g_app.backup_group_count) {
                const SvBackupGameGroup *g = &g_app.backups[g_app.selected_restore_group];
                if (hb->idx >= 0 && hb->idx < (int)g->version_count) {
                    g_app.selected_restore_version = hb->idx;
                    launch_restore_for_version(&g->versions[hb->idx]);
                }
            }
            break;
        case ACT_RESTORE_SELECTED:
            if (g_app.selected_restore_group >= 0 && g_app.selected_restore_group < (int)g_app.backup_group_count) {
                const SvBackupGameGroup *g = &g_app.backups[g_app.selected_restore_group];
                int vi = g_app.selected_restore_version;
                if (vi >= 0 && vi < (int)g->version_count) {
                    launch_restore_for_version(&g->versions[vi]);
                } else {
                    show_toast(0, "请先选择一个备份版本");
                }
            }
            break;
        case ACT_DEL_VERSION:
            if (g_app.selected_restore_group >= 0 && g_app.selected_restore_group < (int)g_app.backup_group_count) {
                const SvBackupGameGroup *g = &g_app.backups[g_app.selected_restore_group];
                if (hb->idx >= 0 && hb->idx < (int)g->version_count) {
                    sv_delete_backup_version(&g->versions[hb->idx]);
                    reload_backups_and_sync_state();
                    show_toast(0, "已删除备份版本");
                }
            }
            break;
        case ACT_SYNC_ONE_GAME: {
            WorkerJob *job = (WorkerJob *)calloc(1, sizeof(WorkerJob));
            if (!job) break;
            job->task = WTASK_SYNC_ONE;
            job->cfg = g_app.cfg;
            job->sync_mode = g_app.cfg.sync_mode;
            sv_strlcpy(job->str_arg, hb->str_arg, sizeof(job->str_arg));
            spawn_worker_job(job, "正在同步此游戏到云端...");
            break;
        }
        case ACT_BROWSE_CUSTOM_DIR:
            if (pick_folder_dialog(g_app.hwnd, L"选择游戏存档目录", g_app.custom_path, sizeof(g_app.custom_path))) {
                set_edit_text_utf8(EDIT_CUSTOM_PATH, g_app.custom_path);
            }
            break;
        case ACT_BROWSE_CUSTOM_FILE:
            if (pick_file_dialog(g_app.hwnd, false, L"所有文件\0*.*\0", nullptr, "", g_app.custom_path, sizeof(g_app.custom_path))) {
                set_edit_text_utf8(EDIT_CUSTOM_PATH, g_app.custom_path);
            }
            break;
        case ACT_BROWSE_CUSTOM_POSTER:
            if (pick_file_dialog(g_app.hwnd, false, L"图片文件 (*.jpg;*.png;*.webp;*.bmp)\0*.jpg;*.jpeg;*.png;*.webp;*.bmp\0",
                                 nullptr, "", g_app.custom_poster, sizeof(g_app.custom_poster))) {
                set_edit_text_utf8(EDIT_CUSTOM_POSTER, g_app.custom_poster);
            }
            break;
        case ACT_INSERT_PLACEHOLDER: {
            char cur[SV_MAX_PATH];
            sv_strlcpy(cur, g_app.custom_path, sizeof(cur));
            size_t cl = strlen(cur);
            if (cl > 0 && cur[cl - 1] != '\\' && cur[cl - 1] != '/') {
                snprintf(g_app.custom_path, sizeof(g_app.custom_path), "%.900s\\%.63s\\", cur, hb->str_arg);
            } else {
                snprintf(g_app.custom_path, sizeof(g_app.custom_path), "%.900s%.63s\\", cur, hb->str_arg);
            }
            set_edit_text_utf8(EDIT_CUSTOM_PATH, g_app.custom_path);
            break;
        }
        case ACT_ADD_CUSTOM_GAME: {
            if (!g_app.custom_title[0] || (!g_app.custom_path[0] && !g_app.custom_reg[0])) {
                show_toast(2, "请填写游戏名称和至少一个存档/注册表路径");
                break;
            }
            SvGameEntry *next = (SvGameEntry *)realloc(g_app.custom_games, (g_app.custom_count + 1) * sizeof(SvGameEntry));
            if (next) {
                g_app.custom_games = next;
                SvGameEntry *cg = &g_app.custom_games[g_app.custom_count];
                memset(cg, 0, sizeof(*cg));
                sv_strlist_init(&cg->win_templates);
                sv_strlist_init(&cg->reg_templates);
                sv_strlist_init(&cg->exe_names);
                snprintf(cg->id, sizeof(cg->id), "custom_%llu", (unsigned long long)sv_now_unix_ms());
                sv_strlcpy(cg->title, g_app.custom_title, sizeof(cg->title));
                sv_strlcpy(cg->platform, "Custom", sizeof(cg->platform));
                sv_strlcpy(cg->poster_path, g_app.custom_poster, sizeof(cg->poster_path));
                cg->is_custom = true;
                cg->auto_monitor = true;
                if (g_app.custom_path[0]) sv_strlist_push(&cg->win_templates, g_app.custom_path);
                if (g_app.custom_reg[0]) sv_strlist_push(&cg->reg_templates, g_app.custom_reg);
                if (g_app.custom_exe[0]) sv_strlist_push(&cg->exe_names, g_app.custom_exe);
                ++g_app.custom_count;
                sv_custom_games_save(nullptr, g_app.custom_games, g_app.custom_count);
                g_app.custom_title[0] = g_app.custom_exe[0] = g_app.custom_path[0] = g_app.custom_reg[0] = g_app.custom_poster[0] = '\0';
                sync_edits_from_state();
                notify_agent_reload_async();
                start_async_scan(false, false, "已保存自定义游戏，正在刷新检测...");
            }
            break;
        }
        case ACT_DEL_CUSTOM_GAME:
            if (hb->idx >= 0 && hb->idx < (int)g_app.custom_count) {
                sv_game_entry_free(&g_app.custom_games[hb->idx]);
                for (size_t k = (size_t)hb->idx; k + 1 < g_app.custom_count; ++k) {
                    g_app.custom_games[k] = g_app.custom_games[k + 1];
                }
                --g_app.custom_count;
                sv_custom_games_save(nullptr, g_app.custom_games, g_app.custom_count);
                notify_agent_reload_async();
                start_async_scan(false, true, nullptr);
                show_toast(0, "已删除自定义游戏");
            }
            break;
        case ACT_TOGGLE_EXPORT_CFG: g_app.export_include_cfg = !g_app.export_include_cfg; break;
        case ACT_TOGGLE_EXPORT_SEC: g_app.export_include_sec = !g_app.export_include_sec; break;
        case ACT_EXPORT_LIVE_GAME_ZIP:
            if (hb->idx >= 0 && hb->idx < (int)g_app.detected_count) {
                const SvDetectedGame *dg = &g_app.detected[hb->idx];
                const char *nm = dg->entry.zh_cn[0] ? dg->entry.zh_cn : dg->entry.title;
                char clean_nm[128], ver[32], init_nm[192], out_zip[SV_MAX_PATH];
                sv_strlcpy(clean_nm, nm, sizeof(clean_nm));
                for (char *p = clean_nm; *p; ++p) {
                    if (*p == ':' || *p == '/' || *p == '\\' || *p == '*' || *p == '?' || *p == '"' || *p == '<' || *p == '>' || *p == '|') *p = '_';
                }
                sv_format_version_now(ver, sizeof(ver));
                snprintf(init_nm, sizeof(init_nm), "%s-%s.zip", clean_nm, ver);
                if (pick_file_dialog(g_app.hwnd, true, L"ZIP 压缩包 (*.zip)\0*.zip\0", L"zip", init_nm, out_zip, sizeof(out_zip))) {
                    WorkerJob *job = (WorkerJob *)calloc(1, sizeof(WorkerJob));
                    if (!job) break;
                    job->task = WTASK_EXPORT_LIVE_ZIP;
                    job->cfg = g_app.cfg;
                    job->single_game = clone_detected_game(dg);
                    job->has_single_game = true;
                    sv_strlcpy(job->str_arg, out_zip, sizeof(job->str_arg));
                    char msg[192];
                    snprintf(msg, sizeof(msg), "正在导出《%.80s》存档压缩包...", nm);
                    spawn_worker_job(job, msg);
                }
            }
            break;
        case ACT_EXPORT_GAME_BACKUPS_ZIP:
            if (g_app.selected_restore_group >= 0 && g_app.selected_restore_group < (int)g_app.backup_group_count) {
                const SvBackupGameGroup *g = &g_app.backups[g_app.selected_restore_group];
                char clean_nm[128], ver[32], init_nm[192], out_zip[SV_MAX_PATH];
                sv_strlcpy(clean_nm, g->game_title[0] ? g->game_title : g->game_id, sizeof(clean_nm));
                for (char *p = clean_nm; *p; ++p) {
                    if (*p == ':' || *p == '/' || *p == '\\' || *p == '*' || *p == '?' || *p == '"' || *p == '<' || *p == '>' || *p == '|') *p = '_';
                }
                sv_format_version_now(ver, sizeof(ver));
                snprintf(init_nm, sizeof(init_nm), "%s-全部历史备份-%s.zip", clean_nm, ver);
                if (pick_file_dialog(g_app.hwnd, true, L"ZIP 压缩包 (*.zip)\0*.zip\0", L"zip", init_nm, out_zip, sizeof(out_zip))) {
                    WorkerJob *job = (WorkerJob *)calloc(1, sizeof(WorkerJob));
                    if (!job) break;
                    job->task = WTASK_EXPORT_GAME_ZIP;
                    job->cfg = g_app.cfg;
                    sv_strlcpy(job->game_id_arg, g->game_id, sizeof(job->game_id_arg));
                    sv_strlcpy(job->str_arg, out_zip, sizeof(job->str_arg));
                    spawn_worker_job(job, "正在打包导出该游戏全部历史版本...");
                }
            }
            break;
        case ACT_EXPORT_VERSION_ZIP:
            if (g_app.selected_restore_group >= 0 && g_app.selected_restore_group < (int)g_app.backup_group_count) {
                const SvBackupGameGroup *g = &g_app.backups[g_app.selected_restore_group];
                if (hb->idx >= 0 && hb->idx < (int)g->version_count) {
                    const SvBackupVersion *v = &g->versions[hb->idx];
                    char clean_nm[128], init_nm[192], out_zip[SV_MAX_PATH];
                    sv_strlcpy(clean_nm, g->game_title[0] ? g->game_title : g->game_id, sizeof(clean_nm));
                    for (char *p = clean_nm; *p; ++p) {
                        if (*p == ':' || *p == '/' || *p == '\\' || *p == '*' || *p == '?' || *p == '"' || *p == '<' || *p == '>' || *p == '|') *p = '_';
                    }
                    snprintf(init_nm, sizeof(init_nm), "%s-%s.zip", clean_nm, v->version_id);
                    if (pick_file_dialog(g_app.hwnd, true, L"ZIP 压缩包 (*.zip)\0*.zip\0", L"zip", init_nm, out_zip, sizeof(out_zip))) {
                        WorkerJob *job = (WorkerJob *)calloc(1, sizeof(WorkerJob));
                        if (!job) break;
                        job->task = WTASK_EXPORT_VERSION_ZIP;
                        job->cfg = g_app.cfg;
                        job->restore_ver = clone_backup_version(v);
                        job->has_restore_ver = true;
                        sv_strlcpy(job->str_arg, out_zip, sizeof(job->str_arg));
                        spawn_worker_job(job, "正在导出所选历史版本 ZIP...");
                    }
                }
            }
            break;
        case ACT_EXPORT_ARCHIVE: {
            char out_zip[SV_MAX_PATH], init_nm[64], ver[32];
            sv_format_version_now(ver, sizeof(ver));
            snprintf(init_nm, sizeof(init_nm), "GameSaver-Export-%s.zip", ver);
            if (pick_file_dialog(g_app.hwnd, true, L"ZIP 压缩包 (*.zip)\0*.zip\0Game Saver 归档 (*.svb)\0*.svb\0", L"zip", init_nm, out_zip, sizeof(out_zip))) {
                WorkerJob *job = (WorkerJob *)calloc(1, sizeof(WorkerJob));
                if (!job) break;
                job->task = WTASK_EXPORT_ARCHIVE;
                job->cfg = g_app.cfg;
                job->bool_arg1 = g_app.export_include_cfg;
                job->bool_arg2 = g_app.export_include_sec;
                sv_strlcpy(job->str_arg, out_zip, sizeof(job->str_arg));
                spawn_worker_job(job, "正在打包导出存档压缩包...");
            }
            break;
        }
        case ACT_IMPORT_ARCHIVE: {
            char in_zip[SV_MAX_PATH];
            if (pick_file_dialog(g_app.hwnd, false, L"ZIP / Game Saver 归档 (*.zip;*.svb)\0*.zip;*.svb\0", L"zip", "", in_zip, sizeof(in_zip))) {
                WorkerJob *job = (WorkerJob *)calloc(1, sizeof(WorkerJob));
                if (!job) break;
                job->task = WTASK_IMPORT_ARCHIVE;
                job->cfg = g_app.cfg;
                sv_strlcpy(job->str_arg, in_zip, sizeof(job->str_arg));
                spawn_worker_job(job, "正在从压缩包导入存档...");
            }
            break;
        }
        case ACT_TOGGLE_REDUNDANT_CLOUD:
            g_app.cfg.redundant_cloud_backup = !g_app.cfg.redundant_cloud_backup;
            if (!g_app.cfg.redundant_cloud_backup) {
                sync_active_cloud_fallback(&g_app.cfg);
                if (g_app.cfg.active_cloud != SV_CLOUD_NONE) {
                    set_cloud_provider_enabled(g_app.cfg.active_cloud, true);
                }
            }
            sv_config_save(&g_app.cfg, nullptr);
            notify_agent_reload_async();
            show_toast(0, g_app.cfg.redundant_cloud_backup
                              ? "已开启多重备份：存档将备份到多个已启用网盘"
                              : "已关闭多重备份：恢复单网盘模式");
            break;
        case ACT_TOGGLE_SCHED_ENABLED:
            g_app.cfg.scheduled_sync_enabled = !g_app.cfg.scheduled_sync_enabled;
            if (g_app.cfg.scheduled_sync_enabled) {
                g_app.cfg.scheduled_anchor_unix = sv_now_unix_sec();
            }
            sv_config_save(&g_app.cfg, nullptr);
            notify_agent_reload_async();
            show_toast(0, g_app.cfg.scheduled_sync_enabled
                              ? "已开启定时同步 / 上传备份"
                              : "已关闭定时同步 / 上传备份");
            break;
        case ACT_RUN_SCHED_NOW: {
            if (g_app.agent_status.connected && g_app.agent_status.sched_running) {
                show_toast(0, "后台定时任务正在执行中...");
                break;
            }
            if (InterlockedCompareExchange(&g_app.sched_worker_busy, 1, 0) != 0) {
                show_toast(0, "定时任务正在执行中...");
                break;
            }
            sv_config_save(&g_app.cfg, nullptr);
            WorkerJob *job = (WorkerJob *)calloc(1, sizeof(WorkerJob));
            if (!job) {
                InterlockedExchange(&g_app.sched_worker_busy, 0);
                break;
            }
            job->task = WTASK_SCHEDULED_RUN;
            job->cfg = g_app.cfg;
            job->sync_mode = (g_app.cfg.scheduled_action == SV_SCHED_CLOUD_SYNC_BIDIR)
                                 ? SV_SYNC_BIDIRECTIONAL : SV_SYNC_INCREMENTAL;
            clone_launcher_info(&g_app.launcher, &job->launcher_copy);
            job->has_launcher_copy = true;
            job->custom_copy = clone_game_entries(g_app.custom_games, g_app.custom_count);
            job->custom_copy_cnt = g_app.custom_count;
            spawn_worker_job(job, "正在执行定时同步 / 上传备份...");
            break;
        }
        case ACT_SYNC_ALL_NOW: {
            sv_config_save(&g_app.cfg, nullptr);
            WorkerJob *job = (WorkerJob *)calloc(1, sizeof(WorkerJob));
            if (!job) break;
            job->task = WTASK_SYNC_ALL;
            job->cfg = g_app.cfg;
            job->sync_mode = g_app.cfg.sync_mode;
            job->sync_provider = SV_CLOUD_NONE;
            const char *busy = g_app.cfg.redundant_cloud_backup
                                   ? (g_app.cfg.sync_mode == SV_SYNC_INCREMENTAL
                                          ? "正在向多个已启用网盘执行多重备份（按保留上限清理旧版）..."
                                          : "正在执行多网盘双向同步（保留最新备份并清理旧版）...")
                                   : (g_app.cfg.sync_mode == SV_SYNC_INCREMENTAL
                                          ? "正在向当前主网盘执行备份（按保留上限清理旧版）..."
                                          : "正在向当前主网盘执行双向同步（保留最新备份并清理旧版）...");
            spawn_worker_job(job, busy);
            break;
        }
        case ACT_TOGGLE_WD:
            set_cloud_provider_enabled(SV_CLOUD_WEBDAV, !g_app.cfg.webdav.enabled);
            sv_config_save(&g_app.cfg, nullptr);
            notify_agent_reload_async();
            break;
        case ACT_TEST_WD:
            sv_config_save(&g_app.cfg, nullptr);
            start_simple_task(WTASK_TEST_WD, "正在测试 WebDAV 连接...");
            break;
        case ACT_SYNC_WD: {
            set_cloud_provider_enabled(SV_CLOUD_WEBDAV, true);
            sv_config_save(&g_app.cfg, nullptr);
            WorkerJob *job = (WorkerJob *)calloc(1, sizeof(WorkerJob));
            if (!job) break;
            job->task = WTASK_SYNC_ALL;
            job->cfg = g_app.cfg;
            job->sync_mode = g_app.cfg.sync_mode;
            job->sync_provider = SV_CLOUD_WEBDAV;
            spawn_worker_job(job, "正在同步到 WebDAV...");
            break;
        }
        case ACT_TOGGLE_OD:
            set_cloud_provider_enabled(SV_CLOUD_ONEDRIVE, !g_app.cfg.onedrive.enabled);
            sv_config_save(&g_app.cfg, nullptr);
            notify_agent_reload_async();
            break;
        case ACT_QUICK_OD:
            sv_config_save(&g_app.cfg, nullptr);
            start_simple_task(WTASK_QUICK_OD, "正在打开浏览器，请登录微软账号授权 OneDrive...");
            break;
        case ACT_PICK_OD_DIR: {
            char dir[SV_MAX_PATH] = "";
            if (pick_folder_dialog(g_app.hwnd, L"选择本机 OneDrive 同步目录", dir, sizeof(dir))) {
                char msg[256] = "";
                SvStatus st = sv_onedrive_bind_local_dir(&g_app.cfg.onedrive, dir, msg, sizeof(msg));
                if (st == SV_OK) set_cloud_provider_enabled(SV_CLOUD_ONEDRIVE, true);
                sv_config_save(&g_app.cfg, nullptr);
                notify_agent_reload_async();
                sync_edits_from_state();
                show_toast(st == SV_OK ? 1 : 2, msg);
            }
            break;
        }
        case ACT_DISCONNECT_OD:
            memset(&g_app.cfg.onedrive, 0, sizeof(g_app.cfg.onedrive));
            sv_strlcpy(g_app.cfg.onedrive.remote_folder, "game_saver", sizeof(g_app.cfg.onedrive.remote_folder));
            sync_active_cloud_fallback(&g_app.cfg);
            sv_config_save(&g_app.cfg, nullptr);
            notify_agent_reload_async();
            sync_edits_from_state();
            refresh_local_cloud_detection();
            show_toast(0, "已解绑 OneDrive");
            break;
        case ACT_AUTH_OD:
            sv_config_save(&g_app.cfg, nullptr);
            start_simple_task(WTASK_AUTH_OD, "已打开浏览器，请完成 OneDrive 登录授权...");
            break;
        case ACT_TEST_OD:
            start_simple_task(WTASK_TEST_OD, "正在验证 OneDrive 连接...");
            break;
        case ACT_SYNC_OD: {
            set_cloud_provider_enabled(SV_CLOUD_ONEDRIVE, true);
            sv_config_save(&g_app.cfg, nullptr);
            WorkerJob *job = (WorkerJob *)calloc(1, sizeof(WorkerJob));
            if (!job) break;
            job->task = WTASK_SYNC_ALL;
            job->cfg = g_app.cfg;
            job->sync_mode = g_app.cfg.sync_mode;
            job->sync_provider = SV_CLOUD_ONEDRIVE;
            spawn_worker_job(job, "正在同步到 OneDrive...");
            break;
        }
        case ACT_TOGGLE_OD_ADV:
            g_app.od_show_advanced = !g_app.od_show_advanced;
            break;
        case ACT_TOGGLE_GD:
            set_cloud_provider_enabled(SV_CLOUD_GDRIVE, !g_app.cfg.gdrive.enabled);
            sv_config_save(&g_app.cfg, nullptr);
            notify_agent_reload_async();
            break;
        case ACT_QUICK_GD:
            sv_config_save(&g_app.cfg, nullptr);
            start_simple_task(WTASK_QUICK_GD, "正在打开浏览器，请登入 Google 账号授权云端同步...");
            break;
        case ACT_PICK_GD_DIR: {
            char dir[SV_MAX_PATH] = "";
            if (pick_folder_dialog(g_app.hwnd, L"选择本机 Google Drive 同步目录", dir, sizeof(dir))) {
                char msg[256] = "";
                SvStatus st = sv_gdrive_bind_local_dir(&g_app.cfg.gdrive, dir, msg, sizeof(msg));
                if (st == SV_OK) set_cloud_provider_enabled(SV_CLOUD_GDRIVE, true);
                sv_config_save(&g_app.cfg, nullptr);
                notify_agent_reload_async();
                sync_edits_from_state();
                show_toast(st == SV_OK ? 1 : 2, msg);
            }
            break;
        }
        case ACT_DISCONNECT_GD:
            memset(&g_app.cfg.gdrive, 0, sizeof(g_app.cfg.gdrive));
            sv_strlcpy(g_app.cfg.gdrive.remote_folder, "game_saver", sizeof(g_app.cfg.gdrive.remote_folder));
            sync_active_cloud_fallback(&g_app.cfg);
            sv_config_save(&g_app.cfg, nullptr);
            notify_agent_reload_async();
            sync_edits_from_state();
            refresh_local_cloud_detection();
            show_toast(0, "已解绑 Google Drive");
            break;
        case ACT_IMPORT_GD_JSON: {
            char jpath[SV_MAX_PATH];
            if (pick_file_dialog(g_app.hwnd, false, L"Google OAuth JSON (*.json)\0*.json\0", L"json", "", jpath, sizeof(jpath))) {
                char err[256] = "";
                if (sv_gdrive_import_oauth_json(jpath, &g_app.cfg.gdrive, err, sizeof(err))) {
                    sv_config_save(&g_app.cfg, nullptr);
                    sync_edits_from_state();
                    start_simple_task(WTASK_AUTH_GD, "已导入凭证并打开浏览器，请完成 Google Drive 登录...");
                } else {
                    show_toast(2, err);
                }
            }
            break;
        }
        case ACT_AUTH_GD:
            sv_config_save(&g_app.cfg, nullptr);
            start_simple_task(WTASK_AUTH_GD, "已打开浏览器，请完成 Google Drive 登录授权...");
            break;
        case ACT_TEST_GD:
            start_simple_task(WTASK_TEST_GD, "正在验证 Google Drive 连接...");
            break;
        case ACT_SYNC_GD: {
            set_cloud_provider_enabled(SV_CLOUD_GDRIVE, true);
            sv_config_save(&g_app.cfg, nullptr);
            WorkerJob *job = (WorkerJob *)calloc(1, sizeof(WorkerJob));
            if (!job) break;
            job->task = WTASK_SYNC_ALL;
            job->cfg = g_app.cfg;
            job->sync_mode = g_app.cfg.sync_mode;
            job->sync_provider = SV_CLOUD_GDRIVE;
            spawn_worker_job(job, "正在同步到 Google Drive...");
            break;
        }
        case ACT_TOGGLE_GD_ADV:
            g_app.gd_show_advanced = !g_app.gd_show_advanced;
            break;
        case ACT_AGENT_START_STOP:
            if (g_app.agent_status.connected) {
                start_simple_task(WTASK_AGENT_STOP, "正在停止后台自动运行...");
            } else {
                start_simple_task(WTASK_AGENT_START, "正在启动后台自动运行...");
            }
            break;
        case ACT_AGENT_PAUSE_RESUME: {
            WorkerJob *job = (WorkerJob *)calloc(1, sizeof(WorkerJob));
            if (job) {
                job->task = WTASK_AGENT_PAUSE_RESUME;
                job->bool_arg1 = g_app.agent_status.paused;
                spawn_worker_job(job, nullptr);
            }
            break;
        }
        case ACT_OPEN_GLOBAL_BACKUP_DIR: {
            wchar_t *path = sv_utf8_to_wide(g_app.cfg.backup_dir);
            if (!path || !sv_dir_exists(g_app.cfg.backup_dir) ||
                (INT_PTR)ShellExecuteW(g_app.hwnd, L"open", path, nullptr, nullptr, SW_SHOWNORMAL) <= 32)
                show_toast(2, "无法打开本机备份文件夹");
            free(path);
            break;
        }
        case ACT_BROWSE_BACKUP_DIR: {
            char path[SV_MAX_PATH] = "";
            if (pick_folder_dialog(g_app.hwnd, L"选择备份存储目录", path, sizeof(path)))
                commit_backup_directory(path);
            break;
        }
        case ACT_TOGGLE_AUTOSTART: {
            g_app.cfg.monitor_autostart = !g_app.cfg.monitor_autostart;
            char exe_dir[SV_MAX_PATH], ag_exe[SV_MAX_PATH];
            sv_get_exe_dir(exe_dir, sizeof(exe_dir));
            sv_path_join(ag_exe, sizeof(ag_exe), exe_dir, "gamesaver_agent.exe");
            sv_set_agent_autostart(g_app.cfg.monitor_autostart, ag_exe);
            sv_config_save(&g_app.cfg, nullptr);
            break;
        }
        case ACT_TOGGLE_AUTOSYNC:
            g_app.cfg.auto_sync_after_backup = !g_app.cfg.auto_sync_after_backup;
            sv_config_save(&g_app.cfg, nullptr);
            notify_agent_reload_async();
            break;
        case ACT_TOGGLE_NOTIFY:
            g_app.cfg.monitor_notify = !g_app.cfg.monitor_notify;
            sv_config_save(&g_app.cfg, nullptr);
            notify_agent_reload_async();
            break;
        case ACT_TOGGLE_ALL_ACCOUNTS:
            g_app.cfg.backup_all_accounts = !g_app.cfg.backup_all_accounts;
            sv_config_save(&g_app.cfg, nullptr);
            notify_agent_reload_async();
            start_async_scan(false, true, nullptr);
            break;
        case ACT_LOG_REFRESH:
            reload_log_cache();
            show_toast(0, "已刷新运行日志");
            break;
        case ACT_LOG_COPY_ALL:
            if (!g_app.log_cache) reload_log_cache();
            if (g_app.log_cache && g_app.log_cache[0]) {
                wchar_t *ws = sv_utf8_to_wide(g_app.log_cache);
                if (ws) {
                    size_t bytes = (wcslen(ws) + 1) * sizeof(wchar_t);
                    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, bytes);
                    if (hg) {
                        void *dst = GlobalLock(hg);
                        if (dst) { memcpy(dst, ws, bytes); GlobalUnlock(hg); }
                        if (OpenClipboard(g_app.hwnd)) {
                            EmptyClipboard();
                            SetClipboardData(CF_UNICODETEXT, hg);
                            CloseClipboard();
                            show_toast(1, "已复制全部日志到剪贴板");
                        } else {
                            GlobalFree(hg);
                        }
                    }
                    free(ws);
                }
            } else {
                show_toast(0, "当前暂无日志可复制");
            }
            break;
        case ACT_LOG_OPEN_FILE: {
            char lp[SV_MAX_PATH] = "";
            sv_log_get_path(lp, sizeof(lp));
            if (!sv_file_exists(lp)) SV_LOG_INFO("系统", "日志文件初始化");
            wchar_t *wlp = sv_utf8_to_wide(lp);
            if (wlp) { ShellExecuteW(nullptr, L"open", wlp, nullptr, nullptr, SW_SHOWNORMAL); free(wlp); }
            break;
        }
        case ACT_LOG_CLEAR:
            sv_log_clear();
            reload_log_cache();
            g_app.scroll_y[TAB_LOGS] = 0;
            show_toast(0, "已清空运行日志");
            break;
        default: break;
    }
    InvalidateRect(g_app.hwnd, nullptr, FALSE);
}

bool ui_app_create(HWND hwnd) {
    memset(&g_app, 0, sizeof(g_app));
    InitializeSRWLock(&g_app.db_lock);
    InitializeSRWLock(&g_app.prog_lock);
    g_app.hwnd = hwnd;
    g_app.focused_edit = -1;
    g_app.export_include_cfg = true;
    g_app.selected_restore_group = -1;
    g_app.selected_restore_version = -1;

    sv_config_load(&g_app.cfg, nullptr);
    sv_launcher_init(&g_app.launcher);
    sv_gamedb_init(&g_app.db);
    sv_gamedb_load(&g_app.db, g_app.cfg.db_path);
    sv_custom_games_load(nullptr, &g_app.custom_games, &g_app.custom_count);
    refresh_local_cloud_detection();

    UINT dpi = GetDpiForWindow(hwnd);
    float scale = (float)dpi / 96.0f;
    RECT rc;
    GetClientRect(hwnd, &rc);
    g_app.win_w = (float)(rc.right - rc.left) / scale;
    g_app.win_h = (float)(rc.bottom - rc.top) / scale;

    ui_renderer_apply_mica(hwnd, ui_app_is_dark());
    if (!ui_renderer_init(&g_app.ren, hwnd, scale)) return false;
    g_app.has_app_icon = ui_load_app_icon_bitmap(&g_app.ren, &g_app.app_icon_bmp);

    sync_edits_from_state();

    // Non-blocking startup: load existing backups right away & scan games asynchronously!
    reload_backups_and_sync_state_ex(false);
    start_async_scan(false, true, nullptr);
    if (g_app.cfg.monitor_enabled) sv_agent_launch_if_needed();
    poll_agent_status_async();
    SetTimer(hwnd, TIMER_AGENT_POLL, 450, nullptr);
    SetTimer(hwnd, TIMER_SCHED_POLL, 5000, nullptr);
    return true;
}

void ui_app_destroy(void) {
    sv_cloud_cancel_oauth();
    HWND hwnd = g_app.hwnd;
    g_app.hwnd = nullptr;
    KillTimer(hwnd, TIMER_AGENT_POLL);
    KillTimer(hwnd, TIMER_TOAST_HIDE);
    KillTimer(hwnd, TIMER_CARET_BLINK);
    KillTimer(hwnd, TIMER_PROG_HIDE);
    KillTimer(hwnd, TIMER_SCHED_POLL);
    free_poster_cache();
    ui_bitmap_free(&g_app.app_icon_bmp);
    free(g_app.log_cache);
    g_app.log_cache = nullptr;
    free(g_app.display_order);
    g_app.display_order = nullptr;
    sv_backup_groups_free(g_app.backups, g_app.backup_group_count);
    sv_detected_games_free(g_app.detected, g_app.detected_count);
    sv_game_entries_free(g_app.custom_games, g_app.custom_count);
    sv_gamedb_free(&g_app.db);
    sv_launcher_free(&g_app.launcher);
    ui_renderer_free(&g_app.ren);
}

void ui_app_on_resize(UINT px_w, UINT px_h, float dpi_scale) {
    g_app.win_w = (float)px_w / dpi_scale;
    g_app.win_h = (float)px_h / dpi_scale;
    ui_renderer_resize(&g_app.ren, px_w, px_h, dpi_scale);
    InvalidateRect(g_app.hwnd, nullptr, FALSE);
}

void ui_app_on_mouse_move(float x, float y) {
    g_app.mouse_x = x;
    g_app.mouse_y = y;
    InvalidateRect(g_app.hwnd, nullptr, FALSE);
}

void ui_app_on_lbutton_down(float x, float y) {
    g_app.mouse_x = x;
    g_app.mouse_y = y;
    g_app.mouse_down = true;
    SetFocus(g_app.hwnd);
    for (int i = g_app.hit_count - 1; i >= 0; --i) {
        const HitBox *hb = &g_app.hits[i];
        if (x >= hb->x && x <= hb->x + hb->w && y >= hb->y && y <= hb->y + hb->h) {
            if (hb->act != ACT_FOCUS_EDIT && g_app.focused_edit >= 0) {
                set_focused_edit(-1);
            }
            execute_hit(hb);
            return;
        }
    }
    if (g_app.focused_edit >= 0) {
        set_focused_edit(-1);
        InvalidateRect(g_app.hwnd, nullptr, FALSE);
    }
}

void ui_app_on_lbutton_up(float x, float y) {
    (void)x; (void)y;
    g_app.mouse_down = false;
}

static void append_utf8_to_focused(const char *utf8) {
    int idx = g_app.focused_edit;
    if (idx < 0 || idx >= EDIT_NUM || !utf8 || !utf8[0]) return;
    EditId id = (EditId)(EDIT_SEARCH + idx);
    char *dst = g_app.edit_bufs[idx];
    size_t max_b = edit_field_max_bytes(id);
    if (max_b >= sizeof(g_app.edit_bufs[idx])) max_b = sizeof(g_app.edit_bufs[idx]) - 1;
    size_t cur = strlen(dst);

    if (is_numeric_edit(id)) {
        for (const char *p = utf8; *p && cur < max_b; ++p) {
            if (*p >= '0' && *p <= '9') dst[cur++] = *p;
        }
        dst[cur] = '\0';
    } else {
        const char *p = utf8;
        while (*p) {
            unsigned char c = (unsigned char)*p;
            size_t clen = 1;
            if ((c & 0xE0) == 0xC0) clen = 2;
            else if ((c & 0xF0) == 0xE0) clen = 3;
            else if ((c & 0xF8) == 0xF0) clen = 4;
            if (c < 0x20 || c == 0x7F) {
                p += 1;
                continue;
            }
            for (size_t k = 1; k < clen; ++k) {
                if (!p[k]) { clen = k; break; }
            }
            if (cur + clen > max_b) break;
            memcpy(dst + cur, p, clen);
            cur += clen;
            p += clen;
        }
        dst[cur] = '\0';
    }
    apply_edit_change(id);
}

void ui_app_on_key_down(WPARAM vk) {
    if (vk == VK_ESCAPE && g_app.open_dd != DD_NONE) {
        g_app.open_dd = DD_NONE;
        InvalidateRect(g_app.hwnd, nullptr, FALSE);
        return;
    }
    if (vk == VK_TAB) {
        int dir = GetKeyState(VK_SHIFT) < 0 ? -1 : 1;
        int start = g_app.focused_edit;
        int cur = (start < 0) ? (dir > 0 ? -1 : 0) : start;
        for (int n = 0; n < EDIT_NUM; ++n) {
            cur = (cur + dir + EDIT_NUM) % EDIT_NUM;
            if (g_app.edit_vis[cur]) {
                set_focused_edit(cur);
                InvalidateRect(g_app.hwnd, nullptr, FALSE);
                return;
            }
        }
        return;
    }

    int idx = g_app.focused_edit;
    if (idx < 0 || idx >= EDIT_NUM) return;
    EditId id = (EditId)(EDIT_SEARCH + idx);
    bool ctrl = GetKeyState(VK_CONTROL) < 0;

    if (vk == VK_RETURN) {
        set_focused_edit(-1);
        InvalidateRect(g_app.hwnd, nullptr, FALSE);
        return;
    }
    if (vk == VK_ESCAPE) {
        if (id == EDIT_BACKUP_DIR) set_edit_text_utf8(EDIT_BACKUP_DIR, g_app.cfg.backup_dir);
        else if (is_numeric_edit(id)) format_numeric_edit_from_cfg(id);
        g_app.focused_edit = -1;
        g_app.caret_visible = false;
        KillTimer(g_app.hwnd, TIMER_CARET_BLINK);
        InvalidateRect(g_app.hwnd, nullptr, FALSE);
        return;
    }
    if (vk == VK_DELETE || (ctrl && (vk == VK_BACK || vk == 'U'))) {
        g_app.edit_bufs[idx][0] = '\0';
        g_app.caret_visible = true;
        apply_edit_change(id);
        InvalidateRect(g_app.hwnd, nullptr, FALSE);
        return;
    }
    if (vk == VK_BACK) {
        char *buf = g_app.edit_bufs[idx];
        size_t len = strlen(buf);
        if (len > 0) {
            while (len > 0 && ((unsigned char)buf[len - 1] & 0xC0) == 0x80) --len;
            if (len > 0) --len;
            buf[len] = '\0';
            apply_edit_change(id);
        }
        g_app.caret_visible = true;
        InvalidateRect(g_app.hwnd, nullptr, FALSE);
        return;
    }
    if (ctrl && vk == 'V') {
        if (OpenClipboard(g_app.hwnd)) {
            HANDLE h = GetClipboardData(CF_UNICODETEXT);
            if (h) {
                const wchar_t *ws = (const wchar_t *)GlobalLock(h);
                if (ws) {
                    char *u8 = sv_wide_to_utf8(ws);
                    GlobalUnlock(h);
                    if (u8) {
                        append_utf8_to_focused(u8);
                        free(u8);
                    }
                }
            }
            CloseClipboard();
        }
        g_app.caret_visible = true;
        InvalidateRect(g_app.hwnd, nullptr, FALSE);
        return;
    }
    if (ctrl && vk == 'C') {
        if (id == EDIT_WD_PASS || id == EDIT_GD_SECRET) return;
        wchar_t *ws = sv_utf8_to_wide(g_app.edit_bufs[idx]);
        if (ws) {
            size_t bytes = (wcslen(ws) + 1) * sizeof(wchar_t);
            HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, bytes);
            if (hg) {
                void *dst = GlobalLock(hg);
                if (dst) { memcpy(dst, ws, bytes); GlobalUnlock(hg); }
                if (OpenClipboard(g_app.hwnd)) {
                    EmptyClipboard();
                    SetClipboardData(CF_UNICODETEXT, hg);
                    CloseClipboard();
                } else {
                    GlobalFree(hg);
                }
            }
            free(ws);
        }
        return;
    }
}

void ui_app_on_char(wchar_t ch) {
    static wchar_t high_surrogate = 0;
    if (g_app.focused_edit < 0 || g_app.focused_edit >= EDIT_NUM) {
        high_surrogate = 0;
        return;
    }
    if (GetKeyState(VK_CONTROL) < 0 || ch < 0x20 || ch == 0x7F) return;

    wchar_t wseq[3] = {0};
    if (ch >= 0xD800 && ch <= 0xDBFF) {
        high_surrogate = ch;
        return;
    } else if (ch >= 0xDC00 && ch <= 0xDFFF && high_surrogate != 0) {
        wseq[0] = high_surrogate;
        wseq[1] = ch;
        high_surrogate = 0;
    } else {
        high_surrogate = 0;
        wseq[0] = ch;
    }

    char u8[16] = "";
    WideCharToMultiByte(CP_UTF8, 0, wseq, -1, u8, sizeof(u8), nullptr, nullptr);
    append_utf8_to_focused(u8);
    g_app.caret_visible = true;
    InvalidateRect(g_app.hwnd, nullptr, FALSE);
}

void ui_app_on_ime_start(HWND hwnd) {
    int idx = g_app.focused_edit;
    if (idx < 0 || idx >= EDIT_NUM || !g_app.edit_vis[idx]) return;
    HIMC himc = ImmGetContext(hwnd);
    if (!himc) return;
    float s = g_app.ren.dpi_scale;
    D2D1_RECT_F r = g_app.edit_d2d_rect[idx];
    COMPOSITIONFORM cf = {
        .dwStyle = CFS_POINT,
        .ptCurrentPos = { (LONG)((r.left + 8.0f) * s), (LONG)((r.bottom + 2.0f) * s) },
    };
    ImmSetCompositionWindow(himc, &cf);
    ImmReleaseContext(hwnd, himc);
}

void ui_app_on_wheel(float delta) {
    if (g_app.open_dd != DD_NONE) g_app.open_dd = DD_NONE;
    if (g_app.tab == TAB_RESTORE && g_app.mouse_x >= 216.0f && g_app.mouse_x <= 520.0f) {
        g_app.scroll_restore_left -= delta * 0.45f;
        float max_l = (float)g_app.backup_group_count * 58.0f - (g_app.win_h - 160.0f);
        if (max_l < 0.0f) max_l = 0.0f;
        if (g_app.scroll_restore_left < 0.0f) g_app.scroll_restore_left = 0.0f;
        if (g_app.scroll_restore_left > max_l) g_app.scroll_restore_left = max_l;
        InvalidateRect(g_app.hwnd, nullptr, FALSE);
        return;
    }
    float *sy = &g_app.scroll_y[g_app.tab];
    *sy -= delta * 0.45f;
    float viewport = g_app.tab_viewport_h[g_app.tab] > 0.0f
                         ? g_app.tab_viewport_h[g_app.tab]
                         : (g_app.win_h - 140.0f - (g_app.prog_visible ? 102.0f : 0.0f));
    float max_scroll = g_app.content_h[g_app.tab] - viewport;
    if (max_scroll < 0.0f) max_scroll = 0.0f;
    if (*sy < 0.0f) *sy = 0.0f;
    if (*sy > max_scroll) *sy = max_scroll;
    InvalidateRect(g_app.hwnd, nullptr, FALSE);
}

void ui_app_on_timer(UINT_PTR id) {
    if (id == TIMER_AGENT_POLL) {
        poll_agent_status_async();
    } else if (id == TIMER_TOAST_HIDE) {
        g_app.toast_visible = false;
        KillTimer(g_app.hwnd, TIMER_TOAST_HIDE);
        InvalidateRect(g_app.hwnd, nullptr, FALSE);
    } else if (id == TIMER_PROG_HIDE) {
        KillTimer(g_app.hwnd, TIMER_PROG_HIDE);
        if (InterlockedCompareExchange(&g_app.prog_task_active, 0, 0) == 0) {
            g_app.prog_visible = false;
            InvalidateRect(g_app.hwnd, nullptr, FALSE);
        }
    } else if (id == TIMER_SCHED_POLL) {
        if (g_app.cfg.scheduled_sync_enabled &&
            !g_app.agent_status.connected &&
            sv_schedule_is_due(&g_app.cfg, sv_now_unix_sec()) &&
            InterlockedCompareExchange(&g_app.sched_worker_busy, 1, 0) == 0) {
            WorkerJob *job = (WorkerJob *)calloc(1, sizeof(WorkerJob));
            if (job) {
                job->task = WTASK_SCHEDULED_RUN;
                job->cfg = g_app.cfg;
                job->sync_mode = (g_app.cfg.scheduled_action == SV_SCHED_CLOUD_SYNC_BIDIR)
                                     ? SV_SYNC_BIDIRECTIONAL : SV_SYNC_INCREMENTAL;
                clone_launcher_info(&g_app.launcher, &job->launcher_copy);
                job->has_launcher_copy = true;
                job->custom_copy = clone_game_entries(g_app.custom_games, g_app.custom_count);
                job->custom_copy_cnt = g_app.custom_count;
                spawn_worker_job(job, "正在执行定时同步 / 上传备份...");
            } else {
                InterlockedExchange(&g_app.sched_worker_busy, 0);
            }
        }
    } else if (id == TIMER_CARET_BLINK) {
        if (g_app.focused_edit >= 0) {
            g_app.caret_visible = !g_app.caret_visible;
            InvalidateRect(g_app.hwnd, nullptr, FALSE);
        } else {
            KillTimer(g_app.hwnd, TIMER_CARET_BLINK);
        }
    }
}

LRESULT ui_app_nchittest(HWND hwnd, LPARAM lParam) {
    POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
    ScreenToClient(hwnd, &pt);
    RECT rc;
    GetClientRect(hwnd, &rc);
    if (!IsZoomed(hwnd)) {
        int bw = 6;
        bool left = pt.x < bw, right = pt.x >= rc.right - bw;
        bool top = pt.y < bw, bottom = pt.y >= rc.bottom - bw;
        if (top && left) return HTTOPLEFT;
        if (top && right) return HTTOPRIGHT;
        if (bottom && left) return HTBOTTOMLEFT;
        if (bottom && right) return HTBOTTOMRIGHT;
        if (left) return HTLEFT;
        if (right) return HTRIGHT;
        if (top) return HTTOP;
        if (bottom) return HTBOTTOM;
    }

    float dx = (float)pt.x / g_app.ren.dpi_scale;
    float dy = (float)pt.y / g_app.ren.dpi_scale;
    if (dy < 40.0f && dx < g_app.win_w - 224.0f) return HTCAPTION;
    return HTCLIENT;
}
