#include "sv_http.h"

#include <winhttp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void sv_http_response_free(SvHttpResponse *resp) {
    if (!resp) return;
    free(resp->body);
    resp->body = nullptr;
    resp->body_len = 0;
}

static bool crack_url_utf8(const char *url, wchar_t *host, size_t host_cch,
                           wchar_t *path, size_t path_cch, INTERNET_PORT *port, bool *is_https) {
    wchar_t *wurl = sv_utf8_to_wide(url);
    if (!wurl) return false;
    URL_COMPONENTS uc = {0};
    uc.dwStructSize = sizeof(uc);
    uc.lpszHostName = host;
    uc.dwHostNameLength = (DWORD)host_cch;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = (DWORD)path_cch;
    BOOL ok = WinHttpCrackUrl(wurl, 0, 0, &uc);
    free(wurl);
    if (!ok) return false;
    *port = uc.nPort;
    *is_https = (uc.nScheme == INTERNET_SCHEME_HTTPS);
    return true;
}

bool sv_http_request(const char *method, const char *url,
                     const SvHttpHeader *headers, size_t header_count,
                     const void *body, size_t body_len,
                     SvHttpResponse *out_resp) {
    if (!method || !url || !out_resp) return false;
    memset(out_resp, 0, sizeof(*out_resp));

    wchar_t host[256] = {0}, path[2048] = {0};
    INTERNET_PORT port = 0;
    bool is_https = true;
    if (!crack_url_utf8(url, host, 256, path, 2048, &port, &is_https)) {
        sv_strlcpy(out_resp->error_msg, "Invalid URL", sizeof(out_resp->error_msg));
        return false;
    }

    wchar_t *wmethod = sv_utf8_to_wide(method);
    DWORD flags = is_https ? WINHTTP_FLAG_SECURE : 0;
    for (int attempt = 0; attempt < 2; ++attempt) {
        HINTERNET hSession = WinHttpOpen(L"GameSaver/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                         WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!hSession) {
            snprintf(out_resp->error_msg, sizeof(out_resp->error_msg), "WinHttpOpen failed (%lu)", GetLastError());
            if (attempt == 0) { Sleep(250); continue; }
            free(wmethod);
            return false;
        }
        WinHttpSetTimeouts(hSession, 15000, 15000, 30000, 60000);

        HINTERNET hConnect = WinHttpConnect(hSession, host, port, 0);
        if (!hConnect) {
            snprintf(out_resp->error_msg, sizeof(out_resp->error_msg), "WinHttpConnect failed (%lu)", GetLastError());
            WinHttpCloseHandle(hSession);
            if (attempt == 0) { Sleep(250); continue; }
            free(wmethod);
            return false;
        }

        HINTERNET hRequest = WinHttpOpenRequest(hConnect, wmethod, path[0] ? path : L"/",
                                                nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (!hRequest) {
            snprintf(out_resp->error_msg, sizeof(out_resp->error_msg), "WinHttpOpenRequest failed (%lu)", GetLastError());
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            if (attempt == 0) { Sleep(250); continue; }
            free(wmethod);
            return false;
        }

        for (size_t i = 0; i < header_count; ++i) {
            if (!headers[i].name || !headers[i].value) continue;
            size_t hlen = strlen(headers[i].name) + strlen(headers[i].value) + 8;
            char *hline = (char *)malloc(hlen);
            if (hline) {
                snprintf(hline, hlen, "%s: %s", headers[i].name, headers[i].value);
                wchar_t *wh = sv_utf8_to_wide(hline);
                if (wh) {
                    WinHttpAddRequestHeaders(hRequest, wh, (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
                    free(wh);
                }
                free(hline);
            }
        }

        BOOL ok = WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                     (LPVOID)(body ? body : ""), (DWORD)body_len, (DWORD)body_len, 0);
        if (!ok || !WinHttpReceiveResponse(hRequest, nullptr)) {
            snprintf(out_resp->error_msg, sizeof(out_resp->error_msg), "HTTP request error (%lu)", GetLastError());
            WinHttpCloseHandle(hRequest);
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            if (attempt == 0) { Sleep(250); continue; }
            free(wmethod);
            return false;
        }

        DWORD status = 0, ssz = sizeof(status);
        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &ssz, WINHTTP_NO_HEADER_INDEX);
        out_resp->status_code = (int)status;

        size_t cap = 4096, len = 0;
        char *buf = (char *)malloc(cap);
        if (buf) {
            DWORD avail = 0;
            while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
                if (len + avail + 1 > cap) {
                    size_t ncap = cap * 2;
                    while (ncap < len + avail + 1) ncap *= 2;
                    char *nb = (char *)realloc(buf, ncap);
                    if (!nb) break;
                    buf = nb;
                    cap = ncap;
                }
                DWORD rd = 0;
                if (!WinHttpReadData(hRequest, buf + len, avail, &rd) || rd == 0) break;
                len += rd;
            }
            buf[len] = '\0';
        }
        out_resp->body = buf;
        out_resp->body_len = len;

        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        free(wmethod);
        return true;
    }
    free(wmethod);
    return false;
}

bool sv_http_download_to_file(const char *url,
                              const SvHttpHeader *headers, size_t header_count,
                              const char *dest_path,
                              int *out_status_code, char *err_buf, size_t err_cap) {
    if (out_status_code) *out_status_code = 0;
    wchar_t host[256] = {0}, path[2048] = {0};
    INTERNET_PORT port = 0;
    bool is_https = true;
    if (!crack_url_utf8(url, host, 256, path, 2048, &port, &is_https)) {
        if (err_buf) sv_strlcpy(err_buf, "Invalid URL", err_cap);
        return false;
    }

    for (int attempt = 0; attempt < 2; ++attempt) {
        HINTERNET hSession = WinHttpOpen(L"GameSaver/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                         WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!hSession) {
            if (attempt == 0) { Sleep(250); continue; }
            return false;
        }
        WinHttpSetTimeouts(hSession, 15000, 15000, 30000, 120000);

        HINTERNET hConnect = WinHttpConnect(hSession, host, port, 0);
        HINTERNET hRequest = hConnect ? WinHttpOpenRequest(hConnect, L"GET", path[0] ? path : L"/",
                                                           nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                           is_https ? WINHTTP_FLAG_SECURE : 0) : nullptr;
        if (!hRequest) {
            if (hConnect) WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            if (attempt == 0) { Sleep(250); continue; }
            return false;
        }

        for (size_t i = 0; i < header_count; ++i) {
            if (!headers[i].name || !headers[i].value) continue;
            size_t hlen = strlen(headers[i].name) + strlen(headers[i].value) + 8;
            char *hline = (char *)malloc(hlen);
            if (hline) {
                snprintf(hline, hlen, "%s: %s", headers[i].name, headers[i].value);
                wchar_t *wh = sv_utf8_to_wide(hline);
                if (wh) {
                    WinHttpAddRequestHeaders(hRequest, wh, (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
                    free(wh);
                }
                free(hline);
            }
        }

        bool transport_ok = WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) &&
                            WinHttpReceiveResponse(hRequest, nullptr);
        if (!transport_ok) {
            if (err_buf) snprintf(err_buf, err_cap, "Download failed (%lu)", GetLastError());
            WinHttpCloseHandle(hRequest);
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            if (attempt == 0) { Sleep(250); continue; }
            return false;
        }

        bool ok = false;
        DWORD status = 0, ssz = sizeof(status);
        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &ssz, WINHTTP_NO_HEADER_INDEX);
        if (out_status_code) *out_status_code = (int)status;

        if (status >= 200 && status < 300) {
            char parent[SV_MAX_PATH];
            sv_path_dirname(parent, sizeof(parent), dest_path);
            if (parent[0]) sv_ensure_dir(parent);
            char tmp_path[SV_MAX_PATH];
            snprintf(tmp_path, sizeof(tmp_path), "%s.%lu.%lu.dl", dest_path,
                     (unsigned long)GetCurrentProcessId(), (unsigned long)GetCurrentThreadId());
            wchar_t *wt = sv_utf8_to_wide(tmp_path);
            wchar_t *wf = sv_utf8_to_wide(dest_path);
            HANDLE hf = wt ? CreateFileW(wt, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr)
                           : INVALID_HANDLE_VALUE;
            if (hf != INVALID_HANDLE_VALUE) {
                uint8_t buf[65536];
                DWORD avail = 0;
                ok = true;
                while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
                    DWORD to_read = avail > sizeof(buf) ? sizeof(buf) : avail;
                    DWORD rd = 0, wr = 0;
                    if (!WinHttpReadData(hRequest, buf, to_read, &rd) || rd == 0) break;
                    if (!WriteFile(hf, buf, rd, &wr, nullptr) || wr != rd) {
                        ok = false;
                        break;
                    }
                }
                CloseHandle(hf);
                if (ok) ok = MoveFileExW(wt, wf, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
                if (!ok) DeleteFileW(wt);
            }
            free(wt);
            free(wf);
        } else if (err_buf) {
            snprintf(err_buf, err_cap, "HTTP status %lu", status);
        }

        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return ok;
    }
    return false;
}
