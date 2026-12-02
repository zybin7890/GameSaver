#include "sv_cloud.h"
#include "sv_agent_ipc.h"
#include "sv_backup.h"
#include "sv_config.h"
#include "sv_gamedb.h"
#include "sv_http.h"
#include "sv_launcher.h"
#include "sv_log.h"
#include "cJSON.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static volatile LONG s_oauth_gen = 0;

void sv_cloud_cancel_oauth(void) {
    InterlockedIncrement(&s_oauth_gen);
}

static const char BUILTIN_GD_CLIENT_ID[] = "202264815644.apps.googleusercontent.com";
static const char BUILTIN_GD_SECRET_OBS[] = "eX8GpZTVx3vxMWVkuuBdDWmAUE6rGhTwVrvG9GhllYccSdj2-mvHVg";
static const char BUILTIN_GD_REDIRECT[] = "http://127.0.0.1:53682/";

static const char BUILTIN_OD_CLIENT_ID[] = "b15665d9-eda6-4092-8539-0eec376afd59";
static const char BUILTIN_OD_SECRET_OBS[] = "_JUdzh3LnKNqSPcf4Wu5fgMFIQOI8glZu_akYgR8yf6egowNBg-R";
static const char BUILTIN_OD_REDIRECT[] = "http://localhost:53682/";

bool sv_obscure_reveal(const char *obscured, char *out, size_t out_cap) {
    if (!obscured || !obscured[0] || !out || out_cap == 0) return false;
    out[0] = '\0';

    size_t len = strlen(obscured);
    size_t pad = (4 - (len % 4)) % 4;
    char *b64 = (char *)malloc(len + pad + 1);
    if (!b64) return false;
    for (size_t i = 0; i < len; ++i) {
        char c = obscured[i];
        if (c == '-') c = '+';
        else if (c == '_') c = '/';
        b64[i] = c;
    }
    for (size_t i = 0; i < pad; ++i) b64[len + i] = '=';
    b64[len + pad] = '\0';

    uint8_t *raw = nullptr;
    size_t raw_len = 0;
    bool dec_ok = sv_base64_decode(b64, &raw, &raw_len);
    free(b64);
    if (!dec_ok || !raw || raw_len <= 16) {
        free(raw);
        return false;
    }

    size_t ct_len = raw_len - 16;
    if (ct_len >= out_cap) {
        SecureZeroMemory(raw, raw_len);
        free(raw);
        return false;
    }

    static const uint8_t key[32] = {
        0x9c, 0x93, 0x5b, 0x48, 0x73, 0x0a, 0x55, 0x4d,
        0x6b, 0xfd, 0x7c, 0x63, 0xc8, 0x86, 0xa9, 0x2b,
        0xd3, 0x90, 0x19, 0x8e, 0xb8, 0x12, 0x8a, 0xfb,
        0xf4, 0xde, 0x16, 0x2b, 0x8b, 0x95, 0xf6, 0x38
    };

    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_KEY_HANDLE hkey = nullptr;
    uint8_t *kobj = nullptr;
    bool ok = false;

    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0) == 0) {
        DWORD obj_len = 0, res_len = 0;
        if (BCryptSetProperty(alg, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_ECB,
                              sizeof(BCRYPT_CHAIN_MODE_ECB), 0) == 0 &&
            BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, (PUCHAR)&obj_len, sizeof(obj_len), &res_len, 0) == 0 &&
            obj_len > 0) {
            kobj = (uint8_t *)malloc(obj_len);
            if (kobj && BCryptGenerateSymmetricKey(alg, &hkey, kobj, obj_len, (PUCHAR)key, sizeof(key), 0) == 0) {
                uint8_t ctr[16];
                memcpy(ctr, raw, 16);
                ok = true;
                for (size_t off = 0; off < ct_len; off += 16) {
                    uint8_t block[16] = {0};
                    ULONG cb = 0;
                    if (BCryptEncrypt(hkey, ctr, 16, nullptr, nullptr, 0, block, 16, &cb, 0) != 0 || cb != 16) {
                        ok = false;
                        break;
                    }
                    size_t chunk = (ct_len - off) < 16 ? (ct_len - off) : 16;
                    for (size_t i = 0; i < chunk; ++i) {
                        out[off + i] = (char)(raw[16 + off + i] ^ block[i]);
                    }
                    SecureZeroMemory(block, sizeof(block));
                    for (int b = 15; b >= 0; --b) {
                        if (++ctr[b] != 0) break;
                    }
                }
                SecureZeroMemory(ctr, sizeof(ctr));
                if (ok) out[ct_len] = '\0';
                else out[0] = '\0';
                BCryptDestroyKey(hkey);
            }
        }
        BCryptCloseAlgorithmProvider(alg, 0);
    }

    if (kobj) {
        SecureZeroMemory(kobj, 64);
        free(kobj);
    }
    SecureZeroMemory(raw, raw_len);
    free(raw);
    return ok;
}

// ======================================================================
// Local OneDrive / Google Drive Desktop Auto-Detection & Sync Helpers
// ======================================================================
static bool find_onedrive_exe(char *out_exe, size_t cap) {
    if (out_exe && cap > 0) out_exe[0] = '\0';
    char cand[SV_MAX_PATH] = "";
    if (sv_reg_read_str("HKEY_CURRENT_USER\\Software\\Microsoft\\OneDrive", "OneDriveTrigger", cand, sizeof(cand)) &&
        cand[0] && sv_file_exists(cand)) {
        if (out_exe) sv_strlcpy(out_exe, cand, cap);
        return true;
    }
    const char *la = getenv("LOCALAPPDATA");
    if (la && la[0]) {
        sv_path_join(cand, sizeof(cand), la, "Microsoft\\OneDrive\\OneDrive.exe");
        if (sv_file_exists(cand)) {
            if (out_exe) sv_strlcpy(out_exe, cand, cap);
            return true;
        }
    }
    static const char *const pf_cands[] = {
        "C:\\Program Files\\Microsoft OneDrive\\OneDrive.exe",
        "C:\\Program Files (x86)\\Microsoft OneDrive\\OneDrive.exe",
    };
    for (size_t i = 0; i < sizeof(pf_cands) / sizeof(pf_cands[0]); ++i) {
        if (sv_file_exists(pf_cands[i])) {
            if (out_exe) sv_strlcpy(out_exe, pf_cands[i], cap);
            return true;
        }
    }
    return false;
}

static bool find_gdrive_exe(char *out_exe, size_t cap) {
    if (out_exe && cap > 0) out_exe[0] = '\0';
    static const char *const roots[] = {
        "C:\\Program Files\\Google\\Drive File Stream",
        "C:\\Program Files (x86)\\Google\\Drive File Stream",
    };
    for (size_t r = 0; r < sizeof(roots) / sizeof(roots[0]); ++r) {
        if (!sv_dir_exists(roots[r])) continue;
        char pat[SV_MAX_PATH];
        sv_path_join(pat, sizeof(pat), roots[r], "*");
        wchar_t *wp = sv_utf8_to_wide(pat);
        if (!wp) continue;
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(wp, &fd);
        free(wp);
        if (h == INVALID_HANDLE_VALUE) continue;
        bool found = false;
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            char sub[SV_MAX_PATH], sub_dir[SV_MAX_PATH], exe[SV_MAX_PATH];
            sv_wide_to_utf8_buf(fd.cFileName, sub, sizeof(sub));
            sv_path_join(sub_dir, sizeof(sub_dir), roots[r], sub);
            sv_path_join(exe, sizeof(exe), sub_dir, "GoogleDriveFS.exe");
            if (sv_file_exists(exe)) {
                if (out_exe) sv_strlcpy(out_exe, exe, cap);
                found = true;
                break;
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        if (found) return true;
    }
    return false;
}

bool sv_detect_local_onedrive(char *out_dir, size_t dir_cap, char *out_email, size_t email_cap, bool *out_app_installed) {
    if (out_dir && dir_cap > 0) out_dir[0] = '\0';
    if (out_email && email_cap > 0) out_email[0] = '\0';
    if (out_app_installed) *out_app_installed = find_onedrive_exe(nullptr, 0);

    char folder[SV_MAX_PATH] = "";
    char email[128] = "";

    SvStrList accts;
    sv_strlist_init(&accts);
    sv_reg_enum_subkeys("HKEY_CURRENT_USER\\Software\\Microsoft\\OneDrive\\Accounts", &accts);
    for (size_t i = 0; i < accts.count; ++i) {
        char reg_key[SV_MAX_PATH], fcand[SV_MAX_PATH] = "", ecand[128] = "";
        snprintf(reg_key, sizeof(reg_key), "HKEY_CURRENT_USER\\Software\\Microsoft\\OneDrive\\Accounts\\%s", accts.items[i]);
        sv_reg_read_str(reg_key, "UserFolder", fcand, sizeof(fcand));
        sv_reg_read_str(reg_key, "UserEmail", ecand, sizeof(ecand));
        if (ecand[0] && !email[0]) sv_strlcpy(email, ecand, sizeof(email));
        if (fcand[0]) {
            sv_path_normalize_win(fcand);
            if (sv_dir_exists(fcand)) {
                sv_strlcpy(folder, fcand, sizeof(folder));
                if (ecand[0]) sv_strlcpy(email, ecand, sizeof(email));
                break;
            }
        }
    }
    sv_strlist_free(&accts);

    if (!folder[0]) {
        static const char *const envs[] = {"OneDriveConsumer", "OneDriveCommercial", "OneDrive"};
        for (size_t i = 0; i < sizeof(envs) / sizeof(envs[0]); ++i) {
            const char *env = getenv(envs[i]);
            if (env && env[0]) {
                char cand[SV_MAX_PATH];
                sv_strlcpy(cand, env, sizeof(cand));
                sv_path_normalize_win(cand);
                if (sv_dir_exists(cand)) {
                    sv_strlcpy(folder, cand, sizeof(folder));
                    break;
                }
            }
        }
    }
    if (!folder[0]) {
        const char *up = getenv("USERPROFILE");
        if (up && up[0]) {
            char cand[SV_MAX_PATH];
            sv_path_join(cand, sizeof(cand), up, "OneDrive");
            if (sv_dir_exists(cand)) sv_strlcpy(folder, cand, sizeof(folder));
        }
    }
    if (out_email && email_cap > 0 && email[0]) sv_strlcpy(out_email, email, email_cap);
    if (folder[0] && sv_dir_exists(folder)) {
        if (out_dir && dir_cap > 0) sv_strlcpy(out_dir, folder, dir_cap);
        return true;
    }
    return false;
}

bool sv_detect_local_gdrive(char *out_dir, size_t dir_cap, bool *out_app_installed) {
    if (out_dir && dir_cap > 0) out_dir[0] = '\0';
    if (out_app_installed) {
        *out_app_installed = sv_reg_key_exists("HKEY_CURRENT_USER\\Software\\Google\\DriveFS") || find_gdrive_exe(nullptr, 0);
    }
    // Check mounted Google DriveFS drive letters D:..Z: for "My Drive" / "我的云端硬盘"
    DWORD drives = GetLogicalDrives();
    static const char *const subnames[] = {"My Drive", "我的云端硬盘", "Meine Ablage", "Mon Drive"};
    for (int d = 3; d < 26; ++d) {
        if (!(drives & (1u << d))) continue;
        char root[8];
        snprintf(root, sizeof(root), "%c:\\", 'A' + d);
        for (size_t s = 0; s < sizeof(subnames) / sizeof(subnames[0]); ++s) {
            char cand[SV_MAX_PATH];
            sv_path_join(cand, sizeof(cand), root, subnames[s]);
            if (sv_dir_exists(cand)) {
                if (out_dir && dir_cap > 0) sv_strlcpy(out_dir, cand, dir_cap);
                return true;
            }
        }
    }
    const char *up = getenv("USERPROFILE");
    if (up && up[0]) {
        char cand[SV_MAX_PATH];
        sv_path_join(cand, sizeof(cand), up, "Google Drive");
        if (sv_dir_exists(cand)) {
            if (out_dir && dir_cap > 0) sv_strlcpy(out_dir, cand, dir_cap);
            return true;
        }
    }
    return false;
}

static void normalize_remote_folder(const SvOAuthCloudConfig *cfg, char *out, size_t cap) {
    if (!out || cap == 0) return;
    const char *raw = (cfg && cfg->remote_folder[0]) ? cfg->remote_folder : "game_saver";
    while (*raw == '/' || *raw == '\\' || *raw == ' ') ++raw;
    sv_strlcpy(out, raw, cap);
    size_t len = strlen(out);
    while (len > 0 && (out[len - 1] == '/' || out[len - 1] == '\\' || out[len - 1] == ' ')) {
        out[--len] = '\0';
    }
    for (size_t i = 0; i < len; ++i) {
        if (out[i] == '\\') out[i] = '/';
    }
    if (!out[0]) sv_strlcpy(out, "game_saver", cap);
}

static bool has_archive_ext(const char *name) {
    if (!name) return false;
    size_t nl = strlen(name);
    if (nl <= 4) return false;
    const char *ext = name + nl - 4;
    return sv_strcasecmp(ext, ".zip") == 0 || sv_strcasecmp(ext, ".svb") == 0;
}

static void local_cloud_root(const SvOAuthCloudConfig *cfg, char *out, size_t cap) {
    char rf[256], selected[SV_MAX_PATH];
    normalize_remote_folder(cfg, rf, sizeof(rf));
    sv_path_normalize_win(rf);
    sv_strlcpy(selected, cfg->local_sync_dir, sizeof(selected));
    sv_path_normalize_win(selected);
    sv_path_join(out, cap, selected, rf);

    // The picker accepts both the sync provider's root and the backup folder itself.
    size_t n = strlen(selected), m = strlen(rf);
    bool same_folder = n >= m && (n == m || selected[n - m - 1] == '\\') &&
                       sv_strcasecmp(selected + n - m, rf) == 0;
    const char *leaf = sv_path_basename(selected);
    bool selected_legacy_root = sv_strcasecmp(rf, "game_saver") == 0 &&
        (sv_strcasecmp(leaf, "GameSaver") == 0 || sv_strcasecmp(leaf, "SaveVault") == 0);
    if ((same_folder || selected_legacy_root) && !sv_dir_exists(out)) {
        // Older installations may already have backed up inside the nested path.
        // Keep addressing it when it exists so those versions remain available.
        sv_strlcpy(out, selected, cap);
    }
}

static void local_cloud_list_subdirs(const char *root_dir, SvStrList *out_names) {
    sv_strlist_init(out_names);
    if (!sv_dir_exists(root_dir)) return;
    char pat[SV_MAX_PATH];
    sv_path_join(pat, sizeof(pat), root_dir, "*");
    wchar_t *wp = sv_utf8_to_wide(pat);
    if (!wp) return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(wp, &fd);
    free(wp);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        char name[SV_MAX_NAME];
        sv_wide_to_utf8_buf(fd.cFileName, name, sizeof(name));
        sv_strlist_push_unique_ci(out_names, name);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static SvStatus local_cloud_list_files(const SvOAuthCloudConfig *cfg, const char *rel_dir, SvStrList *out_names) {
    sv_strlist_init(out_names);
    char root[SV_MAX_PATH], dir[SV_MAX_PATH], pat[SV_MAX_PATH];
    local_cloud_root(cfg, root, sizeof(root));
    sv_path_join(dir, sizeof(dir), root, rel_dir);
    if (!sv_dir_exists(dir)) return SV_OK;
    sv_path_join(pat, sizeof(pat), dir, "*");
    wchar_t *wp = sv_utf8_to_wide(pat);
    if (!wp) return SV_OK;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(wp, &fd);
    free(wp);
    if (h == INVALID_HANDLE_VALUE) return SV_OK;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        char name[SV_MAX_NAME];
        sv_wide_to_utf8_buf(fd.cFileName, name, sizeof(name));
        if (has_archive_ext(name)) sv_strlist_push_unique_ci(out_names, name);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return SV_OK;
}

static SvStatus local_cloud_upload_file(const SvOAuthCloudConfig *cfg, const char *rel_path, const char *local_file, char *err_buf, size_t err_cap) {
    char root[SV_MAX_PATH], dst[SV_MAX_PATH];
    local_cloud_root(cfg, root, sizeof(root));
    sv_path_join(dst, sizeof(dst), root, rel_path);
    char parent[SV_MAX_PATH];
    sv_path_dirname(parent, sizeof(parent), dst);
    wchar_t *ws = sv_utf8_to_wide(local_file), *wd = sv_utf8_to_wide(dst);
    bool copied = ws && wd && sv_ensure_dir(parent) && CopyFileW(ws, wd, TRUE);
    DWORD reason = GetLastError();
    free(ws);
    free(wd);
    if (!copied) {
        if (reason == ERROR_FILE_EXISTS || reason == ERROR_ALREADY_EXISTS) return SV_ERR_CONFLICT;
        if (err_buf) sv_strlcpy(err_buf, "复制到本机云盘同步目录失败", err_cap);
        return SV_ERR_IO;
    }
    return SV_OK;
}

static SvStatus local_cloud_download_file(const SvOAuthCloudConfig *cfg, const char *rel_path, const char *local_file, char *err_buf, size_t err_cap) {
    char root[SV_MAX_PATH], src[SV_MAX_PATH];
    local_cloud_root(cfg, root, sizeof(root));
    sv_path_join(src, sizeof(src), root, rel_path);
    if (!sv_copy_file(src, local_file)) {
        if (err_buf) sv_strlcpy(err_buf, "从本机云盘同步目录读取失败", err_cap);
        return SV_ERR_IO;
    }
    return SV_OK;
}

static SvStatus local_cloud_delete_file(const SvOAuthCloudConfig *cfg, const char *rel_path, char *err_buf, size_t err_cap) {
    char root[SV_MAX_PATH], dst[SV_MAX_PATH];
    local_cloud_root(cfg, root, sizeof(root));
    sv_path_join(dst, sizeof(dst), root, rel_path);
    wchar_t *wd = sv_utf8_to_wide(dst);
    if (!wd) return SV_ERR_IO;
    BOOL ok = DeleteFileW(wd);
    DWORD err = GetLastError();
    free(wd);
    if (!ok && err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND) {
        if (err_buf) sv_strlcpy(err_buf, "删除本机云盘同步目录旧备份失败", err_cap);
        return SV_ERR_IO;
    }
    return SV_OK;
}

// ======================================================================
// Shared URL / Auth / OAuth2 Loopback helpers
// ======================================================================
static void join_url(const char *base, const char *rel, char *out, size_t cap) {
    char b[1024];
    sv_strlcpy(b, base ? base : "", sizeof(b));
    size_t bl = strlen(b);
    while (bl > 0 && b[bl - 1] == '/') b[--bl] = '\0';
    if (!rel || !rel[0]) {
        sv_strlcpy(out, b, cap);
        return;
    }
    while (*rel == '/') ++rel;
    snprintf(out, cap, "%s/%s", b, rel);
}

static void url_decode_inplace(char *s) {
    char *r = s, *w = s;
    while (*r) {
        if (r[0] == '%' && isxdigit((unsigned char)r[1]) && isxdigit((unsigned char)r[2])) {
            char hex[3] = {r[1], r[2], '\0'};
            *w++ = (char)strtol(hex, nullptr, 16);
            r += 3;
        } else if (*r == '+') {
            *w++ = ' ';
            ++r;
        } else {
            *w++ = *r++;
        }
    }
    *w = '\0';
}

static bool build_basic_auth(const char *user, const char *pass, char *out_hdr, size_t cap) {
    char raw[512];
    snprintf(raw, sizeof(raw), "%s:%s", user ? user : "", pass ? pass : "");
    char *b64 = sv_base64_encode((const uint8_t *)raw, strlen(raw), false);
    if (!b64) return false;
    snprintf(out_hdr, cap, "Basic %s", b64);
    free(b64);
    return true;
}

static void extract_oauth_error(const char *body, int status_code, char *err_buf, size_t err_cap) {
    if (!err_buf || err_cap == 0) return;
    if (body) {
        cJSON *j = cJSON_Parse(body);
        if (j) {
            const cJSON *ed = cJSON_GetObjectItemCaseSensitive(j, "error_description");
            const cJSON *er = cJSON_GetObjectItemCaseSensitive(j, "error");
            if (cJSON_IsString(ed) && ed->valuestring && ed->valuestring[0]) {
                snprintf(err_buf, err_cap, "授权失败 (HTTP %d): %.160s", status_code, ed->valuestring);
                cJSON_Delete(j);
                return;
            }
            if (cJSON_IsString(er) && er->valuestring && er->valuestring[0]) {
                snprintf(err_buf, err_cap, "授权失败 (HTTP %d): %.160s", status_code, er->valuestring);
                cJSON_Delete(j);
                return;
            }
            cJSON_Delete(j);
        }
    }
    snprintf(err_buf, err_cap, "Token 交换失败 (HTTP %d)", status_code);
}

static bool extract_query_param(const char *req, const char *key, char *out, size_t cap) {
    if (!req || !key || !out || cap == 0) return false;
    out[0] = '\0';
    // Restrict search to the request line (first line)
    const char *eol = strpbrk(req, "\r\n");
    size_t line_len = eol ? (size_t)(eol - req) : strlen(req);
    size_t klen = strlen(key);
    for (size_t i = 0; i + klen + 1 < line_len; ++i) {
        if ((i == 0 || req[i - 1] == '?' || req[i - 1] == '&') &&
            strncmp(req + i, key, klen) == 0 && req[i + klen] == '=') {
            const char *val = req + i + klen + 1;
            size_t w = 0;
            while (*val && *val != '&' && *val != ' ' && *val != '\r' && *val != '\n' && w + 1 < cap) {
                out[w++] = *val++;
            }
            out[w] = '\0';
            url_decode_inplace(out);
            return true;
        }
    }
    return false;
}

static bool oauth_pkce_browser_flow(const char *auth_endpoint, const char *token_endpoint,
                                    const char *client_id, const char *client_secret,
                                    const char *scope, const char *extra_params,
                                    int preferred_port, const char *fixed_redirect_uri,
                                    char *out_access, size_t access_cap,
                                    char *out_refresh, size_t refresh_cap,
                                    uint64_t *out_expires_at,
                                    char *err_buf, size_t err_cap) {
    if (!client_id || !client_id[0]) {
        if (err_buf) sv_strlcpy(err_buf, "Client ID is required.", err_cap);
        return false;
    }

    LONG my_gen = InterlockedIncrement(&s_oauth_gen);

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        if (err_buf) sv_strlcpy(err_buf, "WSAStartup failed.", err_cap);
        return false;
    }

    SOCKET srv4 = INVALID_SOCKET;
    SOCKET srv6 = INVALID_SOCKET;
    int port = preferred_port;
    bool bound4 = false;

    for (int attempt = 0; attempt < (preferred_port > 0 ? 8 : 1); ++attempt) {
        srv4 = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (srv4 == INVALID_SOCKET) break;
        BOOL reuse = TRUE;
        setsockopt(srv4, SOL_SOCKET, SO_REUSEADDR, (const char *)&reuse, sizeof(reuse));
        struct sockaddr_in addr4 = {0};
        addr4.sin_family = AF_INET;
        addr4.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr4.sin_port = htons((u_short)(preferred_port > 0 ? preferred_port : 0));
        if (bind(srv4, (struct sockaddr *)&addr4, sizeof(addr4)) == 0 && listen(srv4, 4) == 0) {
            int alen = sizeof(addr4);
            getsockname(srv4, (struct sockaddr *)&addr4, &alen);
            port = ntohs(addr4.sin_port);
            bound4 = true;
            break;
        }
        closesocket(srv4);
        srv4 = INVALID_SOCKET;
        if (preferred_port > 0) Sleep(100);
    }

    if (preferred_port > 0) {
        srv6 = socket(AF_INET6, SOCK_STREAM, IPPROTO_TCP);
        if (srv6 != INVALID_SOCKET) {
            int v6only = 1;
            BOOL reuse = TRUE;
            setsockopt(srv6, IPPROTO_IPV6, IPV6_V6ONLY, (const char *)&v6only, sizeof(v6only));
            setsockopt(srv6, SOL_SOCKET, SO_REUSEADDR, (const char *)&reuse, sizeof(reuse));
            struct sockaddr_in6 addr6 = {0};
            addr6.sin6_family = AF_INET6;
            addr6.sin6_addr = in6addr_loopback;
            addr6.sin6_port = htons((u_short)port);
            if (bind(srv6, (struct sockaddr *)&addr6, sizeof(addr6)) != 0 || listen(srv6, 4) != 0) {
                closesocket(srv6);
                srv6 = INVALID_SOCKET;
            }
        }
    }

    if (!bound4 && srv6 == INVALID_SOCKET) {
        WSACleanup();
        if (err_buf) {
            if (preferred_port > 0) snprintf(err_buf, err_cap, "本地回调端口 %d 被占用，请关闭占用程序后重试。", preferred_port);
            else sv_strlcpy(err_buf, "Failed to bind loopback callback server.", err_cap);
        }
        return false;
    }

    uint8_t rand_bytes[32];
    sv_random_bytes(rand_bytes, sizeof(rand_bytes));
    char *verifier = sv_base64_encode(rand_bytes, sizeof(rand_bytes), true);
    uint8_t chal_hash[32];
    sv_sha256_bytes(verifier, strlen(verifier), chal_hash);
    char *challenge = sv_base64_encode(chal_hash, 32, true);

    char redir[256], enc_redir[512], enc_cid[256], enc_scope[512];
    if (fixed_redirect_uri && fixed_redirect_uri[0]) {
        sv_strlcpy(redir, fixed_redirect_uri, sizeof(redir));
    } else {
        snprintf(redir, sizeof(redir), "http://127.0.0.1:%d/callback", port);
    }
    sv_url_encode(redir, enc_redir, sizeof(enc_redir));
    sv_url_encode(client_id, enc_cid, sizeof(enc_cid));
    sv_url_encode(scope, enc_scope, sizeof(enc_scope));

    char auth_url[2048];
    snprintf(auth_url, sizeof(auth_url),
             "%s?client_id=%s&response_type=code&redirect_uri=%s&scope=%s"
             "&code_challenge=%s&code_challenge_method=S256%s",
             auth_endpoint, enc_cid, enc_redir, enc_scope, challenge, extra_params ? extra_params : "");

    bool launched = false;
    wchar_t *wurl = sv_utf8_to_wide(auth_url);
    if (wurl) {
        HINSTANCE sh = ShellExecuteW(nullptr, L"open", wurl, nullptr, nullptr, SW_SHOWNORMAL);
        launched = ((INT_PTR)sh > 32);
        free(wurl);
    }

    if (!launched) {
        if (srv4 != INVALID_SOCKET) closesocket(srv4);
        if (srv6 != INVALID_SOCKET) closesocket(srv6);
        WSACleanup();
        free(verifier);
        free(challenge);
        if (err_buf) sv_strlcpy(err_buf, "无法拉起默认浏览器进行登录授权，请检查系统默认浏览器设置。", err_cap);
        return false;
    }

    char auth_code[1024] = "";
    char auth_err[256] = "";
    bool superseded = false;
    ULONGLONG start_ms = GetTickCount64();

    while (GetTickCount64() - start_ms < 150000ULL) {
        if (InterlockedCompareExchange(&s_oauth_gen, 0, 0) != my_gen) {
            superseded = true;
            break;
        }
        fd_set fds;
        FD_ZERO(&fds);
        if (srv4 != INVALID_SOCKET) FD_SET(srv4, &fds);
        if (srv6 != INVALID_SOCKET) FD_SET(srv6, &fds);
        struct timeval tv = { .tv_sec = 0, .tv_usec = 250000 };
        int sel = select(0, &fds, nullptr, nullptr, &tv);
        if (sel <= 0) continue;

        SOCKET ready[2] = { INVALID_SOCKET, INVALID_SOCKET };
        int rcnt = 0;
        if (srv4 != INVALID_SOCKET && FD_ISSET(srv4, &fds)) ready[rcnt++] = srv4;
        if (srv6 != INVALID_SOCKET && FD_ISSET(srv6, &fds)) ready[rcnt++] = srv6;

        bool got_result = false;
        for (int ri = 0; ri < rcnt && !got_result; ++ri) {
            SOCKET cli = accept(ready[ri], nullptr, nullptr);
            if (cli == INVALID_SOCKET) continue;
            struct timeval rtv = { .tv_sec = 2, .tv_usec = 0 };
            setsockopt(cli, SOL_SOCKET, SO_RCVTIMEO, (const char *)&rtv, sizeof(rtv));

            char req[4096] = {0};
            int r = recv(cli, req, sizeof(req) - 1, 0);
            if (r > 0) {
                if (extract_query_param(req, "code", auth_code, sizeof(auth_code)) && auth_code[0]) {
                    const char *html =
                        "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\n\r\n"
                        "<!DOCTYPE html><html><meta charset='utf-8'><body style='font-family:Segoe UI,Microsoft YaHei UI,sans-serif;text-align:center;padding:56px;background:#111318;color:#f3f4f6;'>"
                        "<h2 style='color:#60cdff;'>Game Saver 授权成功</h2><p>您可以关闭此浏览器标签页并返回 Game Saver。</p>"
                        "</body></html>";
                    send(cli, html, (int)strlen(html), 0);
                    got_result = true;
                } else if (extract_query_param(req, "error", auth_err, sizeof(auth_err))) {
                    const char *html =
                        "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\n\r\n"
                        "<!DOCTYPE html><html><meta charset='utf-8'><body style='font-family:Segoe UI,Microsoft YaHei UI,sans-serif;text-align:center;padding:56px;background:#111318;color:#f3f4f6;'>"
                        "<h2 style='color:#f87171;'>授权已取消</h2><p>您可在 Game Saver 中重新发起浏览器登录。</p>"
                        "</body></html>";
                    send(cli, html, (int)strlen(html), 0);
                    got_result = true;
                } else {
                    // Ignore /favicon.ico or browser speculative connections without dropping the wait loop
                    const char *nocontent = "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n";
                    send(cli, nocontent, (int)strlen(nocontent), 0);
                }
            }
            closesocket(cli);
        }
        if (got_result) break;
    }

    if (srv4 != INVALID_SOCKET) closesocket(srv4);
    if (srv6 != INVALID_SOCKET) closesocket(srv6);
    WSACleanup();

    if (!auth_code[0]) {
        free(verifier);
        free(challenge);
        if (err_buf) {
            if (auth_err[0]) snprintf(err_buf, err_cap, "浏览器授权未完成 (%s)", auth_err);
            else if (superseded) sv_strlcpy(err_buf, "已切换为新的浏览器登录请求。", err_cap);
            else sv_strlcpy(err_buf, "浏览器登录超时或已取消，可重新点击一键登录。", err_cap);
        }
        return false;
    }

    char enc_code[1024], enc_ver[256], enc_sec[560] = "";
    sv_url_encode(auth_code, enc_code, sizeof(enc_code));
    sv_url_encode(verifier, enc_ver, sizeof(enc_ver));
    if (client_secret && client_secret[0]) {
        char tmp_sec[512];
        sv_url_encode(client_secret, tmp_sec, sizeof(tmp_sec));
        snprintf(enc_sec, sizeof(enc_sec), "&client_secret=%s", tmp_sec);
    }

    char post_body[2560];
    snprintf(post_body, sizeof(post_body),
             "grant_type=authorization_code&client_id=%s%s&code=%s&redirect_uri=%s&code_verifier=%s",
             enc_cid, enc_sec, enc_code, enc_redir, enc_ver);

    free(verifier);
    free(challenge);

    SvHttpHeader hdrs[1] = {{"Content-Type", "application/x-www-form-urlencoded"}};
    SvHttpResponse resp;
    if (!sv_http_request("POST", token_endpoint, hdrs, 1, post_body, strlen(post_body), &resp)) {
        if (err_buf) sv_strlcpy(err_buf, resp.error_msg, err_cap);
        sv_http_response_free(&resp);
        return false;
    }

    bool ok = false;
    cJSON *json = resp.body ? cJSON_Parse(resp.body) : nullptr;
    if (resp.status_code >= 200 && resp.status_code < 300 && json) {
        const cJSON *at = cJSON_GetObjectItemCaseSensitive(json, "access_token");
        const cJSON *rt = cJSON_GetObjectItemCaseSensitive(json, "refresh_token");
        const cJSON *ex = cJSON_GetObjectItemCaseSensitive(json, "expires_in");
        if (cJSON_IsString(at) && at->valuestring) {
            sv_strlcpy(out_access, at->valuestring, access_cap);
            if (cJSON_IsString(rt) && rt->valuestring) sv_strlcpy(out_refresh, rt->valuestring, refresh_cap);
            uint64_t ttl = cJSON_IsNumber(ex) ? (uint64_t)ex->valuedouble : 3600ULL;
            if (out_expires_at) *out_expires_at = sv_now_unix_sec() + ttl;
            ok = true;
        }
    }
    if (!ok) {
        extract_oauth_error(resp.body, resp.status_code, err_buf, err_cap);
    }
    if (json) cJSON_Delete(json);
    sv_http_response_free(&resp);
    return ok;
}

static bool oauth_refresh_impl(const char *token_endpoint, SvOAuthCloudConfig *cfg,
                               const char *effective_cid, const char *effective_secret,
                               bool send_secret, char *err_buf, size_t err_cap) {
    if (!cfg || !effective_cid || !effective_cid[0] || !cfg->refresh_token[0]) {
        if (err_buf) sv_strlcpy(err_buf, "缺少 Refresh Token，请重新浏览器登录授权。", err_cap);
        return false;
    }
    char enc_cid[256], enc_rt[1024], enc_sec[560] = "";
    sv_url_encode(effective_cid, enc_cid, sizeof(enc_cid));
    sv_url_encode(cfg->refresh_token, enc_rt, sizeof(enc_rt));
    if (send_secret && effective_secret && effective_secret[0]) {
        char ts[512];
        sv_url_encode(effective_secret, ts, sizeof(ts));
        snprintf(enc_sec, sizeof(enc_sec), "&client_secret=%s", ts);
    }
    char body[2048];
    snprintf(body, sizeof(body), "grant_type=refresh_token&client_id=%s%s&refresh_token=%s",
             enc_cid, enc_sec, enc_rt);

    SvHttpHeader hdrs[1] = {{"Content-Type", "application/x-www-form-urlencoded"}};
    SvHttpResponse resp;
    if (!sv_http_request("POST", token_endpoint, hdrs, 1, body, strlen(body), &resp)) {
        if (err_buf) sv_strlcpy(err_buf, resp.error_msg, err_cap);
        sv_http_response_free(&resp);
        return false;
    }

    bool ok = false;
    cJSON *json = resp.body ? cJSON_Parse(resp.body) : nullptr;
    if (resp.status_code >= 200 && resp.status_code < 300 && json) {
        const cJSON *at = cJSON_GetObjectItemCaseSensitive(json, "access_token");
        const cJSON *rt = cJSON_GetObjectItemCaseSensitive(json, "refresh_token");
        const cJSON *ex = cJSON_GetObjectItemCaseSensitive(json, "expires_in");
        if (cJSON_IsString(at) && at->valuestring) {
            sv_strlcpy(cfg->access_token, at->valuestring, sizeof(cfg->access_token));
            if (cJSON_IsString(rt) && rt->valuestring) sv_strlcpy(cfg->refresh_token, rt->valuestring, sizeof(cfg->refresh_token));
            uint64_t ttl = cJSON_IsNumber(ex) ? (uint64_t)ex->valuedouble : 3600ULL;
            cfg->expires_at_unix = sv_now_unix_sec() + ttl;
            ok = true;
        }
    }
    if (!ok) extract_oauth_error(resp.body, resp.status_code, err_buf, err_cap);
    if (json) cJSON_Delete(json);
    sv_http_response_free(&resp);
    return ok;
}

// ======================================================================
// WebDAV implementation
// ======================================================================
static SvStatus webdav_mkcol(const SvWebDavConfig *wd, const char *rel_dir) {
    char auth[512], url[1024];
    if (!build_basic_auth(wd->username, wd->password, auth, sizeof(auth))) return SV_ERR_INVALID;
    join_url(wd->url, rel_dir, url, sizeof(url));
    SvHttpHeader hdrs[1] = {{"Authorization", auth}};
    SvHttpResponse resp;
    if (!sv_http_request("MKCOL", url, hdrs, 1, nullptr, 0, &resp)) {
        sv_http_response_free(&resp);
        return SV_ERR_NET;
    }
    int sc = resp.status_code;
    sv_http_response_free(&resp);
    // 201 Created, 405 Method Not Allowed (already exists), 301/200 OK
    if (sc == 201 || sc == 405 || sc == 200 || sc == 301 || sc == 204) return SV_OK;
    if (sc == 401 || sc == 403) return SV_ERR_AUTH;
    return SV_ERR_NET;
}

static void webdav_ensure_path(const SvWebDavConfig *wd, const char *rel_dir) {
    webdav_mkcol(wd, "");
    if (!rel_dir || !rel_dir[0]) return;
    char tmp[512];
    sv_strlcpy(tmp, rel_dir, sizeof(tmp));
    for (char *p = tmp; *p; ++p) {
        if (*p == '\\') *p = '/';
        if (*p == '/' && p != tmp) {
            *p = '\0';
            webdav_mkcol(wd, tmp);
            *p = '/';
        }
    }
    webdav_mkcol(wd, tmp);
}

SvStatus sv_webdav_test(const SvWebDavConfig *wd, char *msg_buf, size_t msg_cap) {
    if (!wd || !wd->url[0]) {
        if (msg_buf) sv_strlcpy(msg_buf, "WebDAV URL 为空", msg_cap);
        return SV_ERR_INVALID;
    }
    char auth[512];
    if (!build_basic_auth(wd->username, wd->password, auth, sizeof(auth))) return SV_ERR_INVALID;
    SvHttpHeader hdrs[2] = {{"Authorization", auth}, {"Depth", "0"}};
    SvHttpResponse resp;
    if (!sv_http_request("PROPFIND", wd->url, hdrs, 2, nullptr, 0, &resp)) {
        if (msg_buf) sv_strlcpy(msg_buf, resp.error_msg, msg_cap);
        sv_http_response_free(&resp);
        return SV_ERR_NET;
    }
    int sc = resp.status_code;
    sv_http_response_free(&resp);
    if (sc == 404) {
        if (webdav_mkcol(wd, "") == SV_OK) {
            if (msg_buf) sv_strlcpy(msg_buf, "连接成功（已自动创建远程目录）", msg_cap);
            SV_LOG_INFO("云同步", "WebDAV 测试成功并自动创建远程目录: %s", wd->url);
            return SV_OK;
        }
    }
    if (sc == 200 || sc == 207 || sc == 204) {
        if (msg_buf) snprintf(msg_buf, msg_cap, "WebDAV 连接正常 (HTTP %d)", sc);
        SV_LOG_INFO("云同步", "WebDAV 连接测试成功 (HTTP %d): %s", sc, wd->url);
        return SV_OK;
    }
    if (msg_buf) snprintf(msg_buf, msg_cap, "WebDAV 响应异常 (HTTP %d)", sc);
    SV_LOG_ERR("云同步", "WebDAV 连接测试失败 (HTTP %d): %s", sc, wd->url);
    return (sc == 401 || sc == 403) ? SV_ERR_AUTH : SV_ERR_NET;
}

SvStatus sv_webdav_list_files(const SvWebDavConfig *wd, const char *rel_dir, SvStrList *out_names, char *err_buf, size_t err_cap) {
    sv_strlist_init(out_names);
    char auth[512], url[1024];
    if (!build_basic_auth(wd->username, wd->password, auth, sizeof(auth))) return SV_ERR_INVALID;
    join_url(wd->url, rel_dir, url, sizeof(url));

    SvHttpHeader hdrs[3] = {
        {"Authorization", auth},
        {"Depth", "1"},
        {"Content-Type", "application/xml; charset=utf-8"}
    };
    const char *prop_xml = "<?xml version=\"1.0\" encoding=\"utf-8\"?><D:propfind xmlns:D=\"DAV:\"><D:prop><D:resourcetype/></D:prop></D:propfind>";
    SvHttpResponse resp;
    if (!sv_http_request("PROPFIND", url, hdrs, 3, prop_xml, strlen(prop_xml), &resp)) {
        if (err_buf) sv_strlcpy(err_buf, resp.error_msg, err_cap);
        sv_http_response_free(&resp);
        return SV_ERR_NET;
    }
    int sc = resp.status_code;
    if (sc == 404) {
        sv_http_response_free(&resp);
        return SV_OK; // Empty remote dir
    }
    if (sc != 200 && sc != 207) {
        if (err_buf) snprintf(err_buf, err_cap, "PROPFIND HTTP %d", sc);
        sv_http_response_free(&resp);
        return (sc == 401 || sc == 403) ? SV_ERR_AUTH : SV_ERR_NET;
    }

    if (resp.body) {
        // Parse <href>...</href> or <D:href>...</D:href> or <d:href>...</d:href>
        const char *p = resp.body;
        while (*p) {
            const char *open = sv_strcasestr(p, "href>");
            if (!open) break;
            // Verify preceding '<'
            const char *lt = open;
            while (lt > p && *lt != '<') --lt;
            const char *val_start = open + 5;
            const char *close = sv_strcasestr(val_start, "</");
            if (!close) break;
            if (*lt == '<') {
                size_t len = (size_t)(close - val_start);
                if (len > 0 && len < 1024) {
                    char href[1024];
                    memcpy(href, val_start, len);
                    href[len] = '\0';
                    while (len > 0 && href[len - 1] == '/') href[--len] = '\0';
                    url_decode_inplace(href);
                    const char *bn = sv_path_basename(href);
                    if (has_archive_ext(bn)) {
                        sv_strlist_push_unique_ci(out_names, bn);
                    }
                }
            }
            p = close + 2;
        }
    }
    sv_http_response_free(&resp);
    return SV_OK;
}

SvStatus sv_webdav_upload_file(const SvWebDavConfig *wd, const char *rel_path, const char *local_file, char *err_buf, size_t err_cap) {
    char auth[512], url[1024];
    if (!build_basic_auth(wd->username, wd->password, auth, sizeof(auth))) return SV_ERR_INVALID;
    char dir_part[512];
    sv_strlcpy(dir_part, rel_path, sizeof(dir_part));
    char *slash = strrchr(dir_part, '/');
    if (slash) {
        *slash = '\0';
        webdav_ensure_path(wd, dir_part);
    }
    join_url(wd->url, rel_path, url, sizeof(url));

    char *data = nullptr;
    size_t len = 0;
    if (!sv_read_entire_file(local_file, &data, &len)) {
        if (err_buf) sv_strlcpy(err_buf, "Failed to read local file.", err_cap);
        return SV_ERR_IO;
    }

    SvHttpHeader hdrs[3] = {
        {"Authorization", auth},
        {"Content-Type", "application/octet-stream"},
        {"If-None-Match", "*"}
    };
    SvHttpResponse resp;
    bool ok = sv_http_request("PUT", url, hdrs, 3, data, len, &resp);
    free(data);
    int sc = resp.status_code;
    if (!ok) {
        if (err_buf) sv_strlcpy(err_buf, resp.error_msg, err_cap);
        sv_http_response_free(&resp);
        return SV_ERR_NET;
    }
    sv_http_response_free(&resp);
    if (sc >= 200 && sc < 300) return SV_OK;
    if (sc == 412) return SV_ERR_CONFLICT;
    if (err_buf) snprintf(err_buf, err_cap, "WebDAV PUT HTTP %d", sc);
    return (sc == 401 || sc == 403) ? SV_ERR_AUTH : SV_ERR_NET;
}

SvStatus sv_webdav_download_file(const SvWebDavConfig *wd, const char *rel_path, const char *local_file, char *err_buf, size_t err_cap) {
    char auth[512], url[1024];
    if (!build_basic_auth(wd->username, wd->password, auth, sizeof(auth))) return SV_ERR_INVALID;
    join_url(wd->url, rel_path, url, sizeof(url));
    SvHttpHeader hdrs[1] = {{"Authorization", auth}};
    int sc = 0;
    if (!sv_http_download_to_file(url, hdrs, 1, local_file, &sc, err_buf, err_cap)) {
        return (sc == 401 || sc == 403) ? SV_ERR_AUTH : SV_ERR_NET;
    }
    return SV_OK;
}

static SvStatus webdav_delete_file(const SvWebDavConfig *wd, const char *rel_path, char *err_buf, size_t err_cap) {
    char auth[512], url[1024];
    if (!build_basic_auth(wd->username, wd->password, auth, sizeof(auth))) return SV_ERR_INVALID;
    join_url(wd->url, rel_path, url, sizeof(url));
    SvHttpHeader hdrs[1] = {{"Authorization", auth}};
    SvHttpResponse resp;
    if (!sv_http_request("DELETE", url, hdrs, 1, nullptr, 0, &resp)) {
        if (err_buf) sv_strlcpy(err_buf, resp.error_msg, err_cap);
        sv_http_response_free(&resp);
        return SV_ERR_NET;
    }
    int sc = resp.status_code;
    sv_http_response_free(&resp);
    if (sc == 200 || sc == 202 || sc == 204 || sc == 404) return SV_OK;
    if (err_buf) snprintf(err_buf, err_cap, "WebDAV DELETE HTTP %d", sc);
    return (sc == 401 || sc == 403) ? SV_ERR_AUTH : SV_ERR_NET;
}

// ======================================================================
// OneDrive (Microsoft Graph API v1.0)
// ======================================================================
SvStatus sv_onedrive_bind_local_dir(SvOAuthCloudConfig *od, const char *dir, char *msg_buf, size_t msg_cap) {
    if (!od || !dir || !dir[0] || !sv_dir_exists(dir)) {
        if (msg_buf) sv_strlcpy(msg_buf, "所选 OneDrive 目录不存在", msg_cap);
        return SV_ERR_INVALID;
    }
    od->use_local_sync = true;
    sv_strlcpy(od->local_sync_dir, dir, sizeof(od->local_sync_dir));
    sv_path_normalize_win(od->local_sync_dir);
    if (!od->remote_folder[0]) sv_strlcpy(od->remote_folder, "game_saver", sizeof(od->remote_folder));
    if (!od->account_email[0]) {
        char det_dir[SV_MAX_PATH] = "", email[128] = "";
        sv_detect_local_onedrive(det_dir, sizeof(det_dir), email, sizeof(email), nullptr);
        sv_strlcpy(od->account_email, email[0] ? email : "本机 OneDrive", sizeof(od->account_email));
    }
    char root[SV_MAX_PATH];
    local_cloud_root(od, root, sizeof(root));
    if (!sv_ensure_dir(root)) {
        if (msg_buf) sv_strlcpy(msg_buf, "无法在所选目录创建 Game Saver 同步文件夹", msg_cap);
        return SV_ERR_IO;
    }
    od->enabled = true;
    if (msg_buf) snprintf(msg_buf, msg_cap, "OneDrive 一键连接成功 (%s)", od->account_email);
    return SV_OK;
}

SvStatus sv_onedrive_quick_connect(SvOAuthCloudConfig *od, char *msg_buf, size_t msg_cap) {
    return sv_onedrive_authorize(od, msg_buf, msg_cap);
}

SvStatus sv_onedrive_authorize(SvOAuthCloudConfig *od, char *msg_buf, size_t msg_cap) {
    if (!od) return SV_ERR_INVALID;
    bool use_builtin = (od->client_id[0] == '\0');
    const char *cid = use_builtin ? BUILTIN_OD_CLIENT_ID : od->client_id;
    char builtin_sec[128] = "";
    const char *sec = nullptr;
    if (use_builtin) {
        if (!sv_obscure_reveal(BUILTIN_OD_SECRET_OBS, builtin_sec, sizeof(builtin_sec))) {
            if (msg_buf) sv_strlcpy(msg_buf, "内置 OneDrive 客户端配置解码失败", msg_cap);
            return SV_ERR_INVALID;
        }
        sec = builtin_sec;
    } else if (od->client_secret[0]) {
        sec = od->client_secret;
    }

    od->use_local_sync = false;
    bool ok = oauth_pkce_browser_flow(
        "https://login.microsoftonline.com/common/oauth2/v2.0/authorize",
        "https://login.microsoftonline.com/common/oauth2/v2.0/token",
        cid, sec,
        "Files.ReadWrite offline_access User.Read",
        "&prompt=select_account",
        use_builtin ? 53682 : 0,
        use_builtin ? BUILTIN_OD_REDIRECT : nullptr,
        od->access_token, sizeof(od->access_token),
        od->refresh_token, sizeof(od->refresh_token),
        &od->expires_at_unix, msg_buf, msg_cap);
    SecureZeroMemory(builtin_sec, sizeof(builtin_sec));
    if (!ok) return SV_ERR_AUTH;

    if (!od->remote_folder[0]) sv_strlcpy(od->remote_folder, "game_saver", sizeof(od->remote_folder));
    od->enabled = true;
    SV_LOG_INFO("云端授权", "OneDrive 浏览器登录授权成功");
    return sv_onedrive_test(od, msg_buf, msg_cap);
}

SvStatus sv_onedrive_refresh(SvOAuthCloudConfig *od, char *err_buf, size_t err_cap) {
    if (!od) return SV_ERR_INVALID;
    bool use_builtin = (od->client_id[0] == '\0');
    const char *cid = use_builtin ? BUILTIN_OD_CLIENT_ID : od->client_id;
    char builtin_sec[128] = "";
    const char *sec = nullptr;
    if (use_builtin) {
        sv_obscure_reveal(BUILTIN_OD_SECRET_OBS, builtin_sec, sizeof(builtin_sec));
        sec = builtin_sec;
    } else if (od->client_secret[0]) {
        sec = od->client_secret;
    }
    bool ok = oauth_refresh_impl("https://login.microsoftonline.com/common/oauth2/v2.0/token",
                                 od, cid, sec, sec && sec[0], err_buf, err_cap);
    SecureZeroMemory(builtin_sec, sizeof(builtin_sec));
    return ok ? SV_OK : SV_ERR_AUTH;
}

static SvStatus onedrive_ensure_valid_token(SvOAuthCloudConfig *od, char *err_buf, size_t err_cap) {
    static SRWLOCK s_od_tok_lock = SRWLOCK_INIT;
    AcquireSRWLockExclusive(&s_od_tok_lock);
    SvStatus st = SV_OK;
    if (!od || !od->access_token[0]) {
        if (od && od->refresh_token[0]) st = sv_onedrive_refresh(od, err_buf, err_cap);
        else {
            if (err_buf) sv_strlcpy(err_buf, "OneDrive 未登录授权", err_cap);
            st = SV_ERR_AUTH;
        }
    } else if (od->expires_at_unix > 0 && sv_now_unix_sec() + 120 >= od->expires_at_unix && od->refresh_token[0]) {
        st = sv_onedrive_refresh(od, err_buf, err_cap);
    }
    ReleaseSRWLockExclusive(&s_od_tok_lock);
    return st;
}

SvStatus sv_onedrive_test(SvOAuthCloudConfig *od, char *msg_buf, size_t msg_cap) {
    if (od && od->use_local_sync) {
        if (!od->local_sync_dir[0] || !sv_dir_exists(od->local_sync_dir)) {
            char dir[SV_MAX_PATH] = "", email[128] = "";
            if (!sv_detect_local_onedrive(dir, sizeof(dir), email, sizeof(email), nullptr)) {
                if (msg_buf) sv_strlcpy(msg_buf, "本机 OneDrive 目录不可用", msg_cap);
                return SV_ERR_NOT_FOUND;
            }
            sv_strlcpy(od->local_sync_dir, dir, sizeof(od->local_sync_dir));
            if (email[0]) sv_strlcpy(od->account_email, email, sizeof(od->account_email));
        }
        char root[SV_MAX_PATH];
        local_cloud_root(od, root, sizeof(root));
        if (!sv_ensure_dir(root)) {
            if (msg_buf) sv_strlcpy(msg_buf, "无法创建 OneDrive 同步目录", msg_cap);
            return SV_ERR_IO;
        }
        if (msg_buf) snprintf(msg_buf, msg_cap, "OneDrive 本地同步就绪 (%s)", od->account_email[0] ? od->account_email : od->local_sync_dir);
        return SV_OK;
    }
    SvStatus st = onedrive_ensure_valid_token(od, msg_buf, msg_cap);
    if (st != SV_OK) return st;

    char auth[2200];
    snprintf(auth, sizeof(auth), "Bearer %s", od->access_token);
    SvHttpHeader hdrs[1] = {{"Authorization", auth}};
    SvHttpResponse resp;
    if (!sv_http_request("GET", "https://graph.microsoft.com/v1.0/me", hdrs, 1, nullptr, 0, &resp)) {
        if (msg_buf) sv_strlcpy(msg_buf, resp.error_msg, msg_cap);
        sv_http_response_free(&resp);
        return SV_ERR_NET;
    }
    int sc = resp.status_code;
    if (sc == 200 && resp.body) {
        cJSON *j = cJSON_Parse(resp.body);
        if (j) {
            const cJSON *mail = cJSON_GetObjectItemCaseSensitive(j, "userPrincipalName");
            if (!cJSON_IsString(mail)) mail = cJSON_GetObjectItemCaseSensitive(j, "mail");
            if (cJSON_IsString(mail) && mail->valuestring) {
                sv_strlcpy(od->account_email, mail->valuestring, sizeof(od->account_email));
            }
            cJSON_Delete(j);
        }
        sv_http_response_free(&resp);
        if (msg_buf) snprintf(msg_buf, msg_cap, "OneDrive 已连接 (%s)", od->account_email[0] ? od->account_email : "OK");
        return SV_OK;
    }
    sv_http_response_free(&resp);
    if (msg_buf) snprintf(msg_buf, msg_cap, "OneDrive 验证失败 (HTTP %d)", sc);
    return SV_ERR_AUTH;
}

static SvStatus onedrive_list_files(SvOAuthCloudConfig *od, const char *rel_dir, SvStrList *out_names, char *err_buf, size_t err_cap) {
    sv_strlist_init(out_names);
    SvStatus st = onedrive_ensure_valid_token(od, err_buf, err_cap);
    if (st != SV_OK) return st;

    for (int attempt = 0; attempt < 2; ++attempt) {
        char auth[2200], url[1024], root_f[256];
        snprintf(auth, sizeof(auth), "Bearer %s", od->access_token);
        normalize_remote_folder(od, root_f, sizeof(root_f));
        snprintf(url, sizeof(url), "https://graph.microsoft.com/v1.0/me/drive/root:/%s/%s:/children?$select=name", root_f, rel_dir);

        SvHttpHeader hdrs[1] = {{"Authorization", auth}};
        SvHttpResponse resp;
        if (!sv_http_request("GET", url, hdrs, 1, nullptr, 0, &resp)) {
            if (err_buf) sv_strlcpy(err_buf, resp.error_msg[0] ? resp.error_msg : "OneDrive 网络请求失败", err_cap);
            sv_http_response_free(&resp);
            return SV_ERR_NET;
        }
        if (resp.status_code == 401 && attempt == 0 && od->refresh_token[0]) {
            sv_http_response_free(&resp);
            if (sv_onedrive_refresh(od, err_buf, err_cap) == SV_OK) continue;
            return SV_ERR_AUTH;
        }
        if (resp.status_code == 404) {
            sv_http_response_free(&resp);
            return SV_OK;
        }
        if (resp.status_code >= 200 && resp.status_code < 300 && resp.body) {
            cJSON *j = cJSON_Parse(resp.body);
            if (j) {
                const cJSON *vals = cJSON_GetObjectItemCaseSensitive(j, "value");
                const cJSON *el = nullptr;
                cJSON_ArrayForEach(el, vals) {
                    const cJSON *nm = cJSON_GetObjectItemCaseSensitive(el, "name");
                    if (cJSON_IsString(nm) && nm->valuestring && has_archive_ext(nm->valuestring)) {
                        sv_strlist_push_unique_ci(out_names, nm->valuestring);
                    }
                }
                cJSON_Delete(j);
            }
            sv_http_response_free(&resp);
            return SV_OK;
        }
        if (err_buf) snprintf(err_buf, err_cap, "OneDrive list HTTP %d", resp.status_code);
        sv_http_response_free(&resp);
        return (resp.status_code == 401 || resp.status_code == 403) ? SV_ERR_AUTH : SV_ERR_NET;
    }
    return SV_ERR_AUTH;
}

static SvStatus onedrive_upload_file(SvOAuthCloudConfig *od, const char *rel_path, const char *local_file, char *err_buf, size_t err_cap) {
    SvStatus st = onedrive_ensure_valid_token(od, err_buf, err_cap);
    if (st != SV_OK) return st;

    char *data = nullptr;
    size_t len = 0;
    if (!sv_read_entire_file(local_file, &data, &len)) {
        if (err_buf) sv_strlcpy(err_buf, "读取本地归档文件失败", err_cap);
        return SV_ERR_IO;
    }

    char auth[2200], url[1024], root_f[256];
    snprintf(auth, sizeof(auth), "Bearer %s", od->access_token);
    normalize_remote_folder(od, root_f, sizeof(root_f));

    if (len <= 4 * 1024 * 1024) {
        snprintf(url, sizeof(url), "https://graph.microsoft.com/v1.0/me/drive/root:/%s/%s:/content?@microsoft.graph.conflictBehavior=fail", root_f, rel_path);
        SvHttpHeader hdrs[2] = {{"Authorization", auth}, {"Content-Type", "application/octet-stream"}};
        SvHttpResponse resp;
        bool ok = sv_http_request("PUT", url, hdrs, 2, data, len, &resp);
        free(data);
        int sc = resp.status_code;
        if (!ok || sc < 200 || sc >= 300) {
            if (sc == 409 || sc == 412) { sv_http_response_free(&resp); return SV_ERR_CONFLICT; }
            if (err_buf) {
                if (!ok && resp.error_msg[0]) sv_strlcpy(err_buf, resp.error_msg, err_cap);
                else snprintf(err_buf, err_cap, "OneDrive upload HTTP %d", sc);
            }
            sv_http_response_free(&resp);
            return (sc == 401 || sc == 403) ? SV_ERR_AUTH : SV_ERR_NET;
        }
        sv_http_response_free(&resp);
        return SV_OK;
    }

    // Large file (>4MB) via Upload Session (conservative fail-on-conflict)
    snprintf(url, sizeof(url), "https://graph.microsoft.com/v1.0/me/drive/root:/%s/%s:/createUploadSession", root_f, rel_path);
    const char *sess_body = "{\"item\":{\"@microsoft.graph.conflictBehavior\":\"fail\"}}";
    SvHttpHeader shdrs[2] = {{"Authorization", auth}, {"Content-Type", "application/json"}};
    SvHttpResponse sresp;
    bool sok = sv_http_request("POST", url, shdrs, 2, sess_body, strlen(sess_body), &sresp);
    if (!sok || sresp.status_code < 200 || sresp.status_code >= 300) {
        int sc = sresp.status_code;
        free(data);
        if (sc == 409) { sv_http_response_free(&sresp); return SV_ERR_CONFLICT; }
        if (err_buf) {
            if (!sok && sresp.error_msg[0]) sv_strlcpy(err_buf, sresp.error_msg, err_cap);
            else snprintf(err_buf, err_cap, "OneDrive upload session HTTP %d", sc);
        }
        sv_http_response_free(&sresp);
        return (sc == 401 || sc == 403) ? SV_ERR_AUTH : SV_ERR_NET;
    }
    char upload_url[2048] = "";
    cJSON *sj = sresp.body ? cJSON_Parse(sresp.body) : nullptr;
    if (sj) {
        const cJSON *uu = cJSON_GetObjectItemCaseSensitive(sj, "uploadUrl");
        if (cJSON_IsString(uu) && uu->valuestring) sv_strlcpy(upload_url, uu->valuestring, sizeof(upload_url));
        cJSON_Delete(sj);
    }
    sv_http_response_free(&sresp);
    if (!upload_url[0]) {
        free(data);
        if (err_buf) sv_strlcpy(err_buf, "OneDrive uploadUrl missing", err_cap);
        return SV_ERR_NET;
    }

    size_t chunk_sz = 3276800; // 10 * 320 KiB
    size_t off = 0;
    while (off < len) {
        size_t take = (len - off > chunk_sz) ? chunk_sz : (len - off);
        char crange[128];
        snprintf(crange, sizeof(crange), "bytes %zu-%zu/%zu", off, off + take - 1, len);
        SvHttpHeader chdrs[2] = {{"Content-Range", crange}, {"Content-Type", "application/octet-stream"}};
        SvHttpResponse cresp;
        bool ok = sv_http_request("PUT", upload_url, chdrs, 2, data + off, take, &cresp);
        int sc = cresp.status_code;
        if (!ok || (sc != 200 && sc != 201 && sc != 202)) {
            free(data);
            if (sc == 409 || sc == 412) { sv_http_response_free(&cresp); return SV_ERR_CONFLICT; }
            if (err_buf) {
                if (!ok && cresp.error_msg[0]) sv_strlcpy(err_buf, cresp.error_msg, err_cap);
                else snprintf(err_buf, err_cap, "OneDrive chunk HTTP %d", sc);
            }
            sv_http_response_free(&cresp);
            return SV_ERR_NET;
        }
        sv_http_response_free(&cresp);
        off += take;
    }
    free(data);
    return SV_OK;
}

static SvStatus onedrive_download_file(SvOAuthCloudConfig *od, const char *rel_path, const char *local_file, char *err_buf, size_t err_cap) {
    SvStatus st = onedrive_ensure_valid_token(od, err_buf, err_cap);
    if (st != SV_OK) return st;
    char auth[2200], url[1024], root_f[256];
    snprintf(auth, sizeof(auth), "Bearer %s", od->access_token);
    normalize_remote_folder(od, root_f, sizeof(root_f));
    snprintf(url, sizeof(url), "https://graph.microsoft.com/v1.0/me/drive/root:/%s/%s:/content", root_f, rel_path);
    SvHttpHeader hdrs[1] = {{"Authorization", auth}};
    int sc = 0;
    return sv_http_download_to_file(url, hdrs, 1, local_file, &sc, err_buf, err_cap) ? SV_OK : SV_ERR_NET;
}

static SvStatus onedrive_delete_file(SvOAuthCloudConfig *od, const char *rel_path, char *err_buf, size_t err_cap) {
    SvStatus st = onedrive_ensure_valid_token(od, err_buf, err_cap);
    if (st != SV_OK) return st;
    char auth[2200], url[1024], root_f[256];
    snprintf(auth, sizeof(auth), "Bearer %s", od->access_token);
    normalize_remote_folder(od, root_f, sizeof(root_f));
    snprintf(url, sizeof(url), "https://graph.microsoft.com/v1.0/me/drive/root:/%s/%s", root_f, rel_path);
    SvHttpHeader hdrs[1] = {{"Authorization", auth}};
    SvHttpResponse resp;
    if (!sv_http_request("DELETE", url, hdrs, 1, nullptr, 0, &resp)) {
        if (err_buf) sv_strlcpy(err_buf, resp.error_msg, err_cap);
        sv_http_response_free(&resp);
        return SV_ERR_NET;
    }
    int sc = resp.status_code;
    sv_http_response_free(&resp);
    if (sc == 200 || sc == 202 || sc == 204 || sc == 404) return SV_OK;
    if (err_buf) snprintf(err_buf, err_cap, "OneDrive delete HTTP %d", sc);
    return (sc == 401 || sc == 403) ? SV_ERR_AUTH : SV_ERR_NET;
}

// ======================================================================
// Google Drive (Drive API v3 + Local DriveFS 1-Click)
// ======================================================================
bool sv_gdrive_import_oauth_json(const char *json_path, SvOAuthCloudConfig *gd, char *err_buf, size_t err_cap) {
    if (!json_path || !gd) return false;
    char *text = nullptr;
    if (!sv_read_entire_file(json_path, &text, nullptr)) {
        if (err_buf) sv_strlcpy(err_buf, "无法读取 Google OAuth JSON 文件", err_cap);
        return false;
    }
    cJSON *root = cJSON_Parse(text);
    free(text);
    if (!root) {
        if (err_buf) sv_strlcpy(err_buf, "Google OAuth JSON 格式无效", err_cap);
        return false;
    }
    const cJSON *sec = cJSON_GetObjectItemCaseSensitive(root, "installed");
    if (!sec) sec = cJSON_GetObjectItemCaseSensitive(root, "web");
    if (!sec) sec = root;
    const cJSON *cid = cJSON_GetObjectItemCaseSensitive(sec, "client_id");
    const cJSON *csec = cJSON_GetObjectItemCaseSensitive(sec, "client_secret");
    bool ok = false;
    if (cJSON_IsString(cid) && cid->valuestring && cid->valuestring[0]) {
        sv_strlcpy(gd->client_id, cid->valuestring, sizeof(gd->client_id));
        if (cJSON_IsString(csec) && csec->valuestring) {
            sv_strlcpy(gd->client_secret, csec->valuestring, sizeof(gd->client_secret));
        }
        gd->use_local_sync = false;
        ok = true;
    } else if (err_buf) {
        sv_strlcpy(err_buf, "JSON 中未找到 client_id 字段", err_cap);
    }
    cJSON_Delete(root);
    return ok;
}

SvStatus sv_gdrive_bind_local_dir(SvOAuthCloudConfig *gd, const char *dir, char *msg_buf, size_t msg_cap) {
    if (!gd || !dir || !dir[0] || !sv_dir_exists(dir)) {
        if (msg_buf) sv_strlcpy(msg_buf, "所选 Google Drive 目录不存在", msg_cap);
        return SV_ERR_INVALID;
    }
    gd->use_local_sync = true;
    sv_strlcpy(gd->local_sync_dir, dir, sizeof(gd->local_sync_dir));
    sv_path_normalize_win(gd->local_sync_dir);
    sv_strlcpy(gd->account_email, "本机 Google Drive", sizeof(gd->account_email));
    if (!gd->remote_folder[0]) sv_strlcpy(gd->remote_folder, "game_saver", sizeof(gd->remote_folder));
    char root[SV_MAX_PATH];
    local_cloud_root(gd, root, sizeof(root));
    if (!sv_ensure_dir(root)) {
        if (msg_buf) sv_strlcpy(msg_buf, "无法在所选目录创建 Game Saver 同步文件夹", msg_cap);
        return SV_ERR_IO;
    }
    gd->enabled = true;
    if (msg_buf) snprintf(msg_buf, msg_cap, "Google Drive 一键关联成功 (%s)", gd->local_sync_dir);
    return SV_OK;
}

SvStatus sv_gdrive_quick_connect(SvOAuthCloudConfig *gd, char *msg_buf, size_t msg_cap) {
    return sv_gdrive_authorize(gd, msg_buf, msg_cap);
}

SvStatus sv_gdrive_authorize(SvOAuthCloudConfig *gd, char *msg_buf, size_t msg_cap) {
    if (!gd) return SV_ERR_INVALID;
    bool use_builtin = (gd->client_id[0] == '\0');
    const char *cid = use_builtin ? BUILTIN_GD_CLIENT_ID : gd->client_id;
    char builtin_sec[128] = "";
    const char *sec = gd->client_secret;
    if (use_builtin) {
        if (!sv_obscure_reveal(BUILTIN_GD_SECRET_OBS, builtin_sec, sizeof(builtin_sec))) {
            if (msg_buf) sv_strlcpy(msg_buf, "内置 Google OAuth 客户端配置解码失败", msg_cap);
            return SV_ERR_INVALID;
        }
        sec = builtin_sec;
    }

    gd->use_local_sync = false;
    bool ok = oauth_pkce_browser_flow(
        "https://accounts.google.com/o/oauth2/v2/auth",
        "https://oauth2.googleapis.com/token",
        cid, sec,
        "openid email profile https://www.googleapis.com/auth/drive.file",
        "&access_type=offline&prompt=select_account%20consent",
        use_builtin ? 53682 : 0,
        use_builtin ? BUILTIN_GD_REDIRECT : nullptr,
        gd->access_token, sizeof(gd->access_token),
        gd->refresh_token, sizeof(gd->refresh_token),
        &gd->expires_at_unix, msg_buf, msg_cap);
    SecureZeroMemory(builtin_sec, sizeof(builtin_sec));
    if (!ok) return SV_ERR_AUTH;

    if (!gd->remote_folder[0]) sv_strlcpy(gd->remote_folder, "game_saver", sizeof(gd->remote_folder));
    gd->enabled = true;
    SV_LOG_INFO("云端授权", "Google Drive 浏览器登录授权成功");
    return sv_gdrive_test(gd, msg_buf, msg_cap);
}

SvStatus sv_gdrive_refresh(SvOAuthCloudConfig *gd, char *err_buf, size_t err_cap) {
    if (!gd) return SV_ERR_INVALID;
    bool use_builtin = (gd->client_id[0] == '\0');
    const char *cid = use_builtin ? BUILTIN_GD_CLIENT_ID : gd->client_id;
    char builtin_sec[128] = "";
    const char *sec = gd->client_secret;
    if (use_builtin) {
        sv_obscure_reveal(BUILTIN_GD_SECRET_OBS, builtin_sec, sizeof(builtin_sec));
        sec = builtin_sec;
    }
    bool ok = oauth_refresh_impl("https://oauth2.googleapis.com/token",
                                 gd, cid, sec, true, err_buf, err_cap);
    SecureZeroMemory(builtin_sec, sizeof(builtin_sec));
    return ok ? SV_OK : SV_ERR_AUTH;
}

static SvStatus gdrive_ensure_valid_token(SvOAuthCloudConfig *gd, char *err_buf, size_t err_cap) {
    static SRWLOCK s_gd_tok_lock = SRWLOCK_INIT;
    AcquireSRWLockExclusive(&s_gd_tok_lock);
    SvStatus st = SV_OK;
    if (!gd || !gd->access_token[0]) {
        if (gd && gd->refresh_token[0]) st = sv_gdrive_refresh(gd, err_buf, err_cap);
        else {
            if (err_buf) sv_strlcpy(err_buf, "Google Drive 未登录授权", err_cap);
            st = SV_ERR_AUTH;
        }
    } else if (gd->expires_at_unix > 0 && sv_now_unix_sec() + 120 >= gd->expires_at_unix && gd->refresh_token[0]) {
        st = sv_gdrive_refresh(gd, err_buf, err_cap);
    }
    ReleaseSRWLockExclusive(&s_gd_tok_lock);
    return st;
}

SvStatus sv_gdrive_test(SvOAuthCloudConfig *gd, char *msg_buf, size_t msg_cap) {
    if (gd && gd->use_local_sync) {
        if (!gd->local_sync_dir[0] || !sv_dir_exists(gd->local_sync_dir)) {
            char dir[SV_MAX_PATH] = "";
            if (!sv_detect_local_gdrive(dir, sizeof(dir), nullptr)) {
                if (msg_buf) sv_strlcpy(msg_buf, "本机 Google Drive 目录未挂载", msg_cap);
                return SV_ERR_NOT_FOUND;
            }
            sv_strlcpy(gd->local_sync_dir, dir, sizeof(gd->local_sync_dir));
        }
        char root[SV_MAX_PATH];
        local_cloud_root(gd, root, sizeof(root));
        if (!sv_ensure_dir(root)) {
            if (msg_buf) sv_strlcpy(msg_buf, "无法创建 Google Drive 同步目录", msg_cap);
            return SV_ERR_IO;
        }
        if (msg_buf) snprintf(msg_buf, msg_cap, "Google Drive 本地同步就绪 (%s)", gd->local_sync_dir);
        return SV_OK;
    }
    SvStatus st = gdrive_ensure_valid_token(gd, msg_buf, msg_cap);
    if (st != SV_OK) return st;

    char auth[2200];
    snprintf(auth, sizeof(auth), "Bearer %s", gd->access_token);
    SvHttpHeader hdrs[1] = {{"Authorization", auth}};
    SvHttpResponse resp;
    if (!sv_http_request("GET", "https://www.googleapis.com/drive/v3/about?fields=user", hdrs, 1, nullptr, 0, &resp)) {
        if (msg_buf) sv_strlcpy(msg_buf, resp.error_msg, msg_cap);
        sv_http_response_free(&resp);
        return SV_ERR_NET;
    }
    int sc = resp.status_code;
    if (sc == 200 && resp.body) {
        cJSON *j = cJSON_Parse(resp.body);
        if (j) {
            const cJSON *usr = cJSON_GetObjectItemCaseSensitive(j, "user");
            const cJSON *em = cJSON_GetObjectItemCaseSensitive(usr, "emailAddress");
            if (cJSON_IsString(em) && em->valuestring) sv_strlcpy(gd->account_email, em->valuestring, sizeof(gd->account_email));
            cJSON_Delete(j);
        }
        sv_http_response_free(&resp);
        if (msg_buf) snprintf(msg_buf, msg_cap, "Google Drive 已连接 (%s)", gd->account_email[0] ? gd->account_email : "OK");
        return SV_OK;
    }
    sv_http_response_free(&resp);
    if (msg_buf) snprintf(msg_buf, msg_cap, "Google Drive 验证失败 (HTTP %d)", sc);
    return SV_ERR_AUTH;
}

static void gdrive_escape_query_str(const char *in, char *out, size_t cap) {
    if (!out || cap == 0) return;
    size_t w = 0;
    for (const char *p = in ? in : ""; *p && w + 2 < cap; ++p) {
        if (*p == '\\' || *p == '\'') {
            if (w + 3 >= cap) break;
            out[w++] = '\\';
        }
        out[w++] = *p;
    }
    out[w] = '\0';
}

static bool gdrive_http_json_req(SvOAuthCloudConfig *gd, const char *method, const char *url,
                                 const char *body, cJSON **out_json, int *out_sc,
                                 char *err_buf, size_t err_cap) {
    if (out_json) *out_json = nullptr;
    if (out_sc) *out_sc = 0;
    bool refreshed = false;
    for (int attempt = 0; attempt < 6; ++attempt) {
        char auth[2200];
        snprintf(auth, sizeof(auth), "Bearer %s", gd->access_token);
        SvHttpHeader hdrs[2] = {{"Authorization", auth}, {"Content-Type", "application/json"}};
        size_t nhdrs = body ? 2 : 1;
        SvHttpResponse resp;
        bool ok = sv_http_request(method, url, hdrs, nhdrs, body, body ? strlen(body) : 0, &resp);
        if (!ok) {
            if (err_buf) sv_strlcpy(err_buf, resp.error_msg[0] ? resp.error_msg : "Google Drive 网络请求失败", err_cap);
            sv_http_response_free(&resp);
            return false;
        }
        if (out_sc) *out_sc = resp.status_code;
        if (resp.status_code == 401 && !refreshed && gd->refresh_token[0]) {
            refreshed = true;
            sv_http_response_free(&resp);
            if (sv_gdrive_refresh(gd, err_buf, err_cap) == SV_OK) continue;
            return false;
        }
        bool rate_limited = resp.status_code == 429 ||
                            (resp.status_code == 403 && resp.body &&
                             (sv_strcasestr(resp.body, "Quota exceeded") ||
                              sv_strcasestr(resp.body, "rateLimitExceeded") ||
                              sv_strcasestr(resp.body, "userRateLimitExceeded")));
        if (rate_limited && attempt < 5) {
            sv_http_response_free(&resp);
            Sleep((DWORD)(2500 * (attempt + 1) + (GetTickCount() % 600)));
            continue;
        }
        if (resp.status_code >= 200 && resp.status_code < 300) {
            if (out_json && resp.body && resp.body[0]) {
                *out_json = cJSON_Parse(resp.body);
            }
            sv_http_response_free(&resp);
            return true;
        }
        if (err_buf) {
            char detail[160] = "";
            if (resp.body && resp.body[0]) {
                cJSON *ej = cJSON_Parse(resp.body);
                if (ej) {
                    const cJSON *er = cJSON_GetObjectItemCaseSensitive(ej, "error");
                    const cJSON *em = cJSON_GetObjectItemCaseSensitive(er, "message");
                    if (cJSON_IsString(em) && em->valuestring) sv_strlcpy(detail, em->valuestring, sizeof(detail));
                    cJSON_Delete(ej);
                }
            }
            if (detail[0]) snprintf(err_buf, err_cap, "Google Drive HTTP %d: %s", resp.status_code, detail);
            else snprintf(err_buf, err_cap, "Google Drive HTTP %d", resp.status_code);
        }
        sv_http_response_free(&resp);
        return false;
    }
    return false;
}

static SvStatus gdrive_delete_file_id(SvOAuthCloudConfig *gd, const char *file_id, char *err_buf, size_t err_cap) {
    if (!gd || !file_id || !file_id[0]) return SV_ERR_INVALID;
    SvStatus st = gdrive_ensure_valid_token(gd, err_buf, err_cap);
    if (st != SV_OK) return st;
    char url[512];
    snprintf(url, sizeof(url), "https://www.googleapis.com/drive/v3/files/%s", file_id);
    int sc = 0;
    if (gdrive_http_json_req(gd, "DELETE", url, nullptr, nullptr, &sc, err_buf, err_cap) || sc == 404) {
        return SV_OK;
    }
    return (sc == 401 || sc == 403) ? SV_ERR_AUTH : SV_ERR_NET;
}

static bool gdrive_trash_if_empty(SvOAuthCloudConfig *gd, const char *folder_id) {
    char q[256], enc_q[512], url[1024];
    snprintf(q, sizeof(q), "'%s' in parents and trashed=false", folder_id);
    sv_url_encode(q, enc_q, sizeof(enc_q));
    snprintf(url, sizeof(url), "https://www.googleapis.com/drive/v3/files?q=%s&pageSize=1&fields=files(id)", enc_q);
    cJSON *j = nullptr;
    if (!gdrive_http_json_req(gd, "GET", url, nullptr, &j, nullptr, nullptr, 0) || !j) {
        if (j) cJSON_Delete(j);
        return false;
    }
    const cJSON *files = cJSON_GetObjectItemCaseSensitive(j, "files");
    int cnt = cJSON_IsArray(files) ? cJSON_GetArraySize(files) : -1;
    cJSON_Delete(j);
    if (cnt != 0) return false;

    if (gdrive_delete_file_id(gd, folder_id, nullptr, 0) == SV_OK) return true;
    snprintf(url, sizeof(url), "https://www.googleapis.com/drive/v3/files/%s", folder_id);
    return gdrive_http_json_req(gd, "PATCH", url, "{\"trashed\":true}", nullptr, nullptr, nullptr, 0);
}

static bool gdrive_move_item(SvOAuthCloudConfig *gd, const char *item_id, const char *new_parent, const char *old_parent) {
    char url[768];
    snprintf(url, sizeof(url), "https://www.googleapis.com/drive/v3/files/%s?addParents=%s&removeParents=%s",
             item_id, new_parent, old_parent);
    return gdrive_http_json_req(gd, "PATCH", url, "{}", nullptr, nullptr, nullptr, 0);
}

static bool gdrive_find_existing_in_parent(SvOAuthCloudConfig *gd, const char *name, const char *parent_id,
                                           bool folder_only, char *out_id, size_t id_cap) {
    char esc_name[512], q[1024], enc_q[2048], url[2560];
    gdrive_escape_query_str(name, esc_name, sizeof(esc_name));
    if (folder_only) {
        snprintf(q, sizeof(q), "name='%s' and '%s' in parents and mimeType='application/vnd.google-apps.folder' and trashed=false",
                 esc_name, parent_id);
    } else {
        snprintf(q, sizeof(q), "name='%s' and '%s' in parents and mimeType!='application/vnd.google-apps.folder' and trashed=false",
                 esc_name, parent_id);
    }
    sv_url_encode(q, enc_q, sizeof(enc_q));
    snprintf(url, sizeof(url), "https://www.googleapis.com/drive/v3/files?q=%s&orderBy=createdTime%%20asc&pageSize=1&fields=files(id)", enc_q);
    cJSON *j = nullptr;
    if (!gdrive_http_json_req(gd, "GET", url, nullptr, &j, nullptr, nullptr, 0) || !j) {
        if (j) cJSON_Delete(j);
        return false;
    }
    bool found = false;
    const cJSON *files = cJSON_GetObjectItemCaseSensitive(j, "files");
    const cJSON *first = cJSON_GetArrayItem(files, 0);
    const cJSON *fid = cJSON_GetObjectItemCaseSensitive(first, "id");
    if (cJSON_IsString(fid) && fid->valuestring && fid->valuestring[0]) {
        if (out_id && id_cap > 0) sv_strlcpy(out_id, fid->valuestring, id_cap);
        found = true;
    }
    cJSON_Delete(j);
    return found;
}

static void gdrive_merge_duplicate_folder(SvOAuthCloudConfig *gd, const char *keep_id, const char *dup_id) {
    char q[256], enc_q[512], url[1024];
    snprintf(q, sizeof(q), "'%s' in parents and trashed=false", dup_id);
    sv_url_encode(q, enc_q, sizeof(enc_q));
    snprintf(url, sizeof(url), "https://www.googleapis.com/drive/v3/files?q=%s&pageSize=200&fields=files(id,name,mimeType)", enc_q);
    cJSON *j = nullptr;
    if (!gdrive_http_json_req(gd, "GET", url, nullptr, &j, nullptr, nullptr, 0) || !j) {
        if (j) cJSON_Delete(j);
        return;
    }
    const cJSON *children = cJSON_GetObjectItemCaseSensitive(j, "files");
    if (!cJSON_IsArray(children) || cJSON_GetArraySize(children) == 0) {
        cJSON_Delete(j);
        if (gdrive_delete_file_id(gd, dup_id, nullptr, 0) != SV_OK) {
            gdrive_trash_if_empty(gd, dup_id);
        }
        return;
    }

    // Fetch keep_id children once so we avoid per-item lookup queries
    snprintf(q, sizeof(q), "'%s' in parents and trashed=false", keep_id);
    sv_url_encode(q, enc_q, sizeof(enc_q));
    snprintf(url, sizeof(url), "https://www.googleapis.com/drive/v3/files?q=%s&pageSize=200&fields=files(id,name,mimeType)", enc_q);
    cJSON *kj = nullptr;
    gdrive_http_json_req(gd, "GET", url, nullptr, &kj, nullptr, nullptr, 0);
    const cJSON *kchildren = kj ? cJSON_GetObjectItemCaseSensitive(kj, "files") : nullptr;

    const cJSON *ch = nullptr;
    cJSON_ArrayForEach(ch, children) {
        const cJSON *cid = cJSON_GetObjectItemCaseSensitive(ch, "id");
        const cJSON *cname = cJSON_GetObjectItemCaseSensitive(ch, "name");
        const cJSON *cmime = cJSON_GetObjectItemCaseSensitive(ch, "mimeType");
        if (!cJSON_IsString(cid) || !cid->valuestring || !cJSON_IsString(cname) || !cname->valuestring) continue;
        bool is_dir = cJSON_IsString(cmime) && cmime->valuestring &&
                      strcmp(cmime->valuestring, "application/vnd.google-apps.folder") == 0;
        char target_sub[128] = "";
        bool match = false;
        if (cJSON_IsArray(kchildren)) {
            const cJSON *kc = nullptr;
            cJSON_ArrayForEach(kc, kchildren) {
                const cJSON *kcid = cJSON_GetObjectItemCaseSensitive(kc, "id");
                const cJSON *kcname = cJSON_GetObjectItemCaseSensitive(kc, "name");
                const cJSON *kcmime = cJSON_GetObjectItemCaseSensitive(kc, "mimeType");
                if (!cJSON_IsString(kcid) || !kcid->valuestring || !cJSON_IsString(kcname) || !kcname->valuestring) continue;
                bool kc_dir = cJSON_IsString(kcmime) && kcmime->valuestring &&
                              strcmp(kcmime->valuestring, "application/vnd.google-apps.folder") == 0;
                if (kc_dir == is_dir && sv_strcasecmp(kcname->valuestring, cname->valuestring) == 0) {
                    sv_strlcpy(target_sub, kcid->valuestring, sizeof(target_sub));
                    match = true;
                    break;
                }
            }
        }
        if (!kj && gdrive_find_existing_in_parent(gd, cname->valuestring, keep_id, is_dir, target_sub, sizeof(target_sub))) {
            match = true;
        }
        if (match && is_dir) {
            gdrive_merge_duplicate_folder(gd, target_sub, cid->valuestring);
        } else if (match && !is_dir) {
            gdrive_delete_file_id(gd, cid->valuestring, nullptr, 0);
        } else {
            gdrive_move_item(gd, cid->valuestring, keep_id, dup_id);
        }
    }
    if (kj) cJSON_Delete(kj);
    cJSON_Delete(j);
    gdrive_trash_if_empty(gd, dup_id);
}

static bool gdrive_find_or_create_folder(SvOAuthCloudConfig *gd, const char *name, const char *parent_id,
                                         bool create_if_missing, char *out_id, size_t id_cap,
                                         char *err_buf, size_t err_cap) {
    static SRWLOCK s_gdrive_dir_lock = SRWLOCK_INIT;
    if (!gd || !name || !name[0] || !out_id || id_cap == 0) return false;
    out_id[0] = '\0';

    HANDLE hMtx = nullptr;
    if (create_if_missing) {
        AcquireSRWLockExclusive(&s_gdrive_dir_lock);
        hMtx = CreateMutexA(nullptr, FALSE, "Local\\GameSaver.GDriveDir");
        if (hMtx) WaitForSingleObject(hMtx, 30000);
    }

    bool ok = false;
    const char *par = (parent_id && parent_id[0]) ? parent_id : "root";
    bool is_default_root = strcmp(par, "root") == 0 &&
                           (sv_strcasecmp(name, "game_saver") == 0 ||
                            sv_strcasecmp(name, "GameSaver") == 0 ||
                            sv_strcasecmp(name, "SaveVault") == 0);
    char esc_name[512], q[1024], enc_q[2048], url[2560];
    gdrive_escape_query_str(name, esc_name, sizeof(esc_name));
    if (is_default_root) {
        snprintf(q, sizeof(q),
                 "(name='%s' or name='game_saver' or name='GameSaver' or name='SaveVault') "
                 "and 'root' in parents and mimeType='application/vnd.google-apps.folder' and trashed=false",
                 esc_name);
    } else {
        snprintf(q, sizeof(q),
                 "name='%s' and '%s' in parents and mimeType='application/vnd.google-apps.folder' and trashed=false",
                 esc_name, par);
    }
    sv_url_encode(q, enc_q, sizeof(enc_q));
    snprintf(url, sizeof(url),
             "https://www.googleapis.com/drive/v3/files?q=%s&orderBy=createdTime%%20asc&pageSize=200&fields=files(id,name)",
             enc_q);

    cJSON *j = nullptr;
    if (!gdrive_http_json_req(gd, "GET", url, nullptr, &j, nullptr, err_buf, err_cap) || !j) {
        if (j) cJSON_Delete(j);
        goto unlock;
    }

    const cJSON *files = cJSON_GetObjectItemCaseSensitive(j, "files");
    if (!cJSON_IsArray(files)) {
        cJSON_Delete(j);
        if (err_buf) sv_strlcpy(err_buf, "Google Drive 目录列表解析失败", err_cap);
        goto unlock;
    }

    int n = cJSON_GetArraySize(files);
    if (n >= 1) {
        int keep_idx = 0;
        for (int k = 0; k < n; ++k) {
            const cJSON *it = cJSON_GetArrayItem(files, k);
            const cJSON *nm = cJSON_GetObjectItemCaseSensitive(it, "name");
            if (cJSON_IsString(nm) && nm->valuestring && strcmp(nm->valuestring, name) == 0) {
                keep_idx = k;
                break;
            }
        }
        const cJSON *keep_item = cJSON_GetArrayItem(files, keep_idx);
        const cJSON *fid = cJSON_GetObjectItemCaseSensitive(keep_item, "id");
        const cJSON *fname = cJSON_GetObjectItemCaseSensitive(keep_item, "name");
        if (cJSON_IsString(fid) && fid->valuestring && fid->valuestring[0]) {
            sv_strlcpy(out_id, fid->valuestring, id_cap);
            ok = true;
            if (n > 1 || (cJSON_IsString(fname) && fname->valuestring && strcmp(fname->valuestring, name) != 0)) {
                if (!create_if_missing) {
                    AcquireSRWLockExclusive(&s_gdrive_dir_lock);
                    hMtx = CreateMutexA(nullptr, FALSE, "Local\\GameSaver.GDriveDir");
                    if (hMtx) WaitForSingleObject(hMtx, 30000);
                }
                if (cJSON_IsString(fname) && fname->valuestring && strcmp(fname->valuestring, name) != 0) {
                    cJSON *rn = cJSON_CreateObject();
                    cJSON_AddStringToObject(rn, "name", name);
                    char *rbody = cJSON_PrintUnformatted(rn);
                    cJSON_Delete(rn);
                    if (rbody) {
                        char rurl[512];
                        snprintf(rurl, sizeof(rurl), "https://www.googleapis.com/drive/v3/files/%s", out_id);
                        gdrive_http_json_req(gd, "PATCH", rurl, rbody, nullptr, nullptr, nullptr, 0);
                        free(rbody);
                    }
                }
                for (int k = 0; k < n; ++k) {
                    if (k == keep_idx) continue;
                    const cJSON *dup = cJSON_GetArrayItem(files, k);
                    const cJSON *did = cJSON_GetObjectItemCaseSensitive(dup, "id");
                    if (cJSON_IsString(did) && did->valuestring && strcmp(did->valuestring, out_id) != 0) {
                        gdrive_merge_duplicate_folder(gd, out_id, did->valuestring);
                    }
                }
                if (!create_if_missing) {
                    if (hMtx) { ReleaseMutex(hMtx); CloseHandle(hMtx); hMtx = nullptr; }
                    ReleaseSRWLockExclusive(&s_gdrive_dir_lock);
                }
            }
        }
        cJSON_Delete(j);
        goto unlock;
    }
    cJSON_Delete(j);

    if (!create_if_missing) goto unlock;

    cJSON *meta = cJSON_CreateObject();
    cJSON_AddStringToObject(meta, "name", name);
    cJSON_AddStringToObject(meta, "mimeType", "application/vnd.google-apps.folder");
    if (parent_id && parent_id[0]) {
        cJSON *pars = cJSON_AddArrayToObject(meta, "parents");
        cJSON_AddItemToArray(pars, cJSON_CreateString(parent_id));
    }
    char *body = cJSON_PrintUnformatted(meta);
    cJSON_Delete(meta);
    if (!body) goto unlock;

    cJSON *cj = nullptr;
    bool cok = gdrive_http_json_req(gd, "POST", "https://www.googleapis.com/drive/v3/files", body, &cj, nullptr, err_buf, err_cap);
    free(body);
    if (cok && cj) {
        const cJSON *fid = cJSON_GetObjectItemCaseSensitive(cj, "id");
        if (cJSON_IsString(fid) && fid->valuestring && fid->valuestring[0]) {
            sv_strlcpy(out_id, fid->valuestring, id_cap);
            ok = true;
        }
    }
    if (cj) cJSON_Delete(cj);

unlock:
    if (create_if_missing) {
        if (hMtx) { ReleaseMutex(hMtx); CloseHandle(hMtx); }
        ReleaseSRWLockExclusive(&s_gdrive_dir_lock);
    }
    return ok;
}

static bool gdrive_resolve_remote_root(SvOAuthCloudConfig *gd, bool create_if_missing,
                                       char *out_id, size_t id_cap, char *err_buf, size_t err_cap) {
    char root_f[256];
    normalize_remote_folder(gd, root_f, sizeof(root_f));
    char cur_parent[128] = "";
    char *p = root_f;
    while (*p) {
        while (*p == '/') ++p;
        if (!*p) break;
        char *slash = strchr(p, '/');
        if (slash) *slash = '\0';
        char next_id[128] = "";
        if (!gdrive_find_or_create_folder(gd, p, cur_parent[0] ? cur_parent : nullptr,
                                          create_if_missing, next_id, sizeof(next_id), err_buf, err_cap)) {
            return false;
        }
        sv_strlcpy(cur_parent, next_id, sizeof(cur_parent));
        if (!slash) break;
        p = slash + 1;
    }
    if (!cur_parent[0]) return false;
    sv_strlcpy(out_id, cur_parent, id_cap);
    return true;
}

static SvStatus gdrive_list_folder_files(SvOAuthCloudConfig *gd, const char *game_fid,
                                         SvStrList *out_names, SvStrList *out_ids,
                                         char *err_buf, size_t err_cap) {
    char q[512], enc_q[1024], url[1536];
    snprintf(q, sizeof(q), "'%s' in parents and trashed=false", game_fid);
    sv_url_encode(q, enc_q, sizeof(enc_q));
    snprintf(url, sizeof(url), "https://www.googleapis.com/drive/v3/files?q=%s&orderBy=createdTime%%20asc&pageSize=200&fields=files(id,name)", enc_q);

    cJSON *j = nullptr;
    if (!gdrive_http_json_req(gd, "GET", url, nullptr, &j, nullptr, err_buf, err_cap)) {
        if (j) cJSON_Delete(j);
        return SV_ERR_NET;
    }
    if (j) {
        const cJSON *files = cJSON_GetObjectItemCaseSensitive(j, "files");
        const cJSON *el = nullptr;
        cJSON_ArrayForEach(el, files) {
            const cJSON *nm = cJSON_GetObjectItemCaseSensitive(el, "name");
            const cJSON *fid = cJSON_GetObjectItemCaseSensitive(el, "id");
            if (cJSON_IsString(nm) && cJSON_IsString(fid) && nm->valuestring && fid->valuestring) {
                if (has_archive_ext(nm->valuestring)) {
                    if (sv_strlist_contains_ci(out_names, nm->valuestring)) {
                        gdrive_delete_file_id(gd, fid->valuestring, nullptr, 0);
                        continue;
                    }
                    sv_strlist_push(out_names, nm->valuestring);
                    sv_strlist_push(out_ids, fid->valuestring);
                }
            }
        }
        cJSON_Delete(j);
    }
    return SV_OK;
}

static bool gdrive_load_root_subdirs(SvOAuthCloudConfig *gd, const char *root_id,
                                     SvStrList *out_names, SvStrList *out_ids,
                                     char *err_buf, size_t err_cap) {
    sv_strlist_init(out_names);
    sv_strlist_init(out_ids);
    if (!root_id || !root_id[0]) return true;

    char q[512], enc_q[1024], url[1536];
    snprintf(q, sizeof(q), "'%s' in parents and mimeType='application/vnd.google-apps.folder' and trashed=false", root_id);
    sv_url_encode(q, enc_q, sizeof(enc_q));
    snprintf(url, sizeof(url), "https://www.googleapis.com/drive/v3/files?q=%s&orderBy=createdTime%%20asc&pageSize=200&fields=files(id,name)", enc_q);

    cJSON *j = nullptr;
    if (!gdrive_http_json_req(gd, "GET", url, nullptr, &j, nullptr, err_buf, err_cap) || !j) {
        if (j) cJSON_Delete(j);
        return false;
    }
    const cJSON *files = cJSON_GetObjectItemCaseSensitive(j, "files");
    const cJSON *el = nullptr;
    cJSON_ArrayForEach(el, files) {
        const cJSON *nm = cJSON_GetObjectItemCaseSensitive(el, "name");
        const cJSON *fid = cJSON_GetObjectItemCaseSensitive(el, "id");
        if (!cJSON_IsString(nm) || !cJSON_IsString(fid) || !nm->valuestring || !fid->valuestring) continue;
        bool merged = false;
        for (size_t i = 0; i < out_names->count; ++i) {
            if (sv_strcasecmp(out_names->items[i], nm->valuestring) == 0) {
                gdrive_merge_duplicate_folder(gd, out_ids->items[i], fid->valuestring);
                merged = true;
                break;
            }
        }
        if (!merged) {
            sv_strlist_push(out_names, nm->valuestring);
            sv_strlist_push(out_ids, fid->valuestring);
        }
    }
    cJSON_Delete(j);
    return true;
}

static SvStatus gdrive_list_game_files_with_root(SvOAuthCloudConfig *gd, const char *cached_root_id,
                                                 const char *game_id, SvStrList *out_names, SvStrList *out_ids,
                                                 char *err_buf, size_t err_cap) {
    sv_strlist_init(out_names);
    sv_strlist_init(out_ids);
    SvStatus st = gdrive_ensure_valid_token(gd, err_buf, err_cap);
    if (st != SV_OK) return st;

    char root_id[128] = "", game_fid[128] = "";
    if (cached_root_id && cached_root_id[0]) {
        sv_strlcpy(root_id, cached_root_id, sizeof(root_id));
    } else if (!gdrive_resolve_remote_root(gd, false, root_id, sizeof(root_id), err_buf, err_cap)) {
        return (err_buf && err_buf[0]) ? SV_ERR_NET : SV_OK;
    }
    if (!gdrive_find_or_create_folder(gd, game_id, root_id, false, game_fid, sizeof(game_fid), err_buf, err_cap)) {
        return (err_buf && err_buf[0]) ? SV_ERR_NET : SV_OK;
    }
    return gdrive_list_folder_files(gd, game_fid, out_names, out_ids, err_buf, err_cap);
}

static SvStatus gdrive_upload_game_file(SvOAuthCloudConfig *gd, const char *cached_root_id,
                                        const char *game_id, const char *filename,
                                        const char *local_file, char *err_buf, size_t err_cap) {
    SvStatus st = gdrive_ensure_valid_token(gd, err_buf, err_cap);
    if (st != SV_OK) return st;

    char root_id[128] = "", game_fid[128] = "";
    if (cached_root_id && cached_root_id[0]) {
        sv_strlcpy(root_id, cached_root_id, sizeof(root_id));
    } else if (!gdrive_resolve_remote_root(gd, true, root_id, sizeof(root_id), err_buf, err_cap)) {
        if (err_buf && !err_buf[0]) sv_strlcpy(err_buf, "Failed to create Google Drive root folder.", err_cap);
        return SV_ERR_NET;
    }
    if (!gdrive_find_or_create_folder(gd, game_id, root_id, true, game_fid, sizeof(game_fid), err_buf, err_cap)) {
        if (err_buf && !err_buf[0]) sv_strlcpy(err_buf, "Failed to create Google Drive game folder.", err_cap);
        return SV_ERR_NET;
    }

    if (gdrive_find_existing_in_parent(gd, filename, game_fid, false, nullptr, 0)) {
        return SV_ERR_CONFLICT;
    }

    char *data = nullptr;
    size_t len = 0;
    if (!sv_read_entire_file(local_file, &data, &len)) return SV_ERR_IO;

    // Multipart upload (works cleanly up to 5MB+; simple single request for saves)
    const char *boundary = "===GameSaverMultipartBoundary===";
    cJSON *meta = cJSON_CreateObject();
    cJSON_AddStringToObject(meta, "name", filename);
    cJSON *pars = cJSON_AddArrayToObject(meta, "parents");
    cJSON_AddItemToArray(pars, cJSON_CreateString(game_fid));
    char *meta_str = cJSON_PrintUnformatted(meta);
    cJSON_Delete(meta);

    char head_part[1024], tail_part[128];
    int hlen = snprintf(head_part, sizeof(head_part),
                        "--%s\r\nContent-Type: application/json; charset=UTF-8\r\n\r\n%s\r\n"
                        "--%s\r\nContent-Type: application/octet-stream\r\n\r\n",
                        boundary, meta_str, boundary);
    free(meta_str);
    int tlen = snprintf(tail_part, sizeof(tail_part), "\r\n--%s--\r\n", boundary);

    size_t total_len = (size_t)hlen + len + (size_t)tlen;
    uint8_t *payload = (uint8_t *)malloc(total_len);
    if (!payload) { free(data); return SV_ERR_IO; }
    memcpy(payload, head_part, (size_t)hlen);
    memcpy(payload + hlen, data, len);
    memcpy(payload + hlen + len, tail_part, (size_t)tlen);
    free(data);

    bool refreshed = false;
    int sc = 0;
    for (int attempt = 0; attempt < 5; ++attempt) {
        char auth[2200], ctype[128];
        snprintf(auth, sizeof(auth), "Bearer %s", gd->access_token);
        snprintf(ctype, sizeof(ctype), "multipart/related; boundary=%s", boundary);
        SvHttpHeader hdrs[2] = {{"Authorization", auth}, {"Content-Type", ctype}};
        SvHttpResponse resp;
        bool ok = sv_http_request("POST", "https://www.googleapis.com/upload/drive/v3/files?uploadType=multipart",
                                  hdrs, 2, payload, total_len, &resp);
        sc = resp.status_code;
        if (!ok) {
            if (err_buf) sv_strlcpy(err_buf, resp.error_msg[0] ? resp.error_msg : "Google Drive upload failed", err_cap);
            sv_http_response_free(&resp);
            if (attempt < 2) { Sleep(500); continue; }
            free(payload);
            return SV_ERR_NET;
        }
        if (sc == 401 && !refreshed && gd->refresh_token[0]) {
            refreshed = true;
            sv_http_response_free(&resp);
            if (sv_gdrive_refresh(gd, err_buf, err_cap) == SV_OK) continue;
            free(payload);
            return SV_ERR_AUTH;
        }
        bool rate_limited = sc == 429 ||
                            (sc == 403 && resp.body &&
                             (sv_strcasestr(resp.body, "Quota exceeded") ||
                              sv_strcasestr(resp.body, "rateLimitExceeded") ||
                              sv_strcasestr(resp.body, "userRateLimitExceeded")));
        if (rate_limited && attempt < 4) {
            sv_http_response_free(&resp);
            Sleep((DWORD)(2000 * (attempt + 1) + (GetCurrentThreadId() % 700)));
            continue;
        }
        if (sc >= 200 && sc < 300) {
            sv_http_response_free(&resp);
            free(payload);
            return SV_OK;
        }
        if (err_buf) {
            char detail[160] = "";
            if (resp.body && resp.body[0]) {
                cJSON *ej = cJSON_Parse(resp.body);
                if (ej) {
                    const cJSON *er = cJSON_GetObjectItemCaseSensitive(ej, "error");
                    const cJSON *em = cJSON_GetObjectItemCaseSensitive(er, "message");
                    if (cJSON_IsString(em) && em->valuestring) sv_strlcpy(detail, em->valuestring, sizeof(detail));
                    cJSON_Delete(ej);
                }
            }
            if (detail[0]) snprintf(err_buf, err_cap, "Google Drive upload HTTP %d: %s", sc, detail);
            else snprintf(err_buf, err_cap, "Google Drive upload HTTP %d", sc);
        }
        sv_http_response_free(&resp);
        free(payload);
        return (sc == 401 || sc == 403) ? SV_ERR_AUTH : SV_ERR_NET;
    }
    free(payload);
    return SV_ERR_NET;
}

static SvStatus gdrive_download_file(SvOAuthCloudConfig *gd, const char *file_id, const char *local_file, char *err_buf, size_t err_cap) {
    SvStatus st = gdrive_ensure_valid_token(gd, err_buf, err_cap);
    if (st != SV_OK) return st;
    char auth[2200], url[512];
    snprintf(auth, sizeof(auth), "Bearer %s", gd->access_token);
    snprintf(url, sizeof(url), "https://www.googleapis.com/drive/v3/files/%s?alt=media", file_id);
    SvHttpHeader hdrs[1] = {{"Authorization", auth}};
    int sc = 0;
    return sv_http_download_to_file(url, hdrs, 1, local_file, &sc, err_buf, err_cap) ? SV_OK : SV_ERR_NET;
}

static SvStatus webdav_list_subdirs(const SvWebDavConfig *wd, SvStrList *out_dirs) {
    sv_strlist_init(out_dirs);
    char auth[512];
    if (!build_basic_auth(wd->username, wd->password, auth, sizeof(auth))) return SV_ERR_INVALID;

    // Extract normalized path of wd->url (e.g. "/dav/SaveVault") to skip self-entry in PROPFIND Depth:1
    char root_path[512] = "";
    const char *scheme = strstr(wd->url, "://");
    const char *p_start = scheme ? strchr(scheme + 3, '/') : strchr(wd->url, '/');
    if (p_start) sv_strlcpy(root_path, p_start, sizeof(root_path));
    // DAV hrefs below are decoded before comparing against the configured URL.
    root_path[strcspn(root_path, "?#")] = '\0';
    url_decode_inplace(root_path);
    size_t rplen = strlen(root_path);
    while (rplen > 1 && root_path[rplen - 1] == '/') root_path[--rplen] = '\0';

    SvHttpHeader hdrs[3] = {
        {"Authorization", auth},
        {"Depth", "1"},
        {"Content-Type", "application/xml; charset=utf-8"}
    };
    const char *prop_xml = "<?xml version=\"1.0\" encoding=\"utf-8\"?><D:propfind xmlns:D=\"DAV:\"><D:prop><D:resourcetype/></D:prop></D:propfind>";
    SvHttpResponse resp;
    if (!sv_http_request("PROPFIND", wd->url, hdrs, 3, prop_xml, strlen(prop_xml), &resp)) {
        sv_http_response_free(&resp);
        return SV_ERR_NET;
    }
    if ((resp.status_code == 200 || resp.status_code == 207) && resp.body) {
        const char *p = resp.body;
        while (*p) {
            const char *open = sv_strcasestr(p, "href>");
            if (!open) break;
            const char *lt = open;
            while (lt > p && *lt != '<') --lt;
            const char *val_start = open + 5;
            const char *close = sv_strcasestr(val_start, "</");
            if (!close) break;

            // Check if enclosing <response> element specifies a non-collection resourcetype
            bool skip_non_dir = false;
            const char *resp_end = sv_strcasestr(close, "response>");
            if (resp_end) {
                size_t blk_len = (size_t)(resp_end - close);
                if (blk_len < 4096) {
                    char blk[4096];
                    memcpy(blk, close, blk_len);
                    blk[blk_len] = '\0';
                    if (sv_strcasestr(blk, "resourcetype") && !sv_strcasestr(blk, "collection")) {
                        skip_non_dir = true;
                    }
                }
            }

            if (*lt == '<' && !skip_non_dir) {
                size_t len = (size_t)(close - val_start);
                if (len > 0 && len < 1024) {
                    char href[1024];
                    memcpy(href, val_start, len);
                    href[len] = '\0';
                    while (len > 1 && href[len - 1] == '/') href[--len] = '\0';
                    url_decode_inplace(href);
                    const char *hpath = href;
                    const char *hs = strstr(href, "://");
                    if (hs) {
                        const char *hp = strchr(hs + 3, '/');
                        if (hp) hpath = hp;
                    }
                    bool is_self = (root_path[0] && sv_strcasecmp(hpath, root_path) == 0);
                    const char *bn = sv_path_basename(hpath);
                    if (!is_self && bn[0] && !has_archive_ext(bn)) {
                        sv_strlist_push_unique_ci(out_dirs, bn);
                    }
                }
            }
            p = close + 2;
        }
    }
    sv_http_response_free(&resp);
    return SV_OK;
}

static void onedrive_list_subdirs(SvOAuthCloudConfig *od, SvStrList *out_dirs) {
    sv_strlist_init(out_dirs);
    if (od->use_local_sync) {
        char root[SV_MAX_PATH];
        local_cloud_root(od, root, sizeof(root));
        local_cloud_list_subdirs(root, out_dirs);
        return;
    }
    if (onedrive_ensure_valid_token(od, nullptr, 0) != SV_OK) return;
    char auth[2200], url[1024], root_f[256];
    snprintf(auth, sizeof(auth), "Bearer %s", od->access_token);
    normalize_remote_folder(od, root_f, sizeof(root_f));
    snprintf(url, sizeof(url), "https://graph.microsoft.com/v1.0/me/drive/root:/%s:/children?$select=name,folder", root_f);
    SvHttpHeader hdrs[1] = {{"Authorization", auth}};
    SvHttpResponse resp;
    if (sv_http_request("GET", url, hdrs, 1, nullptr, 0, &resp) && resp.status_code >= 200 && resp.status_code < 300 && resp.body) {
        cJSON *j = cJSON_Parse(resp.body);
        if (j) {
            const cJSON *vals = cJSON_GetObjectItemCaseSensitive(j, "value");
            const cJSON *el = nullptr;
            cJSON_ArrayForEach(el, vals) {
                if (!cJSON_GetObjectItemCaseSensitive(el, "folder")) continue;
                const cJSON *nm = cJSON_GetObjectItemCaseSensitive(el, "name");
                if (cJSON_IsString(nm) && nm->valuestring) sv_strlist_push_unique_ci(out_dirs, nm->valuestring);
            }
            cJSON_Delete(j);
        }
    }
    sv_http_response_free(&resp);
}

static void gdrive_list_subdirs_with_root(SvOAuthCloudConfig *gd, const char *cached_root_id, SvStrList *out_dirs) {
    sv_strlist_init(out_dirs);
    if (gd->use_local_sync) {
        char root[SV_MAX_PATH];
        local_cloud_root(gd, root, sizeof(root));
        local_cloud_list_subdirs(root, out_dirs);
        return;
    }
    if (gdrive_ensure_valid_token(gd, nullptr, 0) != SV_OK) return;
    char root_id[128] = "";
    if (cached_root_id && cached_root_id[0]) {
        sv_strlcpy(root_id, cached_root_id, sizeof(root_id));
    } else if (!gdrive_resolve_remote_root(gd, false, root_id, sizeof(root_id), nullptr, 0)) {
        return;
    }

    char q[512], enc_q[1024], url[1536];
    snprintf(q, sizeof(q), "'%s' in parents and mimeType='application/vnd.google-apps.folder' and trashed=false", root_id);
    sv_url_encode(q, enc_q, sizeof(enc_q));
    snprintf(url, sizeof(url), "https://www.googleapis.com/drive/v3/files?q=%s&pageSize=200&fields=files(name)", enc_q);
    cJSON *j = nullptr;
    if (gdrive_http_json_req(gd, "GET", url, nullptr, &j, nullptr, nullptr, 0) && j) {
        const cJSON *files = cJSON_GetObjectItemCaseSensitive(j, "files");
        const cJSON *el = nullptr;
        cJSON_ArrayForEach(el, files) {
            const cJSON *nm = cJSON_GetObjectItemCaseSensitive(el, "name");
            if (cJSON_IsString(nm) && nm->valuestring) sv_strlist_push_unique_ci(out_dirs, nm->valuestring);
        }
    }
    if (j) cJSON_Delete(j);
}

// ======================================================================
// Unified Redundant Multi-Cloud & Configurable Concurrent Sync Pool
// ======================================================================
static const char *provider_display_name(SvCloudProvider p) {
    switch (p) {
        case SV_CLOUD_WEBDAV:   return "WebDAV";
        case SV_CLOUD_ONEDRIVE: return "OneDrive";
        case SV_CLOUD_GDRIVE:   return "Google Drive";
        default:                return "Cloud";
    }
}

static int clamp_conc(int v) {
    return (v < 1) ? 1 : (v > 16 ? 16 : v);
}

static bool is_provider_enabled(const SvConfig *cfg, SvCloudProvider p) {
    if (!cfg) return false;
    switch (p) {
        case SV_CLOUD_WEBDAV:   return cfg->webdav.enabled;
        case SV_CLOUD_ONEDRIVE: return cfg->onedrive.enabled;
        case SV_CLOUD_GDRIVE:   return cfg->gdrive.enabled;
        default:                return false;
    }
}

static int select_target_providers(const SvConfig *cfg, SvCloudProvider filter, SvCloudProvider out[3]) {
    static const SvCloudProvider kAll[3] = {SV_CLOUD_WEBDAV, SV_CLOUD_ONEDRIVE, SV_CLOUD_GDRIVE};
    if (!cfg) return 0;
    if (filter != SV_CLOUD_NONE) {
        if (is_provider_enabled(cfg, filter)) {
            out[0] = filter;
            return 1;
        }
        return 0;
    }
    if (cfg->redundant_cloud_backup) {
        int n = 0;
        for (int i = 0; i < 3; ++i) {
            if (is_provider_enabled(cfg, kAll[i])) out[n++] = kAll[i];
        }
        return n;
    }
    if (cfg->active_cloud != SV_CLOUD_NONE && is_provider_enabled(cfg, cfg->active_cloud)) {
        out[0] = cfg->active_cloud;
        return 1;
    }
    for (int i = 0; i < 3; ++i) {
        if (is_provider_enabled(cfg, kAll[i])) {
            out[0] = kAll[i];
            return 1;
        }
    }
    return 0;
}

typedef struct ProviderSyncSlot {
    SvCloudProvider provider;
    SvStatus st;
    char err[256];
    int up;
    int down;
    int deleted;
} ProviderSyncSlot;

typedef struct CloudUploadTask {
    int slot_idx;
    int game_prog_idx;
    char game_id[SV_MAX_ID];
    const SvBackupVersion *ver;
} CloudUploadTask;

typedef struct CloudDownloadTask {
    int slot_idx;
    int game_prog_idx;
    char game_id[SV_MAX_ID];
    char rname[SV_MAX_NAME];
    char remote_id[128];
    char ver_id[64];
} CloudDownloadTask;

typedef struct CloudDeleteTask {
    int slot_idx;
    char game_id[SV_MAX_ID];
    char rname[SV_MAX_NAME];
    char remote_id[128];
} CloudDeleteTask;

typedef struct GameProgressEntry {
    char game_id[SV_MAX_ID];
    char game_title[SV_MAX_NAME];
    int total_ops;
    int done_ops;
} GameProgressEntry;

typedef struct CloudPoolCtx {
    SvConfig *cfg;
    const char *tmp_dir;
    const char *mode_label;
    ProviderSyncSlot *slots;
    SRWLOCK stat_lock;
    SvProgressFn prog_fn;
    void *prog_ctx;
    char gdrive_root_id[128];
    SvStrList gdrive_sub_names;
    SvStrList gdrive_sub_ids;
    bool gdrive_subs_loaded;
    GameProgressEntry *gitems;
    size_t gitem_count;
    size_t gitem_cap;
    int total_games;
    int done_games;
    int total_ops;
    int done_ops;
    CloudUploadTask *up_tasks;
    size_t up_count;
    size_t up_cap;
    volatile LONG next_up;
    CloudDownloadTask *dl_tasks;
    size_t dl_count;
    size_t dl_cap;
    volatile LONG next_dl;
    CloudDeleteTask *del_tasks;
    size_t del_count;
    size_t del_cap;
    volatile LONG next_del;
} CloudPoolCtx;

static int get_or_add_game_progress(CloudPoolCtx *ctx, const char *game_id, const char *title) {
    for (size_t i = 0; i < ctx->gitem_count; ++i) {
        if (sv_strcasecmp(ctx->gitems[i].game_id, game_id) == 0) {
            if (title && title[0] && sv_strcasecmp(ctx->gitems[i].game_title, game_id) == 0) {
                sv_strlcpy(ctx->gitems[i].game_title, title, sizeof(ctx->gitems[i].game_title));
            }
            return (int)i;
        }
    }
    if (ctx->gitem_count == ctx->gitem_cap) {
        size_t ncap = ctx->gitem_cap ? ctx->gitem_cap * 2 : 16;
        GameProgressEntry *nb = (GameProgressEntry *)realloc(ctx->gitems, ncap * sizeof(GameProgressEntry));
        if (!nb) return -1;
        ctx->gitems = nb;
        ctx->gitem_cap = ncap;
    }
    int idx = (int)ctx->gitem_count++;
    GameProgressEntry *ge = &ctx->gitems[idx];
    memset(ge, 0, sizeof(*ge));
    sv_strlcpy(ge->game_id, game_id, sizeof(ge->game_id));
    sv_strlcpy(ge->game_title, (title && title[0]) ? title : game_id, sizeof(ge->game_title));
    return idx;
}

static void emit_cloud_progress(CloudPoolCtx *ctx, SvProgressPhase phase, int game_prog_idx, SvCloudProvider prov) {
    if (!ctx->prog_fn) return;
    SvProgressInfo info = {0};
    AcquireSRWLockShared(&ctx->stat_lock);
    info.phase = phase;
    sv_strlcpy(info.mode_label, ctx->mode_label ? ctx->mode_label : "云端操作", sizeof(info.mode_label));
    if (game_prog_idx >= 0 && (size_t)game_prog_idx < ctx->gitem_count) {
        sv_strlcpy(info.cur_game_title, ctx->gitems[game_prog_idx].game_title, sizeof(info.cur_game_title));
        info.cur_done = ctx->gitems[game_prog_idx].done_ops;
        info.cur_total = ctx->gitems[game_prog_idx].total_ops;
    }
    sv_strlcpy(info.cur_provider, provider_display_name(prov), sizeof(info.cur_provider));
    info.overall_games_done = ctx->done_games;
    info.overall_games_total = ctx->total_games;
    info.overall_items_done = ctx->done_ops;
    info.overall_items_total = ctx->total_ops;
    ReleaseSRWLockShared(&ctx->stat_lock);
    ctx->prog_fn(ctx->prog_ctx, &info);
}

static void mark_game_op_done(CloudPoolCtx *ctx, SvProgressPhase phase, int game_prog_idx, SvCloudProvider prov) {
    AcquireSRWLockExclusive(&ctx->stat_lock);
    ctx->done_ops += 1;
    if (game_prog_idx >= 0 && (size_t)game_prog_idx < ctx->gitem_count) {
        GameProgressEntry *ge = &ctx->gitems[game_prog_idx];
        ge->done_ops += 1;
        if (ge->done_ops == ge->total_ops) {
            ctx->done_games += 1;
        }
    }
    ReleaseSRWLockExclusive(&ctx->stat_lock);
    emit_cloud_progress(ctx, phase, game_prog_idx, prov);
}

static void record_slot_error(CloudPoolCtx *ctx, int slot_idx, SvStatus st, const char *err_msg) {
    AcquireSRWLockExclusive(&ctx->stat_lock);
    ProviderSyncSlot *s = &ctx->slots[slot_idx];
    if (s->st == SV_OK) {
        s->st = st;
        if (err_msg && err_msg[0]) sv_strlcpy(s->err, err_msg, sizeof(s->err));
    }
    ReleaseSRWLockExclusive(&ctx->stat_lock);
}

static bool enqueue_upload_task(CloudPoolCtx *ctx, int slot_idx, int game_prog_idx, const char *game_id, const SvBackupVersion *ver) {
    if (ctx->up_count == ctx->up_cap) {
        size_t ncap = ctx->up_cap ? ctx->up_cap * 2 : 32;
        CloudUploadTask *nb = (CloudUploadTask *)realloc(ctx->up_tasks, ncap * sizeof(CloudUploadTask));
        if (!nb) return false;
        ctx->up_tasks = nb;
        ctx->up_cap = ncap;
    }
    CloudUploadTask *t = &ctx->up_tasks[ctx->up_count++];
    memset(t, 0, sizeof(*t));
    t->slot_idx = slot_idx;
    t->game_prog_idx = game_prog_idx;
    sv_strlcpy(t->game_id, game_id, sizeof(t->game_id));
    t->ver = ver;
    if (game_prog_idx >= 0 && (size_t)game_prog_idx < ctx->gitem_count) {
        ctx->gitems[game_prog_idx].total_ops += 1;
    }
    return true;
}

static bool enqueue_download_task(CloudPoolCtx *ctx, int slot_idx, int game_prog_idx, const char *game_id,
                                  const char *rname, const char *remote_id, const char *ver_id) {
    if (ctx->dl_count == ctx->dl_cap) {
        size_t ncap = ctx->dl_cap ? ctx->dl_cap * 2 : 32;
        CloudDownloadTask *nb = (CloudDownloadTask *)realloc(ctx->dl_tasks, ncap * sizeof(CloudDownloadTask));
        if (!nb) return false;
        ctx->dl_tasks = nb;
        ctx->dl_cap = ncap;
    }
    CloudDownloadTask *t = &ctx->dl_tasks[ctx->dl_count++];
    memset(t, 0, sizeof(*t));
    t->slot_idx = slot_idx;
    t->game_prog_idx = game_prog_idx;
    sv_strlcpy(t->game_id, game_id, sizeof(t->game_id));
    sv_strlcpy(t->rname, rname, sizeof(t->rname));
    if (remote_id) sv_strlcpy(t->remote_id, remote_id, sizeof(t->remote_id));
    sv_strlcpy(t->ver_id, ver_id, sizeof(t->ver_id));
    if (game_prog_idx >= 0 && (size_t)game_prog_idx < ctx->gitem_count) {
        ctx->gitems[game_prog_idx].total_ops += 1;
    }
    return true;
}

static bool enqueue_delete_task(CloudPoolCtx *ctx, int slot_idx, const char *game_id,
                                const char *rname, const char *remote_id) {
    if (ctx->del_count == ctx->del_cap) {
        size_t ncap = ctx->del_cap ? ctx->del_cap * 2 : 32;
        CloudDeleteTask *nb = (CloudDeleteTask *)realloc(ctx->del_tasks, ncap * sizeof(CloudDeleteTask));
        if (!nb) return false;
        ctx->del_tasks = nb;
        ctx->del_cap = ncap;
    }
    CloudDeleteTask *t = &ctx->del_tasks[ctx->del_count++];
    memset(t, 0, sizeof(*t));
    t->slot_idx = slot_idx;
    sv_strlcpy(t->game_id, game_id, sizeof(t->game_id));
    sv_strlcpy(t->rname, rname, sizeof(t->rname));
    if (remote_id) sv_strlcpy(t->remote_id, remote_id, sizeof(t->remote_id));
    return true;
}

static DWORD WINAPI cloud_upload_worker(LPVOID param) {
    CloudPoolCtx *ctx = (CloudPoolCtx *)param;
    DWORD pid = GetCurrentProcessId();
    DWORD tid = GetCurrentThreadId();
    for (;;) {
        LONG idx = InterlockedIncrement(&ctx->next_up) - 1;
        if (idx < 0 || (size_t)idx >= ctx->up_count) break;
        const CloudUploadTask *t = &ctx->up_tasks[idx];
        SvCloudProvider p = ctx->slots[t->slot_idx].provider;

        emit_cloud_progress(ctx, SV_PROG_CLOUD_UPLOAD, t->game_prog_idx, p);

        char zip_name[64], uniq_name[256], local_zip[SV_MAX_PATH], rel_path[512], terr[256] = "";
        HANDLE permit = sv_acquire_work_slot("Upload", ctx->cfg->cloud_upload_concurrency);
        if (!permit) {
            record_slot_error(ctx, t->slot_idx, SV_ERR_IO, "无法获取上传并发槽");
            mark_game_op_done(ctx, SV_PROG_CLOUD_UPLOAD, t->game_prog_idx, p);
            continue;
        }
        snprintf(zip_name, sizeof(zip_name), "%s.zip", t->ver->version_id);
        snprintf(uniq_name, sizeof(uniq_name), "up_%lu_%lu_%ld_%.40s_%.120s",
                 (unsigned long)pid, (unsigned long)tid, idx, t->game_id, zip_name);
        sv_path_join(local_zip, sizeof(local_zip), ctx->tmp_dir, uniq_name);
        if (!sv_pack_version_zip(t->ver, local_zip)) {
            sv_remove_tree(local_zip);
            record_slot_error(ctx, t->slot_idx, SV_ERR_IO, "无法打包本地备份版本");
            sv_release_work_slot(permit);
            mark_game_op_done(ctx, SV_PROG_CLOUD_UPLOAD, t->game_prog_idx, p);
            continue;
        }

        snprintf(rel_path, sizeof(rel_path), "%s/%s", t->game_id, zip_name);
        SvStatus ust = SV_OK;
        if (p == SV_CLOUD_WEBDAV) {
            ust = sv_webdav_upload_file(&ctx->cfg->webdav, rel_path, local_zip, terr, sizeof(terr));
        } else if (p == SV_CLOUD_ONEDRIVE) {
            ust = ctx->cfg->onedrive.use_local_sync
                ? local_cloud_upload_file(&ctx->cfg->onedrive, rel_path, local_zip, terr, sizeof(terr))
                : onedrive_upload_file(&ctx->cfg->onedrive, rel_path, local_zip, terr, sizeof(terr));
        } else if (p == SV_CLOUD_GDRIVE) {
            ust = ctx->cfg->gdrive.use_local_sync
                ? local_cloud_upload_file(&ctx->cfg->gdrive, rel_path, local_zip, terr, sizeof(terr))
                : gdrive_upload_game_file(&ctx->cfg->gdrive, ctx->gdrive_root_id, t->game_id, zip_name, local_zip, terr, sizeof(terr));
        }
        sv_remove_tree(local_zip);
        if (ust == SV_OK) {
            AcquireSRWLockExclusive(&ctx->stat_lock);
            ctx->slots[t->slot_idx].up += 1;
            ReleaseSRWLockExclusive(&ctx->stat_lock);
        } else if (ust != SV_ERR_CONFLICT) {
            record_slot_error(ctx, t->slot_idx, ust, terr);
        }
        sv_release_work_slot(permit);
        mark_game_op_done(ctx, SV_PROG_CLOUD_UPLOAD, t->game_prog_idx, p);
    }
    return 0;
}

static DWORD WINAPI cloud_download_worker(LPVOID param) {
    CloudPoolCtx *ctx = (CloudPoolCtx *)param;
    DWORD pid = GetCurrentProcessId();
    DWORD tid = GetCurrentThreadId();
    for (;;) {
        LONG idx = InterlockedIncrement(&ctx->next_dl) - 1;
        if (idx < 0 || (size_t)idx >= ctx->dl_count) break;
        const CloudDownloadTask *t = &ctx->dl_tasks[idx];
        SvCloudProvider p = ctx->slots[t->slot_idx].provider;

        emit_cloud_progress(ctx, SV_PROG_CLOUD_DOWNLOAD, t->game_prog_idx, p);

        // Skip downloading over network if already present locally (e.g. pulled by another provider)
        char gdir[SV_MAX_PATH], vdir[SV_MAX_PATH], info_p[SV_MAX_PATH];
        sv_path_join(gdir, sizeof(gdir), ctx->cfg->backup_dir, t->game_id);
        sv_path_join(vdir, sizeof(vdir), gdir, t->ver_id);
        sv_path_join(info_p, sizeof(info_p), vdir, "backup_info.json");
        if (sv_file_exists(info_p)) {
            mark_game_op_done(ctx, SV_PROG_CLOUD_DOWNLOAD, t->game_prog_idx, p);
            continue;
        }
        HANDLE permit = sv_acquire_work_slot("Download", ctx->cfg->cloud_download_concurrency);
        if (!permit) {
            record_slot_error(ctx, t->slot_idx, SV_ERR_IO, "无法获取下载并发槽");
            mark_game_op_done(ctx, SV_PROG_CLOUD_DOWNLOAD, t->game_prog_idx, p);
            continue;
        }

        char uniq_name[256], local_zip[SV_MAX_PATH], rel_path[512], terr[256] = "";
        snprintf(uniq_name, sizeof(uniq_name), "dl_%lu_%lu_%ld_%.40s_%.120s",
                 (unsigned long)pid, (unsigned long)tid, idx, t->game_id, t->rname);
        sv_path_join(local_zip, sizeof(local_zip), ctx->tmp_dir, uniq_name);
        snprintf(rel_path, sizeof(rel_path), "%s/%s", t->game_id, t->rname);

        SvStatus dst = SV_OK;
        if (p == SV_CLOUD_WEBDAV) {
            dst = sv_webdav_download_file(&ctx->cfg->webdav, rel_path, local_zip, terr, sizeof(terr));
        } else if (p == SV_CLOUD_ONEDRIVE) {
            dst = ctx->cfg->onedrive.use_local_sync
                ? local_cloud_download_file(&ctx->cfg->onedrive, rel_path, local_zip, terr, sizeof(terr))
                : onedrive_download_file(&ctx->cfg->onedrive, rel_path, local_zip, terr, sizeof(terr));
        } else if (p == SV_CLOUD_GDRIVE) {
            if (ctx->cfg->gdrive.use_local_sync) {
                dst = local_cloud_download_file(&ctx->cfg->gdrive, rel_path, local_zip, terr, sizeof(terr));
            } else if (t->remote_id[0]) {
                dst = gdrive_download_file(&ctx->cfg->gdrive, t->remote_id, local_zip, terr, sizeof(terr));
            } else {
                dst = SV_ERR_NOT_FOUND;
            }
        }
        if (dst == SV_OK) {
            if (sv_unpack_version_zip(local_zip, ctx->cfg->backup_dir, t->game_id, t->ver_id)) {
                AcquireSRWLockExclusive(&ctx->stat_lock);
                ctx->slots[t->slot_idx].down += 1;
                ReleaseSRWLockExclusive(&ctx->stat_lock);
            } else if (!sv_file_exists(info_p)) {
                record_slot_error(ctx, t->slot_idx, SV_ERR_IO, "下载的备份包无效或无法写入本地目录");
            }
        } else {
            record_slot_error(ctx, t->slot_idx, dst, terr);
        }
        sv_remove_tree(local_zip);
        sv_release_work_slot(permit);
        mark_game_op_done(ctx, SV_PROG_CLOUD_DOWNLOAD, t->game_prog_idx, p);
    }
    return 0;
}

static DWORD WINAPI cloud_delete_worker(LPVOID param) {
    CloudPoolCtx *ctx = (CloudPoolCtx *)param;
    for (;;) {
        LONG idx = InterlockedIncrement(&ctx->next_del) - 1;
        if (idx < 0 || (size_t)idx >= ctx->del_count) break;
        const CloudDeleteTask *t = &ctx->del_tasks[idx];
        AcquireSRWLockShared(&ctx->stat_lock);
        SvStatus slot_st = ctx->slots[t->slot_idx].st;
        SvCloudProvider p = ctx->slots[t->slot_idx].provider;
        ReleaseSRWLockShared(&ctx->stat_lock);
        if (slot_st != SV_OK) continue;

        char rel_path[512], derr[256] = "";
        snprintf(rel_path, sizeof(rel_path), "%s/%s", t->game_id, t->rname);
        SvStatus dst = SV_OK;
        if (p == SV_CLOUD_WEBDAV) {
            dst = webdav_delete_file(&ctx->cfg->webdav, rel_path, derr, sizeof(derr));
        } else if (p == SV_CLOUD_ONEDRIVE) {
            dst = ctx->cfg->onedrive.use_local_sync
                ? local_cloud_delete_file(&ctx->cfg->onedrive, rel_path, derr, sizeof(derr))
                : onedrive_delete_file(&ctx->cfg->onedrive, rel_path, derr, sizeof(derr));
        } else if (p == SV_CLOUD_GDRIVE) {
            if (ctx->cfg->gdrive.use_local_sync) {
                dst = local_cloud_delete_file(&ctx->cfg->gdrive, rel_path, derr, sizeof(derr));
            } else if (t->remote_id[0]) {
                dst = gdrive_delete_file_id(&ctx->cfg->gdrive, t->remote_id, derr, sizeof(derr));
            }
        }
        if (dst == SV_OK) {
            AcquireSRWLockExclusive(&ctx->stat_lock);
            ctx->slots[t->slot_idx].deleted += 1;
            ReleaseSRWLockExclusive(&ctx->stat_lock);
        }
    }
    return 0;
}

static int cmp_cloud_ver_str_asc(const void *a, const void *b) {
    const char *sa = *(const char *const *)a;
    const char *sb = *(const char *const *)b;
    return sv_compare_version_ids_asc(sa, sb);
}

static bool extract_archive_ver_id(const char *rname, char *ver_id, size_t cap) {
    if (!rname || !ver_id || cap == 0) return false;
    size_t rl = strlen(rname);
    if (rl <= 4) return false;
    size_t vlen = rl - 4;
    if (vlen >= cap) return false;
    memcpy(ver_id, rname, vlen);
    ver_id[vlen] = '\0';
    return true;
}

static void inspect_game_for_provider(CloudPoolCtx *ctx, int slot_idx, SvSyncMode mode,
                                      const char *game_id, const SvBackupGameGroup *local_grp) {
    SvCloudProvider p = ctx->slots[slot_idx].provider;
    SvStrList remote_names, remote_ids;
    sv_strlist_init(&remote_names);
    sv_strlist_init(&remote_ids);
    char lerr[256] = "";
    SvStatus st = SV_OK;

    if (p == SV_CLOUD_WEBDAV) {
        st = sv_webdav_list_files(&ctx->cfg->webdav, game_id, &remote_names, lerr, sizeof(lerr));
    } else if (p == SV_CLOUD_ONEDRIVE) {
        st = ctx->cfg->onedrive.use_local_sync
            ? local_cloud_list_files(&ctx->cfg->onedrive, game_id, &remote_names)
            : onedrive_list_files(&ctx->cfg->onedrive, game_id, &remote_names, lerr, sizeof(lerr));
    } else if (p == SV_CLOUD_GDRIVE) {
        if (ctx->cfg->gdrive.use_local_sync) {
            st = local_cloud_list_files(&ctx->cfg->gdrive, game_id, &remote_names);
        } else if (ctx->gdrive_subs_loaded) {
            const char *found_fid = nullptr;
            for (size_t i = 0; i < ctx->gdrive_sub_names.count; ++i) {
                if (sv_strcasecmp(ctx->gdrive_sub_names.items[i], game_id) == 0) {
                    found_fid = ctx->gdrive_sub_ids.items[i];
                    break;
                }
            }
            if (found_fid && found_fid[0]) {
                st = gdrive_list_folder_files(&ctx->cfg->gdrive, found_fid, &remote_names, &remote_ids, lerr, sizeof(lerr));
            }
        } else {
            st = gdrive_list_game_files_with_root(&ctx->cfg->gdrive, ctx->gdrive_root_id, game_id, &remote_names, &remote_ids, lerr, sizeof(lerr));
        }
    }
    if (st != SV_OK) {
        record_slot_error(ctx, slot_idx, st, lerr);
        sv_strlist_free(&remote_names);
        sv_strlist_free(&remote_ids);
        return;
    }

    int max_keep = ctx->cfg->max_backups;
    SvStrList keep_vers, candidates, seen_remote_vers;
    sv_strlist_init(&keep_vers);
    sv_strlist_init(&candidates);
    sv_strlist_init(&seen_remote_vers);

    if (max_keep > 0) {
        if (local_grp) {
            for (size_t i = 0; i < local_grp->version_count; ++i) {
                const char *vid = local_grp->versions[i].version_id;
                if (local_grp->versions[i].is_permanent) {
                    sv_strlist_push_unique_ci(&keep_vers, vid);
                } else if (sv_is_timestamp_version_id(vid)) {
                    sv_strlist_push_unique_ci(&candidates, vid);
                }
            }
        }
        for (size_t r = 0; r < remote_names.count; ++r) {
            char vid[64] = "";
            if (!extract_archive_ver_id(remote_names.items[r], vid, sizeof(vid))) continue;
            if (sv_is_timestamp_version_id(vid) && !sv_strlist_contains_ci(&keep_vers, vid)) {
                sv_strlist_push_unique_ci(&candidates, vid);
            }
        }
        if (candidates.count > 1) {
            qsort(candidates.items, candidates.count, sizeof(char *), cmp_cloud_ver_str_asc);
        }
        size_t start = (candidates.count > (size_t)max_keep) ? (candidates.count - (size_t)max_keep) : 0;
        for (size_t i = start; i < candidates.count; ++i) {
            sv_strlist_push_unique_ci(&keep_vers, candidates.items[i]);
        }
    }

    const char *gtitle = (local_grp && local_grp->game_title[0]) ? local_grp->game_title : game_id;
    int gprog_idx = -1;

    if (local_grp) {
        for (size_t i = 0; i < local_grp->version_count; ++i) {
            const char *vid = local_grp->versions[i].version_id;
            if (max_keep > 0 && !local_grp->versions[i].is_permanent &&
                sv_is_timestamp_version_id(vid) && !sv_strlist_contains_ci(&keep_vers, vid)) {
                continue;
            }
            char zip_name[64], svb_name[64];
            snprintf(zip_name, sizeof(zip_name), "%s.zip", vid);
            snprintf(svb_name, sizeof(svb_name), "%s.svb", vid);
            if (sv_strlist_contains_ci(&remote_names, zip_name) || sv_strlist_contains_ci(&remote_names, svb_name)) {
                continue;
            }
            if (gprog_idx < 0) gprog_idx = get_or_add_game_progress(ctx, game_id, gtitle);
            if (!enqueue_upload_task(ctx, slot_idx, gprog_idx, game_id, &local_grp->versions[i]))
                record_slot_error(ctx, slot_idx, SV_ERR_IO, "无法分配上传队列");
        }
    }

    for (size_t r = 0; r < remote_names.count; ++r) {
        const char *rname = remote_names.items[r];
        char ver_id[64] = "";
        if (!extract_archive_ver_id(rname, ver_id, sizeof(ver_id))) continue;
        const char *rid = (r < remote_ids.count) ? remote_ids.items[r] : "";

        if (sv_strlist_contains_ci(&seen_remote_vers, ver_id)) {
            enqueue_delete_task(ctx, slot_idx, game_id, rname, rid);
            continue;
        }
        sv_strlist_push_unique_ci(&seen_remote_vers, ver_id);

        if (max_keep > 0 && sv_is_timestamp_version_id(ver_id) && !sv_strlist_contains_ci(&keep_vers, ver_id)) {
            enqueue_delete_task(ctx, slot_idx, game_id, rname, rid);
            continue;
        }

        if (mode == SV_SYNC_BIDIRECTIONAL) {
            bool has_local = false;
            if (local_grp) {
                for (size_t i = 0; i < local_grp->version_count; ++i) {
                    if (sv_strcasecmp(local_grp->versions[i].version_id, ver_id) == 0) { has_local = true; break; }
                }
            }
            if (has_local) continue;
            if (gprog_idx < 0) gprog_idx = get_or_add_game_progress(ctx, game_id, gtitle);
            if (!enqueue_download_task(ctx, slot_idx, gprog_idx, game_id, rname, rid, ver_id))
                record_slot_error(ctx, slot_idx, SV_ERR_IO, "无法分配下载队列");
        }
    }

    sv_strlist_free(&keep_vers);
    sv_strlist_free(&candidates);
    sv_strlist_free(&seen_remote_vers);
    sv_strlist_free(&remote_names);
    sv_strlist_free(&remote_ids);
}

static void run_worker_pool(LPTHREAD_START_ROUTINE fn, LPVOID param, size_t task_count, int configured_conc) {
    if (task_count == 0) return;
    int conc = clamp_conc(configured_conc);
    size_t nw = task_count < (size_t)conc ? task_count : (size_t)conc;
    if (nw <= 1) {
        fn(param);
        return;
    }
    HANDLE hs[16] = {0};
    for (size_t i = 1; i < nw; ++i) {
        hs[i] = CreateThread(nullptr, 0, fn, param, 0, nullptr);
    }
    fn(param);
    for (size_t i = 1; i < nw; ++i) {
        if (hs[i]) {
            WaitForSingleObject(hs[i], INFINITE);
            CloseHandle(hs[i]);
        }
    }
}

static SvStatus execute_cloud_sync_pool(SvConfig *cfg, SvCloudProvider provider_filter, SvSyncMode mode,
                                        const char *single_game_id, const SvBackupGameGroup *groups, size_t gcount,
                                        const SvBackupGameGroup *single_grp, const char *scope_label,
                                        SvProgressFn prog_fn, void *prog_ctx,
                                        int *out_uploaded, int *out_downloaded, char *err_buf, size_t err_cap) {
    SvCloudProvider selected[3] = {0};
    int n_slots = select_target_providers(cfg, provider_filter, selected);
    if (n_slots == 0) {
        if (err_buf) sv_strlcpy(err_buf, "未启用任何网盘，请先在「云端同步」开启至少一个网盘", err_cap);
        return SV_ERR_INVALID;
    }

    char appdata[SV_MAX_PATH], tmp_dir[SV_MAX_PATH];
    sv_get_appdata_dir(appdata, sizeof(appdata));
    sv_path_join(tmp_dir, sizeof(tmp_dir), appdata, "SyncTemp");
    sv_ensure_dir(tmp_dir);

    uint64_t od_exp_before = cfg->onedrive.expires_at_unix;
    uint64_t gd_exp_before = cfg->gdrive.expires_at_unix;

    const char *mname = (mode == SV_SYNC_INCREMENTAL) ? "云端备份 (仅上传)" : "云端同步 (双向)";
    ProviderSyncSlot slots[3] = {0};
    CloudPoolCtx ctx = {
        .cfg = cfg,
        .tmp_dir = tmp_dir,
        .mode_label = mname,
        .slots = slots,
        .stat_lock = SRWLOCK_INIT,
        .prog_fn = prog_fn,
        .prog_ctx = prog_ctx,
    };

    // 1. Preflight tokens & list files per enabled provider to build upload/download queues
    int total_scan_games = single_game_id ? 1 : (int)(gcount > 0 ? gcount : 1);
    for (int s = 0; s < n_slots; ++s) {
        slots[s].provider = selected[s];
        slots[s].st = SV_OK;

        if (selected[s] == SV_CLOUD_ONEDRIVE && !cfg->onedrive.use_local_sync) {
            SvStatus tst = onedrive_ensure_valid_token(&cfg->onedrive, slots[s].err, sizeof(slots[s].err));
            if (tst != SV_OK) { slots[s].st = tst; continue; }
        } else if (selected[s] == SV_CLOUD_GDRIVE && !cfg->gdrive.use_local_sync) {
            SvStatus tst = gdrive_ensure_valid_token(&cfg->gdrive, slots[s].err, sizeof(slots[s].err));
            if (tst != SV_OK) { slots[s].st = tst; continue; }
            bool need_create = (single_grp && single_grp->version_count > 0) || (!single_game_id && gcount > 0);
            if (!gdrive_resolve_remote_root(&cfg->gdrive, need_create, ctx.gdrive_root_id, sizeof(ctx.gdrive_root_id),
                                            slots[s].err, sizeof(slots[s].err))) {
                if (slots[s].err[0]) { slots[s].st = SV_ERR_NET; continue; }
            }
            if (!single_game_id && ctx.gdrive_root_id[0]) {
                if (!gdrive_load_root_subdirs(&cfg->gdrive, ctx.gdrive_root_id,
                                              &ctx.gdrive_sub_names, &ctx.gdrive_sub_ids,
                                              slots[s].err, sizeof(slots[s].err))) {
                    slots[s].st = SV_ERR_NET;
                    continue;
                }
                ctx.gdrive_subs_loaded = true;
            }
        }

        if (single_game_id) {
            if (prog_fn) {
                SvProgressInfo pinfo = {0};
                pinfo.phase = SV_PROG_CLOUD_SCAN;
                sv_strlcpy(pinfo.mode_label, mname, sizeof(pinfo.mode_label));
                sv_strlcpy(pinfo.cur_game_title, (single_grp && single_grp->game_title[0]) ? single_grp->game_title : single_game_id, sizeof(pinfo.cur_game_title));
                sv_strlcpy(pinfo.cur_provider, provider_display_name(selected[s]), sizeof(pinfo.cur_provider));
                pinfo.cur_done = s + 1;
                pinfo.cur_total = n_slots;
                pinfo.overall_games_done = 0;
                pinfo.overall_games_total = 1;
                pinfo.overall_items_done = s;
                pinfo.overall_items_total = n_slots;
                prog_fn(prog_ctx, &pinfo);
            }
            inspect_game_for_provider(&ctx, s, mode, single_game_id, single_grp);
        } else {
            for (size_t g = 0; g < gcount; ++g) {
                if (prog_fn) {
                    SvProgressInfo pinfo = {0};
                    pinfo.phase = SV_PROG_CLOUD_SCAN;
                    sv_strlcpy(pinfo.mode_label, mname, sizeof(pinfo.mode_label));
                    sv_strlcpy(pinfo.cur_game_title, groups[g].game_title[0] ? groups[g].game_title : groups[g].game_id, sizeof(pinfo.cur_game_title));
                    sv_strlcpy(pinfo.cur_provider, provider_display_name(selected[s]), sizeof(pinfo.cur_provider));
                    pinfo.cur_done = s + 1;
                    pinfo.cur_total = n_slots;
                    pinfo.overall_games_done = (int)g;
                    pinfo.overall_games_total = total_scan_games;
                    pinfo.overall_items_done = s * total_scan_games + (int)g;
                    pinfo.overall_items_total = n_slots * total_scan_games;
                    prog_fn(prog_ctx, &pinfo);
                }
                inspect_game_for_provider(&ctx, s, mode, groups[g].game_id, &groups[g]);
            }
            if (mode == SV_SYNC_BIDIRECTIONAL || cfg->max_backups > 0) {
                SvStrList rdirs;
                sv_strlist_init(&rdirs);
                const SvStrList *rlist = &rdirs;
                if (selected[s] == SV_CLOUD_WEBDAV) webdav_list_subdirs(&cfg->webdav, &rdirs);
                else if (selected[s] == SV_CLOUD_ONEDRIVE) onedrive_list_subdirs(&cfg->onedrive, &rdirs);
                else if (selected[s] == SV_CLOUD_GDRIVE) {
                    if (ctx.gdrive_subs_loaded) rlist = &ctx.gdrive_sub_names;
                    else gdrive_list_subdirs_with_root(&cfg->gdrive, ctx.gdrive_root_id, &rdirs);
                }
                for (size_t r = 0; r < rlist->count; ++r) {
                    bool seen_local = false;
                    for (size_t g = 0; g < gcount; ++g) {
                        if (sv_strcasecmp(groups[g].game_id, rlist->items[r]) == 0) { seen_local = true; break; }
                    }
                    if (!seen_local) {
                        inspect_game_for_provider(&ctx, s, mode, rlist->items[r], nullptr);
                    }
                }
                sv_strlist_free(&rdirs);
            }
        }
    }

    ctx.total_games = (int)ctx.gitem_count;
    ctx.done_games = 0;
    ctx.total_ops = (int)(ctx.up_count + (mode == SV_SYNC_BIDIRECTIONAL ? ctx.dl_count : 0));
    ctx.done_ops = 0;

    if (prog_fn && ctx.total_ops > 0) {
        int first_g = (ctx.up_count > 0) ? ctx.up_tasks[0].game_prog_idx : ctx.dl_tasks[0].game_prog_idx;
        SvCloudProvider first_p = (ctx.up_count > 0) ? slots[ctx.up_tasks[0].slot_idx].provider : slots[ctx.dl_tasks[0].slot_idx].provider;
        emit_cloud_progress(&ctx, ctx.up_count > 0 ? SV_PROG_CLOUD_UPLOAD : SV_PROG_CLOUD_DOWNLOAD, first_g, first_p);
    }

    // 2. Concurrent Upload Pool (governed by cfg->cloud_upload_concurrency)
    run_worker_pool(cloud_upload_worker, &ctx, ctx.up_count, cfg->cloud_upload_concurrency);

    // 3. Concurrent Download Pool (governed by cfg->cloud_download_concurrency, bidirectional only)
    if (mode == SV_SYNC_BIDIRECTIONAL) {
        run_worker_pool(cloud_download_worker, &ctx, ctx.dl_count, cfg->cloud_download_concurrency);
    }

    // 4. Prune old/excess remote backups only for slots whose upload/download succeeded
    if (ctx.del_count > 0) {
        run_worker_pool(cloud_delete_worker, &ctx, ctx.del_count, cfg->cloud_upload_concurrency);
    }

    int total_down = 0;
    for (int i = 0; i < n_slots; ++i) total_down += slots[i].down;
    if (total_down > 0 && cfg->max_backups > 0) {
        sv_prune_all_backups(cfg);
    }

    if (prog_fn && ctx.total_ops == 0) {
        SvProgressInfo pinfo = {0};
        pinfo.phase = SV_PROG_CLOUD_SCAN;
        sv_strlcpy(pinfo.mode_label, mname, sizeof(pinfo.mode_label));
        sv_strlcpy(pinfo.cur_game_title, "云端已是最新", sizeof(pinfo.cur_game_title));
        sv_strlcpy(pinfo.cur_provider, provider_display_name(selected[n_slots - 1]), sizeof(pinfo.cur_provider));
        pinfo.cur_done = n_slots;
        pinfo.cur_total = n_slots;
        pinfo.overall_games_done = total_scan_games;
        pinfo.overall_games_total = total_scan_games;
        pinfo.overall_items_done = n_slots * total_scan_games;
        pinfo.overall_items_total = n_slots * total_scan_games;
        prog_fn(prog_ctx, &pinfo);
    }

    free(ctx.up_tasks);
    free(ctx.dl_tasks);
    free(ctx.del_tasks);
    free(ctx.gitems);
    sv_strlist_free(&ctx.gdrive_sub_names);
    sv_strlist_free(&ctx.gdrive_sub_ids);
    if (cfg->onedrive.expires_at_unix != od_exp_before || cfg->gdrive.expires_at_unix != gd_exp_before) {
        sv_config_save(cfg, nullptr);
    }

    int ok_cnt = 0, fail_cnt = 0;
    SvStatus first_fail_st = SV_OK;
    char fail_summary[512] = "";
    for (int i = 0; i < n_slots; ++i) {
        const char *pname = provider_display_name(slots[i].provider);
        if (out_uploaded) *out_uploaded += slots[i].up;
        if (out_downloaded) *out_downloaded += slots[i].down;
        if (slots[i].st == SV_OK) {
            ++ok_cnt;
            SV_LOG_INFO("云同步", "%s [%s] (%s): 上传 %d, 下载 %d, 清理旧版 %d",
                        scope_label, pname, mname, slots[i].up, slots[i].down, slots[i].deleted);
        } else {
            ++fail_cnt;
            if (first_fail_st == SV_OK) first_fail_st = slots[i].st;
            SV_LOG_ERR("云同步", "%s [%s] 失败: %s",
                       scope_label, pname, slots[i].err[0] ? slots[i].err : "网络或鉴权异常");
            char frag[160];
            snprintf(frag, sizeof(frag), "%s%s(%.80s)",
                     fail_summary[0] ? "、" : "", pname, slots[i].err[0] ? slots[i].err : "异常");
            if (strlen(fail_summary) + strlen(frag) + 1 < sizeof(fail_summary)) {
                strcat(fail_summary, frag);
            }
        }
    }
    if (fail_cnt > 0 && err_buf && err_cap > 0) {
        if (n_slots == 1) {
            sv_strlcpy(err_buf, slots[0].err[0] ? slots[0].err : "云同步异常", err_cap);
        } else {
            snprintf(err_buf, err_cap, "已成功同步 %d/%d 个网盘；失败: %s", ok_cnt, n_slots, fail_summary);
        }
    }
    return fail_cnt > 0 ? first_fail_st : SV_OK;
}

SvStatus sv_cloud_sync_game_ex(SvConfig *cfg, SvCloudProvider provider_filter, SvSyncMode mode, const char *game_id,
                               SvProgressFn prog_fn, void *prog_ctx,
                               int *out_uploaded, int *out_downloaded, char *err_buf, size_t err_cap) {
    if (out_uploaded) *out_uploaded = 0;
    if (out_downloaded) *out_downloaded = 0;
    if (!cfg || !game_id) return SV_ERR_INVALID;

    char clean_gid[SV_MAX_ID];
    sv_strlcpy(clean_gid, game_id, sizeof(clean_gid));
    for (char *p = clean_gid; *p; ++p) {
        if (*p == ':' || *p == '/' || *p == '\\' || *p == '*' || *p == '?' || *p == '"' || *p == '<' || *p == '>' || *p == '|') {
            *p = '_';
        }
    }

    SvBackupGameGroup *groups = nullptr;
    size_t gcount = 0;
    sv_list_backups(cfg, &groups, &gcount);

    const SvBackupGameGroup *target = nullptr;
    for (size_t i = 0; i < gcount; ++i) {
        if (sv_strcasecmp(groups[i].game_id, clean_gid) == 0) { target = &groups[i]; break; }
    }
    char scope[96];
    snprintf(scope, sizeof(scope), "单游戏[%s]", clean_gid);
    SvStatus final_st = execute_cloud_sync_pool(cfg, provider_filter, mode, clean_gid,
                                                groups, gcount, target, scope,
                                                prog_fn, prog_ctx,
                                                out_uploaded, out_downloaded, err_buf, err_cap);
    sv_backup_groups_free(groups, gcount);
    return final_st;
}

SvStatus sv_cloud_sync_game(SvConfig *cfg, SvCloudProvider provider_filter, SvSyncMode mode, const char *game_id,
                            int *out_uploaded, int *out_downloaded, char *err_buf, size_t err_cap) {
    return sv_cloud_sync_game_ex(cfg, provider_filter, mode, game_id, nullptr, nullptr,
                                 out_uploaded, out_downloaded, err_buf, err_cap);
}

SvStatus sv_cloud_sync_all_ex(SvConfig *cfg, SvCloudProvider provider_filter, SvSyncMode mode,
                              SvProgressFn prog_fn, void *prog_ctx,
                              int *out_uploaded, int *out_downloaded, char *err_buf, size_t err_cap) {
    if (out_uploaded) *out_uploaded = 0;
    if (out_downloaded) *out_downloaded = 0;
    if (!cfg) return SV_ERR_INVALID;

    if (cfg->max_backups > 0) {
        sv_prune_all_backups(cfg);
    }

    SvBackupGameGroup *groups = nullptr;
    size_t gcount = 0;
    sv_list_backups(cfg, &groups, &gcount);

    SvStatus final_st = execute_cloud_sync_pool(cfg, provider_filter, mode, nullptr,
                                                groups, gcount, nullptr, "全量云同步",
                                                prog_fn, prog_ctx,
                                                out_uploaded, out_downloaded, err_buf, err_cap);
    sv_backup_groups_free(groups, gcount);
    return final_st;
}

SvStatus sv_cloud_sync_all(SvConfig *cfg, SvCloudProvider provider_filter, SvSyncMode mode,
                           int *out_uploaded, int *out_downloaded, char *err_buf, size_t err_cap) {
    return sv_cloud_sync_all_ex(cfg, provider_filter, mode, nullptr, nullptr,
                                out_uploaded, out_downloaded, err_buf, err_cap);
}

static bool sched_compute_today_target(const SvConfig *cfg, uint64_t now_unix_sec,
                                       struct tm *out_lt, uint64_t *out_today_target) {
    if (!cfg || !out_lt || !out_today_target) return false;
    int hr = cfg->scheduled_hour;
    int mn = cfg->scheduled_minute;
    if (hr < 0) hr = 0;
    if (hr > 23) hr = 23;
    if (mn < 0) mn = 0;
    if (mn > 59) mn = 59;

    time_t now_t = (time_t)now_unix_sec;
    if (localtime_s(out_lt, &now_t) != 0) return false;
    struct tm target_tm = *out_lt;
    target_tm.tm_hour = hr;
    target_tm.tm_min = mn;
    target_tm.tm_sec = 0;
    target_tm.tm_isdst = -1;
    time_t today_t = mktime(&target_tm);
    if (today_t == (time_t)-1) return false;
    *out_today_target = (uint64_t)today_t;
    return true;
}

bool sv_schedule_is_due(const SvConfig *cfg, uint64_t now_unix_sec) {
    if (!cfg || !cfg->scheduled_sync_enabled) return false;
    if (cfg->scheduled_type == SV_SCHED_TYPE_DAILY_AT) {
        if (cfg->last_scheduled_run_unix > 0 && now_unix_sec < cfg->last_scheduled_run_unix) return false;
        if (cfg->scheduled_anchor_unix > 0 && now_unix_sec < cfg->scheduled_anchor_unix) return false;
        struct tm lt = {0};
        uint64_t today_target = 0;
        if (!sched_compute_today_target(cfg, now_unix_sec, &lt, &today_target)) return false;
        if (now_unix_sec < today_target) return false;
        if (cfg->last_scheduled_run_unix >= today_target) return false;
        if (cfg->scheduled_anchor_unix >= today_target + 60ULL) return false;
        return true;
    }

    if (cfg->scheduled_interval_min <= 0) return false;
    uint64_t base = cfg->last_scheduled_run_unix > cfg->scheduled_anchor_unix
                        ? cfg->last_scheduled_run_unix : cfg->scheduled_anchor_unix;
    if (base == 0) return true;
    if (now_unix_sec < base) return false;
    uint64_t interval_sec = (uint64_t)cfg->scheduled_interval_min * 60ULL;
    return (now_unix_sec - base) >= interval_sec;
}

uint64_t sv_schedule_next_run_unix(const SvConfig *cfg, uint64_t now_unix_sec) {
    if (!cfg || !cfg->scheduled_sync_enabled) return 0;
    if (cfg->scheduled_type == SV_SCHED_TYPE_DAILY_AT) {
        struct tm lt = {0};
        uint64_t today_target = 0;
        if (!sched_compute_today_target(cfg, now_unix_sec, &lt, &today_target)) return 0;
        if (cfg->last_scheduled_run_unix < today_target &&
            cfg->scheduled_anchor_unix < today_target + 60ULL) {
            return today_target;
        }
        int hr = cfg->scheduled_hour < 0 ? 0 : (cfg->scheduled_hour > 23 ? 23 : cfg->scheduled_hour);
        int mn = cfg->scheduled_minute < 0 ? 0 : (cfg->scheduled_minute > 59 ? 59 : cfg->scheduled_minute);
        struct tm tmr_tm = lt;
        tmr_tm.tm_mday += 1;
        tmr_tm.tm_hour = hr;
        tmr_tm.tm_min = mn;
        tmr_tm.tm_sec = 0;
        tmr_tm.tm_isdst = -1;
        time_t tmr_t = mktime(&tmr_tm);
        return (tmr_t != (time_t)-1) ? (uint64_t)tmr_t : (today_target + 86400ULL);
    }

    if (cfg->scheduled_interval_min <= 0) return 0;
    uint64_t base = cfg->last_scheduled_run_unix > cfg->scheduled_anchor_unix
                        ? cfg->last_scheduled_run_unix : cfg->scheduled_anchor_unix;
    if (base == 0) return now_unix_sec;
    return base + (uint64_t)cfg->scheduled_interval_min * 60ULL;
}

typedef struct SchedBackupPoolCtx {
    const SvConfig *cfg;
    const SvDetectedGame *games;
    size_t count;
    SvProgressFn prog_fn;
    void *prog_ctx;
    volatile LONG next_idx;
    volatile LONG ok_count;
    volatile LONG done_count;
} SchedBackupPoolCtx;

static void sched_backup_prog_adapter(void *raw_ctx, const SvProgressInfo *info) {
    SchedBackupPoolCtx *ctx = (SchedBackupPoolCtx *)raw_ctx;
    if (!ctx || !ctx->prog_fn || !info) return;
    SvProgressInfo adj = *info;
    LONG live_done = InterlockedCompareExchange(&ctx->done_count, 0, 0);
    if (live_done > adj.overall_games_done) adj.overall_games_done = (int)live_done;
    if (adj.overall_games_done > (int)ctx->count) adj.overall_games_done = (int)ctx->count;
    adj.overall_games_total = (int)ctx->count;
    adj.overall_items_done = adj.overall_games_done;
    adj.overall_items_total = (int)ctx->count;
    sv_strlcpy(adj.mode_label, "定时本地备份", sizeof(adj.mode_label));
    ctx->prog_fn(ctx->prog_ctx, &adj);
}

static DWORD WINAPI sched_backup_worker(LPVOID param) {
    SchedBackupPoolCtx *ctx = (SchedBackupPoolCtx *)param;
    for (;;) {
        LONG idx = InterlockedIncrement(&ctx->next_idx) - 1;
        if (idx < 0 || (size_t)idx >= ctx->count) break;
        LONG prev_done = InterlockedCompareExchange(&ctx->done_count, 0, 0);
        char ver[32] = "", err[256] = "";
        if (sv_backup_game_ex(ctx->cfg, &ctx->games[idx], ver, sizeof(ver),
                              ctx->prog_fn ? sched_backup_prog_adapter : nullptr, ctx,
                              (int)prev_done, (int)ctx->count,
                              err, sizeof(err)) == SV_OK) {
            InterlockedIncrement(&ctx->ok_count);
        }
        LONG done = InterlockedIncrement(&ctx->done_count);
        if (ctx->prog_fn) {
            const SvGameEntry *e = &ctx->games[idx].entry;
            SvProgressInfo pinfo = {0};
            pinfo.phase = SV_PROG_LOCAL_BACKUP;
            sv_strlcpy(pinfo.mode_label, "定时本地备份", sizeof(pinfo.mode_label));
            sv_strlcpy(pinfo.cur_game_title, e->zh_cn[0] ? e->zh_cn : e->title, sizeof(pinfo.cur_game_title));
            sv_strlcpy(pinfo.cur_provider, "本地存储", sizeof(pinfo.cur_provider));
            pinfo.cur_done = (int)ctx->games[idx].path_count;
            pinfo.cur_total = (int)ctx->games[idx].path_count;
            pinfo.overall_games_done = (int)done;
            pinfo.overall_games_total = (int)ctx->count;
            pinfo.overall_items_done = (int)done;
            pinfo.overall_items_total = (int)ctx->count;
            ctx->prog_fn(ctx->prog_ctx, &pinfo);
        }
    }
    return 0;
}

SvStatus sv_run_scheduled_task(SvConfig *cfg, const struct SvGameDb *db, const SvLauncherInfo *launcher,
                               const SvGameEntry *custom_games, size_t custom_count,
                               SvProgressFn prog_fn, void *prog_ctx,
                               SvScheduleResult *out_res, char *err_buf, size_t err_cap) {
    if (out_res) memset(out_res, 0, sizeof(*out_res));
    if (!cfg) {
        if (err_buf) sv_strlcpy(err_buf, "配置无效", err_cap);
        return SV_ERR_INVALID;
    }

    char mtx_name[128];
    sv_agent_scoped_name("Local\\GameSaverScheduledRunMutex", mtx_name, sizeof(mtx_name));
    HANDLE hMtx = CreateMutexA(nullptr, FALSE, mtx_name);
    if (hMtx) {
        DWORD w = WaitForSingleObject(hMtx, 0);
        if (w != WAIT_OBJECT_0 && w != WAIT_ABANDONED) {
            CloseHandle(hMtx);
            if (err_buf) sv_strlcpy(err_buf, "定时任务正在执行中，请勿重复触发", err_cap);
            return SV_ERR_CONFLICT;
        }
    }

    SvScheduleResult res = {0};
    SvStatus final_st = SV_OK;
    bool any_cloud = cfg->webdav.enabled || cfg->onedrive.enabled || cfg->gdrive.enabled;

    if (cfg->scheduled_action == SV_SCHED_BACKUP_AND_UPLOAD) {
        SvGameDb local_db;
        const SvGameDb *use_db = db;
        if (!use_db) {
            sv_gamedb_init(&local_db);
            sv_gamedb_load(&local_db, cfg->db_path);
            use_db = &local_db;
        }
        SvLauncherInfo local_li;
        const SvLauncherInfo *use_li = launcher;
        if (!use_li) {
            sv_launcher_init(&local_li);
            sv_launcher_detect(&local_li);
            use_li = &local_li;
        }
        SvGameEntry *local_custom = nullptr;
        size_t local_custom_cnt = 0;
        const SvGameEntry *use_custom = custom_games;
        size_t use_custom_cnt = custom_count;
        if (!use_custom && custom_count == 0) {
            sv_custom_games_load(nullptr, &local_custom, &local_custom_cnt);
            use_custom = local_custom;
            use_custom_cnt = local_custom_cnt;
        }

        SvDetectedGame *det = nullptr;
        size_t det_cnt = 0;
        sv_scan_games(use_db, use_li, cfg, use_custom, use_custom_cnt, false, &det, &det_cnt);

        if (det_cnt > 0) {
            SchedBackupPoolCtx bctx = {
                .cfg = cfg,
                .games = det,
                .count = det_cnt,
                .prog_fn = prog_fn,
                .prog_ctx = prog_ctx,
            };
            int conc = clamp_conc(cfg->local_backup_concurrency);
            size_t nw = det_cnt < (size_t)conc ? det_cnt : (size_t)conc;
            if (nw <= 1) {
                sched_backup_worker(&bctx);
            } else {
                HANDLE hs[16] = {0};
                for (size_t i = 0; i < nw; ++i) hs[i] = CreateThread(nullptr, 0, sched_backup_worker, &bctx, 0, nullptr);
                for (size_t i = 0; i < nw; ++i) {
                    if (hs[i]) { WaitForSingleObject(hs[i], INFINITE); CloseHandle(hs[i]); }
                }
            }
            res.games_backed_up = (int)bctx.ok_count;
        }
        sv_detected_games_free(det, det_cnt);
        if (local_custom) sv_game_entries_free(local_custom, local_custom_cnt);
        if (!launcher) sv_launcher_free(&local_li);
        if (!db) sv_gamedb_free(&local_db);

        if (any_cloud) {
            final_st = sv_cloud_sync_all_ex(cfg, SV_CLOUD_NONE, SV_SYNC_INCREMENTAL,
                                            prog_fn, prog_ctx,
                                            &res.uploaded, &res.downloaded, err_buf, err_cap);
        } else {
            res.cloud_skipped = true;
        }
        SV_LOG_INFO("定时任务", "定时备份并上传完成: 备份 %d 款, 上传 %d 个%s",
                    res.games_backed_up, res.uploaded,
                    res.cloud_skipped ? " (未启用网盘, 仅本地备份)" : "");
    } else if (cfg->scheduled_action == SV_SCHED_CLOUD_UPLOAD_ONLY) {
        final_st = sv_cloud_sync_all_ex(cfg, SV_CLOUD_NONE, SV_SYNC_INCREMENTAL,
                                        prog_fn, prog_ctx,
                                        &res.uploaded, &res.downloaded, err_buf, err_cap);
        if (final_st == SV_OK) {
            SV_LOG_INFO("定时任务", "定时仅上传备份完成: 上传 %d 个", res.uploaded);
        }
    } else {
        final_st = sv_cloud_sync_all_ex(cfg, SV_CLOUD_NONE, SV_SYNC_BIDIRECTIONAL,
                                        prog_fn, prog_ctx,
                                        &res.uploaded, &res.downloaded, err_buf, err_cap);
        if (final_st == SV_OK) {
            SV_LOG_INFO("定时任务", "定时双向同步完成: 上传 %d 个, 下载 %d 个", res.uploaded, res.downloaded);
        }
    }

    cfg->last_scheduled_run_unix = sv_now_unix_sec();
    if (out_res) *out_res = res;
    if (hMtx) {
        ReleaseMutex(hMtx);
        CloseHandle(hMtx);
    }
    return final_st;
}
