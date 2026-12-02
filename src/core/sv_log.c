#include "sv_log.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static SRWLOCK s_log_lock = SRWLOCK_INIT;

void sv_log_get_path(char *out_path, size_t cap) {
    if (!out_path || cap == 0) return;
    char appdata[SV_MAX_PATH], dir[SV_MAX_PATH];
    sv_get_appdata_dir(appdata, sizeof(appdata));
    sv_path_join(dir, sizeof(dir), appdata, "logs");
    sv_ensure_dir(dir);
    sv_path_join(out_path, cap, dir, "gamesaver.log");
}

void sv_log_write(SvLogLevel lvl, const char *category, const char *fmt, ...) {
    if (!fmt) return;
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    for (char *p = msg; *p; ++p) {
        if (*p == '\r' || *p == '\n') *p = ' ';
    }

    SYSTEMTIME st;
    GetLocalTime(&st);
    const char *lvl_str = (lvl == SV_LOG_LVL_ERR) ? "ERROR" : ((lvl == SV_LOG_LVL_WARN) ? "WARN" : "INFO");
    const char *cat = (category && category[0]) ? category : "系统";

    char line[1400];
    int n = snprintf(line, sizeof(line), "[%04d-%02d-%02d %02d:%02d:%02d] [%s] [%s] %s\r\n",
                     st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
                     lvl_str, cat, msg);
    if (n <= 0) return;
    if ((size_t)n >= sizeof(line)) n = (int)(sizeof(line) - 1);

    char log_path[SV_MAX_PATH];
    sv_log_get_path(log_path, sizeof(log_path));
    wchar_t *wp = sv_utf8_to_wide(log_path);
    if (!wp) return;

    AcquireSRWLockExclusive(&s_log_lock);

    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (GetFileAttributesExW(wp, GetFileExInfoStandard, &fad)) {
        uint64_t sz = ((uint64_t)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
        if (sz > 2ULL * 1024ULL * 1024ULL) {
            char dir[SV_MAX_PATH], old_path[SV_MAX_PATH];
            sv_path_dirname(dir, sizeof(dir), log_path);
            sv_path_join(old_path, sizeof(old_path), dir, "gamesaver.old.log");
            wchar_t *wo = sv_utf8_to_wide(old_path);
            if (wo) {
                MoveFileExW(wp, wo, MOVEFILE_REPLACE_EXISTING);
                free(wo);
            }
        }
    }

    HANDLE h = CreateFileW(wp, FILE_APPEND_DATA,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD wr = 0;
        WriteFile(h, line, (DWORD)n, &wr, nullptr);
        CloseHandle(h);
    }

    ReleaseSRWLockExclusive(&s_log_lock);
    free(wp);
}

bool sv_log_clear(void) {
    char log_path[SV_MAX_PATH];
    sv_log_get_path(log_path, sizeof(log_path));
    wchar_t *wp = sv_utf8_to_wide(log_path);
    if (!wp) return false;

    AcquireSRWLockExclusive(&s_log_lock);
    HANDLE h = CreateFileW(wp, GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    bool ok = (h != INVALID_HANDLE_VALUE);
    if (ok) CloseHandle(h);
    ReleaseSRWLockExclusive(&s_log_lock);
    free(wp);
    return ok;
}

char *sv_log_read_tail(size_t max_bytes) {
    if (max_bytes < 1024) max_bytes = 1024;
    char log_path[SV_MAX_PATH];
    sv_log_get_path(log_path, sizeof(log_path));
    wchar_t *wp = sv_utf8_to_wide(log_path);
    if (!wp) return nullptr;

    HANDLE h = CreateFileW(wp, GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    free(wp);
    if (h == INVALID_HANDLE_VALUE) return nullptr;

    LARGE_INTEGER li;
    if (!GetFileSizeEx(h, &li) || li.QuadPart <= 0) {
        CloseHandle(h);
        char *empty = (char *)calloc(1, 1);
        return empty;
    }

    uint64_t total = (uint64_t)li.QuadPart;
    uint64_t start = total > max_bytes ? (total - max_bytes) : 0;
    size_t to_read = (size_t)(total - start);

    LARGE_INTEGER ofs = { .QuadPart = (LONGLONG)start };
    SetFilePointerEx(h, ofs, nullptr, FILE_BEGIN);

    char *buf = (char *)malloc(to_read + 1);
    if (!buf) {
        CloseHandle(h);
        return nullptr;
    }
    DWORD rd = 0;
    if (!ReadFile(h, buf, (DWORD)to_read, &rd, nullptr)) {
        free(buf);
        CloseHandle(h);
        return nullptr;
    }
    CloseHandle(h);
    buf[rd] = '\0';

    // If truncated mid-file, skip the partial first line cleanly
    if (start > 0) {
        char *nl = strchr(buf, '\n');
        if (nl && nl[1]) {
            size_t rem = strlen(nl + 1);
            memmove(buf, nl + 1, rem + 1);
        }
    }
    return buf;
}
