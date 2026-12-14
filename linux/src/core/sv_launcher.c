#include "sv_launcher.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

void sv_launcher_init(SvLauncherInfo *info) {
    if (!info) return;
    memset(info, 0, sizeof(*info));
    sv_strlist_init(&info->steam_roots);
    sv_strlist_init(&info->steam_lib_roots);
    sv_strlist_init(&info->install_roots);
    sv_strlist_init(&info->installed_folders);
    sv_strlist_init(&info->installed_paths);
    sv_strlist_init(&info->steam_app_ids);
    sv_strlist_init(&info->steam_app_names);
    sv_strlist_init(&info->steam_app_dirs);
    sv_strlist_init(&info->steam_app_compat);
}

void sv_launcher_free(SvLauncherInfo *info) {
    if (!info) return;
    sv_strlist_free(&info->steam_roots);
    sv_strlist_free(&info->steam_lib_roots);
    sv_strlist_free(&info->install_roots);
    sv_strlist_free(&info->installed_folders);
    sv_strlist_free(&info->installed_paths);
    sv_strlist_free(&info->steam_app_ids);
    sv_strlist_free(&info->steam_app_names);
    sv_strlist_free(&info->steam_app_dirs);
    sv_strlist_free(&info->steam_app_compat);
}

static bool next_vdf_token(const char **p, char *tok, size_t cap, bool *is_quoted) {
    const char *s = *p;
    while (*s) {
        if (isspace((unsigned char)*s)) {
            ++s;
            continue;
        }
        if (s[0] == '/' && s[1] == '/') {
            while (*s && *s != '\n') ++s;
            continue;
        }
        break;
    }
    if (!*s) {
        *p = s;
        return false;
    }
    if (*s == '{' || *s == '}') {
        tok[0] = *s++;
        tok[1] = '\0';
        *is_quoted = false;
        *p = s;
        return true;
    }
    if (*s == '"') {
        ++s;
        size_t w = 0;
        while (*s && *s != '"') {
            if (s[0] == '\\' && s[1] != '\0') {
                if (w + 1 < cap) tok[w++] = (s[1] == '\\') ? '\\' : s[1];
                s += 2;
            } else {
                if (w + 1 < cap) tok[w++] = *s;
                ++s;
            }
        }
        tok[w] = '\0';
        if (*s == '"') ++s;
        *is_quoted = true;
        *p = s;
        return true;
    }
    size_t w = 0;
    while (*s && !isspace((unsigned char)*s) && *s != '{' && *s != '}') {
        if (w + 1 < cap) tok[w++] = *s;
        ++s;
    }
    tok[w] = '\0';
    *is_quoted = false;
    *p = s;
    return true;
}

static void parse_steam_loginusers(SvLauncherInfo *info, const char *steam_root) {
    if (!steam_root || !steam_root[0]) return;
    char vdf_path[SV_MAX_PATH];
    sv_path_join(vdf_path, sizeof(vdf_path), steam_root, "config/loginusers.vdf");
    char *text = nullptr;
    if (!sv_read_entire_file(vdf_path, &text, nullptr)) return;

    const char *p = text;
    char tok[512];
    bool quoted = false;
    int depth = 0;
    char curr_id64[32] = "", curr_acct[128] = "", curr_pers[128] = "";
    int curr_auto = 0;
    uint64_t curr_ts = 0;
    char best_id64[32] = "", best_acct[128] = "", best_pers[128] = "";
    uint64_t best_ts = 0;
    bool found_auto = false;
    char pending_key[256] = "";
    bool have_key = false;

    while (next_vdf_token(&p, tok, sizeof(tok), &quoted)) {
        if (!quoted && strcmp(tok, "{") == 0) {
            if (depth == 1 && have_key) {
                sv_strlcpy(curr_id64, pending_key, sizeof(curr_id64));
                curr_acct[0] = '\0';
                curr_pers[0] = '\0';
                curr_auto = 0;
                curr_ts = 0;
            }
            have_key = false;
            ++depth;
            continue;
        }
        if (!quoted && strcmp(tok, "}") == 0) {
            if (depth == 2 && curr_id64[0]) {
                if (curr_auto == 1) {
                    sv_strlcpy(best_id64, curr_id64, sizeof(best_id64));
                    sv_strlcpy(best_acct, curr_acct, sizeof(best_acct));
                    sv_strlcpy(best_pers, curr_pers, sizeof(best_pers));
                    found_auto = true;
                } else if (!found_auto && curr_ts >= best_ts) {
                    best_ts = curr_ts;
                    sv_strlcpy(best_id64, curr_id64, sizeof(best_id64));
                    sv_strlcpy(best_acct, curr_acct, sizeof(best_acct));
                    sv_strlcpy(best_pers, curr_pers, sizeof(best_pers));
                }
            }
            have_key = false;
            --depth;
            continue;
        }
        if (!have_key) {
            sv_strlcpy(pending_key, tok, sizeof(pending_key));
            have_key = true;
        } else {
            if (depth == 2) {
                if (sv_strcasecmp(pending_key, "AccountName") == 0) sv_strlcpy(curr_acct, tok, sizeof(curr_acct));
                else if (sv_strcasecmp(pending_key, "PersonaName") == 0) sv_strlcpy(curr_pers, tok, sizeof(curr_pers));
                else if (sv_strcasecmp(pending_key, "AutoLogin") == 0) curr_auto = atoi(tok);
                else if (sv_strcasecmp(pending_key, "MostRecent") == 0 && atoi(tok) == 1 && curr_auto == 0) curr_auto = 1;
                else if (sv_strcasecmp(pending_key, "Timestamp") == 0) curr_ts = strtoull(tok, nullptr, 10);
            }
            have_key = false;
        }
    }
    free(text);

    if (best_id64[0]) {
        uint64_t id64 = strtoull(best_id64, nullptr, 10);
        uint32_t id32 = (uint32_t)(id64 & 0xFFFFFFFFULL);
        sv_strlcpy(info->steam_id64, best_id64, sizeof(info->steam_id64));
        snprintf(info->steam_account_id, sizeof(info->steam_account_id), "%u", id32);
        sv_strlcpy(info->steam_account_name, best_acct, sizeof(info->steam_account_name));
        sv_strlcpy(info->steam_persona_name, best_pers, sizeof(info->steam_persona_name));
    }
}

static void add_install_root_and_enumerate(SvLauncherInfo *info, const char *root) {
    if (!root || !root[0] || !sv_dir_exists(root)) return;
    if (sv_strlist_contains_ci(&info->install_roots, root)) return;
    sv_strlist_push(&info->install_roots, root);

    DIR *d = opendir(root);
    if (!d) return;
    struct dirent *ent;
    while ((ent = readdir(d)) != nullptr) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        char full[SV_MAX_PATH];
        sv_path_join(full, sizeof(full), root, ent->d_name);
        if (!sv_dir_exists(full)) continue;
        sv_strlist_push(&info->installed_folders, ent->d_name);
        sv_strlist_push(&info->installed_paths, full);
    }
    closedir(d);
}

static void scan_steam_manifests(SvLauncherInfo *info, const char *steamapps_dir) {
    DIR *d = opendir(steamapps_dir);
    if (!d) return;
    struct dirent *ent;
    while ((ent = readdir(d)) != nullptr) {
        if (strncmp(ent->d_name, "appmanifest_", 12) != 0) continue;
        size_t len = strlen(ent->d_name);
        if (len < 16 || strcmp(ent->d_name + len - 4, ".acf") != 0) continue;

        char acf_path[SV_MAX_PATH];
        sv_path_join(acf_path, sizeof(acf_path), steamapps_dir, ent->d_name);
        char *text = nullptr;
        if (!sv_read_entire_file(acf_path, &text, nullptr)) continue;

        char appid[32] = "", name[SV_MAX_NAME] = "", installdir[SV_MAX_NAME] = "";
        const char *p = text;
        char tok[512], key[256] = "";
        bool quoted = false, have_key = false;
        int depth = 0;
        while (next_vdf_token(&p, tok, sizeof(tok), &quoted)) {
            if (!quoted && strcmp(tok, "{") == 0) { have_key = false; ++depth; continue; }
            if (!quoted && strcmp(tok, "}") == 0) { have_key = false; --depth; continue; }
            if (!have_key) {
                sv_strlcpy(key, tok, sizeof(key));
                have_key = true;
            } else {
                if (depth == 1) {
                    if (sv_strcasecmp(key, "appid") == 0) sv_strlcpy(appid, tok, sizeof(appid));
                    else if (sv_strcasecmp(key, "name") == 0) sv_strlcpy(name, tok, sizeof(name));
                    else if (sv_strcasecmp(key, "installdir") == 0) sv_strlcpy(installdir, tok, sizeof(installdir));
                }
                have_key = false;
            }
        }
        free(text);

        if (appid[0] && installdir[0]) {
            char common_dir[SV_MAX_PATH], game_dir[SV_MAX_PATH], compat_pfx[SV_MAX_PATH] = "";
            sv_path_join(common_dir, sizeof(common_dir), steamapps_dir, "common");
            sv_path_join(game_dir, sizeof(game_dir), common_dir, installdir);
            char compat_cand[SV_MAX_PATH * 2];
            snprintf(compat_cand, sizeof(compat_cand), "%s/compatdata/%s/pfx", steamapps_dir, appid);
            if (sv_dir_exists(compat_cand)) sv_strlcpy(compat_pfx, compat_cand, sizeof(compat_pfx));

            if (sv_dir_exists(game_dir) || compat_pfx[0]) {
                if (!sv_strlist_contains_ci(&info->steam_app_ids, appid)) {
                    sv_strlist_push(&info->steam_app_ids, appid);
                    sv_strlist_push(&info->steam_app_names, name[0] ? name : installdir);
                    sv_strlist_push(&info->steam_app_dirs, game_dir);
                    sv_strlist_push(&info->steam_app_compat, compat_pfx);
                }
            }
        }
    }
    closedir(d);
}

static void add_steam_library_root(SvLauncherInfo *info, const char *lib_root) {
    if (!lib_root || !lib_root[0] || !sv_dir_exists(lib_root)) return;
    char norm[SV_MAX_PATH];
    sv_strlcpy(norm, lib_root, sizeof(norm));
    sv_path_normalize(norm);
    if (sv_strlist_contains_ci(&info->steam_lib_roots, norm)) return;

    char sa[SV_MAX_PATH], common[SV_MAX_PATH];
    sv_path_join(sa, sizeof(sa), norm, "steamapps");
    if (!sv_dir_exists(sa)) return;

    sv_strlist_push(&info->steam_lib_roots, norm);
    sv_path_join(common, sizeof(common), sa, "common");
    add_install_root_and_enumerate(info, common);
    scan_steam_manifests(info, sa);
}

static void parse_libraryfolders_vdf(SvLauncherInfo *info, const char *vdf_path) {
    char *text = nullptr;
    if (!sv_read_entire_file(vdf_path, &text, nullptr)) return;
    const char *p = text;
    char tok[512], key[256] = "";
    bool quoted = false, have_key = false;
    while (next_vdf_token(&p, tok, sizeof(tok), &quoted)) {
        if (!quoted && (strcmp(tok, "{") == 0 || strcmp(tok, "}") == 0)) {
            have_key = false;
            continue;
        }
        if (!have_key) {
            sv_strlcpy(key, tok, sizeof(key));
            have_key = true;
        } else {
            if (sv_strcasecmp(key, "path") == 0 && tok[0]) {
                add_steam_library_root(info, tok);
            } else if (isdigit((unsigned char)key[0]) && tok[0] == '/') {
                add_steam_library_root(info, tok);
            }
            have_key = false;
        }
    }
    free(text);
}

static void add_steam_root(SvLauncherInfo *info, const char *cand) {
    if (!cand || !cand[0] || !sv_dir_exists(cand)) return;
    char resolved[SV_MAX_PATH];
    char *rp = realpath(cand, nullptr);
    if (rp) {
        sv_strlcpy(resolved, rp, sizeof(resolved));
        free(rp);
    } else {
        sv_strlcpy(resolved, cand, sizeof(resolved));
    }
    sv_path_normalize(resolved);
    if (sv_strlist_contains_ci(&info->steam_roots, resolved)) return;
    sv_strlist_push(&info->steam_roots, resolved);

    if (!info->steam_path[0]) sv_strlcpy(info->steam_path, resolved, sizeof(info->steam_path));
    if (!info->steam_account_id[0]) parse_steam_loginusers(info, resolved);

    add_steam_library_root(info, resolved);
    char lf1[SV_MAX_PATH], lf2[SV_MAX_PATH];
    sv_path_join(lf1, sizeof(lf1), resolved, "steamapps/libraryfolders.vdf");
    sv_path_join(lf2, sizeof(lf2), resolved, "config/libraryfolders.vdf");
    if (sv_file_exists(lf1)) parse_libraryfolders_vdf(info, lf1);
    if (sv_file_exists(lf2)) parse_libraryfolders_vdf(info, lf2);
}

static void detect_steam_uid_from_userdata(SvLauncherInfo *info) {
    if (info->steam_account_id[0] || !info->steam_path[0]) return;
    char ud[SV_MAX_PATH];
    sv_path_join(ud, sizeof(ud), info->steam_path, "userdata");
    DIR *d = opendir(ud);
    if (!d) return;
    struct dirent *ent;
    while ((ent = readdir(d)) != nullptr) {
        if (ent->d_name[0] == '.' || strcmp(ent->d_name, "0") == 0) continue;
        bool digits = true;
        for (const char *p = ent->d_name; *p; ++p) {
            if (!isdigit((unsigned char)*p)) { digits = false; break; }
        }
        if (digits) {
            char sub[SV_MAX_PATH];
            sv_path_join(sub, sizeof(sub), ud, ent->d_name);
            if (sv_dir_exists(sub)) {
                sv_strlcpy(info->steam_account_id, ent->d_name, sizeof(info->steam_account_id));
                break;
            }
        }
    }
    closedir(d);
}

void sv_launcher_detect(SvLauncherInfo *info) {
    if (!info) return;
    sv_launcher_free(info);
    sv_launcher_init(info);

    const char *env_steam = getenv("GAMESAVER_STEAM_ROOT");
    if (env_steam && env_steam[0]) {
        add_steam_root(info, env_steam);
    }

    char home[SV_MAX_PATH];
    sv_get_home_dir(home, sizeof(home));

    static const char *const rel_cands[] = {
        ".steam/steam",
        ".steam/root",
        ".local/share/Steam",
        ".var/app/com.valvesoftware.Steam/.local/share/Steam",
        ".var/app/com.valvesoftware.Steam/.steam/steam",
        "snap/steam/common/.local/share/Steam",
    };
    for (size_t i = 0; i < sizeof(rel_cands) / sizeof(rel_cands[0]); ++i) {
        char cand[SV_MAX_PATH];
        sv_path_join(cand, sizeof(cand), home, rel_cands[i]);
        add_steam_root(info, cand);
    }

    detect_steam_uid_from_userdata(info);
}

bool sv_launcher_find_install(const SvLauncherInfo *info, const char *install_folder, const char *steam_id,
                              char *out_path, size_t out_cap) {
    if (out_path && out_cap > 0) out_path[0] = '\0';
    if (!info) return false;

    if (steam_id && steam_id[0]) {
        for (size_t i = 0; i < info->steam_app_ids.count; ++i) {
            if (strcmp(info->steam_app_ids.items[i], steam_id) == 0 && i < info->steam_app_dirs.count) {
                if (sv_dir_exists(info->steam_app_dirs.items[i])) {
                    if (out_path) sv_strlcpy(out_path, info->steam_app_dirs.items[i], out_cap);
                    return true;
                }
            }
        }
    }

    if (install_folder && install_folder[0]) {
        for (size_t i = 0; i < info->installed_folders.count; ++i) {
            if (sv_strcasecmp(info->installed_folders.items[i], install_folder) == 0 &&
                i < info->installed_paths.count &&
                sv_dir_exists(info->installed_paths.items[i])) {
                if (out_path) sv_strlcpy(out_path, info->installed_paths.items[i], out_cap);
                return true;
            }
        }
        for (size_t i = 0; i < info->install_roots.count; ++i) {
            char cand[SV_MAX_PATH];
            sv_path_join(cand, sizeof(cand), info->install_roots.items[i], install_folder);
            if (sv_dir_exists(cand)) {
                if (out_path) sv_strlcpy(out_path, cand, out_cap);
                return true;
            }
        }
    }
    return false;
}

bool sv_launcher_find_compat_pfx(const SvLauncherInfo *info, const char *steam_id,
                                 char *out_pfx, size_t out_cap) {
    if (out_pfx && out_cap > 0) out_pfx[0] = '\0';
    if (!info || !steam_id || !steam_id[0]) return false;

    for (size_t i = 0; i < info->steam_app_ids.count; ++i) {
        if (strcmp(info->steam_app_ids.items[i], steam_id) == 0 &&
            i < info->steam_app_compat.count &&
            info->steam_app_compat.items[i][0] &&
            sv_dir_exists(info->steam_app_compat.items[i])) {
            if (out_pfx) sv_strlcpy(out_pfx, info->steam_app_compat.items[i], out_cap);
            return true;
        }
    }

    for (size_t i = 0; i < info->steam_lib_roots.count; ++i) {
        char cand[SV_MAX_PATH];
        snprintf(cand, sizeof(cand), "%s/steamapps/compatdata/%s/pfx",
                 info->steam_lib_roots.items[i], steam_id);
        if (sv_dir_exists(cand)) {
            if (out_pfx) sv_strlcpy(out_pfx, cand, out_cap);
            return true;
        }
    }
    return false;
}

static bool is_helper_exe(const char *name) {
    static const char *const bad[] = {
        "unins", "crash", "redist", "vcredist", "dxsetup", "ue4prereq",
        "easyanticheat", "battleye", "unitycrashhandler", "cleanup", "touchup",
        "dotnet", "installer", "launcher_helper", nullptr
    };
    for (size_t i = 0; bad[i]; ++i) {
        if (sv_strcasestr(name, bad[i]) != nullptr) return true;
    }
    return false;
}

static void discover_exes_rec(const char *dir, SvStrList *out_exes, int depth) {
    if (depth > 2 || out_exes->count >= 16) return;
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *ent;
    while ((ent = readdir(d)) != nullptr && out_exes->count < 16) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        char full[SV_MAX_PATH];
        sv_path_join(full, sizeof(full), dir, ent->d_name);
        struct stat st;
        if (lstat(full, &st) != 0 || S_ISLNK(st.st_mode)) continue;
        if (S_ISDIR(st.st_mode)) {
            if (sv_strcasecmp(ent->d_name, "redist") == 0 ||
                sv_strcasecmp(ent->d_name, "_commonredist") == 0) continue;
            discover_exes_rec(full, out_exes, depth + 1);
        } else if (S_ISREG(st.st_mode)) {
            size_t len = strlen(ent->d_name);
            bool is_win_exe = (len > 4 && sv_strcasecmp(ent->d_name + len - 4, ".exe") == 0);
            bool is_elf_exec = (!strchr(ent->d_name, '.') && (st.st_mode & S_IXUSR) != 0 && st.st_size > 65536);
            if ((is_win_exe || is_elf_exec) && !is_helper_exe(ent->d_name)) {
                sv_strlist_push_unique_ci(out_exes, ent->d_name);
            }
        }
    }
    closedir(d);
}

void sv_discover_game_exes(const char *install_dir, SvStrList *out_exes) {
    if (!install_dir || !install_dir[0] || !out_exes || !sv_dir_exists(install_dir)) return;
    discover_exes_rec(install_dir, out_exes, 0);
}

const char *sv_launcher_detect_platform(const SvLauncherInfo *info, const char *install_path,
                                        const SvResolvedPath *paths, size_t path_count,
                                        const char *fallback_platform) {
    if (paths) {
        for (size_t i = 0; i < path_count; ++i) {
            if (sv_strcasestr(paths[i].resolved, "/compatdata/") != nullptr ||
                sv_strcasestr(paths[i].resolved, "/userdata/") != nullptr) {
                return "Steam";
            }
        }
    }
    if (info && install_path && install_path[0]) {
        for (size_t i = 0; i < info->steam_app_dirs.count; ++i) {
            if (sv_strcasecmp(install_path, info->steam_app_dirs.items[i]) == 0) return "Steam";
        }
        if (sv_strcasestr(install_path, "/steamapps/common/") != nullptr) return "Steam";
    }
    if (fallback_platform && fallback_platform[0]) return fallback_platform;
    return "Linux";
}
