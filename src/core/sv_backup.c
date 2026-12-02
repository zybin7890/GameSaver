#include "sv_backup.h"
#include "sv_config.h"
#include "sv_gamedb.h"
#include "sv_log.h"
#include "cJSON.h"
#include "miniz.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool make_stage(const char *parent, char *out, size_t cap) {
    static volatile LONG seq;
    if (!parent[0]) parent = ".";
    if (!sv_ensure_dir(parent)) return false;
    for (;;) {
        char leaf[64];
        snprintf(leaf, sizeof(leaf), ".gs-stage-%lu-%lu", GetCurrentProcessId(),
                 (unsigned long)InterlockedIncrement(&seq));
        if (strlen(parent) + strlen(leaf) + 2 > cap) return false;
        sv_path_join(out, cap, parent, leaf);
        wchar_t *w = sv_utf8_to_wide(out);
        if (!w) return false;
        BOOL ok = CreateDirectoryW(w, nullptr);
        DWORD error = GetLastError();
        free(w);
        if (ok) return true;
        if (error != ERROR_ALREADY_EXISTS) return false;
    }
}

static bool move_path(const char *source, const char *target, DWORD flags) {
    wchar_t *from = sv_utf8_to_wide(source), *to = sv_utf8_to_wide(target);
    bool ok = from && to && MoveFileExW(from, to, flags);
    free(from);
    free(to);
    return ok;
}

static bool zip_writer_open_utf8(mz_zip_archive *zip, const char *utf8_path, FILE **out_fp) {
    if (!zip || !utf8_path || !out_fp) return false;
    *out_fp = nullptr;
    mz_zip_zero_struct(zip);
    wchar_t *wp = sv_utf8_to_wide(utf8_path);
    if (!wp) return false;
    FILE *fp = _wfopen(wp, L"wb+");
    free(wp);
    if (!fp) return false;
    if (!mz_zip_writer_init_cfile(zip, fp, 0)) {
        fclose(fp);
        return false;
    }
    *out_fp = fp;
    return true;
}

typedef struct ZipOutput {
    mz_zip_archive zip;
    FILE *file;
    char stage[SV_MAX_PATH];
    char path[SV_MAX_PATH];
} ZipOutput;

static bool open_zip_output(ZipOutput *out, const char *dest) {
    char parent[SV_MAX_PATH];
    sv_path_dirname(parent, sizeof(parent), dest);
    if (!make_stage(parent, out->stage, sizeof(out->stage))) return false;
    sv_path_join(out->path, sizeof(out->path), out->stage, "out.zip");
    if (zip_writer_open_utf8(&out->zip, out->path, &out->file)) return true;
    sv_remove_tree(out->stage);
    return false;
}

static bool finish_zip_output(ZipOutput *out, bool complete, const char *dest) {
    bool ok = complete && mz_zip_writer_finalize_archive(&out->zip);
    if (!mz_zip_writer_end(&out->zip)) ok = false;
    if (fclose(out->file)) ok = false;
    if (ok) ok = move_path(out->path, dest, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    sv_remove_tree(out->stage);
    return ok;
}

static bool zip_reader_open_utf8(mz_zip_archive *zip, const char *utf8_path, FILE **out_fp) {
    if (!zip || !utf8_path || !out_fp) return false;
    *out_fp = nullptr;
    mz_zip_zero_struct(zip);
    wchar_t *wp = sv_utf8_to_wide(utf8_path);
    if (!wp) return false;
    FILE *fp = _wfopen(wp, L"rb");
    free(wp);
    if (!fp) return false;
    if (_fseeki64(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return false;
    }
    int64_t fsz = _ftelli64(fp);
    _fseeki64(fp, 0, SEEK_SET);
    if (fsz <= 0 || !mz_zip_reader_init_cfile(zip, fp, (mz_uint64)fsz, 0)) {
        fclose(fp);
        return false;
    }
    *out_fp = fp;
    return true;
}

static void sanitize_folder_id(const char *id, char *out, size_t cap) {
    sv_strlcpy(out, id, cap);
    for (char *p = out; *p; ++p) {
        if (*p == ':' || *p == '/' || *p == '\\' || *p == '*' || *p == '?' || *p == '"' || *p == '<' || *p == '>' || *p == '|') {
            *p = '_';
        }
    }
}

static bool write_backup_info_json(const char *dir, const SvBackupVersion *ver) {
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "game_id", ver->game_id);
    cJSON_AddStringToObject(root, "title", ver->game_title);
    cJSON_AddNumberToObject(root, "backup_size", (double)ver->size_bytes);
    cJSON_AddNumberToObject(root, "created_ms", (double)ver->created_ms);
    cJSON_AddBoolToObject(root, "is_permanent", ver->is_permanent);
    cJSON_AddStringToObject(root, "note", ver->note);

    cJSON *arr = cJSON_AddArrayToObject(root, "backup_paths");
    for (size_t i = 0; i < ver->path_count; ++i) {
        cJSON *p = cJSON_CreateObject();
        cJSON_AddStringToObject(p, "folder_name", ver->paths[i].folder_name);
        cJSON_AddStringToObject(p, "template", ver->paths[i].template_str);
        cJSON_AddStringToObject(p, "install_folder", ver->paths[i].install_folder);
        const char *tstr = ver->paths[i].type == SV_PATH_REG ? "reg" :
                           (ver->paths[i].type == SV_PATH_DIR ? "folder" : "file");
        cJSON_AddStringToObject(p, "type", tstr);
        cJSON_AddItemToArray(arr, p);
    }

    char *printed = cJSON_Print(root);
    cJSON_Delete(root);
    if (!printed) return false;
    char info_path[SV_MAX_PATH];
    sv_path_join(info_path, sizeof(info_path), dir, "backup_info.json");
    bool ok = sv_write_entire_file(info_path, printed, strlen(printed));
    free(printed);
    return ok;
}

static bool read_backup_info_json(const char *info_path, const char *game_id_fallback, const char *ver_dir, const char *ver_name, SvBackupVersion *out) {
    char *text = nullptr;
    if (!sv_read_entire_file(info_path, &text, nullptr)) return false;
    cJSON *root = cJSON_Parse(text);
    free(text);
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return false;
    }
    memset(out, 0, sizeof(*out));
    sv_strlcpy(out->version_id, ver_name, sizeof(out->version_id));
    sv_strlcpy(out->full_path, ver_dir, sizeof(out->full_path));

    const cJSON *gid = cJSON_GetObjectItemCaseSensitive(root, "game_id");
    sv_strlcpy(out->game_id, (cJSON_IsString(gid) && gid->valuestring) ? gid->valuestring : game_id_fallback, sizeof(out->game_id));
    const cJSON *tt = cJSON_GetObjectItemCaseSensitive(root, "title");
    sv_strlcpy(out->game_title, (cJSON_IsString(tt) && tt->valuestring) ? tt->valuestring : out->game_id, sizeof(out->game_title));
    const cJSON *sz = cJSON_GetObjectItemCaseSensitive(root, "backup_size");
    if (cJSON_IsNumber(sz)) out->size_bytes = (uint64_t)sz->valuedouble;
    const cJSON *cm = cJSON_GetObjectItemCaseSensitive(root, "created_ms");
    if (cJSON_IsNumber(cm)) out->created_ms = (uint64_t)cm->valuedouble;
    const cJSON *pm = cJSON_GetObjectItemCaseSensitive(root, "is_permanent");
    out->is_permanent = cJSON_IsBool(pm) && cJSON_IsTrue(pm);
    const cJSON *nt = cJSON_GetObjectItemCaseSensitive(root, "note");
    if (cJSON_IsString(nt) && nt->valuestring) sv_strlcpy(out->note, nt->valuestring, sizeof(out->note));

    const cJSON *bps = cJSON_GetObjectItemCaseSensitive(root, "backup_paths");
    if (cJSON_IsArray(bps)) {
        int n = cJSON_GetArraySize(bps);
        if (n > 0) {
            out->paths = (SvBackupPathMeta *)calloc((size_t)n, sizeof(SvBackupPathMeta));
            if (out->paths) {
                size_t idx = 0;
                const cJSON *el = nullptr;
                cJSON_ArrayForEach(el, bps) {
                    SvBackupPathMeta *m = &out->paths[idx];
                    const cJSON *fn = cJSON_GetObjectItemCaseSensitive(el, "folder_name");
                    const cJSON *tp = cJSON_GetObjectItemCaseSensitive(el, "template");
                    const cJSON *inf = cJSON_GetObjectItemCaseSensitive(el, "install_folder");
                    const cJSON *ty = cJSON_GetObjectItemCaseSensitive(el, "type");
                    if (cJSON_IsString(fn) && fn->valuestring) sv_strlcpy(m->folder_name, fn->valuestring, sizeof(m->folder_name));
                    if (cJSON_IsString(tp) && tp->valuestring) sv_strlcpy(m->template_str, tp->valuestring, sizeof(m->template_str));
                    if (cJSON_IsString(inf) && inf->valuestring) sv_strlcpy(m->install_folder, inf->valuestring, sizeof(m->install_folder));
                    if (cJSON_IsString(ty) && ty->valuestring) {
                        if (strcmp(ty->valuestring, "reg") == 0) m->type = SV_PATH_REG;
                        else if (strcmp(ty->valuestring, "folder") == 0) m->type = SV_PATH_DIR;
                        else m->type = SV_PATH_FILE;
                    }
                    ++idx;
                }
                out->path_count = idx;
            }
        }
    }
    cJSON_Delete(root);
    if (out->size_bytes == 0) {
        sv_walk_stats(ver_dir, true, &out->size_bytes, nullptr, nullptr);
    }
    return true;
}

bool sv_is_timestamp_version_id(const char *ver_id) {
    if (!ver_id) return false;
    // Expected prefix: YYYY-MM-DD_HH-mm-ss (19 chars), optional _N suffix
    if (strlen(ver_id) < 19) return false;
    for (int i = 0; i < 19; ++i) {
        if (i == 4 || i == 7 || i == 13 || i == 16) {
            if (ver_id[i] != '-') return false;
        } else if (i == 10) {
            if (ver_id[i] != '_') return false;
        } else {
            if (!isdigit((unsigned char)ver_id[i])) return false;
        }
    }
    return true;
}

static long parse_ver_suffix_num(const char *suf) {
    if (!suf || !suf[0]) return 1;
    if (suf[0] != '_' || !isdigit((unsigned char)suf[1])) return 0;
    const char *p = suf + 1;
    while (*p) {
        if (!isdigit((unsigned char)*p)) return 0;
        ++p;
    }
    return strtol(suf + 1, nullptr, 10);
}

int sv_compare_version_ids_asc(const char *a, const char *b) {
    if (!a && !b) return 0;
    if (!a) return -1;
    if (!b) return 1;
    bool ta = sv_is_timestamp_version_id(a);
    bool tb = sv_is_timestamp_version_id(b);
    if (ta != tb) return ta ? 1 : -1;
    if (ta && tb) {
        int c = strncmp(a, b, 19);
        if (c != 0) return c;
        long sa = parse_ver_suffix_num(a + 19);
        long sb = parse_ver_suffix_num(b + 19);
        if (sa > 0 && sb > 0 && sa != sb) return (sa < sb) ? -1 : 1;
    }
    return strcmp(a, b);
}

static int cmp_str_asc(const void *a, const void *b) {
    const char *sa = *(const char *const *)a;
    const char *sb = *(const char *const *)b;
    return sv_compare_version_ids_asc(sa, sb);
}

static void prune_old_backups(const char *game_backup_dir, int max_backups) {
    if (max_backups <= 0 || !sv_dir_exists(game_backup_dir)) return;
    char pat[SV_MAX_PATH];
    sv_path_join(pat, sizeof(pat), game_backup_dir, "*");
    wchar_t *wp = sv_utf8_to_wide(pat);
    if (!wp) return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(wp, &fd);
    free(wp);
    if (h == INVALID_HANDLE_VALUE) return;

    SvStrList non_perm;
    sv_strlist_init(&non_perm);
    size_t pinned_count = 0;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        char vname[64];
        sv_wide_to_utf8_buf(fd.cFileName, vname, sizeof(vname));
        if (vname[0] == '.') continue;
        char vdir[SV_MAX_PATH], info[SV_MAX_PATH];
        sv_path_join(vdir, sizeof(vdir), game_backup_dir, vname);
        sv_path_join(info, sizeof(info), vdir, "backup_info.json");
        if (!sv_file_exists(info)) continue;
        bool pinned = false;
        SvBackupVersion tmp;
        if (read_backup_info_json(info, "", vdir, vname, &tmp)) {
            pinned = tmp.is_permanent;
            free(tmp.paths);
        }
        if (pinned) ++pinned_count;
        else sv_strlist_push(&non_perm, vname);
    } while (FindNextFileW(h, &fd));
    FindClose(h);

    if ((int)non_perm.count > max_backups) {
        qsort(non_perm.items, non_perm.count, sizeof(char *), cmp_str_asc);
        size_t to_del = non_perm.count - (size_t)max_backups;
        for (size_t i = 0; i < to_del; ++i) {
            char vdir[SV_MAX_PATH];
            sv_path_join(vdir, sizeof(vdir), game_backup_dir, non_perm.items[i]);
            sv_remove_tree(vdir);
        }
    }
    if (pinned_count == 0 && non_perm.count == 0) {
        sv_remove_tree(game_backup_dir);
    }
    sv_strlist_free(&non_perm);
}

void sv_prune_all_backups(const SvConfig *cfg) {
    if (!cfg || cfg->max_backups <= 0 || !cfg->backup_dir[0] || !sv_dir_exists(cfg->backup_dir)) return;
    char pat[SV_MAX_PATH];
    sv_path_join(pat, sizeof(pat), cfg->backup_dir, "*");
    wchar_t *wp = sv_utf8_to_wide(pat);
    if (!wp) return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(wp, &fd);
    free(wp);
    if (h == INVALID_HANDLE_VALUE) return;

    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        char gid[SV_MAX_ID];
        sv_wide_to_utf8_buf(fd.cFileName, gid, sizeof(gid));
        if (gid[0] == '.') continue;
        char gdir[SV_MAX_PATH];
        sv_path_join(gdir, sizeof(gdir), cfg->backup_dir, gid);
        prune_old_backups(gdir, cfg->max_backups);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

SvStatus sv_backup_game_ex(const SvConfig *cfg, const SvDetectedGame *game,
                           char *out_version_id, size_t version_cap,
                           SvProgressFn prog_fn, void *prog_ctx,
                           int games_done_so_far, int games_total,
                           char *err_buf, size_t err_cap) {
    if (!cfg || !game || game->path_count == 0) {
        if (err_buf) sv_strlcpy(err_buf, "No save paths found for game.", err_cap);
        return SV_ERR_INVALID;
    }
    char safe_id[SV_MAX_ID];
    sanitize_folder_id(game->entry.id, safe_id, sizeof(safe_id));

    char game_dir[SV_MAX_PATH];
    sv_path_join(game_dir, sizeof(game_dir), cfg->backup_dir, safe_id);
    sv_ensure_dir(game_dir);

    char ver_id[32];
    sv_format_version_now(ver_id, sizeof(ver_id));
    char ver_dir[SV_MAX_PATH];
    sv_path_join(ver_dir, sizeof(ver_dir), game_dir, ver_id);
    if (sv_dir_exists(ver_dir)) {
        for (int s = 2; s <= 99; ++s) {
            char alt[40];
            snprintf(alt, sizeof(alt), "%s_%d", ver_id, s);
            sv_path_join(ver_dir, sizeof(ver_dir), game_dir, alt);
            if (!sv_dir_exists(ver_dir)) {
                sv_strlcpy(ver_id, alt, sizeof(ver_id));
                break;
            }
        }
    }
    if (!sv_ensure_dir(ver_dir)) {
        if (err_buf) sv_strlcpy(err_buf, "Failed to create backup directory.", err_cap);
        return SV_ERR_IO;
    }

    SvBackupVersion ver = {0};
    sv_strlcpy(ver.game_id, safe_id, sizeof(ver.game_id));
    sv_strlcpy(ver.game_title, game->entry.zh_cn[0] ? game->entry.zh_cn : game->entry.title, sizeof(ver.game_title));
    sv_strlcpy(ver.version_id, ver_id, sizeof(ver.version_id));
    sv_strlcpy(ver.full_path, ver_dir, sizeof(ver.full_path));
    ver.created_ms = sv_now_unix_ms();
    ver.paths = (SvBackupPathMeta *)calloc(game->path_count, sizeof(SvBackupPathMeta));
    if (!ver.paths) {
        sv_remove_tree(ver_dir);
        return SV_ERR_IO;
    }

    bool any_copied = false;
    for (size_t i = 0; i < game->path_count; ++i) {
        if (prog_fn) {
            SvProgressInfo pinfo = {0};
            pinfo.phase = SV_PROG_LOCAL_BACKUP;
            sv_strlcpy(pinfo.mode_label, "本地存档备份", sizeof(pinfo.mode_label));
            sv_strlcpy(pinfo.cur_game_title, ver.game_title, sizeof(pinfo.cur_game_title));
            sv_strlcpy(pinfo.cur_provider, "本地存储", sizeof(pinfo.cur_provider));
            pinfo.cur_done = (int)i;
            pinfo.cur_total = (int)game->path_count;
            pinfo.overall_games_done = games_done_so_far;
            pinfo.overall_games_total = games_total > 0 ? games_total : 1;
            pinfo.overall_items_done = games_done_so_far;
            pinfo.overall_items_total = games_total > 0 ? games_total : 1;
            prog_fn(prog_ctx, &pinfo);
        }
        const SvResolvedPath *rp = &game->paths[i];
        char pfolder[64];
        snprintf(pfolder, sizeof(pfolder), "path%zu", i + 1);
        char target_dir[SV_MAX_PATH];
        sv_path_join(target_dir, sizeof(target_dir), ver_dir, pfolder);
        sv_ensure_dir(target_dir);

        SvBackupPathMeta *meta = &ver.paths[ver.path_count];
        sv_strlcpy(meta->folder_name, pfolder, sizeof(meta->folder_name));
        sv_strlcpy(meta->template_str, rp->final_template[0] ? rp->final_template : rp->template_str, sizeof(meta->template_str));
        sv_strlcpy(meta->install_folder, game->entry.install_folder, sizeof(meta->install_folder));
        meta->type = rp->type;

        if (rp->type == SV_PATH_REG) {
            char reg_dst[SV_MAX_PATH];
            sv_path_join(reg_dst, sizeof(reg_dst), target_dir, "registry_backup.reg");
            if (sv_reg_export_file(rp->resolved, reg_dst)) {
                any_copied = true;
                ++ver.path_count;
            }
        } else if (rp->type == SV_PATH_DIR) {
            if (sv_copy_tree(rp->resolved, target_dir)) {
                any_copied = true;
                ++ver.path_count;
            }
        } else {
            char dst_file[SV_MAX_PATH];
            sv_path_join(dst_file, sizeof(dst_file), target_dir, sv_path_basename(rp->resolved));
            if (sv_copy_file(rp->resolved, dst_file)) {
                any_copied = true;
                ++ver.path_count;
            }
        }
        if (prog_fn) {
            SvProgressInfo pinfo = {0};
            pinfo.phase = SV_PROG_LOCAL_BACKUP;
            sv_strlcpy(pinfo.mode_label, "本地存档备份", sizeof(pinfo.mode_label));
            sv_strlcpy(pinfo.cur_game_title, ver.game_title, sizeof(pinfo.cur_game_title));
            sv_strlcpy(pinfo.cur_provider, "本地存储", sizeof(pinfo.cur_provider));
            pinfo.cur_done = (int)(i + 1);
            pinfo.cur_total = (int)game->path_count;
            pinfo.overall_games_done = games_done_so_far;
            pinfo.overall_games_total = games_total > 0 ? games_total : 1;
            pinfo.overall_items_done = games_done_so_far;
            pinfo.overall_items_total = games_total > 0 ? games_total : 1;
            prog_fn(prog_ctx, &pinfo);
        }
    }

    if (!any_copied) {
        free(ver.paths);
        sv_remove_tree(ver_dir);
        if (err_buf) sv_strlcpy(err_buf, "Failed to copy any save files or registry keys.", err_cap);
        SV_LOG_ERR("备份", "备份失败 [%s]: 未能复制任何存档或注册表项", ver.game_title);
        return SV_ERR_IO;
    }

    sv_walk_stats(ver_dir, true, &ver.size_bytes, nullptr, nullptr);
    write_backup_info_json(ver_dir, &ver);
    SV_LOG_INFO("备份", "备份成功 [%s] 版本=%s 路径数=%zu", ver.game_title, ver_id, ver.path_count);
    free(ver.paths);

    prune_old_backups(game_dir, cfg->max_backups);
    if (out_version_id) sv_strlcpy(out_version_id, ver_id, version_cap);
    return SV_OK;
}

SvStatus sv_backup_game(const SvConfig *cfg, const SvDetectedGame *game,
                        char *out_version_id, size_t version_cap,
                        char *err_buf, size_t err_cap) {
    return sv_backup_game_ex(cfg, game, out_version_id, version_cap, nullptr, nullptr, 0, 1, err_buf, err_cap);
}

static int cmp_ver_desc(const void *a, const void *b) {
    const SvBackupVersion *va = (const SvBackupVersion *)a;
    const SvBackupVersion *vb = (const SvBackupVersion *)b;
    return sv_compare_version_ids_asc(vb->version_id, va->version_id);
}

static int cmp_group_title(const void *a, const void *b) {
    const SvBackupGameGroup *ga = (const SvBackupGameGroup *)a;
    const SvBackupGameGroup *gb = (const SvBackupGameGroup *)b;
    return sv_strcasecmp(ga->game_title, gb->game_title);
}

bool sv_list_backups(const SvConfig *cfg, SvBackupGameGroup **out_groups, size_t *out_count) {
    *out_groups = nullptr;
    *out_count = 0;
    if (!cfg || !cfg->backup_dir[0]) return false;
    sv_ensure_dir(cfg->backup_dir);

    char pat[SV_MAX_PATH];
    sv_path_join(pat, sizeof(pat), cfg->backup_dir, "*");
    wchar_t *wp = sv_utf8_to_wide(pat);
    if (!wp) return false;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(wp, &fd);
    free(wp);
    if (h == INVALID_HANDLE_VALUE) return true;

    size_t gcap = 16, gcnt = 0;
    SvBackupGameGroup *groups = (SvBackupGameGroup *)calloc(gcap, sizeof(SvBackupGameGroup));
    if (!groups) {
        FindClose(h);
        return false;
    }

    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        char gid[SV_MAX_ID], gdir[SV_MAX_PATH];
        sv_wide_to_utf8_buf(fd.cFileName, gid, sizeof(gid));
        sv_path_join(gdir, sizeof(gdir), cfg->backup_dir, gid);

        char vpat[SV_MAX_PATH];
        sv_path_join(vpat, sizeof(vpat), gdir, "*");
        wchar_t *wvp = sv_utf8_to_wide(vpat);
        if (!wvp) continue;
        WIN32_FIND_DATAW vfd;
        HANDLE vh = FindFirstFileW(wvp, &vfd);
        free(wvp);
        if (vh == INVALID_HANDLE_VALUE) continue;

        size_t vcap = 8, vcnt = 0;
        SvBackupVersion *vers = (SvBackupVersion *)calloc(vcap, sizeof(SvBackupVersion));
        if (!vers) {
            FindClose(vh);
            continue;
        }
        do {
            if (wcscmp(vfd.cFileName, L".") == 0 || wcscmp(vfd.cFileName, L"..") == 0) continue;
            if (!(vfd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            char vname[32], vdir[SV_MAX_PATH], info[SV_MAX_PATH];
            sv_wide_to_utf8_buf(vfd.cFileName, vname, sizeof(vname));
            sv_path_join(vdir, sizeof(vdir), gdir, vname);
            sv_path_join(info, sizeof(info), vdir, "backup_info.json");
            if (!sv_file_exists(info)) continue;

            SvBackupVersion ver;
            if (read_backup_info_json(info, gid, vdir, vname, &ver)) {
                if (vcnt == vcap) {
                    vcap *= 2;
                    SvBackupVersion *nv = (SvBackupVersion *)realloc(vers, vcap * sizeof(SvBackupVersion));
                    if (!nv) { free(ver.paths); continue; }
                    vers = nv;
                }
                vers[vcnt++] = ver;
            }
        } while (FindNextFileW(vh, &vfd));
        FindClose(vh);

        if (vcnt == 0) {
            free(vers);
            continue;
        }
        qsort(vers, vcnt, sizeof(SvBackupVersion), cmp_ver_desc);

        if (gcnt == gcap) {
            gcap *= 2;
            SvBackupGameGroup *ng = (SvBackupGameGroup *)realloc(groups, gcap * sizeof(SvBackupGameGroup));
            if (!ng) {
                for (size_t i = 0; i < vcnt; ++i) free(vers[i].paths);
                free(vers);
                continue;
            }
            groups = ng;
        }
        SvBackupGameGroup *g = &groups[gcnt++];
        memset(g, 0, sizeof(*g));
        sv_strlcpy(g->game_id, gid, sizeof(g->game_id));
        sv_strlcpy(g->game_title, vers[0].game_title, sizeof(g->game_title));
        g->versions = vers;
        g->version_count = vcnt;
        for (size_t i = 0; i < vcnt; ++i) g->total_size += vers[i].size_bytes;
    } while (FindNextFileW(h, &fd));
    FindClose(h);

    if (gcnt > 1) qsort(groups, gcnt, sizeof(SvBackupGameGroup), cmp_group_title);
    *out_groups = groups;
    *out_count = gcnt;
    return true;
}

void sv_backup_groups_free(SvBackupGameGroup *groups, size_t count) {
    if (!groups) return;
    for (size_t i = 0; i < count; ++i) {
        for (size_t j = 0; j < groups[i].version_count; ++j) {
            free(groups[i].versions[j].paths);
        }
        free(groups[i].versions);
    }
    free(groups);
}

bool sv_set_backup_pin(SvBackupVersion *ver, bool is_permanent) {
    if (!ver) return false;
    ver->is_permanent = is_permanent;
    return write_backup_info_json(ver->full_path, ver);
}

bool sv_set_backup_note(SvBackupVersion *ver, const char *note) {
    if (!ver) return false;
    sv_strlcpy(ver->note, note ? note : "", sizeof(ver->note));
    return write_backup_info_json(ver->full_path, ver);
}

bool sv_delete_backup_version(const SvBackupVersion *ver) {
    if (!ver || !ver->full_path[0]) return false;
    return sv_remove_tree(ver->full_path);
}

bool sv_restore_check_conflict(const SvConfig *cfg, const SvLauncherInfo *launcher, const SvBackupVersion *ver) {
    (void)cfg;
    if (!ver || ver->path_count == 0 || ver->path_count > 64) return false;
    uint64_t max_src_mt = 0, max_dst_mt = 0;
    for (size_t i = 0; i < ver->path_count; ++i) {
        const SvBackupPathMeta *m = &ver->paths[i];
        char dst[SV_MAX_PATH];
        if (!sv_resolve_restore_path(m->template_str, m->install_folder, launcher, dst, sizeof(dst))) {
            continue;
        }
        if (m->type != SV_PATH_REG) {
            char src[SV_MAX_PATH];
            sv_path_join(src, sizeof(src), ver->full_path, m->folder_name);
            uint64_t smt = 0, dmt = 0;
            sv_walk_stats(src, true, nullptr, &smt, nullptr);
            sv_walk_stats(dst, false, nullptr, &dmt, nullptr);
            if (smt > max_src_mt) max_src_mt = smt;
            if (dmt > max_dst_mt) max_dst_mt = dmt;
        }
    }
    return (max_dst_mt / 60000ULL) > (max_src_mt / 60000ULL);
}

SvStatus sv_restore_game(const SvConfig *cfg, const SvLauncherInfo *launcher,
                         const SvBackupVersion *ver, bool force_overwrite,
                         bool *out_local_newer_conflict,
                         char *err_buf, size_t err_cap) {
    (void)cfg;
    if (out_local_newer_conflict) *out_local_newer_conflict = false;
    if (!ver || ver->path_count == 0) {
        if (err_buf) sv_strlcpy(err_buf, "Backup contains no restorable paths.", err_cap);
        return SV_ERR_INVALID;
    }

    char resolved_dsts[64][SV_MAX_PATH];
    if (ver->path_count > 64) {
        if (err_buf) sv_strlcpy(err_buf, "Too many paths in backup.", err_cap);
        return SV_ERR_INVALID;
    }

    uint64_t max_src_mt = 0, max_dst_mt = 0;
    for (size_t i = 0; i < ver->path_count; ++i) {
        const SvBackupPathMeta *m = &ver->paths[i];
        if (!sv_resolve_restore_path(m->template_str, m->install_folder, launcher,
                                     resolved_dsts[i], sizeof(resolved_dsts[i]))) {
            if (err_buf) snprintf(err_buf, err_cap, "Cannot resolve restore path: %s", m->template_str);
            return SV_ERR_NOT_FOUND;
        }
        if (m->type != SV_PATH_REG) {
            char src[SV_MAX_PATH];
            sv_path_join(src, sizeof(src), ver->full_path, m->folder_name);
            uint64_t smt = 0, dmt = 0;
            sv_walk_stats(src, true, nullptr, &smt, nullptr);
            sv_walk_stats(resolved_dsts[i], false, nullptr, &dmt, nullptr);
            if (smt > max_src_mt) max_src_mt = smt;
            if (dmt > max_dst_mt) max_dst_mt = dmt;
        }
    }

    // Round down to minute comparison like GSM to avoid jitter
    if (!force_overwrite && (max_dst_mt / 60000ULL) > (max_src_mt / 60000ULL)) {
        if (out_local_newer_conflict) *out_local_newer_conflict = true;
        if (err_buf) sv_strlcpy(err_buf, "Local save files are newer than this backup.", err_cap);
        SV_LOG_WARN("还原", "还原阻塞 [%s] 版本=%s: 本地存档较新", ver->game_title[0] ? ver->game_title : ver->game_id, ver->version_id);
        return SV_ERR_CONFLICT;
    }

    for (size_t i = 0; i < ver->path_count; ++i) {
        const SvBackupPathMeta *m = &ver->paths[i];
        char src[SV_MAX_PATH];
        sv_path_join(src, sizeof(src), ver->full_path, m->folder_name);
        if (m->type == SV_PATH_REG) {
            char reg_src[SV_MAX_PATH];
            sv_path_join(reg_src, sizeof(reg_src), src, "registry_backup.reg");
            if (!sv_reg_import_file(reg_src)) {
                if (err_buf) sv_strlcpy(err_buf, "Failed to import registry backup.", err_cap);
                SV_LOG_ERR("还原", "注册表恢复失败 [%s]: %s", ver->game_id, reg_src);
                return SV_ERR_IO;
            }
        } else if (m->type == SV_PATH_DIR) {
            sv_ensure_writable_tree(resolved_dsts[i]);
            if (!sv_copy_tree(src, resolved_dsts[i])) {
                if (err_buf) snprintf(err_buf, err_cap, "Failed to restore folder: %s", resolved_dsts[i]);
                SV_LOG_ERR("还原", "目录恢复失败 [%s]: %s", ver->game_id, resolved_dsts[i]);
                return SV_ERR_IO;
            }
        } else {
            char src_file[SV_MAX_PATH];
            sv_path_join(src_file, sizeof(src_file), src, sv_path_basename(resolved_dsts[i]));
            sv_ensure_writable_tree(resolved_dsts[i]);
            if (!sv_copy_file(src_file, resolved_dsts[i])) {
                if (err_buf) snprintf(err_buf, err_cap, "Failed to restore file: %s", resolved_dsts[i]);
                SV_LOG_ERR("还原", "文件恢复失败 [%s]: %s", ver->game_id, resolved_dsts[i]);
                return SV_ERR_IO;
            }
        }
    }
    SV_LOG_INFO("还原", "还原成功 [%s] 版本=%s", ver->game_title[0] ? ver->game_title : ver->game_id, ver->version_id);
    return SV_OK;
}

static bool zip_add_dir_recursive(mz_zip_archive *zip, const char *disk_dir, const char *zip_prefix) {
    char pat[SV_MAX_PATH];
    sv_path_join(pat, sizeof(pat), disk_dir, "*");
    wchar_t *wp = sv_utf8_to_wide(pat);
    if (!wp) return false;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(wp, &fd);
    free(wp);
    if (h == INVALID_HANDLE_VALUE) return false;
    bool ok = true, empty = true;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        empty = false;
        char *name = sv_wide_to_utf8(fd.cFileName);
        if (!name) { ok = false; break; }
        char disk_child[SV_MAX_PATH], zip_child[SV_MAX_PATH];
        int n = snprintf(zip_child, sizeof(zip_child), "%s/%s", zip_prefix, name);
        if (n < 0 || (size_t)n >= sizeof(zip_child) || strlen(disk_dir) + strlen(name) + 2 > sizeof(disk_child)) {
            free(name);
            ok = false;
            break;
        }
        sv_path_join(disk_child, sizeof(disk_child), disk_dir, name);
        free(name);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            ok = zip_add_dir_recursive(zip, disk_child, zip_child);
        } else {
            char *buf = nullptr;
            size_t len = 0;
            ok = sv_read_entire_file(disk_child, &buf, &len) &&
                 mz_zip_writer_add_mem(zip, zip_child, buf, len, MZ_DEFAULT_COMPRESSION);
            free(buf);
        }
    } while (ok && FindNextFileW(h, &fd));
    if (ok && GetLastError() != ERROR_NO_MORE_FILES) ok = false;
    FindClose(h);
    if (ok && empty) {
        char entry[SV_MAX_PATH];
        int n = snprintf(entry, sizeof(entry), "%s/", zip_prefix);
        ok = n > 0 && (size_t)n < sizeof(entry) && mz_zip_writer_add_mem(zip, entry, nullptr, 0, 0);
    }
    return ok;
}

static bool id_in_selection(const char *id, const char **game_ids, size_t count) {
    if (!game_ids || count == 0) return true;
    for (size_t i = 0; i < count; ++i) {
        if (game_ids[i] && sv_strcasecmp(id, game_ids[i]) == 0) return true;
    }
    return false;
}

SvStatus sv_export_archive(const SvConfig *cfg, const char **game_ids, size_t game_id_count,
                           int max_per_game, bool include_config, bool include_secrets,
                           const char *out_zip_path, char *err_buf, size_t err_cap) {
    if (!cfg || !out_zip_path || !out_zip_path[0]) return SV_ERR_INVALID;

    char parent[SV_MAX_PATH];
    sv_path_dirname(parent, sizeof(parent), out_zip_path);
    if (parent[0]) sv_ensure_dir(parent);

    ZipOutput out;
    if (!open_zip_output(&out, out_zip_path)) {
        if (err_buf) sv_strlcpy(err_buf, "无法创建导出压缩包文件", err_cap);
        SV_LOG_ERR("导出", "创建压缩包失败: %s", out_zip_path);
        return SV_ERR_IO;
    }

    SvBackupGameGroup *groups = nullptr;
    size_t gcount = 0;
    bool ok = sv_list_backups(cfg, &groups, &gcount);

    for (size_t i = 0; ok && i < gcount; ++i) {
        const SvBackupGameGroup *g = &groups[i];
        if (!id_in_selection(g->game_id, game_ids, game_id_count)) continue;
        int non_perm_added = 0;
        for (size_t j = 0; ok && j < g->version_count; ++j) {
            const SvBackupVersion *v = &g->versions[j];
            if (!v->is_permanent) {
                if (max_per_game > 0 && non_perm_added >= max_per_game) continue;
                ++non_perm_added;
            }
            char zprefix[SV_MAX_PATH];
            snprintf(zprefix, sizeof(zprefix), "backups/%s/%s", g->game_id, v->version_id);
            ok = zip_add_dir_recursive(&out.zip, v->full_path, zprefix);
        }
    }
    sv_backup_groups_free(groups, gcount);

    char appdata[SV_MAX_PATH], custom_path[SV_MAX_PATH];
    sv_get_appdata_dir(appdata, sizeof(appdata));
    sv_path_join(custom_path, sizeof(custom_path), appdata, "custom_games.json");
    if (ok && sv_file_exists(custom_path)) {
        char *buf = nullptr;
        size_t len = 0;
        ok = sv_read_entire_file(custom_path, &buf, &len) &&
             mz_zip_writer_add_mem(&out.zip, "custom_games.json", buf, len, MZ_DEFAULT_COMPRESSION);
        free(buf);
    }
    if (ok && include_config) {
        char path[SV_MAX_PATH], *buf = nullptr;
        size_t len = 0;
        sv_path_join(path, sizeof(path), out.stage, "config.json");
        ok = sv_config_export(cfg, path, include_secrets) &&
             sv_read_entire_file(path, &buf, &len) &&
             mz_zip_writer_add_mem(&out.zip, "config.json", buf, len, MZ_DEFAULT_COMPRESSION);
        free(buf);
    }
    ok = finish_zip_output(&out, ok, out_zip_path);
    if (!ok) {
        if (err_buf) sv_strlcpy(err_buf, "写入导出压缩包失败", err_cap);
        SV_LOG_ERR("导出", "写入导出压缩包失败: %s", out_zip_path);
        return SV_ERR_IO;
    }
    SV_LOG_INFO("导出", "导出压缩包完成: %s", out_zip_path);
    return SV_OK;
}

SvStatus sv_export_version_zip(const SvBackupVersion *ver, const char *out_zip_path, char *err_buf, size_t err_cap) {
    if (!ver || !ver->full_path[0] || !out_zip_path || !out_zip_path[0]) {
        if (err_buf) sv_strlcpy(err_buf, "无效的备份版本或输出路径", err_cap);
        return SV_ERR_INVALID;
    }
    char parent[SV_MAX_PATH];
    sv_path_dirname(parent, sizeof(parent), out_zip_path);
    if (parent[0]) sv_ensure_dir(parent);

    ZipOutput out;
    if (!open_zip_output(&out, out_zip_path)) {
        if (err_buf) sv_strlcpy(err_buf, "无法创建版本导出压缩包", err_cap);
        SV_LOG_ERR("导出", "创建版本 ZIP 失败: %s", out_zip_path);
        return SV_ERR_IO;
    }

    char safe_id[SV_MAX_ID];
    sanitize_folder_id(ver->game_id, safe_id, sizeof(safe_id));
    char zprefix[SV_MAX_PATH];
    snprintf(zprefix, sizeof(zprefix), "backups/%s/%s", safe_id, ver->version_id);
    bool added = zip_add_dir_recursive(&out.zip, ver->full_path, zprefix);
    if (!finish_zip_output(&out, added, out_zip_path)) {
        if (err_buf) sv_strlcpy(err_buf, "导出版本压缩包失败", err_cap);
        SV_LOG_ERR("导出", "版本 ZIP 写入失败 [%s]: %s", ver->version_id, out_zip_path);
        return SV_ERR_IO;
    }
    SV_LOG_INFO("导出", "已导出历史版本 ZIP [%s/%s] -> %s",
                ver->game_title[0] ? ver->game_title : ver->game_id, ver->version_id, out_zip_path);
    return SV_OK;
}

SvStatus sv_export_live_game_zip(const SvConfig *cfg, const SvDetectedGame *game, const char *out_zip_path, char *err_buf, size_t err_cap) {
    (void)cfg;
    if (!game || !out_zip_path || !out_zip_path[0] || game->path_count == 0) {
        if (err_buf) sv_strlcpy(err_buf, "当前游戏无可导出的存档路径", err_cap);
        return SV_ERR_INVALID;
    }
    char parent[SV_MAX_PATH];
    sv_path_dirname(parent, sizeof(parent), out_zip_path);
    if (parent[0]) sv_ensure_dir(parent);

    char safe_id[SV_MAX_ID], ver_id[48];
    sanitize_folder_id(game->entry.id, safe_id, sizeof(safe_id));
    sv_format_timestamp_id(sv_now_unix_ms(), ver_id, sizeof(ver_id));

    char appdata[SV_MAX_PATH], stage_root[SV_MAX_PATH], stage_dir[SV_MAX_PATH];
    sv_get_appdata_dir(appdata, sizeof(appdata));
    sv_path_join(stage_root, sizeof(stage_root), appdata, "ExportTemp");
    if (!make_stage(stage_root, stage_dir, sizeof(stage_dir))) {
        if (err_buf) sv_strlcpy(err_buf, "无法创建临时导出目录", err_cap);
        return SV_ERR_IO;
    }

    SvBackupVersion ver = {0};
    sv_strlcpy(ver.game_id, safe_id, sizeof(ver.game_id));
    sv_strlcpy(ver.game_title, game->entry.zh_cn[0] ? game->entry.zh_cn : game->entry.title, sizeof(ver.game_title));
    sv_strlcpy(ver.version_id, ver_id, sizeof(ver.version_id));
    sv_strlcpy(ver.full_path, stage_dir, sizeof(ver.full_path));
    ver.created_ms = sv_now_unix_ms();
    ver.paths = (SvBackupPathMeta *)calloc(game->path_count, sizeof(SvBackupPathMeta));
    if (!ver.paths) {
        sv_remove_tree(stage_dir);
        return SV_ERR_IO;
    }

    bool any_copied = false;
    for (size_t i = 0; i < game->path_count; ++i) {
        const SvResolvedPath *rp = &game->paths[i];
        char pfolder[64], target_dir[SV_MAX_PATH];
        snprintf(pfolder, sizeof(pfolder), "path%zu", i + 1);
        sv_path_join(target_dir, sizeof(target_dir), stage_dir, pfolder);
        sv_ensure_dir(target_dir);

        SvBackupPathMeta *meta = &ver.paths[ver.path_count];
        sv_strlcpy(meta->folder_name, pfolder, sizeof(meta->folder_name));
        sv_strlcpy(meta->template_str, rp->final_template[0] ? rp->final_template : rp->template_str, sizeof(meta->template_str));
        sv_strlcpy(meta->install_folder, game->entry.install_folder, sizeof(meta->install_folder));
        meta->type = rp->type;

        if (rp->type == SV_PATH_REG) {
            char reg_dst[SV_MAX_PATH];
            sv_path_join(reg_dst, sizeof(reg_dst), target_dir, "registry_backup.reg");
            if (sv_reg_export_file(rp->resolved, reg_dst)) { any_copied = true; ++ver.path_count; }
        } else if (rp->type == SV_PATH_DIR) {
            if (sv_copy_tree(rp->resolved, target_dir)) { any_copied = true; ++ver.path_count; }
        } else {
            char dst_file[SV_MAX_PATH];
            sv_path_join(dst_file, sizeof(dst_file), target_dir, sv_path_basename(rp->resolved));
            if (sv_copy_file(rp->resolved, dst_file)) { any_copied = true; ++ver.path_count; }
        }
    }

    if (!any_copied || ver.path_count != game->path_count) {
        free(ver.paths);
        sv_remove_tree(stage_dir);
        if (err_buf) sv_strlcpy(err_buf, "未能收集到可导出的存档文件", err_cap);
        SV_LOG_ERR("导出", "实时存档导出失败 [%s]: 未能复制存档内容", ver.game_title);
        return SV_ERR_IO;
    }

    sv_walk_stats(stage_dir, true, &ver.size_bytes, nullptr, nullptr);
    bool saved = write_backup_info_json(stage_dir, &ver);
    SvStatus status = SV_ERR_IO;
    if (saved) status = sv_export_version_zip(&ver, out_zip_path, err_buf, err_cap);
    else if (err_buf) sv_strlcpy(err_buf, "写入存档还原信息失败", err_cap);
    free(ver.paths);
    sv_remove_tree(stage_dir);
    return status;
}

SvStatus sv_import_archive(SvConfig *cfg, const char *zip_path, bool import_config,
                           int *out_imported_versions, char *err_buf, size_t err_cap) {
    if (out_imported_versions) *out_imported_versions = 0;
    if (!cfg || !zip_path || !sv_file_exists(zip_path)) {
        if (err_buf) sv_strlcpy(err_buf, "Archive file not found.", err_cap);
        return SV_ERR_NOT_FOUND;
    }

    mz_zip_archive zip;
    FILE *zfp = nullptr;
    if (!zip_reader_open_utf8(&zip, zip_path, &zfp)) {
        if (err_buf) sv_strlcpy(err_buf, "压缩包无效或已损坏", err_cap);
        SV_LOG_ERR("导入", "读取压缩包失败: %s", zip_path);
        return SV_ERR_PARSE;
    }

    char appdata[SV_MAX_PATH];
    sv_get_appdata_dir(appdata, sizeof(appdata));
    SvStrList imported_ver_dirs;
    sv_strlist_init(&imported_ver_dirs);
    char single_ver_stage[SV_MAX_PATH] = "";
    bool has_single_ver = false;

    mz_uint num = mz_zip_reader_get_num_files(&zip);
    for (mz_uint i = 0; i < num; ++i) {
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(&zip, i, &st)) continue;
        if (st.m_is_directory) continue;
        if (strstr(st.m_filename, "..") != nullptr) continue; // Path traversal guard

        size_t uncomp_sz = 0;
        void *data = mz_zip_reader_extract_to_heap(&zip, i, &uncomp_sz, 0);
        if (!data) continue;

        if (strcmp(st.m_filename, "custom_games.json") == 0) {
            // Merge custom games without overwriting existing IDs
            char tmp_custom[SV_MAX_PATH];
            sv_path_join(tmp_custom, sizeof(tmp_custom), appdata, "import_custom_tmp.json");
            sv_write_entire_file(tmp_custom, data, uncomp_sz);

            SvGameEntry *imp = nullptr, *cur = nullptr;
            size_t imp_cnt = 0, cur_cnt = 0;
            sv_custom_games_load(tmp_custom, &imp, &imp_cnt);
            sv_custom_games_load(nullptr, &cur, &cur_cnt);
            sv_remove_tree(tmp_custom);

            if (imp_cnt > 0) {
                SvGameEntry *merged = (SvGameEntry *)calloc(cur_cnt + imp_cnt, sizeof(SvGameEntry));
                size_t mcnt = 0;
                if (merged) {
                    for (size_t c = 0; c < cur_cnt; ++c) merged[mcnt++] = cur[c];
                    for (size_t k = 0; k < imp_cnt; ++k) {
                        bool exists = false;
                        for (size_t c = 0; c < cur_cnt; ++c) {
                            if (strcmp(cur[c].id, imp[k].id) == 0) { exists = true; break; }
                        }
                        if (!exists) merged[mcnt++] = imp[k];
                        else sv_game_entry_free(&imp[k]);
                    }
                    sv_custom_games_save(nullptr, merged, mcnt);
                    for (size_t c = 0; c < mcnt; ++c) sv_game_entry_free(&merged[c]);
                    free(merged);
                }
                free(cur);
                free(imp);
            } else {
                sv_game_entries_free(cur, cur_cnt);
                sv_game_entries_free(imp, imp_cnt);
            }
        } else if (strcmp(st.m_filename, "config.json") == 0 && import_config) {
            char tmp_cfg[SV_MAX_PATH];
            sv_path_join(tmp_cfg, sizeof(tmp_cfg), appdata, "import_cfg_tmp.json");
            sv_write_entire_file(tmp_cfg, data, uncomp_sz);
            char keep_backup_dir[SV_MAX_PATH];
            sv_strlcpy(keep_backup_dir, cfg->backup_dir, sizeof(keep_backup_dir));
            sv_config_import(cfg, tmp_cfg);
            if (!sv_dir_exists(cfg->backup_dir)) sv_strlcpy(cfg->backup_dir, keep_backup_dir, sizeof(cfg->backup_dir));
            sv_config_save(cfg, nullptr);
            sv_remove_tree(tmp_cfg);
        } else if (strncmp(st.m_filename, "backups/", 8) == 0) {
            const char *rel = st.m_filename + 8;
            char dst[SV_MAX_PATH];
            sv_path_join(dst, sizeof(dst), cfg->backup_dir, rel);
            if (!sv_file_exists(dst)) {
                sv_write_entire_file(dst, data, uncomp_sz);
                // Track unique game/version folders
                const char *s1 = strchr(rel, '/');
                const char *s2 = s1 ? strchr(s1 + 1, '/') : nullptr;
                if (s2) {
                    char vkey[128];
                    size_t klen = (size_t)(s2 - rel);
                    if (klen < sizeof(vkey)) {
                        memcpy(vkey, rel, klen);
                        vkey[klen] = '\0';
                        sv_strlist_push_unique_ci(&imported_ver_dirs, vkey);
                    }
                }
            }
        } else if (strncmp(st.m_filename, "version/", 8) == 0) {
            const char *rel = st.m_filename + 8;
            if (!single_ver_stage[0]) {
                sv_path_join(single_ver_stage, sizeof(single_ver_stage), appdata, "ImportVerTemp");
                sv_remove_tree(single_ver_stage);
                sv_ensure_dir(single_ver_stage);
            }
            char dst[SV_MAX_PATH];
            sv_path_join(dst, sizeof(dst), single_ver_stage, rel);
            sv_write_entire_file(dst, data, uncomp_sz);
            has_single_ver = true;
        }
        mz_free(data);
    }

    mz_zip_reader_end(&zip);
    if (zfp) fclose(zfp);

    if (has_single_ver && single_ver_stage[0]) {
        char info_p[SV_MAX_PATH], gid[SV_MAX_ID] = "", vid[48] = "";
        sv_path_join(info_p, sizeof(info_p), single_ver_stage, "backup_info.json");
        char *ibuf = nullptr;
        size_t ilen = 0;
        if (sv_read_entire_file(info_p, &ibuf, &ilen)) {
            cJSON *j = cJSON_Parse(ibuf);
            if (j) {
                const cJSON *jg = cJSON_GetObjectItemCaseSensitive(j, "game_id");
                const cJSON *jc = cJSON_GetObjectItemCaseSensitive(j, "created_ms");
                if (cJSON_IsString(jg) && jg->valuestring) sanitize_folder_id(jg->valuestring, gid, sizeof(gid));
                if (cJSON_IsNumber(jc) && jc->valuedouble > 0) sv_format_timestamp_id((int64_t)jc->valuedouble, vid, sizeof(vid));
                cJSON_Delete(j);
            }
            free(ibuf);
        }
        if (gid[0]) {
            if (!vid[0]) sv_format_timestamp_id(sv_now_unix_ms(), vid, sizeof(vid));
            char gdir[SV_MAX_PATH], vdir[SV_MAX_PATH];
            sv_path_join(gdir, sizeof(gdir), cfg->backup_dir, gid);
            sv_path_join(vdir, sizeof(vdir), gdir, vid);
            if (!sv_dir_exists(vdir) && sv_copy_tree(single_ver_stage, vdir)) {
                char vkey[128];
                snprintf(vkey, sizeof(vkey), "%s/%s", gid, vid);
                sv_strlist_push_unique_ci(&imported_ver_dirs, vkey);
            }
        }
        sv_remove_tree(single_ver_stage);
    }

    if (out_imported_versions) *out_imported_versions = (int)imported_ver_dirs.count;
    SV_LOG_INFO("导入", "导入压缩包完成: %s (新增 %zu 个版本)", zip_path, imported_ver_dirs.count);
    sv_strlist_free(&imported_ver_dirs);
    return SV_OK;
}

bool sv_pack_version_zip(const SvBackupVersion *ver, const char *out_zip_path) {
    if (!ver || !out_zip_path) return false;
    mz_zip_archive zip;
    FILE *zfp = nullptr;
    if (!zip_writer_open_utf8(&zip, out_zip_path, &zfp)) return false;
    bool ok = zip_add_dir_recursive(&zip, ver->full_path, "version");
    mz_bool fin = mz_zip_writer_finalize_archive(&zip);
    mz_zip_writer_end(&zip);
    if (zfp) fclose(zfp);
    return ok && fin;
}

static bool valid_cloud_component(const char *part, size_t len) {
    return len && part[len - 1] != '.' && part[len - 1] != ' ' &&
           strcspn(part, "\\/:*?\"<>|") >= len;
}

bool sv_unpack_version_zip(const char *zip_path, const char *backup_dir, const char *game_id, const char *version_id) {
    if (!zip_path || !backup_dir || !game_id || !version_id ||
        !valid_cloud_component(game_id, strlen(game_id)) ||
        !valid_cloud_component(version_id, strlen(version_id))) return false;

    char gdir[SV_MAX_PATH], version[SV_MAX_PATH], stage[SV_MAX_PATH];
    if (strlen(backup_dir) + strlen(game_id) + strlen(version_id) + 3 > sizeof(version)) return false;
    sv_path_join(gdir, sizeof(gdir), backup_dir, game_id);
    sv_path_join(version, sizeof(version), gdir, version_id);
    if (sv_dir_exists(version) || !sv_ensure_dir(gdir)) return false;

    uint8_t rnd[8];
    if (!sv_random_bytes(rnd, sizeof(rnd))) return false;
    char rnd_hex[17];
    sv_bytes_to_hex(rnd, sizeof(rnd), rnd_hex);
    char suffix[72];
    snprintf(suffix, sizeof(suffix), ".incoming-%s", rnd_hex);
    if (strlen(backup_dir) + strlen(suffix) + 2 > sizeof(stage)) return false;
    sv_path_join(stage, sizeof(stage), backup_dir, suffix);

    mz_zip_archive zip;
    FILE *zfp = nullptr;
    if (!zip_reader_open_utf8(&zip, zip_path, &zfp)) return false;
    wchar_t *wstage = sv_utf8_to_wide(stage);
    bool owned = wstage && CreateDirectoryW(wstage, nullptr);
    bool ok = owned, metadata = false;
    for (mz_uint i = 0; ok && i < mz_zip_reader_get_num_files(&zip); ++i) {
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(&zip, i, &st)) { ok = false; break; }
        if (st.m_is_directory) continue;
        const char *rel = st.m_filename;
        if (strncmp(rel, "version/", 8) == 0) rel += 8;
        const char *part = rel;
        for (;;) {
            size_t len = strcspn(part, "/\\");
            if (!valid_cloud_component(part, len)) { ok = false; break; }
            if (!part[len]) break;
            part += len + 1;
        }
        if (!ok || strlen(stage) + strlen(rel) + 2 > SV_MAX_PATH) { ok = false; break; }
        size_t size = 0;
        void *data = mz_zip_reader_extract_to_heap(&zip, i, &size, 0);
        char dst[SV_MAX_PATH];
        sv_path_join(dst, sizeof(dst), stage, rel);
        ok = data && sv_write_entire_file(dst, data, size);
        mz_free(data);
        if (sv_strcasecmp(rel, "backup_info.json") == 0) metadata = true;
    }
    mz_zip_reader_end(&zip);
    fclose(zfp);
    wchar_t *wdest = sv_utf8_to_wide(version);
    // MoveFileW publishes the complete directory once, even across processes.
    ok = ok && metadata && wdest && MoveFileW(wstage, wdest);
    if (owned && !ok) sv_remove_tree(stage);
    free(wstage);
    free(wdest);
    return ok;
}
