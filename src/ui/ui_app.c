#include "ui_app.h"
#include "sv_backup.h"
#include "sv_cloud.h"
#include "sv_config.h"
#include "sv_http.h"
#include "sv_i18n.h"
#include "sv_launcher.h"
#include "sv_log.h"
#include "sv_names.h"
#include "sv_poster.h"

#include <imm.h>
#include <math.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern bool ui_pick_folder_dialog(HWND owner, const wchar_t *title, char *out_path, size_t cap);
extern bool ui_pick_file_dialog(HWND owner, bool save_mode, const wchar_t *filter, const wchar_t *def_ext,
                                const char *init_name, char *out_path, size_t cap);

#define TIMER_AGENT_POLL  1
#define TIMER_TOAST_HIDE  2
#define TIMER_CARET_BLINK 3
#define TIMER_PROG_HIDE   4
#define TIMER_SCHED_POLL  5
#define TIMER_ANIM        6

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
    EDIT_LOG_DAYS,
    EDIT_LOG_MB,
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
    DD_LANGUAGE,
    DD_TITLEBAR_LANG,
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
    ACT_SET_SYNC_MODE,
    ACT_WEBDAV_PRESET,
    ACT_TOGGLE_WD_PASS_VIS,
    ACT_TOGGLE_SCHED_ENABLED,
    ACT_SET_SCHED_TYPE,
    ACT_RUN_SCHED_NOW,
    ACT_TOGGLE_INSTALLED_ONLY,
    ACT_SYNC_ALL_NOW,
    ACT_TOGGLE_WD,
    ACT_TEST_WD,
    ACT_SYNC_WD,
    ACT_TOGGLE_OD,
    ACT_QUICK_OD,
    ACT_PICK_OD_DIR,
    ACT_OPEN_OD_DIR,
    ACT_TOGGLE_OD_FORCE_API,
    ACT_DISCONNECT_OD,
    ACT_AUTH_OD,
    ACT_TEST_OD,
    ACT_SYNC_OD,
    ACT_TOGGLE_OD_ADV,
    ACT_TOGGLE_GD,
    ACT_QUICK_GD,
    ACT_PICK_GD_DIR,
    ACT_OPEN_GD_DIR,
    ACT_TOGGLE_GD_FORCE_API,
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
    volatile LONG names_fetch_busy;
    volatile LONG prog_task_active;
    LONG applied_scan_seq;
    SRWLOCK db_lock;
    SRWLOCK prog_lock;
    SvProgressInfo prog_live;
    bool prog_visible;
    char toast_msg[256];
    int toast_level; // 0=info, 1=success, 2=error
    bool toast_visible;
    bool wd_pass_revealed;
    bool win_active;
    int nc_hover_ht;

    // On-demand 60fps Direct2D animation state (0% CPU when settled)
    struct {
        bool timer_running;
        double last_tick_s;
        double qpc_freq;

        float theme_dark_t;
        float theme_dark_target;

        float win_focus_t;
        float win_focus_target;
        float open_enter_t;
        double open_enter_t0;
        bool open_enter_active;

        float nav_top;
        float nav_bot;
        float nav_top_from;
        float nav_top_to;
        float nav_bot_from;
        float nav_bot_to;
        double nav_t0;
        bool nav_active;

        float tab_enter_t;
        double tab_enter_t0;
        bool tab_enter_active;

        float seg_pos;
        float seg_vel;
        float seg_target;

        float hero_ring;
        float hero_ring_from;
        float hero_ring_to;
        double hero_ring_t0;
        bool hero_ring_active;

        float card_en[3];
        float card_en_vel[3];
        float card_en_target[3];

        float sched_en;
        float sched_en_vel;
        float sched_en_target;

        float sched_seg_pos;
        float sched_seg_vel;
        float sched_seg_target;

        float card_adv[2];
        float card_adv_vel[2];
        float card_adv_target[2];

        float card_hov[3];
        float card_hov_target[3];

        float toggle_pos[16];
        float toggle_vel[16];
        float toggle_target[16];
        bool toggle_init[16];

        float focus_line_t;
        double focus_t0;
        bool focus_active;

        float toast_t;
        float toast_target;

        float sync_spin_deg;
        float sync_shimmer_phase;
    } anim;
} AppState;

static AppState g_app;
static void sync_edits_from_state(void);
static void rebuild_display_order(void);
static void notify_agent_reload_async(void);
static void add_hit(float x, float y, float w, float h, HitAction act, int idx, const char *sarg);
static bool is_hovered(float x, float y, float w, float h);

// ======================================================================
// On-demand 60fps Direct2D Animation Engine (QPC + Spring + Ease)
// ======================================================================
static double anim_now_s(void) {
    if (g_app.anim.qpc_freq <= 0.0) {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        g_app.anim.qpc_freq = (f.QuadPart > 0) ? (double)f.QuadPart : 10000000.0;
    }
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / g_app.anim.qpc_freq;
}

static bool anim_system_enabled(void) {
    BOOL en = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &en, 0);
    return en != FALSE;
}

static float ui_btn_w(IDWriteTextFormat *tf, const char *text, float pad, float min_w) {
    float tw = ui_measure_text_width(&g_app.ren, tf ? tf : g_app.ren.tf_body, text);
    float w = ceilf(tw) + pad;
    return w < min_w ? min_w : w;
}

static void apply_language_live(SvLang lang, bool save_cfg) {
    sv_i18n_set_lang(lang);
    sv_strlcpy(g_app.cfg.language, sv_i18n_code(lang), sizeof(g_app.cfg.language));
    const wchar_t *font = L"Microsoft YaHei UI";
    if (lang == SV_LANG_JA) font = L"Yu Gothic UI";
    else if (lang == SV_LANG_KO) font = L"Malgun Gothic";
    else if (lang == SV_LANG_EN || lang == SV_LANG_ES || lang == SV_LANG_RU) font = L"Segoe UI Variable";
    ui_renderer_set_locale(&g_app.ren, sv_i18n_locale_w(lang), font);
    if (save_cfg) {
        sv_config_save(&g_app.cfg, nullptr);
    }
    rebuild_display_order();
    if (g_app.hwnd) InvalidateRect(g_app.hwnd, nullptr, FALSE);
}

static float anim_ease_out_cubic(float t) {
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    float u = 1.0f - t;
    return 1.0f - u * u * u;
}

static float anim_ease_out_quint(float t) {
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    float u = 1.0f - t;
    return 1.0f - u * u * u * u * u;
}

static float anim_ease_in_out_cubic(float t) {
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    return (t < 0.5f) ? (4.0f * t * t * t) : (1.0f - powf(-2.0f * t + 2.0f, 3.0f) * 0.5f);
}

static void anim_kick(void) {
    if (!g_app.hwnd) return;
    if (!g_app.anim.timer_running) {
        g_app.anim.last_tick_s = anim_now_s();
        SetTimer(g_app.hwnd, TIMER_ANIM, 16, nullptr);
        g_app.anim.timer_running = true;
    }
}

static int anim_enabled_cloud_count(void) {
    return (g_app.cfg.gdrive.enabled ? 1 : 0) +
           (g_app.cfg.onedrive.enabled ? 1 : 0) +
           (g_app.cfg.webdav.enabled ? 1 : 0);
}

static float anim_nav_item_y(int tab_idx) {
    return 52.0f + (float)tab_idx * 40.0f;
}

static void anim_init_from_state(void) {
    g_app.anim.last_tick_s = anim_now_s();
    bool dark = ui_app_is_dark();
    g_app.anim.theme_dark_t = dark ? 1.0f : 0.0f;
    g_app.anim.theme_dark_target = g_app.anim.theme_dark_t;

    float ny = anim_nav_item_y((int)g_app.tab);
    g_app.anim.nav_top = ny + 10.0f;
    g_app.anim.nav_bot = ny + 26.0f;
    g_app.anim.nav_active = false;

    g_app.anim.tab_enter_t = 1.0f;
    g_app.anim.tab_enter_active = false;

    g_app.anim.seg_pos = (g_app.cfg.sync_mode == SV_SYNC_BIDIRECTIONAL) ? 1.0f : 0.0f;
    g_app.anim.seg_target = g_app.anim.seg_pos;
    g_app.anim.seg_vel = 0.0f;

    float ring = (float)anim_enabled_cloud_count() / 3.0f;
    g_app.anim.hero_ring = ring;
    g_app.anim.hero_ring_from = ring;
    g_app.anim.hero_ring_to = ring;
    g_app.anim.hero_ring_active = false;

    g_app.anim.card_en[0] = g_app.anim.card_en_target[0] = g_app.cfg.gdrive.enabled ? 1.0f : 0.0f;
    g_app.anim.card_en[1] = g_app.anim.card_en_target[1] = g_app.cfg.onedrive.enabled ? 1.0f : 0.0f;
    g_app.anim.card_en[2] = g_app.anim.card_en_target[2] = g_app.cfg.webdav.enabled ? 1.0f : 0.0f;
    g_app.anim.sched_en = g_app.anim.sched_en_target = g_app.cfg.scheduled_sync_enabled ? 1.0f : 0.0f;
    g_app.anim.sched_en_vel = 0.0f;
    g_app.anim.sched_seg_pos = g_app.anim.sched_seg_target = (g_app.cfg.scheduled_type == SV_SCHED_TYPE_DAILY_AT) ? 1.0f : 0.0f;
    g_app.anim.sched_seg_vel = 0.0f;
    g_app.anim.card_adv[0] = g_app.anim.card_adv_target[0] = g_app.gd_show_advanced ? 1.0f : 0.0f;
    g_app.anim.card_adv[1] = g_app.anim.card_adv_target[1] = g_app.od_show_advanced ? 1.0f : 0.0f;

    g_app.anim.focus_line_t = 1.0f;
    g_app.anim.toast_t = 0.0f;
    g_app.anim.toast_target = 0.0f;
}

static void anim_sync_cloud_targets(void) {
    float next_ring = (float)anim_enabled_cloud_count() / 3.0f;
    if (fabsf(next_ring - g_app.anim.hero_ring_to) > 0.001f) {
        if (!anim_system_enabled()) {
            g_app.anim.hero_ring = g_app.anim.hero_ring_to = next_ring;
            g_app.anim.hero_ring_active = false;
        } else {
            g_app.anim.hero_ring_from = g_app.anim.hero_ring;
            g_app.anim.hero_ring_to = next_ring;
            g_app.anim.hero_ring_t0 = anim_now_s();
            g_app.anim.hero_ring_active = true;
            anim_kick();
        }
    }
    float en_t[3] = {
        g_app.cfg.gdrive.enabled ? 1.0f : 0.0f,
        g_app.cfg.onedrive.enabled ? 1.0f : 0.0f,
        g_app.cfg.webdav.enabled ? 1.0f : 0.0f,
    };
    for (int i = 0; i < 3; ++i) {
        if (fabsf(en_t[i] - g_app.anim.card_en_target[i]) > 0.001f) {
            g_app.anim.card_en_target[i] = en_t[i];
            if (!anim_system_enabled()) {
                g_app.anim.card_en[i] = en_t[i];
                g_app.anim.card_en_vel[i] = 0.0f;
            } else {
                anim_kick();
            }
        }
    }
    float adv_t[2] = {
        g_app.gd_show_advanced ? 1.0f : 0.0f,
        g_app.od_show_advanced ? 1.0f : 0.0f,
    };
    for (int i = 0; i < 2; ++i) {
        if (fabsf(adv_t[i] - g_app.anim.card_adv_target[i]) > 0.001f) {
            g_app.anim.card_adv_target[i] = adv_t[i];
            if (!anim_system_enabled()) {
                g_app.anim.card_adv[i] = adv_t[i];
                g_app.anim.card_adv_vel[i] = 0.0f;
            } else {
                anim_kick();
            }
        }
    }
    float seg_t = (g_app.cfg.sync_mode == SV_SYNC_BIDIRECTIONAL) ? 1.0f : 0.0f;
    if (fabsf(seg_t - g_app.anim.seg_target) > 0.001f) {
        g_app.anim.seg_target = seg_t;
        if (!anim_system_enabled()) {
            g_app.anim.seg_pos = seg_t;
            g_app.anim.seg_vel = 0.0f;
        } else {
            anim_kick();
        }
    }
    float sch_t = g_app.cfg.scheduled_sync_enabled ? 1.0f : 0.0f;
    if (fabsf(sch_t - g_app.anim.sched_en_target) > 0.001f) {
        g_app.anim.sched_en_target = sch_t;
        if (!anim_system_enabled()) {
            g_app.anim.sched_en = sch_t;
            g_app.anim.sched_en_vel = 0.0f;
        } else {
            anim_kick();
        }
    }
    float sseg_t = (g_app.cfg.scheduled_type == SV_SCHED_TYPE_DAILY_AT) ? 1.0f : 0.0f;
    if (fabsf(sseg_t - g_app.anim.sched_seg_target) > 0.001f) {
        g_app.anim.sched_seg_target = sseg_t;
        if (!anim_system_enabled()) {
            g_app.anim.sched_seg_pos = sseg_t;
            g_app.anim.sched_seg_vel = 0.0f;
        } else {
            anim_kick();
        }
    }
}

static void anim_start_nav_transition(int next_tab) {
    float ny = anim_nav_item_y(next_tab);
    float to_top = ny + 10.0f;
    float to_bot = ny + 26.0f;
    if (!anim_system_enabled()) {
        g_app.anim.nav_top = to_top;
        g_app.anim.nav_bot = to_bot;
        g_app.anim.nav_active = false;
        g_app.anim.tab_enter_t = 1.0f;
        g_app.anim.tab_enter_active = false;
        return;
    }
    g_app.anim.nav_top_from = g_app.anim.nav_top;
    g_app.anim.nav_bot_from = g_app.anim.nav_bot;
    g_app.anim.nav_top_to = to_top;
    g_app.anim.nav_bot_to = to_bot;
    g_app.anim.nav_t0 = anim_now_s();
    g_app.anim.nav_active = true;

    g_app.anim.tab_enter_t = 0.0f;
    g_app.anim.tab_enter_t0 = g_app.anim.nav_t0;
    g_app.anim.tab_enter_active = true;
    anim_kick();
}

static int anim_toggle_slot_for_action(HitAction act) {
    switch (act) {
        case ACT_TOGGLE_REDUNDANT_CLOUD: return 0;
        case ACT_TOGGLE_GD: return 1;
        case ACT_TOGGLE_OD: return 2;
        case ACT_TOGGLE_WD: return 3;
        case ACT_TOGGLE_GD_FORCE_API: return 4;
        case ACT_TOGGLE_OD_FORCE_API: return 5;
        case ACT_TOGGLE_AUTOSTART: return 6;
        case ACT_TOGGLE_AUTOSYNC: return 7;
        case ACT_TOGGLE_NOTIFY: return 8;
        case ACT_TOGGLE_ALL_ACCOUNTS: return 9;
        case ACT_TOGGLE_SCHED_ENABLED: return 10;
        case ACT_TOGGLE_EXPORT_CFG: return 11;
        case ACT_TOGGLE_EXPORT_SEC: return 12;
        default: return 15;
    }
}

static bool anim_step_spring(float *val, float *vel, float target, float omega, float zeta, float dt) {
    float x = *val - target;
    float a = -omega * omega * x - 2.0f * zeta * omega * (*vel);
    *vel += a * dt;
    *val += (*vel) * dt;
    if (fabsf(*val - target) < 0.001f && fabsf(*vel) < 0.008f) {
        *val = target;
        *vel = 0.0f;
        return false;
    }
    return true;
}

static bool anim_step_linear(float *val, float target, float speed, float dt) {
    float diff = target - *val;
    if (fabsf(diff) <= 0.002f) {
        *val = target;
        return false;
    }
    float step = speed * dt;
    if (fabsf(diff) <= step) {
        *val = target;
        return false;
    }
    *val += (diff > 0.0f ? step : -step);
    return true;
}

static void anim_tick(void) {
    double now = anim_now_s();
    float dt = (float)(now - g_app.anim.last_tick_s);
    g_app.anim.last_tick_s = now;
    if (dt <= 0.0f || dt > 0.05f) dt = 1.0f / 60.0f;

    bool any = false;

    // 1. Theme crossfade (200ms) + Window focus/blur transition (150ms) + Cold-start open entrance (220ms)
    if (anim_step_linear(&g_app.anim.theme_dark_t, g_app.anim.theme_dark_target, 5.0f, dt)) any = true;
    if (anim_step_linear(&g_app.anim.win_focus_t, g_app.anim.win_focus_target, 6.7f, dt)) any = true;
    if (g_app.anim.open_enter_active) {
        double el = now - g_app.anim.open_enter_t0;
        float p = (float)(el / 0.22);
        if (p >= 1.0f) {
            g_app.anim.open_enter_t = 1.0f;
            g_app.anim.open_enter_active = false;
        } else {
            g_app.anim.open_enter_t = anim_ease_out_cubic(p);
            any = true;
        }
    }

    // 2. Nav indicator "stretch-slide" (leading 167ms, trailing delayed 83ms + 167ms)
    if (g_app.anim.nav_active) {
        double el = now - g_app.anim.nav_t0;
        bool moving_down = (g_app.anim.nav_top_to >= g_app.anim.nav_top_from);
        float p_lead = anim_ease_out_cubic((float)(el / 0.167));
        float p_trail = anim_ease_out_cubic((float)((el - 0.083) / 0.167));
        if (moving_down) {
            g_app.anim.nav_bot = g_app.anim.nav_bot_from + (g_app.anim.nav_bot_to - g_app.anim.nav_bot_from) * p_lead;
            g_app.anim.nav_top = g_app.anim.nav_top_from + (g_app.anim.nav_top_to - g_app.anim.nav_top_from) * p_trail;
        } else {
            g_app.anim.nav_top = g_app.anim.nav_top_from + (g_app.anim.nav_top_to - g_app.anim.nav_top_from) * p_lead;
            g_app.anim.nav_bot = g_app.anim.nav_bot_from + (g_app.anim.nav_bot_to - g_app.anim.nav_bot_from) * p_trail;
        }
        if (el >= 0.255) {
            g_app.anim.nav_top = g_app.anim.nav_top_to;
            g_app.anim.nav_bot = g_app.anim.nav_bot_to;
            g_app.anim.nav_active = false;
        } else {
            any = true;
        }
    }

    // 3. Tab entrance lift (220ms ease_out_cubic)
    if (g_app.anim.tab_enter_active) {
        double el = now - g_app.anim.tab_enter_t0;
        float p = (float)(el / 0.22);
        if (p >= 1.0f) {
            g_app.anim.tab_enter_t = 1.0f;
            g_app.anim.tab_enter_active = false;
        } else {
            g_app.anim.tab_enter_t = anim_ease_out_cubic(p);
            any = true;
        }
    }

    // 4. Segmented control spring (omega=26, zeta=1.0)
    if (anim_step_spring(&g_app.anim.seg_pos, &g_app.anim.seg_vel, g_app.anim.seg_target, 26.0f, 1.0f, dt)) any = true;

    // 5. Hero ring progress sweep (400ms ease_out_quint)
    if (g_app.anim.hero_ring_active) {
        double el = now - g_app.anim.hero_ring_t0;
        float p = (float)(el / 0.40);
        if (p >= 1.0f) {
            g_app.anim.hero_ring = g_app.anim.hero_ring_to;
            g_app.anim.hero_ring_active = false;
        } else {
            g_app.anim.hero_ring = g_app.anim.hero_ring_from +
                (g_app.anim.hero_ring_to - g_app.anim.hero_ring_from) * anim_ease_out_quint(p);
            any = true;
        }
    }

    // 6. Card enable/collapse & advanced accordion springs (omega=22, zeta=1.0)
    if (anim_step_spring(&g_app.anim.sched_en, &g_app.anim.sched_en_vel, g_app.anim.sched_en_target, 22.0f, 1.0f, dt)) any = true;
    if (anim_step_spring(&g_app.anim.sched_seg_pos, &g_app.anim.sched_seg_vel, g_app.anim.sched_seg_target, 26.0f, 1.0f, dt)) any = true;
    for (int i = 0; i < 3; ++i) {
        if (anim_step_spring(&g_app.anim.card_en[i], &g_app.anim.card_en_vel[i], g_app.anim.card_en_target[i], 22.0f, 1.0f, dt)) any = true;
        float spd = (g_app.anim.card_hov_target[i] > g_app.anim.card_hov[i]) ? 10.0f : 6.0f;
        if (anim_step_linear(&g_app.anim.card_hov[i], g_app.anim.card_hov_target[i], spd, dt)) any = true;
    }
    for (int i = 0; i < 2; ++i) {
        if (anim_step_spring(&g_app.anim.card_adv[i], &g_app.anim.card_adv_vel[i], g_app.anim.card_adv_target[i], 22.0f, 1.0f, dt)) any = true;
    }

    // 7. Toggle switch springs (omega=30, zeta=0.82 -> crisp ~2% overshoot)
    for (int i = 0; i < 16; ++i) {
        if (g_app.anim.toggle_init[i]) {
            if (anim_step_spring(&g_app.anim.toggle_pos[i], &g_app.anim.toggle_vel[i], g_app.anim.toggle_target[i], 30.0f, 0.82f, dt)) {
                any = true;
            }
        }
    }

    // 8. Focused textbox accent underline expand (167ms ease_out_cubic)
    if (g_app.anim.focus_active) {
        double el = now - g_app.anim.focus_t0;
        float p = (float)(el / 0.167);
        if (p >= 1.0f) {
            g_app.anim.focus_line_t = 1.0f;
            g_app.anim.focus_active = false;
        } else {
            g_app.anim.focus_line_t = anim_ease_out_cubic(p);
            any = true;
        }
    }

    // 9. Toast slide-in / fade-out
    if (anim_step_linear(&g_app.anim.toast_t, g_app.anim.toast_target, 6.5f, dt)) any = true;
    if (g_app.anim.toast_target <= 0.0f && g_app.anim.toast_t <= 0.01f) {
        g_app.toast_visible = false;
    }

    // 10. Active worker spinner & top shimmer (ONLY while workers are running!)
    if (InterlockedCompareExchange(&g_app.active_workers, 0, 0) > 0) {
        g_app.anim.sync_spin_deg = fmodf(g_app.anim.sync_spin_deg + 360.0f * dt, 360.0f);
        g_app.anim.sync_shimmer_phase = fmodf(g_app.anim.sync_shimmer_phase + dt / 1.4f, 1.0f);
        any = true;
    }

    if (g_app.hwnd) InvalidateRect(g_app.hwnd, nullptr, FALSE);

    if (!any && g_app.anim.timer_running) {
        KillTimer(g_app.hwnd, TIMER_ANIM);
        g_app.anim.timer_running = false;
    }
}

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
    g_app.anim.toast_target = 1.0f;
    if (!anim_system_enabled()) g_app.anim.toast_t = 1.0f;
    else anim_kick();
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
    return (v < 1) ? 1 : (v > 32 ? 32 : v);
}

static bool is_numeric_edit(EditId id) {
    return id == EDIT_MAX_BACKUPS || id == EDIT_SCHED_INTERVAL ||
           id == EDIT_SCHED_HOUR || id == EDIT_SCHED_MIN ||
           id == EDIT_LOCAL_CONC || id == EDIT_UPLOAD_CONC || id == EDIT_DOWNLOAD_CONC ||
           id == EDIT_LOG_DAYS || id == EDIT_LOG_MB;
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
        case EDIT_LOG_DAYS:       v = g_app.cfg.log_max_days < 1 ? 7 : g_app.cfg.log_max_days; break;
        case EDIT_LOG_MB:         v = g_app.cfg.log_max_total_mb < 1 ? 10 : g_app.cfg.log_max_total_mb; break;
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
        case EDIT_LOG_DAYS:
            if (val[0]) {
                int v = atoi(val);
                if (v < 1) v = 1;
                if (v > 90) v = 90;
                if (v != g_app.cfg.log_max_days) {
                    g_app.cfg.log_max_days = v;
                    sv_log_set_retention(g_app.cfg.log_max_days, g_app.cfg.log_max_total_mb);
                    sv_config_save(&g_app.cfg, nullptr);
                    notify_agent_reload_async();
                }
            }
            break;
        case EDIT_LOG_MB:
            if (val[0]) {
                int v = atoi(val);
                if (v < 1) v = 1;
                if (v > 100) v = 100;
                if (v != g_app.cfg.log_max_total_mb) {
                    g_app.cfg.log_max_total_mb = v;
                    sv_log_set_retention(g_app.cfg.log_max_days, g_app.cfg.log_max_total_mb);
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
        case EDIT_DOWNLOAD_CONC:
        case EDIT_LOG_DAYS:       return 2;
        case EDIT_LOG_MB:         return 3;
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
    ui_fill_round_rect(&g_app.ren, x, y, w, h, 4.0f, bg);
    ui_draw_round_rect(&g_app.ren, x, y, w, h, 4.0f, pal->ctrl_border, 1.0f);
    // Win11 Fluent bottom accent bar (subtle at rest, center-expanding 2px Accent when focused)
    D2D1_COLOR_F rest_line = pal->is_dark ? (D2D1_COLOR_F){1,1,1,0.38f} : (D2D1_COLOR_F){0,0,0,0.36f};
    ui_draw_line(&g_app.ren, x + 2.0f, y + h - 0.8f, x + w - 2.0f, y + h - 0.8f, rest_line, 1.0f);
    if (focused) {
        float t = g_app.anim.focus_line_t;
        float half = (w - 4.0f) * 0.5f * t;
        float mid = x + w * 0.5f;
        if (half > 1.0f) {
            ui_fill_round_rect(&g_app.ren, mid - half, y + h - 2.0f, half * 2.0f, 2.0f, 1.0f, pal->accent);
        }
    }

    const char *raw = g_app.edit_bufs[idx];
    bool is_wd_pass = (id == EDIT_WD_PASS);
    bool is_pwd = (is_wd_pass && !g_app.wd_pass_revealed) || (id == EDIT_GD_SECRET);
    bool is_num = is_numeric_edit(id);
    DWRITE_TEXT_ALIGNMENT align = is_num ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_LEADING;
    IDWriteTextFormat *tf = is_num ? g_app.ren.tf_body_bold : g_app.ren.tf_body;
    float pad_x = is_num ? 4.0f : 10.0f;
    float right_reserve = is_wd_pass ? 30.0f : 0.0f;

    if (!raw[0] && !focused) {
        if (placeholder && placeholder[0]) {
            ui_draw_text(&g_app.ren, tf, placeholder, x + pad_x, y, w - pad_x * 2.0f - right_reserve, h,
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
        size_t max_chars_est = (size_t)((w - right_reserve) / 7.5f);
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
                     x + pad_x, y, w - pad_x * 2.0f - right_reserve, h,
                     pal->text_primary, align, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    add_hit(x, y, w - right_reserve, h, ACT_FOCUS_EDIT, (int)id, nullptr);
    if (is_wd_pass) {
        float ex = x + w - 28.0f, ey = y + (h - 24.0f) * 0.5f;
        bool ehov = is_hovered(ex, ey, 24.0f, 24.0f);
        if (ehov) ui_fill_round_rect(&g_app.ren, ex, ey, 24.0f, 24.0f, 4.0f, pal->nav_hover);
        ui_draw_icon(&g_app.ren, g_app.wd_pass_revealed ? 0xED1A : 0xE7B3, ex, ey, 24.0f, 24.0f,
                     ehov ? pal->text_primary : pal->text_secondary);
        add_hit(ex, ey, 24.0f, 24.0f, ACT_TOGGLE_WD_PASS_VIS, 0, nullptr);
    }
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
    const char *eff_steam_id = e->steam_id;
    if (!eff_steam_id[0] && sv_strncasecmp(e->id, "steam_", 6) == 0 && e->id[6] >= '0' && e->id[6] <= '9') {
        eff_steam_id = e->id + 6;
    }
    bool landscape_upgrade = ps->has_poster && !e->is_custom && (eff_steam_id[0] || e->title[0]) &&
                             ps->poster_bmp.w > ps->poster_bmp.h * 1.15f;
    if ((!ps->has_poster || landscape_upgrade) && jobs && job_cnt && (eff_steam_id[0] || e->title[0])) {
        sv_strlcpy(jobs[*job_cnt].game_id, e->id, sizeof(jobs[*job_cnt].game_id));
        sv_strlcpy(jobs[*job_cnt].steam_id, eff_steam_id, sizeof(jobs[*job_cnt].steam_id));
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

static const char *backup_group_display_name(const SvBackupGameGroup *g, char *buf, size_t cap) {
    if (!g || !buf || cap == 0) return "";
    char target_norm[SV_MAX_ID];
    normalize_poster_id(g->game_id, target_norm, sizeof(target_norm));
    for (size_t i = 0; i < g_app.detected_count; ++i) {
        char norm[SV_MAX_ID];
        normalize_poster_id(g_app.detected[i].entry.id, norm, sizeof(norm));
        if (sv_strcasecmp(norm, target_norm) == 0) {
            const char *dn = sv_game_display_name(&g_app.detected[i].entry);
            if (dn && dn[0]) {
                sv_strlcpy(buf, dn, cap);
                return buf;
            }
        }
    }
    AcquireSRWLockShared(&g_app.db_lock);
    for (size_t i = 0; i < g_app.db.count; ++i) {
        char norm[SV_MAX_ID];
        normalize_poster_id(g_app.db.entries[i].id, norm, sizeof(norm));
        if (sv_strcasecmp(norm, target_norm) == 0) {
            const char *dn = sv_game_display_name(&g_app.db.entries[i]);
            if (dn && dn[0]) {
                sv_strlcpy(buf, dn, cap);
                ReleaseSRWLockShared(&g_app.db_lock);
                return buf;
            }
            break;
        }
    }
    ReleaseSRWLockShared(&g_app.db_lock);
    sv_names_resolve_id(g->game_id, g->game_title, buf, cap);
    if (!buf[0]) sv_strlcpy(buf, g->game_title[0] ? g->game_title : g->game_id, cap);
    return buf;
}

typedef struct NamesFetchJob {
    char (*ids)[32];
    size_t count;
    char (*titles)[SV_MAX_NAME];
    size_t title_count;
} NamesFetchJob;

static DWORD WINAPI names_fetch_thread(LPVOID param) {
    NamesFetchJob *job = (NamesFetchJob *)param;
    bool any = false;
    if (job->count > 0 && job->ids && g_app.hwnd) {
        if (sv_names_fetch_batch(job->ids, job->count) > 0) {
            any = true;
            if (g_app.hwnd) PostMessageW(g_app.hwnd, WM_APP_NAMES_READY, 0, 0);
        }
    }
    for (size_t i = 0; i < job->title_count && g_app.hwnd; ++i) {
        if (sv_names_fetch_title_zh(job->titles[i])) {
            any = true;
            if (g_app.hwnd) PostMessageW(g_app.hwnd, WM_APP_NAMES_READY, 0, 0);
        }
        Sleep(80);
    }
    free(job->ids);
    free(job->titles);
    free(job);
    InterlockedExchange(&g_app.names_fetch_busy, 0);
    if (any && g_app.hwnd) PostMessageW(g_app.hwnd, WM_APP_NAMES_READY, 0, 0);
    return 0;
}

static void start_async_names_fetch(void) {
    if (g_app.detected_count == 0) return;
    if (InterlockedCompareExchange(&g_app.names_fetch_busy, 1, 0) != 0) return;
    NamesFetchJob *job = (NamesFetchJob *)calloc(1, sizeof(NamesFetchJob));
    if (!job) {
        InterlockedExchange(&g_app.names_fetch_busy, 0);
        return;
    }
    size_t cap = g_app.detected_count;
    job->ids = (char (*)[32])calloc(cap, 32);
    job->titles = (char (*)[SV_MAX_NAME])calloc(cap, SV_MAX_NAME);
    if (job->ids) {
        job->count = sv_names_missing(g_app.detected, g_app.detected_count, job->ids, cap);
    }
    if (job->titles) {
        job->title_count = sv_names_missing_titles(g_app.detected, g_app.detected_count, job->titles, cap);
    }
    if (job->count == 0 && job->title_count == 0) {
        free(job->ids);
        free(job->titles);
        free(job);
        InterlockedExchange(&g_app.names_fetch_busy, 0);
        return;
    }
    HANDLE ht = CreateThread(nullptr, 0, names_fetch_thread, job, 0, nullptr);
    if (ht) {
        CloseHandle(ht);
    } else {
        free(job->ids);
        free(job->titles);
        free(job);
        InterlockedExchange(&g_app.names_fetch_busy, 0);
    }
}

void ui_app_on_names_ready(void) {
    size_t pruned = sv_names_prune_excluded(g_app.detected, g_app.detected_count);
    bool removed_any = (pruned != g_app.detected_count);
    g_app.detected_count = pruned;
    sv_names_apply(g_app.detected, g_app.detected_count);
    rebuild_display_order();
    if (removed_any) {
        rebuild_poster_cache();
    }
    if (g_app.hwnd) InvalidateRect(g_app.hwnd, nullptr, FALSE);
}

void ui_app_on_poster_ready(WPARAM wParam, LPARAM lParam) {
    PosterReadyMsg *msg = (PosterReadyMsg *)lParam;
    if (!msg) return;
    if ((LONG)wParam == InterlockedCompareExchange(&g_app.poster_gen, 0, 0)) {
        PosterSlot *ps = find_poster_slot_mut_by_id(msg->game_id);
        if (ps && (!ps->has_poster || ps->poster_bmp.w > ps->poster_bmp.h * 1.15f)) {
            UiBitmap next_bmp = {0};
            if (ui_load_bitmap_file(&g_app.ren, msg->img_path, &next_bmp)) {
                ui_bitmap_free(&ps->poster_bmp);
                ps->poster_bmp = next_bmp;
                sv_strlcpy(ps->img_path, msg->img_path, sizeof(ps->img_path));
                ps->has_poster = true;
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
    volatile LONG created_count;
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
        bool created = false;
        if (sv_backup_game_ex2(ctx->cfg, &ctx->games[idx], ver, sizeof(ver),
                               parallel_backup_prog_adapter, ctx,
                               (int)prev_done, (int)ctx->count,
                               &created, true,
                               err, sizeof(err)) == SV_OK) {
            InterlockedIncrement(&ctx->ok_count);
            if (created) InterlockedIncrement(&ctx->created_count);
        }
        LONG done = InterlockedIncrement(&ctx->done_count);
        const SvGameEntry *e = &ctx->games[idx].entry;
        SvProgressInfo pinfo = {0};
        pinfo.phase = SV_PROG_LOCAL_BACKUP;
        sv_strlcpy(pinfo.mode_label, "本地并行备份", sizeof(pinfo.mode_label));
        sv_strlcpy(pinfo.cur_game_title, sv_game_display_name(e), sizeof(pinfo.cur_game_title));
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
        SV_LOG_INFO("扫描", "扫描完成: 检测到 %zu 款 (Steam=%d, Epic=%d, EA=%d, Ubisoft=%d, Rockstar=%d, Xbox=%d, 其他=%d)",
                    res->new_det_cnt, n_steam, n_epic, n_ea, n_ubi, n_rsg, n_xbox, n_other);
        snprintf(res->msg, sizeof(res->msg), "扫描完成，检测到 %zu 款游戏存档", res->new_det_cnt);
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
        bool created = false;
        SvStatus st = sv_backup_game_ex2(&job->cfg, &job->single_game, ver, sizeof(ver),
                                         ui_worker_progress_cb, nullptr, 0, 1,
                                         &created, false, err, sizeof(err));
        if (st == SV_OK) {
            if (!created) {
                res->ok = true;
                sv_strlcpy(res->msg, "存档无变化，已跳过重复备份", sizeof(res->msg));
            } else {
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
            }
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
            .created_count = 0,
            .done_count = 0,
        };
        int conc = job->cfg.local_backup_concurrency;
        if (conc < 1) conc = 1;
        if (conc > 32) conc = 32;
        size_t nw = job->batch_count < (size_t)conc ? job->batch_count : (size_t)conc;
        if (nw == 1) {
            parallel_backup_worker(&bctx);
        } else if (nw > 1) {
            HANDLE hs[32] = {0};
            for (size_t i = 0; i < nw; ++i) hs[i] = CreateThread(nullptr, 0, parallel_backup_worker, &bctx, 0, nullptr);
            for (size_t i = 0; i < nw; ++i) {
                if (hs[i]) { WaitForSingleObject(hs[i], INFINITE); CloseHandle(hs[i]); }
            }
        }
        LONG skipped_count = bctx.ok_count - bctx.created_count;
        if (skipped_count < 0) skipped_count = 0;
        SV_LOG_INFO("备份", "批量并行备份完成: 新建 %ld 款, 无变化跳过 %ld 款 (总计 %zu 款, 并发=%zu)",
                    bctx.created_count, skipped_count, job->batch_count, nw);
        int up = 0, down = 0;
        SvStatus sync_st = SV_OK;
        char sync_err[256] = "";
        bool has_cloud = bctx.created_count > 0 && job->cfg.auto_sync_after_backup &&
                         (job->cfg.webdav.enabled || job->cfg.onedrive.enabled || job->cfg.gdrive.enabled);
        if (has_cloud) {
            sync_st = sv_cloud_sync_all_ex(&job->cfg, SV_CLOUD_NONE, job->cfg.sync_mode,
                                           ui_worker_progress_cb, nullptr,
                                           &up, &down, sync_err, sizeof(sync_err));
        }
        res->ok = bctx.ok_count > 0 && (!has_cloud || sync_st == SV_OK);
        res->reload_backups = (bctx.created_count > 0);
        if (bctx.created_count == 0) {
            snprintf(res->msg, sizeof(res->msg), "检查完成：%ld 款游戏存档均无变化，无需重复备份", skipped_count);
        } else if (has_cloud && sync_st != SV_OK) {
            snprintf(res->msg, sizeof(res->msg), "新建 %ld 款备份（跳过 %ld 款无变化），但云同步异常: %.110s",
                     bctx.created_count, skipped_count, sync_err[0] ? sync_err : "请检查云端设置");
        } else if (has_cloud) {
            snprintf(res->msg, sizeof(res->msg), "并行备份完成：新建 %ld 款（跳过 %ld 款），云同步上传 %d",
                     bctx.created_count, skipped_count, up);
        } else {
            snprintf(res->msg, sizeof(res->msg), "并行备份完成：新建 %ld 款（跳过 %ld 款，并发 %zu）",
                     bctx.created_count, skipped_count, nw);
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
                snprintf(res->msg, sizeof(res->msg), "定时备份上传完成: 新建 %d 款（检查 %d 款），上传 %d 个%s",
                         sres.games_created, sres.games_backed_up, sres.uploaded,
                         sres.cloud_skipped ? "（未启用网盘）" : "");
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
    if (anim_system_enabled()) anim_kick();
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

[[maybe_unused]] static const char *active_cloud_label(const SvConfig *cfg) {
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
            start_async_names_fetch();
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

static void draw_button_ex(const UiPalette *pal, float x, float y, float w, float h, const char *label,
                           wchar_t icon, float spin_deg, float accent_blend, bool subtle, bool danger,
                           HitAction act, int idx, const char *sarg) {
    bool hov = is_hovered(x, y, w, h);
    bool press = hov && g_app.mouse_down;

    D2D1_COLOR_F std_bg = subtle
        ? (press ? pal->ctrl_press : (hov ? pal->nav_hover : (D2D1_COLOR_F){0,0,0,0}))
        : (press ? pal->ctrl_press : (hov ? pal->ctrl_hover : pal->ctrl_bg));
    D2D1_COLOR_F acc_bg = press ? pal->accent : (hov ? pal->accent_hover : pal->accent);
    D2D1_COLOR_F bg = ui_lerp_color(std_bg, acc_bg, accent_blend);
    if (danger && accent_blend < 0.5f && hov) {
        bg = pal->danger_bg;
    }

    D2D1_COLOR_F std_fg = danger ? pal->danger : pal->text_primary;
    D2D1_COLOR_F fg = ui_lerp_color(std_fg, pal->accent_text, accent_blend);

    float bx = x, by = y, bw = w, bh = h;
    if (press) {
        bx += 0.8f; by += 0.6f; bw -= 1.6f; bh -= 1.2f;
    }
    if (bg.a > 0.001f) {
        ui_fill_round_rect(&g_app.ren, bx, by, bw, bh, 4.0f, bg);
    }
    if (!subtle && accent_blend < 0.95f) {
        D2D1_COLOR_F brd = pal->ctrl_border;
        brd.a *= (1.0f - accent_blend);
        if (brd.a > 0.005f) {
            ui_draw_round_rect(&g_app.ren, bx, by, bw, bh, 4.0f, brd, 1.0f);
        }
    }
    if (icon != 0) {
        IDWriteTextFormat *tf = accent_blend > 0.5f ? g_app.ren.tf_body_bold : g_app.ren.tf_body;
        float icon_w = 16.0f;
        float gap = 6.0f;
        float tw = ui_measure_text_width(&g_app.ren, tf, label);
        float total_w = icon_w + gap + tw;
        float start_x = bx + fmaxf(10.0f, (bw - total_w) * 0.5f);
        float text_x = start_x + icon_w + gap;
        ui_draw_icon_ex(&g_app.ren, g_app.ren.tf_icon, icon, start_x, by, icon_w, bh, fg, spin_deg);
        ui_draw_text(&g_app.ren, tf, label, text_x, by, fmaxf(10.0f, bx + bw - text_x - 8.0f), bh, fg,
                     DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    } else {
        ui_draw_text(&g_app.ren, accent_blend > 0.5f ? g_app.ren.tf_body_bold : g_app.ren.tf_body,
                     label, bx + 6.0f, by, bw - 12.0f, bh, fg,
                     DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    add_hit(x, y, w, h, act, idx, sarg);
}

static void draw_button(const UiPalette *pal, float x, float y, float w, float h, const char *label,
                        bool accent, bool danger, HitAction act, int idx, const char *sarg) {
    draw_button_ex(pal, x, y, w, h, label, 0, 0.0f, accent ? 1.0f : 0.0f, false, danger, act, idx, sarg);
}

static void draw_toggle(const UiPalette *pal, float x, float y, bool on, HitAction act, int idx, const char *sarg) {
    float w = 40.0f, h = 20.0f;
    int slot = anim_toggle_slot_for_action(act);
    float target = on ? 1.0f : 0.0f;
    if (!g_app.anim.toggle_init[slot]) {
        g_app.anim.toggle_pos[slot] = target;
        g_app.anim.toggle_target[slot] = target;
        g_app.anim.toggle_vel[slot] = 0.0f;
        g_app.anim.toggle_init[slot] = true;
    } else if (fabsf(g_app.anim.toggle_target[slot] - target) > 0.001f) {
        g_app.anim.toggle_target[slot] = target;
        if (!anim_system_enabled()) {
            g_app.anim.toggle_pos[slot] = target;
            g_app.anim.toggle_vel[slot] = 0.0f;
        } else {
            anim_kick();
        }
    }
    float t = g_app.anim.toggle_pos[slot];
    float tc = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    bool hov = is_hovered(x, y, w, h);

    D2D1_COLOR_F off_bg = hov ? pal->ctrl_hover : pal->ctrl_bg;
    D2D1_COLOR_F on_bg = hov ? pal->accent_hover : pal->accent;
    D2D1_COLOR_F bg = ui_lerp_color(off_bg, on_bg, tc);
    ui_fill_round_rect(&g_app.ren, x, y, w, h, 10.0f, bg);
    if (tc < 0.95f) {
        D2D1_COLOR_F brd = pal->ctrl_border;
        brd.a *= (1.0f - tc);
        ui_draw_round_rect(&g_app.ren, x, y, w, h, 10.0f, brd, 1.1f);
    }
    float knob_x = (x + 10.0f) + (w - 20.0f) * t;
    float knob_r = hov ? 6.6f : 5.8f;
    D2D1_COLOR_F knob = ui_lerp_color(pal->text_secondary, pal->accent_text, tc);
    ui_fill_circle(&g_app.ren, knob_x, y + 10.0f, knob_r, knob);
    add_hit(x, y, w, h, act, idx, sarg);
}

static void draw_badge(const UiPalette *pal, float x, float y, float w, float h, const char *text, D2D1_COLOR_F fg, D2D1_COLOR_F bg) {
    (void)pal;
    ui_fill_round_rect(&g_app.ren, x, y, w, h, h * 0.5f, bg);
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption_bold, text, x + 6, y, w - 12, h, fg,
                 DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
}

static void draw_status_pill(const UiPalette *pal, float x, float y, float w, float h, const char *text,
                             D2D1_COLOR_F dot_col, D2D1_COLOR_F fg, D2D1_COLOR_F bg) {
    (void)pal;
    ui_fill_round_rect(&g_app.ren, x, y, w, h, h * 0.5f, bg);
    ui_fill_circle(&g_app.ren, x + 10.0f, y + h * 0.5f, 3.0f, dot_col);
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption_bold, text, x + 17.0f, y, w - 23.0f, h, fg,
                 DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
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
        ui_draw_bitmap_round(&g_app.ren, &ps->poster_bmp, x, y, w, h, rad, 1.0f, true);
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
    const char *title = sv_tr(STR_LIB_TITLE);
    float title_w = ui_btn_w(g_app.ren.tf_title, title, 12.0f, 80.0f);
    ui_draw_text(&g_app.ren, g_app.ren.tf_title, title, cx, cy, title_w, 32,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    float rx = cx + cw;
    size_t matched_cnt = 0;
    for (size_t k = 0; k < g_app.display_order_count; ++k) {
        const SvDetectedGame *dg = &g_app.detected[g_app.display_order[k]];
        const char *dn = sv_game_display_name(&dg->entry);
        if (g_app.cfg.installed_only && !dg->entry.is_installed) continue;
        if (!platform_matches_filter(dg->entry.platform, g_app.platform_filter)) continue;
        if (g_app.search_query[0] &&
            !sv_strcasestr(dn, g_app.search_query) &&
            !sv_strcasestr(dg->entry.title, g_app.search_query) &&
            !sv_strcasestr(dg->entry.zh_cn, g_app.search_query)) {
            continue;
        }
        ++matched_cnt;
    }
    char stat[128];
    if (matched_cnt != g_app.detected_count) snprintf(stat, sizeof(stat), "%zu / %zu", matched_cnt, g_app.detected_count);
    else snprintf(stat, sizeof(stat), "%zu", g_app.detected_count);
    float stat_w = ui_btn_w(g_app.ren.tf_caption_bold, stat, 16.0f, 44.0f);
    draw_badge(pal, cx + title_w + 4.0f, cy + 7.0f, stat_w, 18.0f, stat, pal->accent, pal->badge_bg);

    const char *vlbl = sv_tr(STR_LIB_VIEW_LABEL);
    float vlbl_w = ui_btn_w(g_app.ren.tf_caption, vlbl, 8.0f, 38.0f);
    DropdownItem kViewItems[2] = {
        {sv_tr(STR_LIB_VIEW_GRID), SV_VIEW_GRID},
        {sv_tr(STR_LIB_VIEW_LIST), SV_VIEW_LIST},
    };
    float vdd_w = fmaxf(ui_btn_w(g_app.ren.tf_body, kViewItems[0].label, 38.0f, 108.0f),
                        ui_btn_w(g_app.ren.tf_body, kViewItems[1].label, 38.0f, 108.0f));
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, vlbl, rx - vdd_w - vlbl_w - 4.0f, cy + 2, vlbl_w, 28,
                 pal->text_secondary, DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_dropdown(pal, DD_VIEW_MODE, rx - vdd_w, cy + 2, vdd_w, 28, nullptr,
                  kViewItems, 2, (int)g_app.cfg.view_mode, true);

    float ty = cy + 42.0f;
    float w_scan = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_LIB_RESCAN), 24.0f, 84.0f);
    float w_db   = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_LIB_UPDATE_DB), 24.0f, 88.0f);
    float w_dir  = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_LIB_OPEN_BACKUP_DIR), 24.0f, 92.0f);
    float w_all  = ui_btn_w(g_app.ren.tf_body_bold, sv_tr(STR_LIB_BACKUP_ALL), 28.0f, 106.0f);
    float btns_total = w_scan + w_db + w_dir + w_all + 36.0f;
    float search_w = fminf(260.0f, cw - btns_total - 10.0f);
    if (search_w < 130.0f) search_w = 130.0f;
    draw_textbox(pal, EDIT_SEARCH, cx, ty, search_w, 32, sv_tr(STR_LIB_SEARCH_HINT), true);
    float bx = cx + search_w + 10.0f;
    draw_button(pal, bx, ty, w_scan, 32, sv_tr(STR_LIB_RESCAN), false, false, ACT_SCAN_FAST, 0, nullptr);
    bx += w_scan + 8.0f;
    draw_button(pal, bx, ty, w_db, 32, sv_tr(STR_LIB_UPDATE_DB), false, false, ACT_UPDATE_DB, 0, nullptr);
    bx += w_db + 8.0f;
    draw_button(pal, bx, ty, w_dir, 32, sv_tr(STR_LIB_OPEN_BACKUP_DIR), false, false, ACT_OPEN_GLOBAL_BACKUP_DIR, 0, nullptr);
    draw_button(pal, rx - w_all, ty, w_all, 32, sv_tr(STR_LIB_BACKUP_ALL), true, false, ACT_BACKUP_ALL, 0, nullptr);

    float filter_y = ty + 42.0f;
    const char *slbl = sv_tr(STR_LIB_SORT_LABEL);
    float slbl_w = ui_btn_w(g_app.ren.tf_body, slbl, 8.0f, 48.0f);
    ui_draw_text(&g_app.ren, g_app.ren.tf_body, slbl, cx, filter_y, slbl_w, 28,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    static const DropdownItem kSortItems[] = {
        {"A → Z", SV_SORT_NAME_ASC},
        {"Z → A", SV_SORT_NAME_DESC},
        {"Save Time (New)", SV_SORT_SAVE_TIME},
        {"Save Time (Old)", SV_SORT_SAVE_TIME_ASC},
        {"Backup Time (New)", SV_SORT_BACKUP_TIME},
        {"Backup Time (Old)", SV_SORT_BACKUP_TIME_ASC},
        {"Size (Desc)", SV_SORT_SIZE_DESC},
        {"Size (Asc)", SV_SORT_SIZE_ASC},
    };
    float sort_x = cx + slbl_w + 4.0f;
    draw_dropdown(pal, DD_SORT_MODE, sort_x, filter_y, 178, 28, nullptr,
                  kSortItems, (int)(sizeof(kSortItems) / sizeof(kSortItems[0])),
                  (int)g_app.cfg.sort_mode, true);

    const char *plbl = sv_tr(STR_LIB_PLATFORM_LABEL);
    float plbl_w = ui_btn_w(g_app.ren.tf_body, plbl, 8.0f, 56.0f);
    float plat_lbl_x = sort_x + 194.0f;
    ui_draw_text(&g_app.ren, g_app.ren.tf_body, plbl, plat_lbl_x, filter_y, plbl_w, 28,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    DropdownItem kPlatItems[8] = {
        {sv_tr(STR_LIB_ALL_PLATFORMS), 0}, {"Steam", 1}, {"Epic", 2}, {"EA", 3},
        {"Ubisoft", 4}, {"Rockstar", 5}, {"Xbox", 6}, {"Other", 7},
    };
    float plat_dd_x = plat_lbl_x + plbl_w + 4.0f;
    draw_dropdown(pal, DD_PLATFORM_FILTER, plat_dd_x, filter_y, 152, 28, nullptr,
                  kPlatItems, 8, g_app.platform_filter, true);

    const char *inst_lbl = sv_tr(STR_LIB_INSTALLED_ONLY);
    float w_inst = ui_btn_w(g_app.ren.tf_body_bold, inst_lbl, 38.0f, 98.0f);
    draw_button_ex(pal, plat_dd_x + 162.0f, filter_y, w_inst, 28.0f, inst_lbl,
                   g_app.cfg.installed_only ? 0xE73E : 0xE71C, 0.0f,
                   g_app.cfg.installed_only ? 1.0f : 0.0f, false, false,
                   ACT_TOGGLE_INSTALLED_ONLY, 0, nullptr);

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
            const char *disp_name = sv_game_display_name(&dg->entry);
            if (g_app.cfg.installed_only && !dg->entry.is_installed) continue;
            if (!platform_matches_filter(dg->entry.platform, g_app.platform_filter)) continue;
            if (g_app.search_query[0] &&
                !sv_strcasestr(disp_name, g_app.search_query) &&
                !sv_strcasestr(dg->entry.title, g_app.search_query) &&
                !sv_strcasestr(dg->entry.zh_cn, g_app.search_query)) {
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
                const char *run_txt = sv_tr(STR_BADGE_RUNNING);
                float rw = ui_btn_w(g_app.ren.tf_caption_bold, run_txt, 14.0f, 54.0f);
                draw_badge(pal, info_x + info_w - 72.0f - rw, y + 11, rw, 20, run_txt,
                           (D2D1_COLOR_F){1,1,1,1}, (D2D1_COLOR_F){0.12f, 0.62f, 0.28f, 0.90f});
            }

            char sz_str[32], mt_str[32], bak_disp[32], sub[192];
            sv_format_size(dg->save_size, sz_str, sizeof(sz_str));
            sv_format_time_ms(dg->latest_mtime_ms, mt_str, sizeof(mt_str));
            sv_format_version_display(dg->latest_backup_str, bak_disp, sizeof(bak_disp));
            snprintf(sub, sizeof(sub), "%s: %s · %s %s   |   %s: %s",
                     sv_tr(STR_LIB_SAVE_LBL), sz_str,
                     sv_tr(STR_LIB_UPDATED_LBL), mt_str,
                     sv_tr(STR_LIB_LATEST_BACKUP_LBL), bak_disp[0] ? bak_disp : sv_tr(STR_LIB_NONE));
            ui_draw_text(&g_app.ren, g_app.ren.tf_caption, sub, info_x, y + 36, info_w, 20,
                         pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

            float act_x = cx + row_w - right_btns_w;
            // Open folder icon button
            bool fhov = is_hovered(act_x, y + 18, 30, 30);
            ui_fill_round_rect(&g_app.ren, act_x, y + 18, 30, 30, 5.0f, fhov ? pal->ctrl_hover : pal->ctrl_bg);
            ui_draw_round_rect(&g_app.ren, act_x, y + 18, 30, 30, 5.0f, pal->ctrl_border, 1.0f);
            ui_draw_icon(&g_app.ren, 0xE8B7, act_x, y + 18, 30, 30, pal->text_primary);
            add_hit(act_x, y + 18, 30, 30, ACT_OPEN_SAVE_DIR, (int)i, nullptr);

            draw_button(pal, act_x + 36, y + 18, 70, 30, sv_tr(STR_LIB_EXPORT), false, false, ACT_EXPORT_LIVE_GAME_ZIP, (int)i, nullptr);
            draw_button(pal, act_x + 112, y + 18, 92, 30, sv_tr(STR_LIB_BACKUP_NOW), true, false, ACT_BACKUP_ONE, (int)i, nullptr);
            draw_button(pal, act_x + 210, y + 18, 70, 30, sv_tr(STR_LIB_RESTORE), false, false, ACT_JUMP_RESTORE_GAME, (int)i, dg->entry.id);
        }
        g_app.content_h[TAB_BACKUP] = (float)shown * (row_h + row_gap) + 24.0f;
    } else {
        // Poster Grid View Mode
        float avail_w = cw - 12.0f;
        float gap_x = 14.0f;
        float gap_y = 16.0f;
        int cols = (int)floorf((avail_w + gap_x) / (196.0f + gap_x));
        if (cols < 2) cols = 2;
        if (cols > 6) cols = 6;
        float card_w = (avail_w - gap_x * (float)(cols - 1)) / (float)cols;
        float poster_pad = 3.0f;
        float inner_w = card_w - poster_pad * 2.0f;
        float poster_h = floorf(inner_w * 1.46f);
        float text_area_h = 104.0f;
        float card_h = poster_pad + poster_h + text_area_h;

        for (size_t k = 0; k < count; ++k) {
            size_t i = g_app.display_order[k];
            const SvDetectedGame *dg = &g_app.detected[i];
            const char *disp_name = sv_game_display_name(&dg->entry);
            if (g_app.cfg.installed_only && !dg->entry.is_installed) continue;
            if (!platform_matches_filter(dg->entry.platform, g_app.platform_filter)) continue;
            if (g_app.search_query[0] &&
                !sv_strcasestr(disp_name, g_app.search_query) &&
                !sv_strcasestr(dg->entry.title, g_app.search_query) &&
                !sv_strcasestr(dg->entry.zh_cn, g_app.search_query)) {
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
                const char *run_txt = sv_tr(STR_BADGE_RUNNING);
                float rw = ui_btn_w(g_app.ren.tf_caption_bold, run_txt, 14.0f, 56.0f);
                draw_badge(pal, px + inner_w - rw - 8.0f, py + 8, rw, 20, run_txt,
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
            snprintf(line2, sizeof(line2), "%s: %s", sv_tr(STR_LIB_BACKUP_SHORT), bak_disp[0] ? bak_disp : sv_tr(STR_LIB_NONE));
            ui_draw_text(&g_app.ren, g_app.ren.tf_caption, line2, tx, ty0 + 40, tw, 18,
                         bak_disp[0] ? pal->accent : pal->text_tertiary,
                         DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

            float by = ty0 + 62.0f;
            float export_w = fminf(58.0f, ui_btn_w(g_app.ren.tf_body, sv_tr(STR_LIB_EXPORT), 12.0f, 44.0f));
            float sec_w    = fminf(58.0f, ui_btn_w(g_app.ren.tf_body, sv_tr(STR_LIB_RESTORE), 12.0f, 44.0f));
            float pri_w    = tw - export_w - sec_w - 8.0f;
            draw_button(pal, tx, by, pri_w, 28, sv_tr(STR_LIB_BACKUP_NOW), true, false, ACT_BACKUP_ONE, (int)i, nullptr);
            draw_button(pal, tx + pri_w + 4.0f, by, export_w, 28, sv_tr(STR_LIB_EXPORT), false, false, ACT_EXPORT_LIVE_GAME_ZIP, (int)i, nullptr);
            draw_button(pal, tx + pri_w + export_w + 8.0f, by, sec_w, 28, sv_tr(STR_LIB_RESTORE), false, false,
                        ACT_JUMP_RESTORE_GAME, (int)i, dg->entry.id);
        }
        int rows = (shown + cols - 1) / cols;
        g_app.content_h[TAB_BACKUP] = (float)rows * (card_h + gap_y) + 24.0f;
    }

    if (shown == 0) {
        const char *empty_msg = (InterlockedCompareExchange(&g_app.active_workers, 0, 0) > 0 && g_app.detected_count == 0)
                                    ? sv_tr(STR_LIB_SCANNING)
                                    : sv_tr(STR_LIB_NO_GAMES);
        ui_draw_text(&g_app.ren, g_app.ren.tf_body, empty_msg,
                     cx, list_y + 40, cw, 40, pal->text_secondary,
                     DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    ui_pop_clip(&g_app.ren);
    // Keep partially scrolled cards from intercepting the fixed toolbar.
    clip_hits_range(list_hit_start, cx, list_y, cw, list_h);
}

static void draw_tab_restore(const UiPalette *pal, float cx, float cy, float cw, float ch) {
    ui_draw_text(&g_app.ren, g_app.ren.tf_title, sv_tr(STR_HIST_TITLE), cx, cy, 420, 32,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    float top_y = cy + 44.0f;
    float left_w = 274.0f;
    float right_x = cx + left_w + 16.0f;
    float right_w = cw - left_w - 16.0f;
    float body_h = ch - 44.0f;

    ui_fill_round_rect(&g_app.ren, cx, top_y, left_w, body_h, 8.0f, pal->card_bg);
    ui_draw_round_rect(&g_app.ren, cx, top_y, left_w, body_h, 8.0f, pal->card_border, 1.0f);

    if (g_app.backup_group_count == 0) {
        ui_draw_text(&g_app.ren, g_app.ren.tf_body, sv_tr(STR_HIST_EMPTY), cx + 12, top_y + 30, left_w - 24, 30,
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

            char gdisp[SV_MAX_NAME];
            backup_group_display_name(g, gdisp, sizeof(gdisp));
            const PosterSlot *ps = find_poster_slot_by_id(g->game_id);
            draw_poster_artwork(ps, gdisp, cx + 16, gy + 5, 32, 44, 4.0f);

            ui_draw_text(&g_app.ren, g_app.ren.tf_body_bold, gdisp, cx + 56, gy + 7, left_w - 68, 20,
                         pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            char meta[64], sz[32];
            sv_format_size(g->total_size, sz, sizeof(sz));
            snprintf(meta, sizeof(meta), "%zu · %s", g->version_count, sz);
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
        // Game-level actions ONLY (removed redundant "还原选中版本")
        float w_up  = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_HIST_UPLOAD_CLOUD), 24.0f, 100.0f);
        float w_exp = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_HIST_EXPORT_ALL), 24.0f, 96.0f);
        char gdisp[SV_MAX_NAME];
        backup_group_display_name(g, gdisp, sizeof(gdisp));
        ui_draw_text(&g_app.ren, g_app.ren.tf_heading, gdisp, right_x, top_y, right_w - w_up - w_exp - 20.0f, 28,
                     pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

        draw_button(pal, right_x + right_w - w_up - w_exp - 8.0f, top_y, w_exp, 28, sv_tr(STR_HIST_EXPORT_ALL), false, false, ACT_EXPORT_GAME_BACKUPS_ZIP, g_app.selected_restore_group, g->game_id);
        draw_button(pal, right_x + right_w - w_up, top_y, w_up, 28, sv_tr(STR_HIST_UPLOAD_CLOUD), false, false, ACT_SYNC_ONE_GAME, 0, g->game_id);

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

                const char *pin_lbl = v->is_permanent ? sv_tr(STR_HIST_UNPIN) : sv_tr(STR_HIST_PIN);
                const char *dir_lbl = sv_tr(STR_HIST_OPEN_DIR);
                const char *zip_lbl = sv_tr(STR_HIST_EXPORT_ZIP);
                const char *rst_lbl = sv_tr(STR_HIST_RESTORE_BTN);
                const char *del_lbl = sv_tr(STR_HIST_DELETE);

                float w_del = ui_btn_w(g_app.ren.tf_body, del_lbl, 18.0f, 52.0f);
                float w_rst = ui_btn_w(g_app.ren.tf_body_bold, rst_lbl, 22.0f, 68.0f);
                float w_zip = ui_btn_w(g_app.ren.tf_body, zip_lbl, 18.0f, 56.0f);
                float w_dir = ui_btn_w(g_app.ren.tf_body, dir_lbl, 18.0f, 64.0f);
                float w_pin = ui_btn_w(g_app.ren.tf_body, pin_lbl, 18.0f, 56.0f);
                float all_bw = w_pin + w_dir + w_zip + w_rst + w_del + 24.0f;
                float bx = right_x + right_w - 14.0f - all_bw;
                add_hit(right_x, vy, fmaxf(120.0f, bx - right_x - 8.0f), 70, ACT_SELECT_RESTORE_VER, (int)j, nullptr);

                char disp_time[32];
                sv_format_version_display(v->version_id, disp_time, sizeof(disp_time));
                ui_draw_text(&g_app.ren, g_app.ren.tf_body_bold, disp_time, right_x + 14, vy + 10, 186, 22,
                             pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                if (v->is_permanent) {
                    float pw = ui_btn_w(g_app.ren.tf_caption_bold, sv_tr(STR_HIST_PIN), 16.0f, 46.0f);
                    draw_badge(pal, right_x + 202, vy + 11, pw, 20, sv_tr(STR_HIST_PIN), pal->warning,
                               (D2D1_COLOR_F){ pal->warning.r, pal->warning.g, pal->warning.b, 0.16f });
                }

                char sz[32];
                sv_format_size(v->size_bytes, sz, sizeof(sz));
                ui_draw_text(&g_app.ren, g_app.ren.tf_caption, sz, right_x + 14, vy + 36, fmaxf(120.0f, bx - right_x - 24.0f), 20,
                             pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

                float cur_bx = bx;
                draw_button(pal, cur_bx, vy + 20, w_pin, 30, pin_lbl, false, false, ACT_PIN_VERSION, (int)j, nullptr);
                cur_bx += w_pin + 6.0f;
                draw_button(pal, cur_bx, vy + 20, w_dir, 30, dir_lbl, false, false, ACT_OPEN_BACKUP_DIR, (int)j, nullptr);
                cur_bx += w_dir + 6.0f;
                draw_button(pal, cur_bx, vy + 20, w_zip, 30, zip_lbl, false, false, ACT_EXPORT_VERSION_ZIP, (int)j, nullptr);
                cur_bx += w_zip + 6.0f;
                draw_button(pal, cur_bx, vy + 20, w_rst, 30, rst_lbl, true, false, ACT_RESTORE_VERSION, (int)j, nullptr);
                cur_bx += w_rst + 6.0f;
                draw_button(pal, cur_bx, vy + 20, w_del, 30, del_lbl, false, true, ACT_DEL_VERSION, (int)j, nullptr);
            }
            vy += 78.0f;
        }
        ui_pop_clip(&g_app.ren);
        clip_hits_range(ver_hit_start, right_x, top_y + 38, right_w, body_h - 38);
        g_app.content_h[TAB_RESTORE] = g->version_count * 78.0f + 20.0f;
    }
}

static void draw_tab_custom(const UiPalette *pal, float cx, float cy, float cw, float ch) {
    ui_draw_text(&g_app.ren, g_app.ren.tf_title, sv_tr(STR_CUST_TITLE), cx, cy, 380, 32,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    float y = cy + 44.0f - g_app.scroll_y[TAB_CUSTOM];
    float clip_top = cy + 38.0f;
    float clip_bot = cy + ch;
    g_app.tab_viewport_h[TAB_CUSTOM] = ch - 38.0f;
    int custom_hit_start = g_app.hit_count;
    ui_push_clip(&g_app.ren, cx, clip_top, cw, ch - 38.0f);

    // Card 1: Export & Import (plaintext credential export removed per security audit)
    g_app.export_include_sec = false;
    ui_fill_round_rect(&g_app.ren, cx, y, cw - 8, 118, 8.0f, pal->card_bg);
    ui_draw_round_rect(&g_app.ren, cx, y, cw - 8, 118, 8.0f, pal->card_border, 1.0f);
    ui_draw_text(&g_app.ren, g_app.ren.tf_heading, sv_tr(STR_CUST_EXPORT_CARD), cx + 16, y + 12, 480, 24,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    float cfg_lbl_w = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_CUST_INC_CONFIG), 12.0f, 160.0f);
    ui_draw_text(&g_app.ren, g_app.ren.tf_body, sv_tr(STR_CUST_INC_CONFIG), cx + 16, y + 48, cfg_lbl_w, 22,
                 pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_toggle(pal, cx + 24.0f + cfg_lbl_w, y + 49, g_app.export_include_cfg, ACT_TOGGLE_EXPORT_CFG, 0, nullptr);

    float w_eall = ui_btn_w(g_app.ren.tf_body_bold, sv_tr(STR_CUST_EXPORT_ALL_BTN), 28.0f, 180.0f);
    float w_imp  = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_CUST_IMPORT_BTN), 28.0f, 170.0f);
    draw_button(pal, cx + 16, y + 78, w_eall, 30, sv_tr(STR_CUST_EXPORT_ALL_BTN), true, false, ACT_EXPORT_ARCHIVE, 0, nullptr);
    draw_button(pal, cx + 26.0f + w_eall, y + 78, w_imp, 30, sv_tr(STR_CUST_IMPORT_BTN), false, false, ACT_IMPORT_ARCHIVE, 0, nullptr);
    y += 134.0f;

    // Precompute wrapped quick-path chips height so card never clips
    static const struct { const char *label; const char *tpl; float w; } chips[] = {
        {"+ AppData", "{{p|appdata}}", 92.0f},
        {"+ LocalAppData", "{{p|localappdata}}", 116.0f},
        {"+ Documents", "{{p|userprofile/documents}}", 102.0f},
        {"+ LocalLow", "{{p|userprofile/appdata/locallow}}", 94.0f},
        {"+ Steam", "{{p|steam}}", 84.0f},
        {"+ UID", "{{p|uid}}", 74.0f},
    };
    float chip_max_x = cx + cw - 24.0f;
    float test_cx = cx + 16.0f;
    int chip_rows = 1;
    for (int i = 0; i < 6; ++i) {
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
    ui_draw_text(&g_app.ren, g_app.ren.tf_heading, sv_tr(STR_CUST_ADD_CARD), cx + 16, y + 12, 580, 24,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    float half_w = (cw - 56) * 0.5f;
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, sv_tr(STR_CUST_GAME_NAME), cx + 16, y + 42, half_w, 18, pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_textbox(pal, EDIT_CUSTOM_TITLE, cx + 16, y + 62, half_w, 30, "Black Myth: Wukong", y + 92 > clip_top && y + 62 < clip_bot);

    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, sv_tr(STR_CUST_PROC_NAME), cx + 32 + half_w, y + 42, half_w, 18, pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_textbox(pal, EDIT_CUSTOM_EXE, cx + 32 + half_w, y + 62, half_w, 30, "b1-Win64-Shipping.exe", y + 92 > clip_top && y + 62 < clip_bot);

    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, sv_tr(STR_CUST_SAVE_PATH), cx + 16, y + 100, 380, 18, pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    float w_bdir = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_CUST_BROWSE_DIR), 22.0f, 84.0f);
    float w_bfil = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_CUST_BROWSE_FILE), 22.0f, 76.0f);
    draw_textbox(pal, EDIT_CUSTOM_PATH, cx + 16, y + 120, cw - w_bdir - w_bfil - 58.0f, 30, "%APPDATA%\\MyGame\\Saves", y + 150 > clip_top && y + 120 < clip_bot);
    draw_button(pal, cx + cw - w_bdir - w_bfil - 32.0f, y + 120, w_bdir, 30, sv_tr(STR_CUST_BROWSE_DIR), false, false, ACT_BROWSE_CUSTOM_DIR, 0, nullptr);
    draw_button(pal, cx + cw - w_bfil - 24.0f, y + 120, w_bfil, 30, sv_tr(STR_CUST_BROWSE_FILE), false, false, ACT_BROWSE_CUSTOM_FILE, 0, nullptr);

    float chip_x = cx + 16.0f;
    float chip_y = y + 158.0f;
    for (int i = 0; i < 6; ++i) {
        if (chip_x + chips[i].w > chip_max_x && chip_x > cx + 16.0f) {
            chip_x = cx + 16.0f;
            chip_y += 30.0f;
        }
        draw_button(pal, chip_x, chip_y, chips[i].w, 24, chips[i].label, false, false,
                    ACT_INSERT_PLACEHOLDER, i, chips[i].tpl);
        chip_x += chips[i].w + 6.0f;
    }

    float y2 = y + 190.0f + extra_chip_h;
    float w_post = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_CUST_BROWSE_POSTER), 24.0f, 118.0f);
    float w_save = ui_btn_w(g_app.ren.tf_body_bold, sv_tr(STR_CUST_SAVE_BTN), 24.0f, 118.0f);
    float right_col_w = fmaxf(w_post, w_save);
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, sv_tr(STR_CUST_POSTER_PATH), cx + 16, y2, 380, 18, pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_textbox(pal, EDIT_CUSTOM_POSTER, cx + 16, y2 + 20, cw - right_col_w - 50.0f, 30, "JPG / PNG / WebP", y2 + 50 > clip_top && y2 + 20 < clip_bot);
    draw_button(pal, cx + cw - right_col_w - 24.0f, y2 + 20, right_col_w, 30, sv_tr(STR_CUST_BROWSE_POSTER), false, false, ACT_BROWSE_CUSTOM_POSTER, 0, nullptr);

    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, sv_tr(STR_CUST_REG_PATH), cx + 16, y2 + 56, 380, 18, pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_textbox(pal, EDIT_CUSTOM_REG, cx + 16, y2 + 74, cw - right_col_w - 50.0f, 30, "HKEY_CURRENT_USER\\Software\\...", y2 + 104 > clip_top && y2 + 74 < clip_bot);
    draw_button(pal, cx + cw - right_col_w - 24.0f, y2 + 74, right_col_w, 30, sv_tr(STR_CUST_SAVE_BTN), true, false, ACT_ADD_CUSTOM_GAME, 0, nullptr);
    y += card2_h + 16.0f;

    ui_draw_text(&g_app.ren, g_app.ren.tf_heading, sv_tr(STR_CUST_LIST_TITLE), cx, y, 280, 24,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    y += 30.0f;
    if (g_app.custom_count == 0) {
        ui_fill_round_rect(&g_app.ren, cx, y, cw - 8, 56, 7.0f, pal->card_bg);
        ui_draw_round_rect(&g_app.ren, cx, y, cw - 8, 56, 7.0f, pal->card_border, 1.0f);
        ui_draw_text(&g_app.ren, g_app.ren.tf_caption, sv_tr(STR_CUST_EMPTY_HINT), cx + 16, y + 12, cw - 40, 32,
                     pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        y += 64.0f;
    }
    for (size_t i = 0; i < g_app.custom_count; ++i) {
        const SvGameEntry *cg = &g_app.custom_games[i];
        ui_fill_round_rect(&g_app.ren, cx, y, cw - 8, 54, 7.0f, pal->card_bg);
        ui_draw_round_rect(&g_app.ren, cx, y, cw - 8, 54, 7.0f, pal->card_border, 1.0f);
        ui_draw_text(&g_app.ren, g_app.ren.tf_body_bold, cg->title, cx + 14, y + 6, 300, 20,
                     pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        const char *p0 = cg->win_templates.count > 0 ? cg->win_templates.items[0] : (cg->reg_templates.count > 0 ? cg->reg_templates.items[0] : "");
        char disp_p0[SV_MAX_PATH];
        if (sv_strncasecmp(p0, "{{p|userprofile/documents}}", 27) == 0) snprintf(disp_p0, sizeof(disp_p0), "~\\Documents%s", p0 + 27);
        else if (sv_strncasecmp(p0, "{{p|userprofile/appdata/locallow}}", 34) == 0) snprintf(disp_p0, sizeof(disp_p0), "~\\AppData\\LocalLow%s", p0 + 34);
        else if (sv_strncasecmp(p0, "{{p|userprofile}}", 17) == 0) snprintf(disp_p0, sizeof(disp_p0), "~%s", p0 + 17);
        else if (sv_strncasecmp(p0, "{{p|appdata}}", 13) == 0) snprintf(disp_p0, sizeof(disp_p0), "%%APPDATA%%%s", p0 + 13);
        else if (sv_strncasecmp(p0, "{{p|localappdata}}", 18) == 0) snprintf(disp_p0, sizeof(disp_p0), "%%LOCALAPPDATA%%%s", p0 + 18);
        else sv_strlcpy(disp_p0, p0, sizeof(disp_p0));
        ui_draw_text(&g_app.ren, g_app.ren.tf_caption, disp_p0, cx + 14, y + 28, cw - 130, 18,
                     pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        float w_del = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_HIST_DELETE), 20.0f, 68.0f);
        draw_button(pal, cx + cw - w_del - 22.0f, y + 12, w_del, 28, sv_tr(STR_HIST_DELETE), false, true, ACT_DEL_CUSTOM_GAME, (int)i, nullptr);
        y += 62.0f;
    }

    ui_pop_clip(&g_app.ren);
    clip_hits_range(custom_hit_start, cx, clip_top, cw, ch - 38.0f);
    g_app.content_h[TAB_CUSTOM] = (y + g_app.scroll_y[TAB_CUSTOM]) - (cy + 44.0f) + 20.0f;
}

static void draw_cloud_shimmer(const UiPalette *pal, float x, float y, float w) {
    if (InterlockedCompareExchange(&g_app.active_workers, 0, 0) <= 0) return;
    float p = anim_ease_in_out_cubic(g_app.anim.sync_shimmer_phase);
    float seg_w = w * 0.30f;
    float sx = x + (w - seg_w) * p;
    ui_fill_round_rect(&g_app.ren, sx, y, seg_w, 2.5f, 1.25f, pal->accent);
}

typedef enum ProviderIconKind {
    PROV_ICON_GDRIVE = 0,
    PROV_ICON_ONEDRIVE = 1,
    PROV_ICON_WEBDAV = 2,
} ProviderIconKind;

static void draw_provider_icon_box(float x, float y, bool enabled, ProviderIconKind kind) {
    if (kind == PROV_ICON_GDRIVE || kind == PROV_ICON_ONEDRIVE) {
        bool dark = ui_app_is_dark();
        D2D1_COLOR_F tile_bg = dark
            ? (D2D1_COLOR_F){ 1.0f, 1.0f, 1.0f, enabled ? 0.085f : 0.045f }
            : (D2D1_COLOR_F){ 1.0f, 1.0f, 1.0f, enabled ? 0.96f : 0.72f };
        D2D1_COLOR_F tile_brd = dark
            ? (D2D1_COLOR_F){ 1.0f, 1.0f, 1.0f, enabled ? 0.14f : 0.07f }
            : (D2D1_COLOR_F){ 0.0f, 0.0f, 0.0f, enabled ? 0.09f : 0.05f };
        ui_fill_round_rect(&g_app.ren, x, y, 40.0f, 40.0f, 9.0f, tile_bg);
        ui_draw_round_rect(&g_app.ren, x, y, 40.0f, 40.0f, 9.0f, tile_brd, 1.0f);
        float alpha = enabled ? 1.0f : 0.42f;
        if (kind == PROV_ICON_GDRIVE) {
            ui_draw_gdrive_logo(&g_app.ren, x + 20.0f, y + 20.0f, 24.0f, alpha);
        } else {
            ui_draw_onedrive_logo(&g_app.ren, x + 20.0f, y + 20.0f, 26.0f, alpha);
        }
        return;
    }
    D2D1_COLOR_F g0 = enabled ? (D2D1_COLOR_F){0.529f, 0.392f, 0.722f, 1.0f} : (D2D1_COLOR_F){0.54f, 0.54f, 0.56f, 0.85f};
    D2D1_COLOR_F g1 = enabled ? (D2D1_COLOR_F){0.706f, 0.627f, 1.0f, 1.0f}   : (D2D1_COLOR_F){0.39f, 0.39f, 0.41f, 0.85f};
    ui_fill_linear_gradient_round_rect(&g_app.ren, x, y, 40.0f, 40.0f, 9.0f,
                                       x, y, x + 40.0f, y + 40.0f, g0, g1);
    D2D1_COLOR_F white = {1.0f, 1.0f, 1.0f, enabled ? 0.98f : 0.78f};
    ui_draw_server_vector(&g_app.ren, x + 20.0f, y + 20.0f, white);
}

static void draw_tab_cloud(const UiPalette *pal, float cx, float cy, float cw, float ch) {
    anim_sync_cloud_targets();

    // Centered max-width 880px container (Win11 Fluent spacious layout)
    float max_w = 880.0f;
    float bx = cx;
    float bw = cw - 8.0f;
    if (bw > max_w) {
        bx = cx + (bw - max_w) * 0.5f;
        bw = max_w;
    }

    bool busy = (InterlockedCompareExchange(&g_app.active_workers, 0, 0) > 0);
    int enabled_clouds = anim_enabled_cloud_count();

    // ------------------------------------------------------------------
    // 1. Page Header: Title + Segmented Mode Control + Single Primary CTA
    // ------------------------------------------------------------------
    ui_draw_text(&g_app.ren, g_app.ren.tf_page_title, sv_tr(STR_CLOUD_TITLE), bx, cy, 320.0f, 38.0f,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    const char *top_act_lbl = (g_app.cfg.sync_mode == SV_SYNC_INCREMENTAL)
                              ? sv_tr(STR_CLOUD_UPLOAD_ALL) : sv_tr(STR_CLOUD_SYNC_ALL);
    wchar_t top_icon = busy ? 0xE895 : ((g_app.cfg.sync_mode == SV_SYNC_INCREMENTAL) ? 0xE898 : 0xE895);
    float cta_w = ui_btn_w(g_app.ren.tf_body_bold, top_act_lbl, 44.0f, 124.0f);
    float cta_x = bx + bw - cta_w;
    draw_button_ex(pal, cta_x, cy + 3.0f, cta_w, 32.0f, top_act_lbl,
                   top_icon, busy ? g_app.anim.sync_spin_deg : 0.0f,
                   1.0f, false, false, ACT_SYNC_ALL_NOW, 0, nullptr);

    // Animated Segmented Control: [ Upload only | Two-way sync ] (dynamically measured!)
    const char *seg0_lbl = sv_tr(STR_CLOUD_MODE_UPLOAD);
    const char *seg1_lbl = sv_tr(STR_CLOUD_MODE_BIDIR);
    float half_seg = fmaxf(ui_btn_w(g_app.ren.tf_body_bold, seg0_lbl, 22.0f, 82.0f),
                           ui_btn_w(g_app.ren.tf_body_bold, seg1_lbl, 22.0f, 82.0f));
    float seg_w = half_seg * 2.0f + 4.0f, seg_h = 32.0f;
    float seg_x = cta_x - seg_w - 10.0f;
    float seg_y = cy + 3.0f;
    D2D1_COLOR_F seg_bg = pal->is_dark ? (D2D1_COLOR_F){1,1,1,0.045f} : (D2D1_COLOR_F){0,0,0,0.045f};
    ui_fill_round_rect(&g_app.ren, seg_x, seg_y, seg_w, seg_h, 6.0f, seg_bg);
    ui_draw_round_rect(&g_app.ren, seg_x, seg_y, seg_w, seg_h, 6.0f, pal->layer_border, 1.0f);

    float sp = g_app.anim.seg_pos;
    if (sp < 0.0f) sp = 0.0f;
    if (sp > 1.0f) sp = 1.0f;
    float thumb_x = seg_x + 2.0f + sp * half_seg;
    D2D1_COLOR_F thumb_bg = pal->is_dark ? (D2D1_COLOR_F){1,1,1,0.12f} : (D2D1_COLOR_F){1,1,1,0.96f};
    ui_fill_round_rect(&g_app.ren, thumb_x, seg_y + 2.0f, half_seg, seg_h - 4.0f, 4.0f, thumb_bg);
    if (!pal->is_dark) {
        ui_draw_round_rect(&g_app.ren, thumb_x, seg_y + 2.0f, half_seg, seg_h - 4.0f, 4.0f, pal->card_border, 0.8f);
    }

    D2D1_COLOR_F lbl0_col = ui_lerp_color(pal->text_primary, pal->text_secondary, sp);
    D2D1_COLOR_F lbl1_col = ui_lerp_color(pal->text_secondary, pal->text_primary, sp);
    ui_draw_text(&g_app.ren, sp < 0.5f ? g_app.ren.tf_body_bold : g_app.ren.tf_body,
                 seg0_lbl, seg_x + 2.0f, seg_y, half_seg, seg_h, lbl0_col,
                 DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    ui_draw_text(&g_app.ren, sp >= 0.5f ? g_app.ren.tf_body_bold : g_app.ren.tf_body,
                 seg1_lbl, seg_x + 2.0f + half_seg, seg_y, half_seg, seg_h, lbl1_col,
                 DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    add_hit(seg_x, seg_y, half_seg + 2.0f, seg_h, ACT_SET_SYNC_MODE, SV_SYNC_INCREMENTAL, nullptr);
    add_hit(seg_x + half_seg + 2.0f, seg_y, half_seg + 2.0f, seg_h, ACT_SET_SYNC_MODE, SV_SYNC_BIDIRECTIONAL, nullptr);

    int cloud_hit_start = g_app.hit_count;
    float clip_top = cy + 48.0f;
    float clip_h = ch - 48.0f;
    g_app.tab_viewport_h[TAB_CLOUD] = clip_h;
    ui_push_clip(&g_app.ren, cx - 4.0f, clip_top, cw + 8.0f, clip_h);

    float y = clip_top + 4.0f - g_app.scroll_y[TAB_CLOUD];
    float col_x = bx + 20.0f + 56.0f;
    float col_w = bw - 20.0f - 56.0f - 20.0f;

    // ------------------------------------------------------------------
    // 2. Hero Overview Card (96px, Dynamic Route Pills — ZERO truncation!)
    // ------------------------------------------------------------------
    float hero_h = 96.0f;
    D2D1_COLOR_F hero_c0 = pal->accent;
    D2D1_COLOR_F hero_c1 = pal->accent;
    hero_c0.a = pal->is_dark ? 0.14f : 0.10f;
    hero_c1.a = pal->is_dark ? 0.03f : 0.02f;
    D2D1_COLOR_F hero_brd = pal->accent;
    hero_brd.a = pal->is_dark ? 0.22f : 0.18f;
    ui_fill_linear_gradient_round_rect(&g_app.ren, bx, y, bw, hero_h, 8.0f,
                                       bx, y, bx + bw, y, hero_c0, hero_c1);
    ui_draw_round_rect(&g_app.ren, bx, y, bw, hero_h, 8.0f, hero_brd, 1.0f);

    float ring_cx = bx + 20.0f + 28.0f;
    float ring_cy = y + hero_h * 0.5f;
    ui_draw_ring_progress(&g_app.ren, ring_cx, ring_cy, 24.0f, 4.5f,
                          g_app.anim.hero_ring, pal->divider, pal->accent);
    char ring_txt[16];
    snprintf(ring_txt, sizeof(ring_txt), "%d/3", enabled_clouds);
    ui_draw_text(&g_app.ren, g_app.ren.tf_heading, ring_txt, ring_cx - 22.0f, ring_cy - 12.0f, 44.0f, 24.0f,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    char hero_title[128];
    snprintf(hero_title, sizeof(hero_title), "%s · %d/3",
             enabled_clouds > 0 ? sv_tr(STR_CLOUD_HERO_ALL_OK) : sv_tr(STR_CLOUD_HERO_DISABLED),
             enabled_clouds);
    ui_draw_text(&g_app.ren, g_app.ren.tf_hero_title, hero_title, bx + 92.0f, y + 14.0f, bw - 180.0f, 24.0f,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, sv_tr(STR_CLOUD_HERO_SUB),
                 bx + 92.0f, y + 39.0f, bw - 180.0f, 18.0f,
                 pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    // Dynamic Route Pills (width measured via DirectWrite — never clips!)
    float px = bx + 92.0f;
    float py = y + 63.0f;
    bool gd_local = g_app.cfg.gdrive.use_local_sync && g_app.cfg.gdrive.local_sync_dir[0];
    bool od_local = g_app.cfg.onedrive.use_local_sync && g_app.cfg.onedrive.local_sync_dir[0];
    int pills_drawn = 0;
    if (g_app.cfg.gdrive.enabled) {
        char t[96];
        snprintf(t, sizeof(t), "Google Drive → %s", gd_local ? sv_tr(STR_CLOUD_STATUS_LOCAL_APP) : "OAuth API");
        float pw = ui_btn_w(g_app.ren.tf_caption_bold, t, 20.0f, 110.0f);
        draw_badge(pal, px, py, pw, 20.0f, t, pal->text_secondary, pal->neutral_pill_bg);
        px += pw + 8.0f;
        ++pills_drawn;
    }
    if (g_app.cfg.onedrive.enabled) {
        char t[96];
        snprintf(t, sizeof(t), "OneDrive → %s", od_local ? sv_tr(STR_CLOUD_STATUS_LOCAL_APP) : "OAuth API");
        float pw = ui_btn_w(g_app.ren.tf_caption_bold, t, 20.0f, 110.0f);
        draw_badge(pal, px, py, pw, 20.0f, t, pal->text_secondary, pal->neutral_pill_bg);
        px += pw + 8.0f;
        ++pills_drawn;
    }
    if (g_app.cfg.webdav.enabled) {
        const char *t = "WebDAV (rclone)";
        float pw = ui_btn_w(g_app.ren.tf_caption_bold, t, 20.0f, 96.0f);
        draw_badge(pal, px, py, pw, 20.0f, t, pal->text_secondary, pal->neutral_pill_bg);
        ++pills_drawn;
    }
    if (pills_drawn == 0) {
        const char *t = sv_tr(STR_CLOUD_HERO_DISABLED);
        float pw = ui_btn_w(g_app.ren.tf_caption_bold, t, 20.0f, 140.0f);
        draw_badge(pal, px, py, pw, 20.0f, t, pal->text_tertiary, pal->neutral_pill_bg);
    }

    draw_toggle(pal, bx + bw - 60.0f, y + (hero_h - 20.0f) * 0.5f,
                g_app.cfg.redundant_cloud_backup, ACT_TOGGLE_REDUNDANT_CLOUD, 0, nullptr);
    y += hero_h + 14.0f;

    // ------------------------------------------------------------------
    // 2b. Scheduled / Daily-Timepoint Backup Card (Zero Duplicate Controls)
    // ------------------------------------------------------------------
    {
        float sch_t = g_app.anim.sched_en;
        if (sch_t < 0.0f) sch_t = 0.0f;
        if (sch_t > 1.0f) sch_t = 1.0f;
        float sch_base_h = 68.0f;
        float sch_body_h = 54.0f;
        float sch_card_h = sch_base_h + sch_t * sch_body_h;

        ui_fill_round_rect(&g_app.ren, bx, y, bw, sch_card_h, 8.0f, pal->card_bg);
        ui_draw_round_rect(&g_app.ren, bx, y, bw, sch_card_h, 8.0f, pal->card_border, 1.0f);

        // Clock icon tile (40x40)
        D2D1_COLOR_F tile_bg = g_app.cfg.scheduled_sync_enabled ? pal->badge_bg : pal->neutral_pill_bg;
        D2D1_COLOR_F tile_fg = g_app.cfg.scheduled_sync_enabled ? pal->accent : pal->text_secondary;
        ui_fill_round_rect(&g_app.ren, bx + 20.0f, y + 14.0f, 40.0f, 40.0f, 9.0f, tile_bg);
        ui_draw_icon(&g_app.ren, 0xE823, bx + 20.0f, y + 14.0f, 40.0f, 40.0f, tile_fg);

        const char *stitle = sv_tr(STR_SCHED_TITLE);
        float stitle_w = ui_btn_w(g_app.ren.tf_heading, stitle, 10.0f, 110.0f);
        ui_draw_text(&g_app.ren, g_app.ren.tf_heading, stitle, col_x, y + 14.0f, stitle_w, 22.0f,
                     g_app.cfg.scheduled_sync_enabled ? pal->text_primary : pal->text_secondary,
                     DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

        // Live status pill (Disabled OR next scheduled run time)
        char spill[128] = "";
        if (!g_app.cfg.scheduled_sync_enabled) {
            sv_strlcpy(spill, sv_tr(STR_CLOUD_STATUS_DISABLED), sizeof(spill));
            float pw = ui_btn_w(g_app.ren.tf_caption_bold, spill, 24.0f, 68.0f);
            draw_status_pill(pal, col_x + stitle_w + 4.0f, y + 15.0f, pw, 20.0f, spill,
                             pal->text_tertiary, pal->text_secondary, pal->neutral_pill_bg);
        } else {
            uint64_t nxt = sv_schedule_next_run_unix(&g_app.cfg, sv_now_unix_sec());
            char next_hm[16] = "--:--";
            if (nxt > 0) {
                time_t tt = (time_t)nxt;
                struct tm lt = {0};
                if (localtime_s(&lt, &tt) == 0) {
                    snprintf(next_hm, sizeof(next_hm), "%02d:%02d", lt.tm_hour, lt.tm_min);
                }
            }
            if (g_app.cfg.scheduled_type == SV_SCHED_TYPE_DAILY_AT) {
                snprintf(spill, sizeof(spill), "%s %02d:%02d · %s %s",
                         sv_tr(STR_SCHED_DAILY_AT), g_app.cfg.scheduled_hour, g_app.cfg.scheduled_minute,
                         sv_tr(STR_SCHED_NEXT), next_hm);
            } else {
                const char *ilbl = nullptr;
                switch (g_app.cfg.scheduled_interval_min) {
                    case 15:   ilbl = sv_tr(STR_SCHED_INT_15M); break;
                    case 30:   ilbl = sv_tr(STR_SCHED_INT_30M); break;
                    case 60:   ilbl = sv_tr(STR_SCHED_INT_1H);  break;
                    case 120:  ilbl = sv_tr(STR_SCHED_INT_2H);  break;
                    case 240:  ilbl = sv_tr(STR_SCHED_INT_4H);  break;
                    case 360:  ilbl = sv_tr(STR_SCHED_INT_6H);  break;
                    case 720:  ilbl = sv_tr(STR_SCHED_INT_12H); break;
                    case 1440: ilbl = sv_tr(STR_SCHED_INT_24H); break;
                    default:   break;
                }
                if (ilbl) {
                    snprintf(spill, sizeof(spill), "%s · %s %s", ilbl, sv_tr(STR_SCHED_NEXT), next_hm);
                } else {
                    snprintf(spill, sizeof(spill), "%d min · %s %s",
                             g_app.cfg.scheduled_interval_min, sv_tr(STR_SCHED_NEXT), next_hm);
                }
            }
            float pw = ui_btn_w(g_app.ren.tf_caption_bold, spill, 24.0f, 110.0f);
            draw_status_pill(pal, col_x + stitle_w + 4.0f, y + 15.0f, pw, 20.0f, spill,
                             pal->success, pal->success, pal->success_bg);
        }

        // Subtitle
        const char *act_desc = (g_app.cfg.scheduled_action == SV_SCHED_CLOUD_SYNC_BIDIR)
                                   ? sv_tr(STR_SCHED_ACT_BIDIR)
                                   : (g_app.cfg.scheduled_action == SV_SCHED_CLOUD_UPLOAD_ONLY
                                          ? sv_tr(STR_SCHED_ACT_UP_ONLY)
                                          : sv_tr(STR_SCHED_ACT_BACKUP_UP));
        ui_draw_text(&g_app.ren, g_app.ren.tf_caption, act_desc, col_x, y + 38.0f, col_w - 220.0f, 18.0f,
                     pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

        // Right controls: [Run Now] (when enabled) + Toggle
        if (g_app.cfg.scheduled_sync_enabled) {
            const char *run_lbl = sv_tr(STR_SCHED_RUN_NOW);
            float w_run = ui_btn_w(g_app.ren.tf_body, run_lbl, 34.0f, 88.0f);
            draw_button_ex(pal, bx + bw - 60.0f - w_run - 12.0f, y + 19.0f, w_run, 30.0f,
                           run_lbl, 0xE768, 0.0f, 0.0f, false, false, ACT_RUN_SCHED_NOW, 0, nullptr);
        }
        draw_toggle(pal, bx + bw - 60.0f, y + 24.0f, g_app.cfg.scheduled_sync_enabled,
                    ACT_TOGGLE_SCHED_ENABLED, 0, nullptr);

        // Collapsible single-row configuration (ONLY ONE value control per mode — zero duplication)
        if (sch_t > 0.02f) {
            ui_push_clip(&g_app.ren, bx, y + sch_base_h - 2.0f, bw, sch_card_h - sch_base_h + 2.0f);
            float row_y = y + sch_base_h;
            ui_draw_line(&g_app.ren, bx + 20.0f, row_y, bx + bw - 20.0f, row_y, pal->divider, 1.0f);
            float ctrl_y = row_y + 11.0f;
            bool row_vis = (sch_t > 0.65f) && (ctrl_y + 30.0f > clip_top) && (ctrl_y < clip_top + clip_h);

            // 1) 2-way Segmented Trigger Switch: [ Interval | Daily time ]
            const char *t0_lbl = sv_tr(STR_SCHED_BY_INTERVAL);
            const char *t1_lbl = sv_tr(STR_SCHED_DAILY_AT);
            float t_half = fmaxf(ui_btn_w(g_app.ren.tf_body_bold, t0_lbl, 22.0f, 76.0f),
                                 ui_btn_w(g_app.ren.tf_body_bold, t1_lbl, 22.0f, 76.0f));
            float t_seg_w = t_half * 2.0f + 4.0f;
            float t_seg_x = col_x;
            D2D1_COLOR_F tseg_bg = pal->is_dark ? (D2D1_COLOR_F){1,1,1,0.045f} : (D2D1_COLOR_F){0,0,0,0.045f};
            ui_fill_round_rect(&g_app.ren, t_seg_x, ctrl_y, t_seg_w, 30.0f, 6.0f, tseg_bg);
            ui_draw_round_rect(&g_app.ren, t_seg_x, ctrl_y, t_seg_w, 30.0f, 6.0f, pal->layer_border, 1.0f);
            float ssp = g_app.anim.sched_seg_pos;
            if (ssp < 0.0f) ssp = 0.0f;
            if (ssp > 1.0f) ssp = 1.0f;
            float t_thumb_x = t_seg_x + 2.0f + ssp * t_half;
            D2D1_COLOR_F t_thumb_bg = pal->is_dark ? (D2D1_COLOR_F){1,1,1,0.12f} : (D2D1_COLOR_F){1,1,1,0.96f};
            ui_fill_round_rect(&g_app.ren, t_thumb_x, ctrl_y + 2.0f, t_half, 26.0f, 4.0f, t_thumb_bg);
            if (!pal->is_dark) {
                ui_draw_round_rect(&g_app.ren, t_thumb_x, ctrl_y + 2.0f, t_half, 26.0f, 4.0f, pal->card_border, 0.8f);
            }
            ui_draw_text(&g_app.ren, ssp < 0.5f ? g_app.ren.tf_body_bold : g_app.ren.tf_body,
                         t0_lbl, t_seg_x + 2.0f, ctrl_y, t_half, 30.0f,
                         ui_lerp_color(pal->text_primary, pal->text_secondary, ssp),
                         DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            ui_draw_text(&g_app.ren, ssp >= 0.5f ? g_app.ren.tf_body_bold : g_app.ren.tf_body,
                         t1_lbl, t_seg_x + 2.0f + t_half, ctrl_y, t_half, 30.0f,
                         ui_lerp_color(pal->text_secondary, pal->text_primary, ssp),
                         DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            add_hit(t_seg_x, ctrl_y, t_half + 2.0f, 30.0f, ACT_SET_SCHED_TYPE, SV_SCHED_TYPE_INTERVAL, nullptr);
            add_hit(t_seg_x + t_half + 2.0f, ctrl_y, t_half + 2.0f, 30.0f, ACT_SET_SCHED_TYPE, SV_SCHED_TYPE_DAILY_AT, nullptr);

            // 2) Mutually exclusive value control
            float val_x = t_seg_x + t_seg_w + 12.0f;
            if (g_app.cfg.scheduled_type == SV_SCHED_TYPE_INTERVAL) {
                DropdownItem kIntItems[8] = {
                    {sv_tr(STR_SCHED_INT_15M), 15},
                    {sv_tr(STR_SCHED_INT_30M), 30},
                    {sv_tr(STR_SCHED_INT_1H),  60},
                    {sv_tr(STR_SCHED_INT_2H),  120},
                    {sv_tr(STR_SCHED_INT_4H),  240},
                    {sv_tr(STR_SCHED_INT_6H),  360},
                    {sv_tr(STR_SCHED_INT_12H), 720},
                    {sv_tr(STR_SCHED_INT_24H), 1440},
                };
                char custom_int_lbl[32] = "";
                bool in_presets = false;
                for (int k = 0; k < 8; ++k) {
                    if (kIntItems[k].value == g_app.cfg.scheduled_interval_min) { in_presets = true; break; }
                }
                if (!in_presets) snprintf(custom_int_lbl, sizeof(custom_int_lbl), "%d min", g_app.cfg.scheduled_interval_min);
                draw_dropdown(pal, DD_SCHED_PRESET, val_x, ctrl_y, 136.0f, 30.0f,
                              in_presets ? nullptr : custom_int_lbl,
                              kIntItems, 8, g_app.cfg.scheduled_interval_min, row_vis);
            } else {
                draw_textbox(pal, EDIT_SCHED_HOUR, val_x, ctrl_y, 48.0f, 30.0f, "22", row_vis);
                ui_draw_text(&g_app.ren, g_app.ren.tf_body_bold, ":", val_x + 48.0f, ctrl_y, 14.0f, 30.0f,
                             pal->text_primary, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                draw_textbox(pal, EDIT_SCHED_MIN, val_x + 62.0f, ctrl_y, 48.0f, 30.0f, "00", row_vis);
            }

            // 3) Right-aligned Action Mode Dropdown
            DropdownItem kActItems[3] = {
                {sv_tr(STR_SCHED_ACT_BACKUP_UP), SV_SCHED_BACKUP_AND_UPLOAD},
                {sv_tr(STR_SCHED_ACT_UP_ONLY),   SV_SCHED_CLOUD_UPLOAD_ONLY},
                {sv_tr(STR_SCHED_ACT_BIDIR),     SV_SCHED_CLOUD_SYNC_BIDIR},
            };
            float act_dd_w = 154.0f;
            draw_dropdown(pal, DD_SCHED_ACTION, bx + bw - 20.0f - act_dd_w, ctrl_y, act_dd_w, 30.0f,
                          nullptr, kActItems, 3, (int)g_app.cfg.scheduled_action, row_vis);

            ui_pop_clip(&g_app.ren);
        }
        y += sch_card_h + 18.0f;
    }

    // Section Label
    ui_draw_text(&g_app.ren, g_app.ren.tf_body_bold, sv_tr(STR_CLOUD_PROVIDERS_HEADING), bx + 2.0f, y, 220.0f, 20.0f,
                 pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    y += 28.0f;

    // ------------------------------------------------------------------
    // 3. Google Drive Card
    // ------------------------------------------------------------------
    {
        float en_t = g_app.anim.card_en[0];
        if (en_t < 0.0f) en_t = 0.0f;
        if (en_t > 1.0f) en_t = 1.0f;
        float adv_t = g_app.anim.card_adv[0];
        if (adv_t < 0.0f) adv_t = 0.0f;
        if (adv_t > 1.0f) adv_t = 1.0f;

        float base_h = 80.0f;
        float body_h = 92.0f;       // action row + divider + advanced trigger row
        float adv_body_h = 164.0f;  // advanced form drawer
        float card_h = base_h + en_t * (body_h + adv_t * adv_body_h);

        bool hov = is_hovered(bx, y, bw, card_h);
        if ((hov ? 1.0f : 0.0f) != g_app.anim.card_hov_target[0]) {
            g_app.anim.card_hov_target[0] = hov ? 1.0f : 0.0f;
            if (anim_system_enabled()) anim_kick();
            else g_app.anim.card_hov[0] = g_app.anim.card_hov_target[0];
        }
        float ht = g_app.anim.card_hov[0];
        D2D1_COLOR_F cbg = ui_lerp_color(pal->card_bg, pal->card_hover, ht);
        D2D1_COLOR_F cbrd = ui_lerp_color(pal->card_border, pal->ctrl_border, ht);

        ui_fill_round_rect(&g_app.ren, bx, y, bw, card_h, 8.0f, cbg);
        ui_draw_round_rect(&g_app.ren, bx, y, bw, card_h, 8.0f, cbrd, 1.0f);
        if (g_app.cfg.gdrive.enabled) draw_cloud_shimmer(pal, bx + 8.0f, y + 1.0f, bw - 16.0f);

        // Official Google Drive multicolor vector brand icon
        draw_provider_icon_box(bx + 20.0f, y + 20.0f, g_app.cfg.gdrive.enabled, PROV_ICON_GDRIVE);

        // Title + Status Pill
        ui_draw_text(&g_app.ren, g_app.ren.tf_heading, "Google Drive", col_x, y + 17.0f, 118.0f, 22.0f,
                     g_app.cfg.gdrive.enabled ? pal->text_primary : pal->text_secondary,
                     DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

        if (!g_app.cfg.gdrive.enabled) {
            const char *st = sv_tr(STR_CLOUD_STATUS_DISABLED);
            draw_status_pill(pal, col_x + 122.0f, y + 18.0f, ui_btn_w(g_app.ren.tf_caption_bold, st, 24.0f, 70.0f), 20.0f, st,
                             pal->text_tertiary, pal->text_secondary, pal->neutral_pill_bg);
        } else if (gd_local) {
            const char *st = sv_tr(STR_CLOUD_STATUS_LOCAL_APP);
            draw_status_pill(pal, col_x + 122.0f, y + 18.0f, ui_btn_w(g_app.ren.tf_caption_bold, st, 24.0f, 88.0f), 20.0f, st,
                             pal->success, pal->success, pal->success_bg);
        } else if (g_app.cfg.gdrive.account_email[0]) {
            const char *st = sv_tr(STR_CLOUD_STATUS_OAUTH_OK);
            draw_status_pill(pal, col_x + 122.0f, y + 18.0f, ui_btn_w(g_app.ren.tf_caption_bold, st, 24.0f, 96.0f), 20.0f, st,
                             pal->accent, pal->accent, pal->badge_bg);
        } else {
            const char *st = sv_tr(STR_CLOUD_STATUS_NOT_SETUP);
            draw_status_pill(pal, col_x + 122.0f, y + 18.0f, ui_btn_w(g_app.ren.tf_caption_bold, st, 24.0f, 74.0f), 20.0f, st,
                             pal->text_tertiary, pal->text_secondary, pal->neutral_pill_bg);
        }
        draw_toggle(pal, bx + bw - 60.0f, y + 30.0f, g_app.cfg.gdrive.enabled, ACT_TOGGLE_GD, 0, nullptr);

        // Meta line
        char gd_meta[SV_MAX_PATH + 128];
        if (gd_local) {
            char gd_target[SV_MAX_PATH] = "";
            sv_path_join(gd_target, sizeof(gd_target), g_app.cfg.gdrive.local_sync_dir,
                         g_app.cfg.gdrive.remote_folder[0] ? g_app.cfg.gdrive.remote_folder : "GameSaver");
            snprintf(gd_meta, sizeof(gd_meta), "%s · %s", gd_target, sv_tr(STR_CLOUD_LOCAL_DESC));
        } else if (g_app.cfg.gdrive.account_email[0]) {
            snprintf(gd_meta, sizeof(gd_meta), "%s · %s: /%s",
                     g_app.cfg.gdrive.account_email, sv_tr(STR_CLOUD_REMOTE_DIR),
                     g_app.cfg.gdrive.remote_folder[0] ? g_app.cfg.gdrive.remote_folder : "game_saver");
        } else {
            sv_strlcpy(gd_meta, sv_tr(STR_CLOUD_STATUS_NOT_SETUP), sizeof(gd_meta));
        }
        ui_draw_icon(&g_app.ren, gd_local ? 0xE8B7 : 0xE77B, col_x - 2.0f, y + 43.0f, 16.0f, 18.0f, pal->text_tertiary);
        ui_draw_text(&g_app.ren, g_app.ren.tf_caption, gd_meta, col_x + 18.0f, y + 43.0f, col_w - 86.0f, 18.0f,
                     pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

        // Collapsible enabled body (action row + advanced drawer)
        if (en_t > 0.02f) {
            ui_push_clip(&g_app.ren, bx, y + base_h - 4.0f, bw, card_h - base_h + 4.0f);
            float act_y = y + 80.0f;
            float btn_accent = ht;
            const char *up_lbl = (g_app.cfg.sync_mode == SV_SYNC_INCREMENTAL) ? sv_tr(STR_CLOUD_UPLOAD_NOW) : sv_tr(STR_CLOUD_SYNC_NOW);
            float w_up = ui_btn_w(g_app.ren.tf_body_bold, up_lbl, 38.0f, 96.0f);
            float w_tst = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_CLOUD_TEST_CONN), 22.0f, 84.0f);
            if (gd_local) {
                float w_opn = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_CLOUD_OPEN_FOLDER), 54.0f, 132.0f);
                float w_chg = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_CLOUD_CHANGE_DIR), 26.0f, 88.0f);
                draw_button_ex(pal, col_x, act_y, w_opn, 32.0f, sv_tr(STR_CLOUD_OPEN_FOLDER), 0xE838, 0.0f, 0.0f, false, false, ACT_OPEN_GD_DIR, 0, nullptr);
                draw_button_ex(pal, col_x + w_opn + 8.0f, act_y, w_chg, 32.0f, sv_tr(STR_CLOUD_CHANGE_DIR), 0, 0.0f, 0.0f, false, false, ACT_PICK_GD_DIR, 0, nullptr);
                draw_button_ex(pal, bx + bw - w_up - w_tst - 28.0f, act_y, w_tst, 32.0f, sv_tr(STR_CLOUD_TEST_CONN), 0, 0.0f, 0.0f, false, false, ACT_TEST_GD, 0, nullptr);
                draw_button_ex(pal, bx + bw - w_up - 20.0f, act_y, w_up, 32.0f, up_lbl,
                               0xE898, 0.0f, btn_accent, false, false, ACT_SYNC_GD, 0, nullptr);
            } else if (g_app.cfg.gdrive.account_email[0]) {
                float w_bnd = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_CLOUD_BIND_LOCAL), 22.0f, 108.0f);
                float w_rec = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_CLOUD_RECONNECT), 22.0f, 96.0f);
                draw_button_ex(pal, col_x, act_y, w_bnd, 32.0f, sv_tr(STR_CLOUD_BIND_LOCAL), 0, 0.0f, 0.0f, false, false, ACT_PICK_GD_DIR, 0, nullptr);
                draw_button_ex(pal, col_x + w_bnd + 8.0f, act_y, w_rec, 32.0f, sv_tr(STR_CLOUD_RECONNECT), 0, 0.0f, 0.0f, false, false, ACT_QUICK_GD, 0, nullptr);
                draw_button_ex(pal, bx + bw - w_up - w_tst - 28.0f, act_y, w_tst, 32.0f, sv_tr(STR_CLOUD_TEST_CONN), 0, 0.0f, 0.0f, false, false, ACT_TEST_GD, 0, nullptr);
                draw_button_ex(pal, bx + bw - w_up - 20.0f, act_y, w_up, 32.0f, up_lbl,
                               0xE898, 0.0f, btn_accent, false, false, ACT_SYNC_GD, 0, nullptr);
            } else {
                float w_bnd = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_CLOUD_BIND_LOCAL), 22.0f, 108.0f);
                float w_con = ui_btn_w(g_app.ren.tf_body_bold, sv_tr(STR_CLOUD_CONNECT), 38.0f, 118.0f);
                draw_button_ex(pal, col_x, act_y, w_bnd, 32.0f, sv_tr(STR_CLOUD_BIND_LOCAL), 0, 0.0f, 0.0f, false, false, ACT_PICK_GD_DIR, 0, nullptr);
                draw_button_ex(pal, bx + bw - w_con - 20.0f, act_y, w_con, 32.0f, sv_tr(STR_CLOUD_CONNECT), 0xE8A7, 0.0f,
                               btn_accent > 0.35f ? btn_accent : 0.35f, false, false, ACT_QUICK_GD, 0, nullptr);
            }

            // Divider + Collapsible Advanced Trigger Row (height 40)
            float adv_row_y = y + 132.0f;
            ui_draw_line(&g_app.ren, bx + 1.0f, adv_row_y, bx + bw - 1.0f, adv_row_y, pal->divider, 1.0f);
            bool adv_hov = is_hovered(bx, adv_row_y, bw, 40.0f);
            if (adv_hov) {
                ui_fill_round_rect(&g_app.ren, bx + 1.0f, adv_row_y + 1.0f, bw - 2.0f, 38.0f, 6.0f, pal->nav_hover);
            }
            ui_draw_text(&g_app.ren, g_app.ren.tf_body, sv_tr(STR_CLOUD_ADVANCED), bx + 20.0f, adv_row_y, 180.0f, 40.0f,
                         adv_hov ? pal->text_primary : pal->text_secondary,
                         DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            ui_draw_icon_ex(&g_app.ren, g_app.ren.tf_icon, 0xE70D, bx + bw - 44.0f, adv_row_y, 24.0f, 40.0f,
                            pal->text_secondary, adv_t * 180.0f);
            add_hit(bx, adv_row_y, bw, 40.0f, ACT_TOGGLE_GD_ADV, 0, nullptr);

            // Spring-animated Advanced Drawer Body
            if (adv_t > 0.02f) {
                float ay = adv_row_y + 40.0f;
                float draw_h = adv_t * adv_body_h;
                ui_push_clip(&g_app.ren, bx, ay, bw, draw_h);
                ui_draw_line(&g_app.ren, bx + 20.0f, ay, bx + bw - 20.0f, ay, pal->divider, 1.0f);
                bool vis_inputs = (adv_t > 0.65f) && (ay + 40.0f > clip_top) && (ay < clip_top + clip_h);
                float fw = (bw - 40.0f - 12.0f) * 0.5f;

                ui_draw_text(&g_app.ren, g_app.ren.tf_caption_bold, sv_tr(STR_CLOUD_GD_CID_LBL), bx + 20.0f, ay + 12.0f, fw, 16.0f,
                             pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                draw_textbox(pal, EDIT_GD_CID, bx + 20.0f, ay + 32.0f, fw, 32.0f, sv_tr(STR_CLOUD_GD_CID_HINT), vis_inputs);

                ui_draw_text(&g_app.ren, g_app.ren.tf_caption_bold, "Client Secret", bx + 20.0f + fw + 12.0f, ay + 12.0f, fw, 16.0f,
                             pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                draw_textbox(pal, EDIT_GD_SECRET, bx + 20.0f + fw + 12.0f, ay + 32.0f, fw, 32.0f, sv_tr(STR_CLOUD_GD_SECRET_HINT), vis_inputs);

                ui_draw_text(&g_app.ren, g_app.ren.tf_caption_bold, sv_tr(STR_CLOUD_REMOTE_DIR), bx + 20.0f, ay + 74.0f, 160.0f, 16.0f,
                             pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                draw_textbox(pal, EDIT_GD_FOLDER, bx + 20.0f, ay + 94.0f, 200.0f, 32.0f, "GameSaver", vis_inputs);

                ui_draw_text(&g_app.ren, g_app.ren.tf_body, sv_tr(STR_CLOUD_FORCE_OAUTH), bx + 240.0f, ay + 94.0f, bw - 310.0f, 32.0f,
                             pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                draw_toggle(pal, bx + bw - 60.0f, ay + 100.0f, g_app.cfg.gdrive.force_api_mode, ACT_TOGGLE_GD_FORCE_API, 0, nullptr);

                // Bottom row inside advanced: Import JSON (left) + Disconnect (right, subtle danger)
                float w_imp = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_CLOUD_IMPORT_JSON), 22.0f, 108.0f);
                draw_button_ex(pal, bx + 20.0f, ay + 132.0f, w_imp, 28.0f, sv_tr(STR_CLOUD_IMPORT_JSON), 0, 0.0f, 0.0f, false, false, ACT_IMPORT_GD_JSON, 0, nullptr);
                if (g_app.cfg.gdrive.account_email[0] || gd_local) {
                    float w_dis = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_CLOUD_DISCONNECT), 34.0f, 96.0f);
                    draw_button_ex(pal, bx + bw - w_dis - 20.0f, ay + 132.0f, w_dis, 28.0f, sv_tr(STR_CLOUD_DISCONNECT), 0xE711, 0.0f, 0.0f, true, true, ACT_DISCONNECT_GD, 0, nullptr);
                }
                ui_pop_clip(&g_app.ren);
            }
            ui_pop_clip(&g_app.ren);
        }
        y += card_h + 12.0f;
    }

    // ------------------------------------------------------------------
    // 4. OneDrive Card
    // ------------------------------------------------------------------
    {
        float en_t = g_app.anim.card_en[1];
        if (en_t < 0.0f) en_t = 0.0f;
        if (en_t > 1.0f) en_t = 1.0f;
        float adv_t = g_app.anim.card_adv[1];
        if (adv_t < 0.0f) adv_t = 0.0f;
        if (adv_t > 1.0f) adv_t = 1.0f;

        float base_h = 80.0f;
        float body_h = 92.0f;
        float adv_body_h = 152.0f;
        float card_h = base_h + en_t * (body_h + adv_t * adv_body_h);

        bool hov = is_hovered(bx, y, bw, card_h);
        if ((hov ? 1.0f : 0.0f) != g_app.anim.card_hov_target[1]) {
            g_app.anim.card_hov_target[1] = hov ? 1.0f : 0.0f;
            if (anim_system_enabled()) anim_kick();
            else g_app.anim.card_hov[1] = g_app.anim.card_hov_target[1];
        }
        float ht = g_app.anim.card_hov[1];
        D2D1_COLOR_F cbg = ui_lerp_color(pal->card_bg, pal->card_hover, ht);
        D2D1_COLOR_F cbrd = ui_lerp_color(pal->card_border, pal->ctrl_border, ht);

        ui_fill_round_rect(&g_app.ren, bx, y, bw, card_h, 8.0f, cbg);
        ui_draw_round_rect(&g_app.ren, bx, y, bw, card_h, 8.0f, cbrd, 1.0f);
        if (g_app.cfg.onedrive.enabled) draw_cloud_shimmer(pal, bx + 8.0f, y + 1.0f, bw - 16.0f);

        // Official Microsoft OneDrive layered vector brand icon
        draw_provider_icon_box(bx + 20.0f, y + 20.0f, g_app.cfg.onedrive.enabled, PROV_ICON_ONEDRIVE);

        ui_draw_text(&g_app.ren, g_app.ren.tf_heading, "OneDrive", col_x, y + 17.0f, 88.0f, 22.0f,
                     g_app.cfg.onedrive.enabled ? pal->text_primary : pal->text_secondary,
                     DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

        if (!g_app.cfg.onedrive.enabled) {
            const char *st = sv_tr(STR_CLOUD_STATUS_DISABLED);
            draw_status_pill(pal, col_x + 92.0f, y + 18.0f, ui_btn_w(g_app.ren.tf_caption_bold, st, 24.0f, 70.0f), 20.0f, st,
                             pal->text_tertiary, pal->text_secondary, pal->neutral_pill_bg);
        } else if (od_local) {
            const char *st = sv_tr(STR_CLOUD_STATUS_LOCAL_APP);
            draw_status_pill(pal, col_x + 92.0f, y + 18.0f, ui_btn_w(g_app.ren.tf_caption_bold, st, 24.0f, 88.0f), 20.0f, st,
                             pal->success, pal->success, pal->success_bg);
        } else if (g_app.cfg.onedrive.account_email[0]) {
            const char *st = sv_tr(STR_CLOUD_STATUS_OAUTH_OK);
            draw_status_pill(pal, col_x + 92.0f, y + 18.0f, ui_btn_w(g_app.ren.tf_caption_bold, st, 24.0f, 96.0f), 20.0f, st,
                             pal->accent, pal->accent, pal->badge_bg);
        } else {
            const char *st = sv_tr(STR_CLOUD_STATUS_NOT_SETUP);
            draw_status_pill(pal, col_x + 92.0f, y + 18.0f, ui_btn_w(g_app.ren.tf_caption_bold, st, 24.0f, 74.0f), 20.0f, st,
                             pal->text_tertiary, pal->text_secondary, pal->neutral_pill_bg);
        }
        draw_toggle(pal, bx + bw - 60.0f, y + 30.0f, g_app.cfg.onedrive.enabled, ACT_TOGGLE_OD, 0, nullptr);

        // Meta line (Email shown cleanly here, NOT in a green pill!)
        char od_meta[SV_MAX_PATH + 128];
        if (od_local) {
            char od_target[SV_MAX_PATH] = "";
            sv_path_join(od_target, sizeof(od_target), g_app.cfg.onedrive.local_sync_dir,
                         g_app.cfg.onedrive.remote_folder[0] ? g_app.cfg.onedrive.remote_folder : "GameSaver");
            snprintf(od_meta, sizeof(od_meta), "%s · %s", od_target, sv_tr(STR_CLOUD_LOCAL_DESC));
        } else if (g_app.cfg.onedrive.account_email[0]) {
            snprintf(od_meta, sizeof(od_meta), "%s · %s: /%s",
                     g_app.cfg.onedrive.account_email, sv_tr(STR_CLOUD_REMOTE_DIR),
                     g_app.cfg.onedrive.remote_folder[0] ? g_app.cfg.onedrive.remote_folder : "game_saver");
        } else {
            sv_strlcpy(od_meta, sv_tr(STR_CLOUD_STATUS_NOT_SETUP), sizeof(od_meta));
        }
        ui_draw_icon(&g_app.ren, od_local ? 0xE8B7 : 0xE77B, col_x - 2.0f, y + 43.0f, 16.0f, 18.0f, pal->text_tertiary);
        ui_draw_text(&g_app.ren, g_app.ren.tf_caption, od_meta, col_x + 18.0f, y + 43.0f, col_w - 86.0f, 18.0f,
                     pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

        if (en_t > 0.02f) {
            ui_push_clip(&g_app.ren, bx, y + base_h - 4.0f, bw, card_h - base_h + 4.0f);
            float act_y = y + 80.0f;
            float btn_accent = ht;
            const char *up_lbl = (g_app.cfg.sync_mode == SV_SYNC_INCREMENTAL) ? sv_tr(STR_CLOUD_UPLOAD_NOW) : sv_tr(STR_CLOUD_SYNC_NOW);
            float w_up = ui_btn_w(g_app.ren.tf_body_bold, up_lbl, 38.0f, 96.0f);
            float w_tst = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_CLOUD_TEST_CONN), 22.0f, 84.0f);
            if (od_local) {
                float w_opn = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_CLOUD_OPEN_FOLDER), 54.0f, 132.0f);
                float w_chg = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_CLOUD_CHANGE_DIR), 26.0f, 88.0f);
                draw_button_ex(pal, col_x, act_y, w_opn, 32.0f, sv_tr(STR_CLOUD_OPEN_FOLDER), 0xE838, 0.0f, 0.0f, false, false, ACT_OPEN_OD_DIR, 0, nullptr);
                draw_button_ex(pal, col_x + w_opn + 8.0f, act_y, w_chg, 32.0f, sv_tr(STR_CLOUD_CHANGE_DIR), 0, 0.0f, 0.0f, false, false, ACT_PICK_OD_DIR, 0, nullptr);
                draw_button_ex(pal, bx + bw - w_up - w_tst - 28.0f, act_y, w_tst, 32.0f, sv_tr(STR_CLOUD_TEST_CONN), 0, 0.0f, 0.0f, false, false, ACT_TEST_OD, 0, nullptr);
                draw_button_ex(pal, bx + bw - w_up - 20.0f, act_y, w_up, 32.0f, up_lbl,
                               0xE898, 0.0f, btn_accent, false, false, ACT_SYNC_OD, 0, nullptr);
            } else if (g_app.cfg.onedrive.account_email[0]) {
                float w_bnd = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_CLOUD_BIND_LOCAL), 22.0f, 108.0f);
                float w_rec = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_CLOUD_RECONNECT), 22.0f, 96.0f);
                draw_button_ex(pal, col_x, act_y, w_bnd, 32.0f, sv_tr(STR_CLOUD_BIND_LOCAL), 0, 0.0f, 0.0f, false, false, ACT_PICK_OD_DIR, 0, nullptr);
                draw_button_ex(pal, col_x + w_bnd + 8.0f, act_y, w_rec, 32.0f, sv_tr(STR_CLOUD_RECONNECT), 0, 0.0f, 0.0f, false, false, ACT_QUICK_OD, 0, nullptr);
                draw_button_ex(pal, bx + bw - w_up - w_tst - 28.0f, act_y, w_tst, 32.0f, sv_tr(STR_CLOUD_TEST_CONN), 0, 0.0f, 0.0f, false, false, ACT_TEST_OD, 0, nullptr);
                draw_button_ex(pal, bx + bw - w_up - 20.0f, act_y, w_up, 32.0f, up_lbl,
                               0xE898, 0.0f, btn_accent, false, false, ACT_SYNC_OD, 0, nullptr);
            } else {
                float w_bnd = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_CLOUD_BIND_LOCAL), 22.0f, 108.0f);
                float w_con = ui_btn_w(g_app.ren.tf_body_bold, sv_tr(STR_CLOUD_CONNECT), 38.0f, 118.0f);
                draw_button_ex(pal, col_x, act_y, w_bnd, 32.0f, sv_tr(STR_CLOUD_BIND_LOCAL), 0, 0.0f, 0.0f, false, false, ACT_PICK_OD_DIR, 0, nullptr);
                draw_button_ex(pal, bx + bw - w_con - 20.0f, act_y, w_con, 32.0f, sv_tr(STR_CLOUD_CONNECT), 0xE8A7, 0.0f,
                               btn_accent > 0.35f ? btn_accent : 0.35f, false, false, ACT_QUICK_OD, 0, nullptr);
            }

            float adv_row_y = y + 132.0f;
            ui_draw_line(&g_app.ren, bx + 1.0f, adv_row_y, bx + bw - 1.0f, adv_row_y, pal->divider, 1.0f);
            bool adv_hov = is_hovered(bx, adv_row_y, bw, 40.0f);
            if (adv_hov) {
                ui_fill_round_rect(&g_app.ren, bx + 1.0f, adv_row_y + 1.0f, bw - 2.0f, 38.0f, 6.0f, pal->nav_hover);
            }
            ui_draw_text(&g_app.ren, g_app.ren.tf_body, sv_tr(STR_CLOUD_ADVANCED), bx + 20.0f, adv_row_y, 180.0f, 40.0f,
                         adv_hov ? pal->text_primary : pal->text_secondary,
                         DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            ui_draw_icon_ex(&g_app.ren, g_app.ren.tf_icon, 0xE70D, bx + bw - 44.0f, adv_row_y, 24.0f, 40.0f,
                            pal->text_secondary, adv_t * 180.0f);
            add_hit(bx, adv_row_y, bw, 40.0f, ACT_TOGGLE_OD_ADV, 0, nullptr);

            if (adv_t > 0.02f) {
                float ay = adv_row_y + 40.0f;
                float draw_h = adv_t * adv_body_h;
                ui_push_clip(&g_app.ren, bx, ay, bw, draw_h);
                ui_draw_line(&g_app.ren, bx + 20.0f, ay, bx + bw - 20.0f, ay, pal->divider, 1.0f);
                bool vis_inputs = (adv_t > 0.65f) && (ay + 40.0f > clip_top) && (ay < clip_top + clip_h);
                float cid_w = bw - 40.0f - 212.0f;

                ui_draw_text(&g_app.ren, g_app.ren.tf_caption_bold, sv_tr(STR_CLOUD_OD_CID_LBL), bx + 20.0f, ay + 12.0f, cid_w, 16.0f,
                             pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                draw_textbox(pal, EDIT_OD_CID, bx + 20.0f, ay + 32.0f, cid_w, 32.0f, sv_tr(STR_CLOUD_OD_CID_HINT), vis_inputs);

                ui_draw_text(&g_app.ren, g_app.ren.tf_caption_bold, sv_tr(STR_CLOUD_REMOTE_DIR), bx + 20.0f + cid_w + 12.0f, ay + 12.0f, 200.0f, 16.0f,
                             pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                draw_textbox(pal, EDIT_OD_FOLDER, bx + 20.0f + cid_w + 12.0f, ay + 32.0f, 200.0f, 32.0f, "game_saver", vis_inputs);

                ui_draw_text(&g_app.ren, g_app.ren.tf_body, sv_tr(STR_CLOUD_FORCE_OAUTH), bx + 20.0f, ay + 78.0f, bw - 90.0f, 28.0f,
                             pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                draw_toggle(pal, bx + bw - 60.0f, ay + 82.0f, g_app.cfg.onedrive.force_api_mode, ACT_TOGGLE_OD_FORCE_API, 0, nullptr);

                if (g_app.cfg.onedrive.account_email[0] || od_local) {
                    float w_dis = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_CLOUD_DISCONNECT), 34.0f, 96.0f);
                    draw_button_ex(pal, bx + bw - w_dis - 20.0f, ay + 116.0f, w_dis, 28.0f, sv_tr(STR_CLOUD_DISCONNECT), 0xE711, 0.0f, 0.0f, true, true, ACT_DISCONNECT_OD, 0, nullptr);
                }
                ui_pop_clip(&g_app.ren);
            }
            ui_pop_clip(&g_app.ren);
        }
        y += card_h + 12.0f;
    }

    // ------------------------------------------------------------------
    // 5. WebDAV Card (Custom Vector Server Icon + Preset Chips + Clean 2-Col Form)
    // ------------------------------------------------------------------
    {
        float en_t = g_app.anim.card_en[2];
        if (en_t < 0.0f) en_t = 0.0f;
        if (en_t > 1.0f) en_t = 1.0f;

        float base_h = 80.0f;
        float form_h = 216.0f;
        float card_h = base_h + en_t * form_h;

        bool hov = is_hovered(bx, y, bw, card_h);
        if ((hov ? 1.0f : 0.0f) != g_app.anim.card_hov_target[2]) {
            g_app.anim.card_hov_target[2] = hov ? 1.0f : 0.0f;
            if (anim_system_enabled()) anim_kick();
            else g_app.anim.card_hov[2] = g_app.anim.card_hov_target[2];
        }
        float ht = g_app.anim.card_hov[2];
        D2D1_COLOR_F cbg = ui_lerp_color(pal->card_bg, pal->card_hover, ht);
        D2D1_COLOR_F cbrd = ui_lerp_color(pal->card_border, pal->ctrl_border, ht);

        ui_fill_round_rect(&g_app.ren, bx, y, bw, card_h, 8.0f, cbg);
        ui_draw_round_rect(&g_app.ren, bx, y, bw, card_h, 8.0f, cbrd, 1.0f);
        if (g_app.cfg.webdav.enabled) draw_cloud_shimmer(pal, bx + 8.0f, y + 1.0f, bw - 16.0f);

        // WebDAV server-rack vector icon
        draw_provider_icon_box(bx + 20.0f, y + 20.0f, g_app.cfg.webdav.enabled, PROV_ICON_WEBDAV);

        ui_draw_text(&g_app.ren, g_app.ren.tf_heading, "WebDAV (rclone)", col_x, y + 17.0f, 144.0f, 22.0f,
                     g_app.cfg.webdav.enabled ? pal->text_primary : pal->text_secondary,
                     DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

        if (!g_app.cfg.webdav.enabled) {
            const char *st = sv_tr(STR_CLOUD_STATUS_DISABLED);
            draw_status_pill(pal, col_x + 148.0f, y + 18.0f, ui_btn_w(g_app.ren.tf_caption_bold, st, 24.0f, 70.0f), 20.0f, st,
                             pal->text_tertiary, pal->text_secondary, pal->neutral_pill_bg);
        } else if (g_app.cfg.webdav.url[0]) {
            const char *st = sv_tr(STR_CLOUD_STATUS_CONFIGURED);
            draw_status_pill(pal, col_x + 148.0f, y + 18.0f, ui_btn_w(g_app.ren.tf_caption_bold, st, 24.0f, 96.0f), 20.0f, st,
                             pal->accent, pal->accent, pal->badge_bg);
        } else {
            const char *st = sv_tr(STR_CLOUD_STATUS_NOT_SETUP);
            draw_status_pill(pal, col_x + 148.0f, y + 18.0f, ui_btn_w(g_app.ren.tf_caption_bold, st, 24.0f, 74.0f), 20.0f, st,
                             pal->warning, pal->warning, pal->warning_bg);
        }
        draw_toggle(pal, bx + bw - 60.0f, y + 30.0f, g_app.cfg.webdav.enabled, ACT_TOGGLE_WD, 0, nullptr);

        char wd_meta[SV_MAX_PATH + 64];
        if (g_app.cfg.webdav.url[0]) {
            snprintf(wd_meta, sizeof(wd_meta), "%s", g_app.cfg.webdav.url);
        } else {
            sv_strlcpy(wd_meta, sv_tr(STR_CLOUD_WEBDAV_DESC), sizeof(wd_meta));
        }
        ui_draw_icon(&g_app.ren, 0xE774, col_x - 2.0f, y + 43.0f, 16.0f, 18.0f, pal->text_tertiary);
        ui_draw_text(&g_app.ren, g_app.ren.tf_caption, wd_meta, col_x + 18.0f, y + 43.0f, col_w - 86.0f, 18.0f,
                     pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

        if (en_t > 0.02f) {
            ui_push_clip(&g_app.ren, bx, y + base_h - 2.0f, bw, card_h - base_h + 2.0f);
            float fy = y + 78.0f;
            ui_draw_line(&g_app.ren, bx + 20.0f, fy, bx + bw - 20.0f, fy, pal->divider, 1.0f);

            // Preset Chips row
            const char *kPresets[4] = { (sv_i18n_get_lang() == SV_LANG_ZH_CN) ? "坚果云" : "Nutstore", "Nextcloud", "Alist", "NAS" };
            const char *pr_lbl = sv_tr(STR_CLOUD_WD_PRESETS);
            float pr_w = ui_measure_text_width(&g_app.ren, g_app.ren.tf_caption, pr_lbl) + 8.0f;
            ui_draw_text(&g_app.ren, g_app.ren.tf_caption, pr_lbl, bx + 20.0f, fy + 12.0f, pr_w, 22.0f,
                         pal->text_tertiary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            float chip_x = bx + 24.0f + pr_w;
            for (int p = 0; p < 4; ++p) {
                float cw_p = ui_btn_w(g_app.ren.tf_caption_bold, kPresets[p], 18.0f, 52.0f);
                bool chov = is_hovered(chip_x, fy + 11.0f, cw_p, 24.0f);
                ui_fill_round_rect(&g_app.ren, chip_x, fy + 11.0f, cw_p, 24.0f, 12.0f,
                                   chov ? pal->ctrl_hover : pal->neutral_pill_bg);
                ui_draw_text(&g_app.ren, g_app.ren.tf_caption_bold, kPresets[p], chip_x, fy + 11.0f, cw_p, 24.0f,
                             chov ? pal->text_primary : pal->text_secondary,
                             DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                add_hit(chip_x, fy + 11.0f, cw_p, 24.0f, ACT_WEBDAV_PRESET, p, nullptr);
                chip_x += cw_p + 8.0f;
            }

            bool vis_wd = (en_t > 0.65f) && (fy + 160.0f > clip_top) && (fy < clip_top + clip_h);
            float inner_w = bw - 40.0f;
            float col2_w = (inner_w - 12.0f) * 0.5f;

            // URL row
            ui_draw_text(&g_app.ren, g_app.ren.tf_caption_bold, sv_tr(STR_CLOUD_WD_URL_LBL), bx + 20.0f, fy + 44.0f, 260.0f, 16.0f,
                         pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            draw_textbox(pal, EDIT_WD_URL, bx + 20.0f, fy + 64.0f, inner_w, 32.0f,
                         sv_tr(STR_CLOUD_WD_URL_HINT), vis_wd);

            // 2-col Username & Password
            ui_draw_text(&g_app.ren, g_app.ren.tf_caption_bold, sv_tr(STR_CLOUD_WD_USER_LBL), bx + 20.0f, fy + 106.0f, col2_w, 16.0f,
                         pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            draw_textbox(pal, EDIT_WD_USER, bx + 20.0f, fy + 126.0f, col2_w, 32.0f,
                         sv_tr(STR_CLOUD_WD_USER_HINT), vis_wd);

            ui_draw_text(&g_app.ren, g_app.ren.tf_caption_bold, sv_tr(STR_CLOUD_WD_PASS_LBL), bx + 20.0f + col2_w + 12.0f, fy + 106.0f, col2_w, 16.0f,
                         pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            draw_textbox(pal, EDIT_WD_PASS, bx + 20.0f + col2_w + 12.0f, fy + 126.0f, col2_w, 32.0f,
                         sv_tr(STR_CLOUD_WD_PASS_HINT), vis_wd);

            // Bottom row: DPAPI security hint (left) + Test & Save/Backup (right)
            const char *wd_up = (g_app.cfg.sync_mode == SV_SYNC_INCREMENTAL) ? sv_tr(STR_CLOUD_UPLOAD_NOW) : sv_tr(STR_CLOUD_SYNC_NOW);
            float w_wdu = ui_btn_w(g_app.ren.tf_body_bold, wd_up, 38.0f, 100.0f);
            float w_wdt = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_CLOUD_TEST_CONN), 22.0f, 84.0f);
            ui_draw_icon(&g_app.ren, 0xE72E, bx + 18.0f, fy + 174.0f, 16.0f, 20.0f, pal->text_tertiary);
            ui_draw_text(&g_app.ren, g_app.ren.tf_caption, sv_tr(STR_CLOUD_WD_DPAPI_HINT),
                         bx + 38.0f, fy + 174.0f, bw - w_wdu - w_wdt - 78.0f, 20.0f,
                         pal->text_tertiary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

            draw_button_ex(pal, bx + bw - w_wdu - w_wdt - 28.0f, fy + 168.0f, w_wdt, 32.0f, sv_tr(STR_CLOUD_TEST_CONN), 0, 0.0f, 0.0f, false, false, ACT_TEST_WD, 0, nullptr);
            draw_button_ex(pal, bx + bw - w_wdu - 20.0f, fy + 168.0f, w_wdu, 32.0f, wd_up,
                           0xE898, 0.0f, ht, false, false, ACT_SYNC_WD, 0, nullptr);
            ui_pop_clip(&g_app.ren);
        }
        y += card_h + 16.0f;
    }

    ui_pop_clip(&g_app.ren);
    clip_hits_range(cloud_hit_start, cx - 4.0f, clip_top, cw + 8.0f, clip_h);
    g_app.content_h[TAB_CLOUD] = (y + g_app.scroll_y[TAB_CLOUD]) - clip_top + 24.0f;
}

static void draw_tab_logs(const UiPalette *pal, float cx, float cy, float cw, float ch) {
    const char *ltitle = sv_tr(STR_LOG_TITLE);
    float lt_w = ui_btn_w(g_app.ren.tf_title, ltitle, 12.0f, 96.0f);
    ui_draw_text(&g_app.ren, g_app.ren.tf_title, ltitle, cx, cy, lt_w, 32,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    char log_path[SV_MAX_PATH] = "", log_hdr[SV_MAX_PATH + 64];
    sv_log_get_path(log_path, sizeof(log_path));
    int keep_d = 7, max_mb = 10;
    sv_log_get_retention(&keep_d, &max_mb);
    snprintf(log_hdr, sizeof(log_hdr), "%s  (%dd / %d MB)", log_path, keep_d, max_mb);
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, log_hdr, cx + lt_w + 4.0f, cy + 3, cw - lt_w - 10.0f, 28,
                 pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    float bar_y = cy + 40.0f;
    const char *flbl = sv_tr(STR_LOG_FILTER_LABEL);
    float flbl_w = ui_btn_w(g_app.ren.tf_body, flbl, 8.0f, 48.0f);
    ui_draw_text(&g_app.ren, g_app.ren.tf_body, flbl, cx, bar_y, flbl_w, 28,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    DropdownItem kLogFilterItems[2] = {
        {sv_tr(STR_LOG_FILTER_ALL), 0},
        {sv_tr(STR_LOG_FILTER_ERR), 1},
    };
    draw_dropdown(pal, DD_LOG_FILTER, cx + flbl_w + 4.0f, bar_y, 148, 28, nullptr,
                  kLogFilterItems, 2, g_app.log_filter, true);

    float rx = cx + cw;
    float w_clr = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_LOG_CLEAR), 20.0f, 64.0f);
    float w_opn = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_LOG_OPEN_DIR), 22.0f, 92.0f);
    float w_cpy = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_LOG_COPY_ALL), 20.0f, 76.0f);
    float w_ref = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_LOG_REFRESH), 20.0f, 64.0f);
    float x_clr = rx - w_clr;
    float x_opn = x_clr - w_opn - 6.0f;
    float x_cpy = x_opn - w_cpy - 6.0f;
    float x_ref = x_cpy - w_ref - 6.0f;
    draw_button(pal, x_ref, bar_y, w_ref, 28, sv_tr(STR_LOG_REFRESH), false, false, ACT_LOG_REFRESH, 0, nullptr);
    draw_button(pal, x_cpy, bar_y, w_cpy, 28, sv_tr(STR_LOG_COPY_ALL), false, false, ACT_LOG_COPY_ALL, 0, nullptr);
    draw_button(pal, x_opn, bar_y, w_opn, 28, sv_tr(STR_LOG_OPEN_DIR), false, false, ACT_LOG_OPEN_FILE, 0, nullptr);
    draw_button(pal, x_clr, bar_y, w_clr, 28, sv_tr(STR_LOG_CLEAR), false, true, ACT_LOG_CLEAR, 0, nullptr);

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
                     sv_tr(STR_LOG_EMPTY),
                     cx + 16.0f, box_y + 36.0f, cw - 36.0f, 36.0f,
                     pal->text_secondary, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    ui_pop_clip(&g_app.ren);
    g_app.tab_viewport_h[TAB_LOGS] = box_h - 16.0f;
    g_app.content_h[TAB_LOGS] = total_h + 24.0f;
}

static void draw_tab_settings(const UiPalette *pal, float cx, float cy, float cw, float ch) {
    ui_draw_text(&g_app.ren, g_app.ren.tf_title, sv_tr(STR_SET_TITLE), cx, cy, 340, 32,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    int set_hit_start = g_app.hit_count;
    g_app.tab_viewport_h[TAB_SETTINGS] = ch - 40.0f;
    ui_push_clip(&g_app.ren, cx, cy + 40.0f, cw, ch - 40.0f);

    float y = cy + 46.0f - g_app.scroll_y[TAB_SETTINGS];

    // 1. Background Service Card
    ui_fill_round_rect(&g_app.ren, cx, y, cw - 8, 110, 8.0f, pal->card_bg);
    ui_draw_round_rect(&g_app.ren, cx, y, cw - 8, 110, 8.0f, pal->card_border, 1.0f);
    ui_draw_text(&g_app.ren, g_app.ren.tf_heading, sv_tr(STR_SET_AGENT_CARD), cx + 16, y + 12, 410, 24,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    const char *st_label = !g_app.agent_status.connected ? sv_tr(STR_AGENT_STOPPED)
                         : (g_app.agent_status.paused ? sv_tr(STR_AGENT_PAUSED) : sv_tr(STR_AGENT_RUNNING));
    D2D1_COLOR_F st_col = !g_app.agent_status.connected ? pal->text_tertiary : (g_app.agent_status.paused ? pal->warning : pal->success);
    float st_pw = ui_btn_w(g_app.ren.tf_caption_bold, st_label, 22.0f, 84.0f);
    draw_badge(pal, cx + cw - st_pw - 24.0f, y + 14, st_pw, 22, st_label, st_col, (D2D1_COLOR_F){ st_col.r, st_col.g, st_col.b, 0.16f });

    char info[512];
    if (g_app.agent_status.connected) {
        snprintf(info, sizeof(info), "PID %u  ·  %.2f MB  ·  %d %s  ·  %.140s",
                 g_app.agent_status.pid, (double)g_app.agent_status.working_set_kb / 1024.0,
                 g_app.agent_status.watched_games, sv_tr(STR_UNIT_GAMES),
                 g_app.agent_status.active_list[0] ? g_app.agent_status.active_list : "-");
    } else {
        sv_strlcpy(info, sv_tr(STR_AGENT_STOPPED), sizeof(info));
    }
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, info, cx + 16, y + 40, cw - 40, 20,
                 pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    const char *ag_lbl = g_app.agent_status.connected ? sv_tr(STR_SET_AGENT_STOP) : sv_tr(STR_SET_AGENT_START);
    float w_ag = ui_btn_w(g_app.ren.tf_body, ag_lbl, 26.0f, 128.0f);
    draw_button(pal, cx + 16, y + 66, w_ag, 30, ag_lbl,
                !g_app.agent_status.connected, g_app.agent_status.connected, ACT_AGENT_START_STOP, 0, nullptr);
    if (g_app.agent_status.connected) {
        const char *p_lbl = g_app.agent_status.paused ? sv_tr(STR_SET_AGENT_RESUME) : sv_tr(STR_SET_AGENT_PAUSE);
        float w_pa = ui_btn_w(g_app.ren.tf_body, p_lbl, 26.0f, 110.0f);
        draw_button(pal, cx + 26.0f + w_ag, y + 66, w_pa, 30, p_lbl,
                    false, false, ACT_AGENT_PAUSE_RESUME, 0, nullptr);
    }
    y += 124.0f;

    // 2. General, Language, Appearance & Backup Strategy Card
    ui_fill_round_rect(&g_app.ren, cx, y, cw - 8, 294, 8.0f, pal->card_bg);
    ui_draw_round_rect(&g_app.ren, cx, y, cw - 8, 294, 8.0f, pal->card_border, 1.0f);
    ui_draw_text(&g_app.ren, g_app.ren.tf_heading, sv_tr(STR_SET_GENERAL_CARD), cx + 16, y + 12, 340, 24,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    // Language & Theme row (top of General card)
    ui_draw_text(&g_app.ren, g_app.ren.tf_body, sv_tr(STR_SET_LANGUAGE), cx + 16, y + 46, 94, 28,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    static const DropdownItem kLangItems[SV_LANG_COUNT] = {
        {"简体中文", SV_LANG_ZH_CN},
        {"English",  SV_LANG_EN},
        {"日本語",   SV_LANG_JA},
        {"한국어",   SV_LANG_KO},
        {"Español",  SV_LANG_ES},
        {"Русский",  SV_LANG_RU},
    };
    draw_dropdown(pal, DD_LANGUAGE, cx + 114, y + 46, 150, 28, nullptr,
                  kLangItems, SV_LANG_COUNT, (int)sv_i18n_get_lang(), y + 74 > cy + 40 && y + 46 < cy + ch);

    ui_draw_text(&g_app.ren, g_app.ren.tf_body, sv_tr(STR_SET_THEME), cx + 310, y + 46, 108, 28,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    DropdownItem kThemeItems[3] = {
        {sv_tr(STR_SET_THEME_SYSTEM), SV_THEME_SYSTEM},
        {sv_tr(STR_SET_THEME_DARK),   SV_THEME_DARK},
        {sv_tr(STR_SET_THEME_LIGHT),  SV_THEME_LIGHT},
    };
    draw_dropdown(pal, DD_THEME_MODE, cx + 422, y + 46, 142, 28, nullptr,
                  kThemeItems, 3, (int)g_app.cfg.theme, y + 74 > cy + 40 && y + 46 < cy + ch);

    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, sv_tr(STR_SET_BACKUP_DIR), cx + 16, y + 86, 260, 18, pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    float w_brw = ui_btn_w(g_app.ren.tf_body, sv_tr(STR_SET_BROWSE), 24.0f, 84.0f);
    draw_textbox(pal, EDIT_BACKUP_DIR, cx + 16, y + 106, cw - w_brw - 50.0f, 30, "E:\\game_saver", y + 136 > cy + 40 && y + 106 < cy + ch);
    draw_button(pal, cx + cw - w_brw - 24.0f, y + 106, w_brw, 30, sv_tr(STR_SET_BROWSE), false, false, ACT_BROWSE_BACKUP_DIR, 0, nullptr);

    ui_draw_text(&g_app.ren, g_app.ren.tf_body, sv_tr(STR_SET_AUTOSTART), cx + 16, y + 150, 224, 22, pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_toggle(pal, cx + 244, y + 151, g_app.cfg.monitor_autostart, ACT_TOGGLE_AUTOSTART, 0, nullptr);

    ui_draw_text(&g_app.ren, g_app.ren.tf_body, sv_tr(STR_SET_AUTO_SYNC), cx + 318, y + 150, 232, 22, pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_toggle(pal, cx + 556, y + 151, g_app.cfg.auto_sync_after_backup, ACT_TOGGLE_AUTOSYNC, 0, nullptr);

    ui_draw_text(&g_app.ren, g_app.ren.tf_body, sv_tr(STR_SET_NOTIFY), cx + 16, y + 186, 224, 22, pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_toggle(pal, cx + 244, y + 187, g_app.cfg.monitor_notify, ACT_TOGGLE_NOTIFY, 0, nullptr);

    ui_draw_text(&g_app.ren, g_app.ren.tf_body, sv_tr(STR_SET_ALL_ACCOUNTS), cx + 318, y + 186, 232, 22, pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_toggle(pal, cx + 556, y + 187, g_app.cfg.backup_all_accounts, ACT_TOGGLE_ALL_ACCOUNTS, 0, nullptr);

    ui_draw_text(&g_app.ren, g_app.ren.tf_body, sv_tr(STR_SET_MAX_BACKUPS), cx + 16.0f, y + 230.0f, 260.0f, 28.0f,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_textbox(pal, EDIT_MAX_BACKUPS, cx + 280.0f, y + 230.0f, 64.0f, 28.0f, "5",
                 y + 258.0f > cy + 40.0f && y + 230.0f < cy + ch);
    y += 310.0f;

    // 3. Log Retention Card (~/GameSaver/logs — days + total MB)
    ui_fill_round_rect(&g_app.ren, cx, y, cw - 8, 86, 8.0f, pal->card_bg);
    ui_draw_round_rect(&g_app.ren, cx, y, cw - 8, 86, 8.0f, pal->card_border, 1.0f);
    ui_draw_text(&g_app.ren, g_app.ren.tf_heading, sv_tr(STR_SET_LOG_CARD), cx + 16, y + 12, 460, 24,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    bool log_vis = (y + 72.0f > cy + 40.0f && y + 44.0f < cy + ch);
    draw_concurrency_input(pal, cx + 16.0f, y + 44.0f, sv_tr(STR_SET_LOG_DAYS), 160.0f, EDIT_LOG_DAYS, log_vis);
    draw_concurrency_input(pal, cx + 270.0f, y + 44.0f, sv_tr(STR_SET_LOG_MB), 192.0f, EDIT_LOG_MB, log_vis);
    y += 102.0f;

    // 4. Concurrency Card
    ui_fill_round_rect(&g_app.ren, cx, y, cw - 8, 84, 8.0f, pal->card_bg);
    ui_draw_round_rect(&g_app.ren, cx, y, cw - 8, 84, 8.0f, pal->card_border, 1.0f);
    ui_draw_text(&g_app.ren, g_app.ren.tf_heading, sv_tr(STR_SET_PERF_CARD), cx + 16, y + 12, 360, 24,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    bool set_conc_vis = (y + 70.0f > cy + 40.0f && y + 44.0f < cy + ch);
    draw_concurrency_input(pal, cx + 16.0f, y + 44.0f, sv_tr(STR_SET_LOCAL_CONC), 104.0f, EDIT_LOCAL_CONC, set_conc_vis);
    draw_concurrency_input(pal, cx + 216.0f, y + 44.0f, sv_tr(STR_SET_UP_CONC), 104.0f, EDIT_UPLOAD_CONC, set_conc_vis);
    draw_concurrency_input(pal, cx + 416.0f, y + 44.0f, sv_tr(STR_SET_DOWN_CONC), 104.0f, EDIT_DOWNLOAD_CONC, set_conc_vis);
    y += 100.0f;

    // 5. About & Diagnostics Card (single authoritative place for DB count + build info)
    ui_fill_round_rect(&g_app.ren, cx, y, cw - 8, 76, 8.0f, pal->card_bg);
    ui_draw_round_rect(&g_app.ren, cx, y, cw - 8, 76, 8.0f, pal->card_border, 1.0f);
    ui_draw_text(&g_app.ren, g_app.ren.tf_heading, sv_tr(STR_SET_ABOUT_CARD), cx + 16, y + 12, 300, 24,
                 pal->text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    char about_txt[64];
    snprintf(about_txt, sizeof(about_txt), "Game Saver %s", SV_APP_VERSION_TAG);
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, about_txt, cx + 16, y + 42, cw - 40, 20,
                 pal->text_secondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    ui_pop_clip(&g_app.ren);
    clip_hits_range(set_hit_start, cx, cy + 40.0f, cw, ch - 40.0f);
    g_app.content_h[TAB_SETTINGS] = (y + 76.0f + g_app.scroll_y[TAB_SETTINGS]) - (cy + 46.0f) + 24.0f;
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
    UiPalette pal_light = ui_get_palette(false);
    UiPalette pal_dark = ui_get_palette(true);
    UiPalette pal = ui_lerp_palette(&pal_light, &pal_dark, g_app.anim.theme_dark_t);
    float w = g_app.win_w, h = g_app.win_h;

    // 1. Custom WinUI 3 TitleBar over Mica (40px height, focus-aware)
    float ft = g_app.anim.win_focus_t;
    D2D1_COLOR_F tb_fg = ui_lerp_color(pal.text_tertiary, pal.text_primary, ft);
    D2D1_COLOR_F tb_sub = ui_lerp_color(pal.text_tertiary, pal.text_secondary, ft);
    if (g_app.has_app_icon && g_app.app_icon_bmp.bmp) {
        ui_draw_bitmap_hq(&g_app.ren, &g_app.app_icon_bmp, 16, 11, 18, 18);
    } else {
        ui_draw_icon(&g_app.ren, 0xE74E, 16, 10, 20, 20, pal.accent);
    }
    ui_draw_text(&g_app.ren, g_app.ren.tf_body_bold, "Game Saver", 44, 0, 86, 40,
                 tb_fg, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    draw_badge(&pal, 134, 11, 52, 18, SV_APP_VERSION_TAG, pal.accent, pal.badge_bg);
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, sv_tr(STR_APP_SUBTITLE), 196, 0, 240, 40,
                 tb_sub, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    float cap_w = 46.0f;
    // Quick 6-language selector pill right next to caption buttons
    static const DropdownItem kTbLangItems[SV_LANG_COUNT] = {
        {"简体中文", SV_LANG_ZH_CN},
        {"English",  SV_LANG_EN},
        {"日本語",   SV_LANG_JA},
        {"한국어",   SV_LANG_KO},
        {"Español",  SV_LANG_ES},
        {"Русский",  SV_LANG_RU},
    };
    float lang_dd_w = 104.0f;
    float lang_dd_x = w - cap_w * 3.0f - lang_dd_w - 10.0f;
    draw_dropdown(&pal, DD_TITLEBAR_LANG, lang_dd_x, 7.0f, lang_dd_w, 26.0f, nullptr,
                  kTbLangItems, SV_LANG_COUNT, (int)sv_i18n_get_lang(), true);

    LONG active_cnt = InterlockedCompareExchange(&g_app.active_workers, 0, 0);
    if (active_cnt > 0) {
        char busy_lbl[64];
        snprintf(busy_lbl, sizeof(busy_lbl), "%ld %s", active_cnt, sv_tr(STR_BADGE_ACTIVE));
        float bw_b = ui_btn_w(g_app.ren.tf_caption_bold, busy_lbl, 16.0f, 76.0f);
        draw_badge(&pal, lang_dd_x - bw_b - 10.0f, 10, bw_b, 20, busy_lbl, pal.accent, pal.badge_bg);
    }

    bool min_hov = (g_app.nc_hover_ht == HTMINBUTTON) || is_hovered(w - cap_w * 3, 0, cap_w, 40);
    if (min_hov) ui_fill_round_rect(&g_app.ren, w - cap_w * 3, 0, cap_w, 40, 0, pal.nav_hover);
    ui_draw_icon(&g_app.ren, 0xE921, w - cap_w * 3, 0, cap_w, 40, tb_fg);
    add_hit(w - cap_w * 3, 0, cap_w, 40, ACT_CAPTION_MIN, 0, nullptr);

    bool max_hov = (g_app.nc_hover_ht == HTMAXBUTTON) || is_hovered(w - cap_w * 2, 0, cap_w, 40);
    if (max_hov) ui_fill_round_rect(&g_app.ren, w - cap_w * 2, 0, cap_w, 40, 0, pal.nav_hover);
    ui_draw_icon(&g_app.ren, IsZoomed(g_app.hwnd) ? 0xE923 : 0xE922, w - cap_w * 2, 0, cap_w, 40, tb_fg);
    add_hit(w - cap_w * 2, 0, cap_w, 40, ACT_CAPTION_MAX, 0, nullptr);

    bool cls_hov = (g_app.nc_hover_ht == HTCLOSE) || is_hovered(w - cap_w, 0, cap_w, 40);
    if (cls_hov) {
        D2D1_COLOR_F close_red = { 0.77f, 0.17f, 0.15f, 0.92f };
        ui_fill_round_rect(&g_app.ren, w - cap_w, 0, cap_w, 40, 0, close_red);
    }
    ui_draw_icon(&g_app.ren, 0xE8BB, w - cap_w, 0, cap_w, 40,
                 cls_hov ? (D2D1_COLOR_F){1,1,1,1} : tb_fg);
    add_hit(w - cap_w, 0, cap_w, 40, ACT_CAPTION_CLOSE, 0, nullptr);

    // 2. NavigationView Left Pane (208px, transparent over Mica)
    float nav_w = 208.0f;
    static const struct { SvStrId str_id; wchar_t icon; } nav_items[6] = {
        {STR_NAV_LIBRARY,  0xE7FC},
        {STR_NAV_HISTORY,  0xE81C},
        {STR_NAV_CUSTOM,   0xE8EC},
        {STR_NAV_CLOUD,    0xE753},
        {STR_NAV_LOGS,     0xE9F9},
        {STR_NAV_SETTINGS, 0xE713},
    };
    D2D1_COLOR_F nav_accent = ui_lerp_color(pal.text_tertiary, pal.accent, ft);
    for (int i = 0; i < 6; ++i) {
        float ny = anim_nav_item_y(i);
        bool active = ((int)g_app.tab == i);
        bool hov = is_hovered(8, ny, nav_w - 16, 36);
        if (active || hov) {
            ui_fill_round_rect(&g_app.ren, 8, ny, nav_w - 16, 36, 4.0f, active ? pal.nav_active : pal.nav_hover);
        }
        ui_draw_icon(&g_app.ren, nav_items[i].icon, 18, ny, 22, 36, active ? nav_accent : pal.text_secondary);
        ui_draw_text(&g_app.ren, active ? g_app.ren.tf_body_bold : g_app.ren.tf_body,
                     sv_tr(nav_items[i].str_id), 48, ny, nav_w - 60, 36,
                     active ? pal.text_primary : pal.text_secondary,
                     DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        add_hit(8, ny, nav_w - 16, 36, ACT_NAV_TAB, i, nullptr);
    }
    // Animated Stretch-Slide Active Indicator Pill (3px wide, focus-aware Accent)
    float ind_h = g_app.anim.nav_bot - g_app.anim.nav_top;
    if (ind_h < 16.0f) ind_h = 16.0f;
    ui_fill_round_rect(&g_app.ren, 8.0f, g_app.anim.nav_top, 3.0f, ind_h, 1.5f, nav_accent);

    // Sidebar Footer: Agent Status Card + Theme Toggle Icon
    float footer_row_y = h - 38.0f;
    float pill_y = footer_row_y - 60.0f;
    ui_fill_round_rect(&g_app.ren, 12, pill_y, nav_w - 24, 52, 8.0f, pal.card_bg);
    ui_draw_round_rect(&g_app.ren, 12, pill_y, nav_w - 24, 52, 8.0f, pal.card_border, 1.0f);
    D2D1_COLOR_F dot_col = !g_app.agent_status.connected ? pal.text_tertiary : (g_app.agent_status.paused ? pal.warning : pal.success);
    ui_fill_circle(&g_app.ren, 26, pill_y + 19, 4.0f, dot_col);
    ui_draw_text(&g_app.ren, g_app.ren.tf_body_bold,
                 g_app.agent_status.connected ? (g_app.agent_status.paused ? sv_tr(STR_AGENT_PAUSED) : sv_tr(STR_AGENT_RUNNING)) : sv_tr(STR_AGENT_STOPPED),
                 38, pill_y + 8, nav_w - 54, 20, pal.text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    char sub_ag[64];
    if (g_app.agent_status.connected) snprintf(sub_ag, sizeof(sub_ag), "%d %s", g_app.agent_status.watched_games, sv_tr(STR_UNIT_GAMES));
    else sv_strlcpy(sub_ag, sv_tr(STR_AGENT_CLICK_SETUP), sizeof(sub_ag));
    ui_draw_text(&g_app.ren, g_app.ren.tf_caption, sub_ag, 38, pill_y + 27, nav_w - 54, 18,
                 pal.text_tertiary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    add_hit(12, pill_y, nav_w - 24, 52, ACT_NAV_TAB, TAB_SETTINGS, nullptr);

    // Subtle Sun/Moon Theme Toggle in sidebar footer (removed duplicate v1.1.0 · Win11 Mica!)
    float th_x = nav_w - 40.0f;
    bool th_hov = is_hovered(th_x, footer_row_y, 28.0f, 28.0f);
    if (th_hov) ui_fill_round_rect(&g_app.ren, th_x, footer_row_y, 28.0f, 28.0f, 4.0f, pal.nav_hover);
    ui_draw_icon(&g_app.ren, ui_app_is_dark() ? 0xE706 : 0xE708, th_x, footer_row_y, 28.0f, 28.0f,
                 th_hov ? pal.text_primary : pal.text_secondary);
    add_hit(th_x, footer_row_y, 28.0f, 28.0f, ACT_THEME_TOGGLE, 0, nullptr);

    // 3. Elevated Content Layer Surface (Win11 NavigationView style)
    float lx = nav_w, ly = 40.0f, lw = w - nav_w, lh = h - 40.0f;
    ui_fill_round_rect(&g_app.ren, lx, ly, lw + 8.0f, lh + 8.0f, 8.0f, pal.layer_bg);
    ui_draw_round_rect(&g_app.ren, lx, ly, lw + 8.0f, lh + 8.0f, 8.0f, pal.layer_border, 1.0f);

    float enter_dy = (1.0f - g_app.anim.tab_enter_t) * 12.0f + (1.0f - g_app.anim.open_enter_t) * 8.0f;
    float cx = lx + 28.0f, cy = ly + 22.0f + enter_dy, cw = lw - 48.0f, ch = lh - 34.0f;
    ui_push_clip(&g_app.ren, lx + 1.0f, ly + 1.0f, lw - 2.0f, lh - 2.0f);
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
    ui_pop_clip(&g_app.ren);

    if (g_app.open_dd != DD_NONE) {
        if (!g_app.open_dd_seen) g_app.open_dd = DD_NONE;
        else draw_dropdown_overlay(&pal);
    }

    // 4. InfoBar Toast Notification (Smooth slide-in / fade-out)
    if (g_app.toast_visible && g_app.toast_msg[0] && g_app.anim.toast_t > 0.01f) {
        float tt = anim_ease_out_cubic(g_app.anim.toast_t);
        float tw = 460.0f, th = 42.0f;
        float tx = w - tw - 24.0f;
        float ty = (h - th - 22.0f) + (1.0f - tt) * 18.0f;
        D2D1_COLOR_F tbg = pal.is_dark ? (D2D1_COLOR_F){0.18f, 0.19f, 0.21f, 0.96f * tt} : (D2D1_COLOR_F){0.98f, 0.98f, 0.99f, 0.96f * tt};
        D2D1_COLOR_F accent = g_app.toast_level == 1 ? pal.success : (g_app.toast_level == 2 ? pal.danger : pal.accent);
        accent.a *= tt;
        D2D1_COLOR_F ttxt = pal.text_primary;
        ttxt.a *= tt;
        ui_fill_round_rect(&g_app.ren, tx, ty, tw, th, 8.0f, tbg);
        ui_draw_round_rect(&g_app.ren, tx, ty, tw, th, 8.0f, accent, 1.1f);
        ui_fill_circle(&g_app.ren, tx + 20, ty + th * 0.5f, 4.5f, accent);
        ui_draw_text(&g_app.ren, g_app.ren.tf_body, g_app.toast_msg, tx + 34, ty, tw - 48, th,
                     ttxt, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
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
        EDIT_LOCAL_CONC, EDIT_UPLOAD_CONC, EDIT_DOWNLOAD_CONC, EDIT_LOG_DAYS, EDIT_LOG_MB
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
        if (anim_system_enabled()) {
            g_app.anim.focus_line_t = 0.0f;
            g_app.anim.focus_t0 = anim_now_s();
            g_app.anim.focus_active = true;
            anim_kick();
        } else {
            g_app.anim.focus_line_t = 1.0f;
            g_app.anim.focus_active = false;
        }
        SetTimer(g_app.hwnd, TIMER_CARET_BLINK, 530, nullptr);
    } else {
        g_app.caret_visible = false;
        g_app.anim.focus_active = false;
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
            g_app.anim.theme_dark_target = ui_app_is_dark() ? 1.0f : 0.0f;
            if (!anim_system_enabled()) g_app.anim.theme_dark_t = g_app.anim.theme_dark_target;
            else anim_kick();
            sv_config_save(&g_app.cfg, nullptr);
            break;
        case DD_LANGUAGE:
        case DD_TITLEBAR_LANG:
            apply_language_live((SvLang)val, true);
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
            if ((int)g_app.tab != hb->idx) {
                g_app.tab = (UiTab)hb->idx;
                anim_start_nav_transition(hb->idx);
            }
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
        case ACT_CAPTION_MIN:   PostMessageW(g_app.hwnd, WM_SYSCOMMAND, SC_MINIMIZE, 0); break;
        case ACT_CAPTION_MAX:   PostMessageW(g_app.hwnd, WM_SYSCOMMAND, IsZoomed(g_app.hwnd) ? SC_RESTORE : SC_MAXIMIZE, 0); break;
        case ACT_CAPTION_CLOSE: PostMessageW(g_app.hwnd, WM_SYSCOMMAND, SC_CLOSE, 0); break;
        case ACT_THEME_TOGGLE:
            g_app.cfg.theme = ui_app_is_dark() ? SV_THEME_LIGHT : SV_THEME_DARK;
            ui_renderer_apply_mica(g_app.hwnd, ui_app_is_dark());
            g_app.anim.theme_dark_target = ui_app_is_dark() ? 1.0f : 0.0f;
            if (!anim_system_enabled()) g_app.anim.theme_dark_t = g_app.anim.theme_dark_target;
            else anim_kick();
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
            size_t take = 0;
            for (size_t i = 0; i < g_app.detected_count; ++i) {
                if (g_app.cfg.installed_only && !g_app.detected[i].entry.is_installed) continue;
                ++take;
            }
            if (take == 0) {
                show_toast(0, "当前筛选条件下暂无可备份的游戏");
                break;
            }
            WorkerJob *job = (WorkerJob *)calloc(1, sizeof(WorkerJob));
            if (!job) break;
            job->task = WTASK_BACKUP_ALL;
            job->cfg = g_app.cfg;
            job->batch_games = (SvDetectedGame *)calloc(take, sizeof(SvDetectedGame));
            if (!job->batch_games) { free(job); break; }
            size_t wi = 0;
            for (size_t i = 0; i < g_app.detected_count; ++i) {
                if (g_app.cfg.installed_only && !g_app.detected[i].entry.is_installed) continue;
                job->batch_games[wi++] = clone_detected_game(&g_app.detected[i]);
            }
            job->batch_count = wi;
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
                const char *nm = sv_game_display_name(&g_app.detected[hb->idx].entry);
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
                const char *nm = sv_game_display_name(&dg->entry);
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
                backup_group_display_name(g, clean_nm, sizeof(clean_nm));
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
                    backup_group_display_name(g, clean_nm, sizeof(clean_nm));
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
            anim_sync_cloud_targets();
            show_toast(0, g_app.cfg.redundant_cloud_backup
                              ? "已开启多重备份：存档将备份到多个已启用网盘"
                              : "已关闭多重备份：恢复单网盘模式");
            break;
        case ACT_SET_SYNC_MODE:
            g_app.cfg.sync_mode = (SvSyncMode)hb->idx;
            sv_config_save(&g_app.cfg, nullptr);
            notify_agent_reload_async();
            anim_sync_cloud_targets();
            break;
        case ACT_WEBDAV_PRESET: {
            static const char *kUrls[4] = {
                "https://dav.jianguoyun.com/dav/game_saver",
                "https://your-nextcloud.example.com/remote.php/dav/files/USER/game_saver",
                "http://127.0.0.1:5244/dav/game_saver",
                "http://192.168.1.100:5005/game_saver",
            };
            int p = hb->idx;
            if (p >= 0 && p < 4) {
                sv_strlcpy(g_app.cfg.webdav.url, kUrls[p], sizeof(g_app.cfg.webdav.url));
                sv_config_save(&g_app.cfg, nullptr);
                sync_edits_from_state();
                set_focused_edit(EDIT_WD_URL - EDIT_SEARCH);
                show_toast(0, "已填入预设地址模板，请按需修改后点击「测试连接」");
            }
            break;
        }
        case ACT_TOGGLE_WD_PASS_VIS:
            g_app.wd_pass_revealed = !g_app.wd_pass_revealed;
            break;
        case ACT_TOGGLE_INSTALLED_ONLY:
            g_app.cfg.installed_only = !g_app.cfg.installed_only;
            g_app.scroll_y[TAB_BACKUP] = 0;
            sv_config_save(&g_app.cfg, nullptr);
            break;
        case ACT_TOGGLE_SCHED_ENABLED:
            g_app.cfg.scheduled_sync_enabled = !g_app.cfg.scheduled_sync_enabled;
            if (g_app.cfg.scheduled_sync_enabled) {
                g_app.cfg.scheduled_anchor_unix = sv_now_unix_sec();
            }
            sv_config_save(&g_app.cfg, nullptr);
            notify_agent_reload_async();
            anim_sync_cloud_targets();
            show_toast(0, g_app.cfg.scheduled_sync_enabled
                              ? "已开启定时 / 定点备份"
                              : "已关闭定时 / 定点备份");
            break;
        case ACT_SET_SCHED_TYPE:
            g_app.cfg.scheduled_type = (hb->idx == SV_SCHED_TYPE_DAILY_AT)
                                           ? SV_SCHED_TYPE_DAILY_AT : SV_SCHED_TYPE_INTERVAL;
            g_app.cfg.scheduled_anchor_unix = sv_now_unix_sec();
            format_numeric_edit_from_cfg(EDIT_SCHED_HOUR);
            format_numeric_edit_from_cfg(EDIT_SCHED_MIN);
            sv_config_save(&g_app.cfg, nullptr);
            notify_agent_reload_async();
            anim_sync_cloud_targets();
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
            anim_sync_cloud_targets();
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
            anim_sync_cloud_targets();
            break;
        case ACT_QUICK_OD:
            g_app.cfg.onedrive.force_api_mode = true;
            g_app.cfg.onedrive.use_local_sync = false;
            sv_config_save(&g_app.cfg, nullptr);
            start_simple_task(WTASK_QUICK_OD, "正在打开浏览器，请登录微软账号授权 OneDrive...");
            break;
        case ACT_PICK_OD_DIR: {
            char dir[SV_MAX_PATH] = "";
            if (pick_folder_dialog(g_app.hwnd, L"选择本机 OneDrive 同步目录", dir, sizeof(dir))) {
                char msg[256] = "";
                SvStatus st = sv_onedrive_bind_local_dir(&g_app.cfg.onedrive, dir, msg, sizeof(msg));
                if (st == SV_OK) {
                    g_app.cfg.onedrive.force_api_mode = false;
                    set_cloud_provider_enabled(SV_CLOUD_ONEDRIVE, true);
                }
                sv_config_save(&g_app.cfg, nullptr);
                notify_agent_reload_async();
                sync_edits_from_state();
                show_toast(st == SV_OK ? 1 : 2, msg);
            }
            break;
        }
        case ACT_OPEN_OD_DIR: {
            char target[SV_MAX_PATH] = "";
            sv_path_join(target, sizeof(target), g_app.cfg.onedrive.local_sync_dir,
                         g_app.cfg.onedrive.remote_folder[0] ? g_app.cfg.onedrive.remote_folder : "GameSaver");
            sv_ensure_dir(target);
            wchar_t *wp = sv_utf8_to_wide(target);
            if (!wp || (INT_PTR)ShellExecuteW(g_app.hwnd, L"open", wp, nullptr, nullptr, SW_SHOWNORMAL) <= 32)
                show_toast(2, "无法打开 OneDrive 同步文件夹");
            free(wp);
            break;
        }
        case ACT_TOGGLE_OD_FORCE_API:
            g_app.cfg.onedrive.force_api_mode = !g_app.cfg.onedrive.force_api_mode;
            if (g_app.cfg.onedrive.force_api_mode) g_app.cfg.onedrive.use_local_sync = false;
            sv_cloud_auto_resolve_modes(&g_app.cfg);
            sv_config_save(&g_app.cfg, nullptr);
            notify_agent_reload_async();
            sync_edits_from_state();
            show_toast(0, g_app.cfg.onedrive.use_local_sync ? "OneDrive 已切换为客户端同步文件夹托管" : "OneDrive 已切换为内置 OAuth API 模式");
            break;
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
            anim_sync_cloud_targets();
            break;
        case ACT_TOGGLE_GD:
            set_cloud_provider_enabled(SV_CLOUD_GDRIVE, !g_app.cfg.gdrive.enabled);
            sv_config_save(&g_app.cfg, nullptr);
            notify_agent_reload_async();
            anim_sync_cloud_targets();
            break;
        case ACT_QUICK_GD:
            g_app.cfg.gdrive.force_api_mode = true;
            g_app.cfg.gdrive.use_local_sync = false;
            sv_config_save(&g_app.cfg, nullptr);
            start_simple_task(WTASK_QUICK_GD, "正在打开浏览器，请登入 Google 账号授权云端同步...");
            break;
        case ACT_PICK_GD_DIR: {
            char dir[SV_MAX_PATH] = "";
            if (pick_folder_dialog(g_app.hwnd, L"选择本机 Google Drive 同步目录", dir, sizeof(dir))) {
                char msg[256] = "";
                SvStatus st = sv_gdrive_bind_local_dir(&g_app.cfg.gdrive, dir, msg, sizeof(msg));
                if (st == SV_OK) {
                    g_app.cfg.gdrive.force_api_mode = false;
                    set_cloud_provider_enabled(SV_CLOUD_GDRIVE, true);
                }
                sv_config_save(&g_app.cfg, nullptr);
                notify_agent_reload_async();
                sync_edits_from_state();
                show_toast(st == SV_OK ? 1 : 2, msg);
            }
            break;
        }
        case ACT_OPEN_GD_DIR: {
            char target[SV_MAX_PATH] = "";
            sv_path_join(target, sizeof(target), g_app.cfg.gdrive.local_sync_dir,
                         g_app.cfg.gdrive.remote_folder[0] ? g_app.cfg.gdrive.remote_folder : "GameSaver");
            sv_ensure_dir(target);
            wchar_t *wp = sv_utf8_to_wide(target);
            if (!wp || (INT_PTR)ShellExecuteW(g_app.hwnd, L"open", wp, nullptr, nullptr, SW_SHOWNORMAL) <= 32)
                show_toast(2, "无法打开 Google Drive 同步文件夹");
            free(wp);
            break;
        }
        case ACT_TOGGLE_GD_FORCE_API:
            g_app.cfg.gdrive.force_api_mode = !g_app.cfg.gdrive.force_api_mode;
            if (g_app.cfg.gdrive.force_api_mode) g_app.cfg.gdrive.use_local_sync = false;
            sv_cloud_auto_resolve_modes(&g_app.cfg);
            sv_config_save(&g_app.cfg, nullptr);
            notify_agent_reload_async();
            sync_edits_from_state();
            show_toast(0, g_app.cfg.gdrive.use_local_sync ? "Google Drive 已切换为客户端同步文件夹托管" : "Google Drive 已切换为内置 OAuth API 模式");
            break;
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
            anim_sync_cloud_targets();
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
    apply_language_live(sv_i18n_from_code(g_app.cfg.language), false);
    g_app.has_app_icon = ui_load_app_icon_bitmap(&g_app.ren, &g_app.app_icon_bmp);

    sync_edits_from_state();
    anim_init_from_state();
    g_app.win_active = true;
    g_app.anim.win_focus_t = 1.0f;
    g_app.anim.win_focus_target = 1.0f;
    if (anim_system_enabled()) {
        g_app.anim.open_enter_t = 0.0f;
        g_app.anim.open_enter_t0 = anim_now_s();
        g_app.anim.open_enter_active = true;
        anim_kick();
    } else {
        g_app.anim.open_enter_t = 1.0f;
        g_app.anim.open_enter_active = false;
    }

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
    KillTimer(hwnd, TIMER_ANIM);
    g_app.anim.timer_running = false;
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
    if (g_app.mouse_down) {
        g_app.mouse_down = false;
        InvalidateRect(g_app.hwnd, nullptr, FALSE);
    }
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
    if (id == TIMER_ANIM) {
        anim_tick();
    } else if (id == TIMER_AGENT_POLL) {
        poll_agent_status_async();
    } else if (id == TIMER_TOAST_HIDE) {
        KillTimer(g_app.hwnd, TIMER_TOAST_HIDE);
        g_app.anim.toast_target = 0.0f;
        if (!anim_system_enabled()) {
            g_app.toast_visible = false;
            g_app.anim.toast_t = 0.0f;
        } else {
            anim_kick();
        }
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

void ui_app_on_activate(bool active) {
    g_app.win_active = active;
    float target = active ? 1.0f : 0.0f;
    if (fabsf(target - g_app.anim.win_focus_target) > 0.001f) {
        g_app.anim.win_focus_target = target;
        if (!anim_system_enabled()) {
            g_app.anim.win_focus_t = target;
            if (g_app.hwnd) InvalidateRect(g_app.hwnd, nullptr, FALSE);
        } else {
            anim_kick();
        }
    }
}

void ui_app_on_minimized(void) {
    if (g_app.anim.timer_running && g_app.hwnd) {
        KillTimer(g_app.hwnd, TIMER_ANIM);
        g_app.anim.timer_running = false;
    }
}

void ui_app_on_nc_hover(int ht) {
    if (g_app.nc_hover_ht != ht) {
        g_app.nc_hover_ht = ht;
        if (g_app.hwnd) InvalidateRect(g_app.hwnd, nullptr, FALSE);
    }
}

LRESULT ui_app_nchittest(HWND hwnd, LPARAM lParam) {
    POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
    ScreenToClient(hwnd, &pt);
    float dx = (float)pt.x / g_app.ren.dpi_scale;
    float dy = (float)pt.y / g_app.ren.dpi_scale;
    if (!IsZoomed(hwnd) && dy < 5.0f) return HTCLIENT; // let main.c / DefWindowProc handle top border resize
    if (dy >= 0.0f && dy < 40.0f) {
        float cap_w = 46.0f;
        if (dx >= g_app.win_w - cap_w) return HTCLOSE;
        if (dx >= g_app.win_w - cap_w * 2.0f) return HTMAXBUTTON;
        if (dx >= g_app.win_w - cap_w * 3.0f) return HTMINBUTTON;
        // Leave room for quick language selector pill right next to caption buttons
        if (dx >= g_app.win_w - cap_w * 3.0f - 122.0f) return HTCLIENT;
        return HTCAPTION;
    }
    return HTCLIENT;
}
