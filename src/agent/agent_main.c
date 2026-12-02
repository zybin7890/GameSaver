#include "sv_types.h"
#include "sv_agent_ipc.h"
#include "sv_backup.h"
#include "sv_cloud.h"
#include "sv_config.h"
#include "sv_gamedb.h"
#include "sv_launcher.h"
#include "sv_log.h"
#include "cJSON.h"

#include <tlhelp32.h>
#include <psapi.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WM_SV_TRAY (WM_APP + 1)
#define ID_TRAY_OPEN   1001
#define ID_TRAY_PAUSE  1002
#define ID_TRAY_RELOAD 1003
#define ID_TRAY_EXIT   1004

typedef struct ActiveSession {
    DWORD pid;
    char exe_name[SV_MAX_NAME];
    char game_id[SV_MAX_ID];
    char game_title[SV_MAX_NAME];
    HANDLE h_proc; // May be NULL if anti-cheat blocks OpenProcess; snapshot fallback handles exit
    bool active;
    bool exit_handled;
} ActiveSession;

typedef struct AgentState {
    CRITICAL_SECTION lock;
    HANDLE wake_event;
    volatile LONG ready_flag;
    volatile LONG stop_flag;
    volatile LONG paused;
    volatile LONG reload_flag;
    volatile LONG sched_busy;
    volatile LONG sched_force_flag;
    HWND hwnd;
    NOTIFYICONDATAW nid;

    SvConfig cfg;
    SvLauncherInfo launcher;
    SvGameDb db;
    SvGameEntry *custom_games;
    size_t custom_count;
    SvDetectedGame *watched;
    size_t watched_count;

    ActiveSession sessions[32];
    char log_ring[4096];
} AgentState;

static AgentState g_agent;

static void agent_log(const char *fmt, ...) {
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    SYSTEMTIME st;
    GetLocalTime(&st);
    char line[600];
    snprintf(line, sizeof(line), "[%02d:%02d:%02d] %s\n", st.wHour, st.wMinute, st.wSecond, msg);

    EnterCriticalSection(&g_agent.lock);
    size_t cur_len = strlen(g_agent.log_ring);
    size_t add_len = strlen(line);
    if (cur_len + add_len >= sizeof(g_agent.log_ring)) {
        // Trim oldest half
        const char *nl = strchr(g_agent.log_ring + sizeof(g_agent.log_ring) / 2, '\n');
        if (nl && nl[1]) {
            size_t rem = strlen(nl + 1);
            memmove(g_agent.log_ring, nl + 1, rem + 1);
        } else {
            g_agent.log_ring[0] = '\0';
        }
    }
    strncat(g_agent.log_ring, line, sizeof(g_agent.log_ring) - strlen(g_agent.log_ring) - 1);
    LeaveCriticalSection(&g_agent.lock);

    char appdata[SV_MAX_PATH], log_path[SV_MAX_PATH];
    sv_get_appdata_dir(appdata, sizeof(appdata));
    sv_path_join(log_path, sizeof(log_path), appdata, "agent.log");
    FILE *fp = fopen(log_path, "ab");
    if (fp) {
        fwrite(line, 1, strlen(line), fp);
        fclose(fp);
    }

    SvLogLevel lvl = (strstr(msg, "失败") || strstr(msg, "异常")) ? SV_LOG_LVL_ERR : SV_LOG_LVL_INFO;
    sv_log_write(lvl, "后台守护", "%s", msg);
}

static void show_tray_balloon(const char *title, const char *body) {
    if (!g_agent.cfg.monitor_notify || !g_agent.hwnd) return;
    NOTIFYICONDATAW nid = g_agent.nid;
    nid.uFlags = NIF_INFO;
    nid.dwInfoFlags = NIIF_INFO;
    sv_utf8_to_wide_buf(title, nid.szInfoTitle, 64);
    sv_utf8_to_wide_buf(body, nid.szInfo, 256);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

static void reload_watch_list(void) {
    SvConfig new_cfg;
    SvLauncherInfo new_launcher;
    SvGameDb new_db;
    SvGameEntry *new_custom = nullptr;
    size_t new_custom_cnt = 0;
    SvDetectedGame *new_watched = nullptr;
    size_t new_watched_cnt = 0;

    sv_config_load(&new_cfg, nullptr);
    sv_launcher_init(&new_launcher);
    sv_launcher_detect(&new_launcher);
    sv_gamedb_init(&new_db);
    sv_gamedb_load(&new_db, new_cfg.db_path);
    sv_custom_games_load(nullptr, &new_custom, &new_custom_cnt);
    sv_scan_games(&new_db, &new_launcher, &new_cfg,
                  new_custom, new_custom_cnt, false,
                  &new_watched, &new_watched_cnt);
    sv_game_entries_free(new_custom, new_custom_cnt);
    sv_gamedb_free(&new_db);
    sv_launcher_free(&new_launcher);

    EnterCriticalSection(&g_agent.lock);
    SvDetectedGame *old_watched = g_agent.watched;
    size_t old_watched_cnt = g_agent.watched_count;

    g_agent.cfg = new_cfg;
    g_agent.watched = new_watched;
    g_agent.watched_count = new_watched_cnt;
    LeaveCriticalSection(&g_agent.lock);

    sv_detected_games_free(old_watched, old_watched_cnt);
    HeapCompact(GetProcessHeap(), 0);
    SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
    agent_log("后台自动运行列表已刷新: 共 %zu 款存档游戏", new_watched_cnt);
}

static void perform_post_exit_backup_and_sync(const char *game_id, const char *game_title) {
    EnterCriticalSection(&g_agent.lock);
    DWORD settle = (DWORD)(g_agent.cfg.monitor_settle_ms > 200 ? g_agent.cfg.monitor_settle_ms : 1500);
    LeaveCriticalSection(&g_agent.lock);
    Sleep(settle);

    // Re-load fresh config + custom games + scan outside lock so STATUS pipe never blocks
    SvConfig cfg_copy;
    sv_config_load(&cfg_copy, nullptr);
    SvLauncherInfo l_copy;
    sv_launcher_init(&l_copy);
    sv_launcher_detect(&l_copy);
    SvGameDb db_copy;
    sv_gamedb_init(&db_copy);
    sv_gamedb_load(&db_copy, cfg_copy.db_path);
    SvGameEntry *cust_copy = nullptr;
    size_t cust_cnt = 0;
    sv_custom_games_load(nullptr, &cust_copy, &cust_cnt);

    SvDetectedGame *fresh = nullptr;
    size_t fresh_cnt = 0;
    sv_scan_games(&db_copy, &l_copy, &cfg_copy, cust_copy, cust_cnt, false, &fresh, &fresh_cnt);
    sv_game_entries_free(cust_copy, cust_cnt);
    sv_gamedb_free(&db_copy);
    sv_launcher_free(&l_copy);

    const SvDetectedGame *target = nullptr;
    for (size_t i = 0; i < fresh_cnt; ++i) {
        if (strcmp(fresh[i].entry.id, game_id) == 0) {
            target = &fresh[i];
            break;
        }
    }

    if (!target) {
        agent_log("退出备份跳过: 未找到 %s 的当前存档路径", game_title);
        sv_detected_games_free(fresh, fresh_cnt);
        return;
    }

    char ver_id[32] = "", err[256] = "";
    SvStatus st = sv_backup_game(&cfg_copy, target, ver_id, sizeof(ver_id), err, sizeof(err));
    sv_detected_games_free(fresh, fresh_cnt);

    if (st != SV_OK) {
        agent_log("自动备份失败 [%s]: %s", game_title, err);
        show_tray_balloon("Game Saver 自动备份失败", game_title);
        return;
    }

    agent_log("已自动备份 [%s] -> 版本 %s", game_title, ver_id);

    int up = 0, down = 0;
    bool any_cloud = cfg_copy.webdav.enabled || cfg_copy.onedrive.enabled || cfg_copy.gdrive.enabled;
    if (cfg_copy.auto_sync_after_backup && any_cloud) {
        SvConfig sync_cfg = cfg_copy;
        SvStatus cst = sv_cloud_sync_game(&sync_cfg, SV_CLOUD_NONE, sync_cfg.sync_mode, game_id, &up, &down, err, sizeof(err));
        if (cst == SV_OK) {
            agent_log("云同步完成 [%s]: 上传 %d, 下载 %d", game_title, up, down);
            char note[200];
            snprintf(note, sizeof(note), "《%s》退出后已自动备份并同步到云端 (%s)", game_title, ver_id);
            show_tray_balloon("Game Saver 备份与同步完成", note);
        } else {
            agent_log("云同步失败 [%s]: %s", game_title, err);
            char note[384];
            snprintf(note, sizeof(note), "《%s》本地已备份 (%s)，云同步失败: %.120s", game_title, ver_id, err);
            show_tray_balloon("Game Saver 云同步异常", note);
        }
    } else {
        char note[200];
        snprintf(note, sizeof(note), "《%s》退出后已自动备份 (%s)", game_title, ver_id);
        show_tray_balloon("Game Saver 自动备份完成", note);
    }
}

typedef struct WaitCtx {
    HANDLE h_proc;
    DWORD pid;
    char game_id[SV_MAX_ID];
    char game_title[SV_MAX_NAME];
    int slot;
} WaitCtx;

static DWORD WINAPI proc_wait_thread(LPVOID param) {
    WaitCtx *wc = (WaitCtx *)param;
    WaitForSingleObject(wc->h_proc, INFINITE);
    CloseHandle(wc->h_proc);

    agent_log("检测到游戏退出: %s (PID %lu)", wc->game_title, (unsigned long)wc->pid);
    EnterCriticalSection(&g_agent.lock);
    if (wc->slot >= 0 && wc->slot < 32 && g_agent.sessions[wc->slot].pid == wc->pid) {
        g_agent.sessions[wc->slot].active = false;
        g_agent.sessions[wc->slot].h_proc = nullptr;
    }
    LeaveCriticalSection(&g_agent.lock);

    if (!InterlockedCompareExchange(&g_agent.stop_flag, 0, 0) &&
        !InterlockedCompareExchange(&g_agent.paused, 0, 0)) {
        perform_post_exit_backup_and_sync(wc->game_id, wc->game_title);
    }
    free(wc);
    return 0;
}

static DWORD WINAPI snapshot_exit_thread(LPVOID param) {
    WaitCtx *wc = (WaitCtx *)param;
    if (wc) {
        if (!InterlockedCompareExchange(&g_agent.stop_flag, 0, 0) &&
            !InterlockedCompareExchange(&g_agent.paused, 0, 0)) {
            perform_post_exit_backup_and_sync(wc->game_id, wc->game_title);
        }
        free(wc);
    }
    return 0;
}

static DWORD WINAPI scheduled_task_thread(LPVOID param) {
    bool forced = (param != nullptr);
    SvConfig cfg_copy;
    sv_config_load(&cfg_copy, nullptr);

    if (forced || sv_schedule_is_due(&cfg_copy, sv_now_unix_sec())) {
        SvLauncherInfo l_copy;
        sv_launcher_init(&l_copy);
        sv_launcher_detect(&l_copy);
        SvGameDb db_copy;
        sv_gamedb_init(&db_copy);
        sv_gamedb_load(&db_copy, cfg_copy.db_path);
        SvGameEntry *cust_copy = nullptr;
        size_t cust_cnt = 0;
        sv_custom_games_load(nullptr, &cust_copy, &cust_cnt);

        SvScheduleResult sres = {0};
        char err[256] = "";
        agent_log("开始执行定时%s任务...",
                  cfg_copy.scheduled_action == SV_SCHED_CLOUD_SYNC_BIDIR ? "双向同步"
                  : (cfg_copy.scheduled_action == SV_SCHED_CLOUD_UPLOAD_ONLY ? "仅上传备份" : "备份与上传"));
        SvStatus st = sv_run_scheduled_task(&cfg_copy, &db_copy, &l_copy, cust_copy, cust_cnt,
                                            nullptr, nullptr, &sres, err, sizeof(err));

        sv_game_entries_free(cust_copy, cust_cnt);
        sv_gamedb_free(&db_copy);
        sv_launcher_free(&l_copy);

        if (st != SV_ERR_CONFLICT) {
            SvConfig latest_cfg;
            sv_config_load(&latest_cfg, nullptr);
            latest_cfg.last_scheduled_run_unix = cfg_copy.last_scheduled_run_unix;
            if (!latest_cfg.onedrive.use_local_sync &&
                cfg_copy.onedrive.expires_at_unix > latest_cfg.onedrive.expires_at_unix &&
                sv_strcasecmp(cfg_copy.onedrive.account_email, latest_cfg.onedrive.account_email) == 0) {
                sv_strlcpy(latest_cfg.onedrive.access_token, cfg_copy.onedrive.access_token, sizeof(latest_cfg.onedrive.access_token));
                sv_strlcpy(latest_cfg.onedrive.refresh_token, cfg_copy.onedrive.refresh_token, sizeof(latest_cfg.onedrive.refresh_token));
                latest_cfg.onedrive.expires_at_unix = cfg_copy.onedrive.expires_at_unix;
            }
            if (!latest_cfg.gdrive.use_local_sync &&
                cfg_copy.gdrive.expires_at_unix > latest_cfg.gdrive.expires_at_unix &&
                sv_strcasecmp(cfg_copy.gdrive.account_email, latest_cfg.gdrive.account_email) == 0) {
                sv_strlcpy(latest_cfg.gdrive.access_token, cfg_copy.gdrive.access_token, sizeof(latest_cfg.gdrive.access_token));
                sv_strlcpy(latest_cfg.gdrive.refresh_token, cfg_copy.gdrive.refresh_token, sizeof(latest_cfg.gdrive.refresh_token));
                latest_cfg.gdrive.expires_at_unix = cfg_copy.gdrive.expires_at_unix;
            }
            sv_config_save(&latest_cfg, nullptr);

            EnterCriticalSection(&g_agent.lock);
            g_agent.cfg.last_scheduled_run_unix = cfg_copy.last_scheduled_run_unix;
            LeaveCriticalSection(&g_agent.lock);

            if (st == SV_OK) {
                char msg[240];
                snprintf(msg, sizeof(msg), "定时任务完成: 备份 %d 款, 上传 %d 个, 下载 %d 个",
                         sres.games_backed_up, sres.uploaded, sres.downloaded);
                agent_log("%s", msg);
                show_tray_balloon("Game Saver 定时任务完成", msg);
            } else {
                agent_log("定时任务失败: %s", err[0] ? err : "网络或配置异常");
                show_tray_balloon("Game Saver 定时任务异常", err[0] ? err : "请检查云端设置");
            }
        }
    } else {
        EnterCriticalSection(&g_agent.lock);
        g_agent.cfg.scheduled_sync_enabled = cfg_copy.scheduled_sync_enabled;
        g_agent.cfg.scheduled_interval_min = cfg_copy.scheduled_interval_min;
        g_agent.cfg.scheduled_action = cfg_copy.scheduled_action;
        g_agent.cfg.scheduled_type = cfg_copy.scheduled_type;
        g_agent.cfg.scheduled_hour = cfg_copy.scheduled_hour;
        g_agent.cfg.scheduled_minute = cfg_copy.scheduled_minute;
        g_agent.cfg.scheduled_anchor_unix = cfg_copy.scheduled_anchor_unix;
        g_agent.cfg.last_scheduled_run_unix = cfg_copy.last_scheduled_run_unix;
        LeaveCriticalSection(&g_agent.lock);
    }
    InterlockedExchange(&g_agent.sched_busy, 0);
    return 0;
}

static DWORD WINAPI monitor_thread(LPVOID param) {
    (void)param;
    reload_watch_list();
    InterlockedExchange(&g_agent.ready_flag, 1);

    while (!InterlockedCompareExchange(&g_agent.stop_flag, 0, 0)) {
        if (InterlockedExchange(&g_agent.reload_flag, 0)) {
            reload_watch_list();
        }

        if (!InterlockedCompareExchange(&g_agent.paused, 0, 0) && g_agent.cfg.monitor_enabled) {
            HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
            if (snap != INVALID_HANDLE_VALUE) {
                PROCESSENTRY32W pe = { .dwSize = sizeof(pe) };
                DWORD seen_pids[512];
                size_t seen_cnt = 0;

                if (Process32FirstW(snap, &pe)) {
                    EnterCriticalSection(&g_agent.lock);
                    do {
                        if (seen_cnt < 512) seen_pids[seen_cnt++] = pe.th32ProcessID;
                        char exe[SV_MAX_NAME];
                        sv_wide_to_utf8_buf(pe.szExeFile, exe, sizeof(exe));

                        // Skip if PID already tracked
                        bool tracked = false;
                        for (int s = 0; s < 32; ++s) {
                            if (g_agent.sessions[s].active && g_agent.sessions[s].pid == pe.th32ProcessID) {
                                tracked = true;
                                break;
                            }
                        }
                        if (tracked) continue;

                        // Match against watched games
                        for (size_t i = 0; i < g_agent.watched_count; ++i) {
                            const SvGameEntry *e = &g_agent.watched[i].entry;
                            if (!e->auto_monitor) continue;
                            if (sv_strlist_contains_ci(&e->exe_names, exe)) {
                                int slot = -1;
                                for (int s = 0; s < 32; ++s) {
                                    if (!g_agent.sessions[s].active) { slot = s; break; }
                                }
                                if (slot >= 0) {
                                    ActiveSession *as = &g_agent.sessions[slot];
                                    memset(as, 0, sizeof(*as));
                                    as->pid = pe.th32ProcessID;
                                    sv_strlcpy(as->exe_name, exe, sizeof(as->exe_name));
                                    sv_strlcpy(as->game_id, e->id, sizeof(as->game_id));
                                    sv_strlcpy(as->game_title, e->zh_cn[0] ? e->zh_cn : e->title, sizeof(as->game_title));
                                    as->active = true;
                                    as->h_proc = OpenProcess(SYNCHRONIZE, FALSE, pe.th32ProcessID);
                                    if (as->h_proc) {
                                        WaitCtx *wc = (WaitCtx *)calloc(1, sizeof(WaitCtx));
                                        if (wc) {
                                            wc->h_proc = as->h_proc;
                                            wc->pid = as->pid;
                                            sv_strlcpy(wc->game_id, as->game_id, sizeof(wc->game_id));
                                            sv_strlcpy(wc->game_title, as->game_title, sizeof(wc->game_title));
                                            wc->slot = slot;
                                            HANDLE ht = CreateThread(nullptr, 0, proc_wait_thread, wc, 0, nullptr);
                                            if (ht) CloseHandle(ht);
                                        }
                                    }
                                    LeaveCriticalSection(&g_agent.lock);
                                    agent_log("检测到游戏启动: %s (%s, PID %lu)", as->game_title, exe, (unsigned long)pe.th32ProcessID);
                                    EnterCriticalSection(&g_agent.lock);
                                }
                                break;
                            }
                        }
                    } while (Process32NextW(snap, &pe));

                    // Handle fallback sessions where OpenProcess returned NULL (e.g. EAC protected)
                    for (int s = 0; s < 32; ++s) {
                        if (g_agent.sessions[s].active && g_agent.sessions[s].h_proc == nullptr) {
                            bool still_alive = false;
                            for (size_t p = 0; p < seen_cnt; ++p) {
                                if (seen_pids[p] == g_agent.sessions[s].pid) { still_alive = true; break; }
                            }
                            if (!still_alive) {
                                WaitCtx *wc = (WaitCtx *)calloc(1, sizeof(WaitCtx));
                                if (wc) {
                                    wc->pid = g_agent.sessions[s].pid;
                                    sv_strlcpy(wc->game_id, g_agent.sessions[s].game_id, sizeof(wc->game_id));
                                    sv_strlcpy(wc->game_title, g_agent.sessions[s].game_title, sizeof(wc->game_title));
                                    wc->slot = s;
                                }
                                g_agent.sessions[s].active = false;
                                if (wc) {
                                    agent_log("检测到游戏退出(快照): %s (PID %lu)", wc->game_title, (unsigned long)wc->pid);
                                    HANDLE hs = CreateThread(nullptr, 0, snapshot_exit_thread, wc, 0, nullptr);
                                    if (hs) CloseHandle(hs);
                                    else free(wc);
                                }
                            }
                        }
                    }
                    LeaveCriticalSection(&g_agent.lock);
                }
                CloseHandle(snap);
            }
        }

        if (!InterlockedCompareExchange(&g_agent.stop_flag, 0, 0) &&
            !InterlockedCompareExchange(&g_agent.paused, 0, 0)) {
            bool force_sched = InterlockedExchange(&g_agent.sched_force_flag, 0) != 0;
            EnterCriticalSection(&g_agent.lock);
            SvConfig sched_snap = g_agent.cfg;
            LeaveCriticalSection(&g_agent.lock);
            if ((force_sched || sv_schedule_is_due(&sched_snap, sv_now_unix_sec())) &&
                InterlockedCompareExchange(&g_agent.sched_busy, 1, 0) == 0) {
                HANDLE hst = CreateThread(nullptr, 0, scheduled_task_thread,
                                          force_sched ? (LPVOID)1 : nullptr, 0, nullptr);
                if (hst) CloseHandle(hst);
                else InterlockedExchange(&g_agent.sched_busy, 0);
            }
        }

        int poll = g_agent.cfg.monitor_poll_ms >= 500 ? g_agent.cfg.monitor_poll_ms : 2000;
        if (g_agent.wake_event) {
            WaitForSingleObject(g_agent.wake_event, (DWORD)poll);
        } else {
            Sleep((DWORD)poll);
        }
    }
    return 0;
}

static DWORD WINAPI pipe_server_thread(LPVOID param) {
    (void)param;
    char pipe_name[128];
    sv_agent_scoped_name(SV_AGENT_PIPE_NAME, pipe_name, sizeof(pipe_name));
    while (!InterlockedCompareExchange(&g_agent.stop_flag, 0, 0)) {
        HANDLE pipe = CreateNamedPipeA(pipe_name, PIPE_ACCESS_DUPLEX,
                                       PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
                                       4, 8192, 1024, 0, nullptr);
        if (pipe == INVALID_HANDLE_VALUE) {
            Sleep(500);
            continue;
        }
        BOOL conn = ConnectNamedPipe(pipe, nullptr) ? TRUE : (GetLastError() == ERROR_PIPE_CONNECTED);
        if (conn) {
            char req[512] = {0};
            DWORD rd = 0;
            if (ReadFile(pipe, req, sizeof(req) - 1, &rd, nullptr) && rd > 0) {
                req[rd] = '\0';
                char reply[8192] = "OK";
                if (strncmp(req, "STATUS", 6) == 0) {
                    PROCESS_MEMORY_COUNTERS pmc = { .cb = sizeof(pmc) };
                    GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc));
                    cJSON *j = cJSON_CreateObject();
                    EnterCriticalSection(&g_agent.lock);
                    cJSON_AddBoolToObject(j, "ready", InterlockedCompareExchange(&g_agent.ready_flag, 0, 0) != 0);
                    cJSON_AddBoolToObject(j, "paused", InterlockedCompareExchange(&g_agent.paused, 0, 0) != 0);
                    cJSON_AddBoolToObject(j, "sched_running", InterlockedCompareExchange(&g_agent.sched_busy, 0, 0) != 0);
                    cJSON_AddNumberToObject(j, "pid", (double)GetCurrentProcessId());
                    cJSON_AddNumberToObject(j, "mem_kb", (double)(pmc.WorkingSetSize / 1024));
                    cJSON_AddNumberToObject(j, "last_scheduled_run_unix", (double)g_agent.cfg.last_scheduled_run_unix);
                    cJSON_AddNumberToObject(j, "watched_games", (double)g_agent.watched_count);

                    int active_cnt = 0;
                    char act_buf[512] = "";
                    for (int s = 0; s < 32; ++s) {
                        if (g_agent.sessions[s].active) {
                            ++active_cnt;
                            if (act_buf[0]) strncat(act_buf, ", ", sizeof(act_buf) - strlen(act_buf) - 1);
                            strncat(act_buf, g_agent.sessions[s].game_title, sizeof(act_buf) - strlen(act_buf) - 1);
                        }
                    }
                    cJSON_AddNumberToObject(j, "active_games", active_cnt);
                    cJSON_AddStringToObject(j, "active_list", act_buf);
                    cJSON_AddStringToObject(j, "recent_logs", g_agent.log_ring);
                    LeaveCriticalSection(&g_agent.lock);
                    char *ps = cJSON_PrintUnformatted(j);
                    cJSON_Delete(j);
                    if (ps) {
                        sv_strlcpy(reply, ps, sizeof(reply));
                        free(ps);
                    }
                } else if (strncmp(req, "RELOAD", 6) == 0) {
                    InterlockedExchange(&g_agent.reload_flag, 1);
                    if (g_agent.wake_event) SetEvent(g_agent.wake_event);
                } else if (strncmp(req, "RUN_SCHED", 9) == 0) {
                    InterlockedExchange(&g_agent.sched_force_flag, 1);
                    if (g_agent.wake_event) SetEvent(g_agent.wake_event);
                } else if (strncmp(req, "PAUSE", 5) == 0) {
                    InterlockedExchange(&g_agent.paused, 1);
                    if (g_agent.wake_event) SetEvent(g_agent.wake_event);
                    agent_log("后台自动运行已暂停");
                } else if (strncmp(req, "RESUME", 6) == 0) {
                    InterlockedExchange(&g_agent.paused, 0);
                    if (g_agent.wake_event) SetEvent(g_agent.wake_event);
                    agent_log("后台自动运行已恢复");
                } else if (strncmp(req, "QUIT", 4) == 0) {
                    InterlockedExchange(&g_agent.stop_flag, 1);
                    if (g_agent.wake_event) SetEvent(g_agent.wake_event);
                    if (g_agent.hwnd) PostMessageW(g_agent.hwnd, WM_CLOSE, 0, 0);
                }
                DWORD wr = 0;
                WriteFile(pipe, reply, (DWORD)strlen(reply), &wr, nullptr);
            }
        }
        DisconnectNamedPipe(pipe);
        CloseHandle(pipe);
    }
    return 0;
}

static void launch_main_ui(void) {
    char exe_dir[SV_MAX_PATH], ui_exe[SV_MAX_PATH];
    sv_get_exe_dir(exe_dir, sizeof(exe_dir));
    sv_path_join(ui_exe, sizeof(ui_exe), exe_dir, "GameSaver.exe");
    wchar_t *wu = sv_utf8_to_wide(ui_exe);
    if (wu) {
        ShellExecuteW(nullptr, L"open", wu, nullptr, nullptr, SW_SHOWNORMAL);
        free(wu);
    }
}

static LRESULT CALLBACK agent_wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_SV_TRAY) {
        if (LOWORD(lParam) == WM_LBUTTONDBLCLK) {
            launch_main_ui();
        } else if (LOWORD(lParam) == WM_RBUTTONUP) {
            POINT pt;
            GetCursorPos(&pt);
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING, ID_TRAY_OPEN, L"打开 Game Saver 主界面");
            bool is_paused = InterlockedCompareExchange(&g_agent.paused, 0, 0) != 0;
            AppendMenuW(menu, MF_STRING, ID_TRAY_PAUSE, is_paused ? L"恢复后台自动运行" : L"暂停后台自动运行");
            AppendMenuW(menu, MF_STRING, ID_TRAY_RELOAD, L"刷新游戏列表");
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, ID_TRAY_EXIT, L"退出后台自动运行");
            SetForegroundWindow(hwnd);
            int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr);
            DestroyMenu(menu);
            if (cmd == ID_TRAY_OPEN) launch_main_ui();
            else if (cmd == ID_TRAY_PAUSE) InterlockedExchange(&g_agent.paused, is_paused ? 0 : 1);
            else if (cmd == ID_TRAY_RELOAD) InterlockedExchange(&g_agent.reload_flag, 1);
            else if (cmd == ID_TRAY_EXIT) {
                InterlockedExchange(&g_agent.stop_flag, 1);
                if (g_agent.wake_event) SetEvent(g_agent.wake_event);
                PostQuitMessage(0);
            }
        }
        return 0;
    } else if (msg == WM_DESTROY) {
        Shell_NotifyIconW(NIM_DELETE, &g_agent.nid);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR lpCmd, int nShow) {
    (void)hPrev; (void)nShow;
    if (lpCmd && (wcsstr(lpCmd, L"--prune-now") || wcsstr(lpCmd, L"--dedup-gdrive-only"))) {
        SvConfig cfg;
        sv_config_load(&cfg, nullptr);
        sv_prune_all_backups(&cfg);
        SvCloudProvider prov = wcsstr(lpCmd, L"--dedup-gdrive-only") ? SV_CLOUD_GDRIVE : SV_CLOUD_NONE;
        if (cfg.webdav.enabled || cfg.onedrive.enabled || cfg.gdrive.enabled) {
            int up = 0, down = 0;
            char err[256] = "";
            sv_cloud_sync_all(&cfg, prov, cfg.sync_mode, &up, &down, err, sizeof(err));
        }
        return 0;
    }
    char mutex_name[128];
    sv_agent_scoped_name(SV_AGENT_MUTEX_NAME, mutex_name, sizeof(mutex_name));
    HANDLE hMutex = CreateMutexA(nullptr, TRUE, mutex_name);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (hMutex) CloseHandle(hMutex);
        return 0;
    }

    memset(&g_agent, 0, sizeof(g_agent));
    InitializeCriticalSection(&g_agent.lock);
    g_agent.wake_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    sv_launcher_init(&g_agent.launcher);
    sv_gamedb_init(&g_agent.db);

    WNDCLASSEXW wc = {
        .cbSize = sizeof(wc),
        .lpfnWndProc = agent_wnd_proc,
        .hInstance = hInst,
        .lpszClassName = L"GameSaverAgentTrayClass"
    };
    RegisterClassExW(&wc);
    g_agent.hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"Game Saver Agent",
                                   WS_OVERLAPPED, 0, 0, 0, 0,
                                   nullptr, nullptr, hInst, nullptr);

    g_agent.nid.cbSize = sizeof(g_agent.nid);
    g_agent.nid.hWnd = g_agent.hwnd;
    g_agent.nid.uID = 1;
    g_agent.nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_agent.nid.uCallbackMessage = WM_SV_TRAY;
    g_agent.nid.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(101));
    if (!g_agent.nid.hIcon) g_agent.nid.hIcon = LoadIconW(nullptr, IDI_SHIELD);
    wcscpy(g_agent.nid.szTip, L"Game Saver 后台自动运行");
    Shell_NotifyIconW(NIM_ADD, &g_agent.nid);

    HANDLE hm = CreateThread(nullptr, 0, monitor_thread, nullptr, 0, nullptr);
    HANDLE hp = CreateThread(nullptr, 0, pipe_server_thread, nullptr, 0, nullptr);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    InterlockedExchange(&g_agent.stop_flag, 1);
    if (g_agent.wake_event) SetEvent(g_agent.wake_event);
    if (hm) { WaitForSingleObject(hm, 3000); CloseHandle(hm); }
    if (hp) { CloseHandle(hp); }
    if (g_agent.wake_event) { CloseHandle(g_agent.wake_event); g_agent.wake_event = nullptr; }

    sv_detected_games_free(g_agent.watched, g_agent.watched_count);
    sv_game_entries_free(g_agent.custom_games, g_agent.custom_count);
    sv_gamedb_free(&g_agent.db);
    sv_launcher_free(&g_agent.launcher);
    DeleteCriticalSection(&g_agent.lock);
    if (hMutex) CloseHandle(hMutex);
    return 0;
}
