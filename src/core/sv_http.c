#include "sv_http.h"

#include "cJSON.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <winhttp.h>

// Never redirect a WebDAV request carrying an explicit Basic credential.
static bool restrict_redirects ( HINTERNET request, const SvHttpHeader* headers, size_t count, bool fixed )
{
    for ( size_t i = 0; i < count && !fixed; ++i )
        fixed = headers[ i ].name && headers[ i ].value && !sv_strcasecmp ( headers[ i ].name, "Authorization" )
             && !_strnicmp ( headers[ i ].value, "Basic ", 6 );
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    return !fixed || WinHttpSetOption ( request, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof ( policy ) );
}

void sv_http_response_free ( SvHttpResponse* resp )
{
    if ( !resp )
        return;
    free ( resp->body );
    resp->body     = nullptr;
    resp->body_len = 0;
}

static bool crack_url_utf8 (
    const char*    url,
    wchar_t*       host,
    size_t         host_cch,
    wchar_t*       path,
    size_t         path_cch,
    INTERNET_PORT* port,
    bool*          is_https
)
{
    wchar_t* wurl = sv_utf8_to_wide ( url );
    if ( !wurl )
        return false;
    URL_COMPONENTS uc   = { 0 };
    uc.dwStructSize     = sizeof ( uc );
    uc.lpszHostName     = host;
    uc.dwHostNameLength = (DWORD) host_cch;
    uc.lpszUrlPath      = path;
    uc.dwUrlPathLength  = (DWORD) path_cch;
    BOOL ok             = WinHttpCrackUrl ( wurl, 0, 0, &uc );
    free ( wurl );
    if ( !ok )
        return false;
    *port     = uc.nPort;
    *is_https = ( uc.nScheme == INTERNET_SCHEME_HTTPS );
    return true;
}

static DWORD http_retry_after ( HINTERNET request )
{
    wchar_t value[ 128 ];
    DWORD   bytes = sizeof ( value );
    if ( !WinHttpQueryHeaders (
             request,
             WINHTTP_QUERY_RETRY_AFTER,
             WINHTTP_HEADER_NAME_BY_INDEX,
             value,
             &bytes,
             WINHTTP_NO_HEADER_INDEX
         ) )
        return 0;
    wchar_t*           end;
    unsigned long long seconds = wcstoull ( value, &end, 10 );
    uint64_t           millis  = 0;
    if ( value[ 0 ] >= L'0' && value[ 0 ] <= L'9' && *end == L'\0' )
    {
        if ( seconds > MAXDWORD / 1000 )
            return MAXDWORD;
        millis = seconds * 1000;
    }
    else
    {
        SYSTEMTIME then;
        FILETIME   date, now;
        if ( !WinHttpTimeToSystemTime ( value, &then ) || !SystemTimeToFileTime ( &then, &date ) )
            return 0;
        GetSystemTimeAsFileTime ( &now );
        uint64_t deadline = ( (uint64_t) date.dwHighDateTime << 32 ) | date.dwLowDateTime;
        uint64_t current  = ( (uint64_t) now.dwHighDateTime << 32 ) | now.dwLowDateTime;
        if ( deadline > current )
            millis = ( deadline - current + 9999 ) / 10000;
    }
    return millis > MAXDWORD ? MAXDWORD : (DWORD) millis;
}

static bool http_transient ( DWORD error )
{
    return error == ERROR_WINHTTP_CANNOT_CONNECT || error == ERROR_WINHTTP_CONNECTION_ERROR
        || error == ERROR_WINHTTP_TIMEOUT || error == ERROR_WINHTTP_NAME_NOT_RESOLVED;
}

static void http_transport_error ( char* out, size_t cap, DWORD code )
{
    if ( !out || !cap )
        return;
    const char* reason = code == ERROR_WINHTTP_CANNOT_CONNECT    ? "无法连接服务器或代理"
                       : code == ERROR_WINHTTP_TIMEOUT           ? "请求超时"
                       : code == ERROR_WINHTTP_NAME_NOT_RESOLVED ? "域名解析失败"
                       : code == ERROR_WINHTTP_CONNECTION_ERROR  ? "连接中断"
                                                                 : "HTTP 请求失败";
    snprintf ( out, cap, "%s (WinHTTP %lu)", reason, code );
}

// The same complete-body check applies to JSON metadata and to downloaded ZIPs.
static bool http_read_body (
    HINTERNET       request,
    HANDLE          file,
    SvHttpResponse* resp,
    bool            has_body,
    bool*           retryable,
    size_t          limit
)
{
    wchar_t  header[ 32 ];
    DWORD    bytes        = sizeof ( header );
    uint64_t advertised   = 0;
    bool     known_length = has_body
                         && WinHttpQueryHeaders (
                             request,
                             WINHTTP_QUERY_CONTENT_LENGTH,
                             WINHTTP_HEADER_NAME_BY_INDEX,
                             header,
                             &bytes,
                             WINHTTP_NO_HEADER_INDEX
                         );
    if ( known_length )
        advertised = wcstoull ( header, nullptr, 10 );
    char     chunk[ 16384 ];
    char*    data     = nullptr;
    size_t   capacity = 0;
    uint64_t total    = 0;
    for ( ;; )
    {
        DWORD got = 0;
        if ( !WinHttpReadData ( request, chunk, sizeof ( chunk ), &got ) )
        {
            DWORD error = GetLastError ();
            if ( retryable )
                *retryable = http_transient ( error );
            http_transport_error ( resp->error_msg, sizeof ( resp->error_msg ), error );
            free ( data );
            return false;
        }
        if ( !got )
            break;
        if ( file != INVALID_HANDLE_VALUE )
        {
            DWORD written = 0;
            if ( !WriteFile ( file, chunk, got, &written, nullptr ) || written != got )
            {
                snprintf ( resp->error_msg, sizeof ( resp->error_msg ), "写入下载临时文件失败 (%lu)", GetLastError () );
                return false;
            }
        }
        else
        {
            if ( total >= limit || got > limit - total )
            {
                free ( data );
                sv_strlcpy ( resp->error_msg, "HTTP response too large", sizeof ( resp->error_msg ) );
                return false;
            }
            size_t needed = (size_t) total + got + 1;
            if ( needed > capacity )
            {
                size_t next   = needed > capacity * 2 ? needed : capacity * 2;
                char*  bigger = realloc ( data, next );
                if ( !bigger )
                {
                    free ( data );
                    sv_strlcpy ( resp->error_msg, "读取 HTTP 响应时内存不足", sizeof ( resp->error_msg ) );
                    return false;
                }
                data     = bigger;
                capacity = next;
            }
            memcpy ( data + (size_t) total, chunk, got );
        }
        total += got;
    }
    if ( known_length && total != advertised )
    {
        if ( retryable )
            *retryable = total < advertised;
        snprintf (
            resp->error_msg,
            sizeof ( resp->error_msg ),
            "HTTP 响应不完整：收到 %llu / %llu 字节",
            (unsigned long long) total,
            (unsigned long long) advertised
        );
        free ( data );
        return false;
    }
    if ( data )
        data[ total ] = '\0';
    resp->body     = data;
    resp->body_len = (size_t) total;
    return true;
}

static bool http_receive_body ( HINTERNET request, const char* method, SvHttpResponse* resp, size_t limit )
{
    DWORD status = 0, size = sizeof ( status );
    if ( !WinHttpQueryHeaders (
             request,
             WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
             WINHTTP_HEADER_NAME_BY_INDEX,
             &status,
             &size,
             WINHTTP_NO_HEADER_INDEX
         ) )
    {
        http_transport_error ( resp->error_msg, sizeof ( resp->error_msg ), GetLastError () );
        return false;
    }
    resp->status_code    = (int) status;
    resp->retry_after_ms = http_retry_after ( request );
    if ( status == 308 )
    {
        wchar_t range[ 96 ];
        size = sizeof ( range );
        if ( WinHttpQueryHeaders ( request, WINHTTP_QUERY_CUSTOM, L"Range", range, &size, WINHTTP_NO_HEADER_INDEX ) )
        {
            sv_wide_to_utf8_buf ( range, resp->range, sizeof ( resp->range ) );
        }
        else if ( GetLastError () != ERROR_WINHTTP_HEADER_NOT_FOUND )
        {
            sv_strlcpy ( resp->error_msg, "读取分片确认位置失败", sizeof ( resp->error_msg ) );
            return false;
        }
    }
    wchar_t location[ 2048 ];
    size = sizeof ( location );
    if ( WinHttpQueryHeaders (
             request,
             WINHTTP_QUERY_LOCATION,
             WINHTTP_HEADER_NAME_BY_INDEX,
             location,
             &size,
             WINHTTP_NO_HEADER_INDEX
         ) )
        sv_wide_to_utf8_buf ( location, resp->location, sizeof ( resp->location ) );
    return http_read_body (
        request,
        INVALID_HANDLE_VALUE,
        resp,
        strcmp ( method, "HEAD" ) && status != 204 && status != 304,
        nullptr,
        limit
    );
}

static bool http_request_impl (
    const char*         method,
    const char*         url,
    const SvHttpHeader* headers,
    size_t              header_count,
    const void*         body,
    size_t              body_len,
    DWORD               send_timeout_ms,
    DWORD               recv_timeout_ms,
    SvHttpResponse*     out_resp,
    bool                fixed_endpoint
)
{
    if ( !method || !url || !out_resp )
        return false;
    memset ( out_resp, 0, sizeof ( *out_resp ) );

    // Drive files.list can carry a grouped query and a long pagination token.
    wchar_t       host[ 256 ] = { 0 }, path[ 8192 ] = { 0 };
    INTERNET_PORT port     = 0;
    bool          is_https = true;
    if ( !crack_url_utf8 (
             url,
             host,
             sizeof ( host ) / sizeof ( host[ 0 ] ),
             path,
             sizeof ( path ) / sizeof ( path[ 0 ] ),
             &port,
             &is_https
         ) )
    {
        sv_strlcpy ( out_resp->error_msg, "Invalid URL", sizeof ( out_resp->error_msg ) );
        return false;
    }

    wchar_t* wmethod = sv_utf8_to_wide ( method );
    DWORD    flags   = is_https ? WINHTTP_FLAG_SECURE : 0;
    for ( int attempt = 0; attempt < 3; ++attempt )
    {
        HINTERNET hSession = WinHttpOpen (
            L"GameSaver/1.0",
            WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
            WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS,
            0
        );
        if ( !hSession )
        {
            snprintf (
                out_resp->error_msg,
                sizeof ( out_resp->error_msg ),
                "WinHttpOpen failed (%lu)",
                GetLastError ()
            );

            free ( wmethod );
            return false;
        }
        WinHttpSetTimeouts ( hSession, 15000, 15000, send_timeout_ms, recv_timeout_ms );

        HINTERNET hConnect = WinHttpConnect ( hSession, host, port, 0 );
        if ( !hConnect )
        {
            snprintf (
                out_resp->error_msg,
                sizeof ( out_resp->error_msg ),
                "WinHttpConnect failed (%lu)",
                GetLastError ()
            );
            WinHttpCloseHandle ( hSession );

            free ( wmethod );
            return false;
        }

        HINTERNET hRequest = WinHttpOpenRequest (
            hConnect,
            wmethod,
            path[ 0 ] ? path : L"/",
            nullptr,
            WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES,
            flags
        );
        if ( !hRequest )
        {
            snprintf (
                out_resp->error_msg,
                sizeof ( out_resp->error_msg ),
                "WinHttpOpenRequest failed (%lu)",
                GetLastError ()
            );
            WinHttpCloseHandle ( hConnect );
            WinHttpCloseHandle ( hSession );

            free ( wmethod );
            return false;
        }

        bool range_put = false;
        for ( size_t i = 0; i < header_count; ++i )
        {
            if ( !headers[ i ].name || !headers[ i ].value )
                continue;
            // Drive uses 308 without Location to acknowledge a resumable PUT.
            if ( !strcmp ( method, "PUT" ) && !sv_strcasecmp ( headers[ i ].name, "Content-Range" ) )
                range_put = true;
            size_t hlen  = strlen ( headers[ i ].name ) + strlen ( headers[ i ].value ) + 8;
            char*  hline = (char*) malloc ( hlen );
            if ( hline )
            {
                snprintf ( hline, hlen, "%s: %s", headers[ i ].name, headers[ i ].value );
                wchar_t* wh = sv_utf8_to_wide ( hline );
                if ( wh )
                {
                    WinHttpAddRequestHeaders (
                        hRequest,
                        wh,
                        (DWORD) -1,
                        WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE
                    );
                    free ( wh );
                }
                free ( hline );
            }
        }

        if ( !restrict_redirects ( hRequest, headers, header_count, fixed_endpoint || range_put ) )
        {
            http_transport_error ( out_resp->error_msg, sizeof ( out_resp->error_msg ), GetLastError () );
            WinHttpCloseHandle ( hRequest );
            WinHttpCloseHandle ( hConnect );
            WinHttpCloseHandle ( hSession );
            free ( wmethod );
            return false;
        }
        BOOL ok = WinHttpSendRequest (
            hRequest,
            WINHTTP_NO_ADDITIONAL_HEADERS,
            0,
            (LPVOID) ( body ? body : "" ),
            (DWORD) body_len,
            (DWORD) body_len,
            0
        );
        if ( !ok || !WinHttpReceiveResponse ( hRequest, nullptr ) )
        {
            DWORD error = GetLastError ();
            http_transport_error ( out_resp->error_msg, sizeof ( out_resp->error_msg ), error );
            WinHttpCloseHandle ( hRequest );
            WinHttpCloseHandle ( hConnect );
            WinHttpCloseHandle ( hSession );
            bool replayable =
                strcmp ( method, "POST" ) != 0
                || ( !ok && ( error == ERROR_WINHTTP_CANNOT_CONNECT || error == ERROR_WINHTTP_NAME_NOT_RESOLVED ) );
            if ( !range_put && attempt < 2 && http_transient ( error ) && replayable )
            {
                Sleep ( 500u << attempt );
                continue;
            }
            free ( wmethod );
            return false;
        }

        out_resp->error_msg[ 0 ] = 0;
        bool received = http_receive_body ( hRequest, method, out_resp, fixed_endpoint ? 32768 : SIZE_MAX - 1 );
        WinHttpCloseHandle ( hRequest );
        WinHttpCloseHandle ( hConnect );
        WinHttpCloseHandle ( hSession );
        free ( wmethod );
        return received;
    }
    free ( wmethod );
    return false;
}

bool sv_http_request_ex (
    const char*         method,
    const char*         url,
    const SvHttpHeader* headers,
    size_t              header_count,
    const void*         body,
    size_t              body_len,
    DWORD               send_timeout_ms,
    DWORD               recv_timeout_ms,
    SvHttpResponse*     out_resp
)
{
    return http_request_impl (
        method,
        url,
        headers,
        header_count,
        body,
        body_len,
        send_timeout_ms,
        recv_timeout_ms,
        out_resp,
        false
    );
}

bool sv_http_fixed_request (
    const char*         method,
    const char*         url,
    const SvHttpHeader* headers,
    size_t              header_count,
    const void*         body,
    size_t              body_len,
    SvHttpResponse*     out_resp
)
{
    return http_request_impl ( method, url, headers, header_count, body, body_len, 15000, 20000, out_resp, true );
}
// Ordinary JSON/metadata requests keep the historical default timeouts; only the
// resumable chunk PUT path needs the extended send window.
bool sv_http_request (
    const char*         method,
    const char*         url,
    const SvHttpHeader* headers,
    size_t              header_count,
    const void*         body,
    size_t              body_len,
    SvHttpResponse*     out_resp
)
{
    return sv_http_request_ex ( method, url, headers, header_count, body, body_len, 30000, 60000, out_resp );
}

bool sv_http_upload_file (
    const char*         method,
    const char*         url,
    const SvHttpHeader* headers,
    size_t              header_count,
    const char*         file_path,
    SvHttpResponse*     out_resp
)
{
    if ( !method || !url || !file_path || !out_resp )
        return false;
    memset ( out_resp, 0, sizeof ( *out_resp ) );

    wchar_t* wfp = sv_utf8_to_wide ( file_path );
    if ( !wfp )
    {
        sv_strlcpy ( out_resp->error_msg, "Invalid file path", sizeof ( out_resp->error_msg ) );
        return false;
    }
    HANDLE hFile = CreateFileW (
        wfp,
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_SEQUENTIAL_SCAN,
        nullptr
    );
    free ( wfp );
    if ( hFile == INVALID_HANDLE_VALUE )
    {
        snprintf ( out_resp->error_msg, sizeof ( out_resp->error_msg ), "Failed to open file (%lu)", GetLastError () );
        return false;
    }
    LARGE_INTEGER li = { 0 };
    if ( !GetFileSizeEx ( hFile, &li ) || li.QuadPart < 0 )
    {
        CloseHandle ( hFile );
        sv_strlcpy ( out_resp->error_msg, "Failed to query file size", sizeof ( out_resp->error_msg ) );
        return false;
    }
    uint64_t total_sz = (uint64_t) li.QuadPart;

    wchar_t       host[ 256 ] = { 0 }, path[ 2048 ] = { 0 };
    INTERNET_PORT port     = 0;
    bool          is_https = true;
    if ( !crack_url_utf8 ( url, host, 256, path, 2048, &port, &is_https ) )
    {
        CloseHandle ( hFile );
        sv_strlcpy ( out_resp->error_msg, "Invalid URL", sizeof ( out_resp->error_msg ) );
        return false;
    }

    const size_t chunk_cap = 4 * 1024 * 1024;
    uint8_t*     chunk_buf = (uint8_t*) malloc ( chunk_cap );
    if ( !chunk_buf )
    {
        CloseHandle ( hFile );
        sv_strlcpy ( out_resp->error_msg, "Out of memory for upload buffer", sizeof ( out_resp->error_msg ) );
        return false;
    }

    wchar_t* wmethod = sv_utf8_to_wide ( method );
    DWORD    flags   = is_https ? WINHTTP_FLAG_SECURE : 0;
    for ( int attempt = 0; attempt < 2; ++attempt )
    {
        LARGE_INTEGER zero = { 0 };
        SetFilePointerEx ( hFile, zero, nullptr, FILE_BEGIN );

        HINTERNET hSession = WinHttpOpen (
            L"GameSaver/1.0",
            WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
            WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS,
            0
        );
        if ( !hSession )
        {
            snprintf (
                out_resp->error_msg,
                sizeof ( out_resp->error_msg ),
                "WinHttpOpen failed (%lu)",
                GetLastError ()
            );
            if ( attempt == 0 )
            {
                Sleep ( 250 );
                continue;
            }
            break;
        }
        WinHttpSetTimeouts ( hSession, 15000, 15000, 300000, 300000 );

        HINTERNET hConnect = WinHttpConnect ( hSession, host, port, 0 );
        HINTERNET hRequest = hConnect ? WinHttpOpenRequest (
                                            hConnect,
                                            wmethod,
                                            path[ 0 ] ? path : L"/",
                                            nullptr,
                                            WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            flags
                                        )
                                      : nullptr;
        if ( !hRequest )
        {
            snprintf (
                out_resp->error_msg,
                sizeof ( out_resp->error_msg ),
                "WinHttpRequest init failed (%lu)",
                GetLastError ()
            );
            if ( hConnect )
                WinHttpCloseHandle ( hConnect );
            WinHttpCloseHandle ( hSession );
            if ( attempt == 0 )
            {
                Sleep ( 250 );
                continue;
            }
            break;
        }

        bool has_cl = false;
        for ( size_t i = 0; i < header_count; ++i )
        {
            if ( !headers[ i ].name || !headers[ i ].value )
                continue;
            if ( sv_strcasecmp ( headers[ i ].name, "Content-Length" ) == 0 )
                has_cl = true;
            size_t hlen  = strlen ( headers[ i ].name ) + strlen ( headers[ i ].value ) + 8;
            char*  hline = (char*) malloc ( hlen );
            if ( hline )
            {
                snprintf ( hline, hlen, "%s: %s", headers[ i ].name, headers[ i ].value );
                wchar_t* wh = sv_utf8_to_wide ( hline );
                if ( wh )
                {
                    WinHttpAddRequestHeaders (
                        hRequest,
                        wh,
                        (DWORD) -1,
                        WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE
                    );
                    free ( wh );
                }
                free ( hline );
            }
        }
        if ( !has_cl )
        {
            wchar_t wcl[ 64 ];
            _snwprintf ( wcl, 64, L"Content-Length: %llu", (unsigned long long) total_sz );
            WinHttpAddRequestHeaders (
                hRequest,
                wcl,
                (DWORD) -1,
                WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE
            );
        }

        DWORD dw_len = ( total_sz <= 0xFFFFFFFFULL ) ? (DWORD) total_sz : 0;
        BOOL  send_ok = restrict_redirects ( hRequest, headers, header_count, false )
                     && WinHttpSendRequest ( hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, dw_len, 0 );
        if ( send_ok )
        {
            uint64_t sent = 0;
            while ( sent < total_sz )
            {
                DWORD rd = 0;
                if ( !ReadFile ( hFile, chunk_buf, (DWORD) chunk_cap, &rd, nullptr ) )
                {
                    send_ok = FALSE;
                    break;
                }
                if ( rd == 0 )
                    break;
                DWORD wr = 0;
                if ( !WinHttpWriteData ( hRequest, chunk_buf, rd, &wr ) || wr != rd )
                {
                    send_ok = FALSE;
                    break;
                }
                sent += rd;
            }
            if ( send_ok && sent != total_sz )
                send_ok = FALSE;
        }
        if ( !send_ok || !WinHttpReceiveResponse ( hRequest, nullptr ) )
        {
            snprintf (
                out_resp->error_msg,
                sizeof ( out_resp->error_msg ),
                "HTTP stream upload error (%lu)",
                GetLastError ()
            );
            WinHttpCloseHandle ( hRequest );
            WinHttpCloseHandle ( hConnect );
            WinHttpCloseHandle ( hSession );
            if ( attempt == 0 )
            {
                Sleep ( 250 );
                continue;
            }
            break;
        }

        out_resp->error_msg[ 0 ] = 0;
        bool received            = http_receive_body ( hRequest, method, out_resp, SIZE_MAX - 1 );
        WinHttpCloseHandle ( hRequest );
        WinHttpCloseHandle ( hConnect );
        WinHttpCloseHandle ( hSession );
        free ( wmethod );
        free ( chunk_buf );
        CloseHandle ( hFile );
        return received;
    }

    free ( wmethod );
    free ( chunk_buf );
    CloseHandle ( hFile );
    return false;
}

bool sv_http_download_to_file (
    const char*         url,
    const SvHttpHeader* headers,
    size_t              header_count,
    const char*         dest_path,
    int*                out_status_code,
    char*               err_buf,
    size_t              err_cap
)
{
    return sv_http_download_to_file_ex (
        url,
        headers,
        header_count,
        dest_path,
        out_status_code,
        err_buf,
        err_cap,
        nullptr
    );
}

bool sv_http_download_to_file_ex (
    const char*         url,
    const SvHttpHeader* headers,
    size_t              header_count,
    const char*         dest_path,
    int*                out_status_code,
    char*               err_buf,
    size_t              err_cap,
    DWORD*              retry_after_ms
)
{
    if ( out_status_code )
        *out_status_code = 0;
    if ( retry_after_ms )
        *retry_after_ms = 0;
    if ( err_buf && err_cap )
        err_buf[ 0 ] = 0;
    wchar_t       host[ 256 ] = { 0 }, path[ 2048 ] = { 0 };
    INTERNET_PORT port     = 0;
    bool          is_https = true;
    if ( !crack_url_utf8 ( url, host, 256, path, 2048, &port, &is_https ) )
    {
        if ( err_buf )
            sv_strlcpy ( err_buf, "Invalid URL", err_cap );
        return false;
    }

    for ( int attempt = 0; attempt < 3; ++attempt )
    {
        HINTERNET hSession = WinHttpOpen (
            L"GameSaver/1.0",
            WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
            WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS,
            0
        );
        if ( !hSession )
        {
            http_transport_error ( err_buf, err_cap, GetLastError () );
            if ( attempt == 0 )
            {
                Sleep ( 250 );
                continue;
            }
            return false;
        }
        WinHttpSetTimeouts ( hSession, 15000, 15000, 30000, 120000 );

        HINTERNET hConnect = WinHttpConnect ( hSession, host, port, 0 );
        HINTERNET hRequest = hConnect ? WinHttpOpenRequest (
                                            hConnect,
                                            L"GET",
                                            path[ 0 ] ? path : L"/",
                                            nullptr,
                                            WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            is_https ? WINHTTP_FLAG_SECURE : 0
                                        )
                                      : nullptr;
        if ( !hRequest )
        {
            http_transport_error ( err_buf, err_cap, GetLastError () );
            if ( hConnect )
                WinHttpCloseHandle ( hConnect );
            WinHttpCloseHandle ( hSession );
            if ( attempt == 0 )
            {
                Sleep ( 250 );
                continue;
            }
            return false;
        }

        for ( size_t i = 0; i < header_count; ++i )
        {
            if ( !headers[ i ].name || !headers[ i ].value )
                continue;
            size_t hlen  = strlen ( headers[ i ].name ) + strlen ( headers[ i ].value ) + 8;
            char*  hline = (char*) malloc ( hlen );
            if ( hline )
            {
                snprintf ( hline, hlen, "%s: %s", headers[ i ].name, headers[ i ].value );
                wchar_t* wh = sv_utf8_to_wide ( hline );
                if ( wh )
                {
                    WinHttpAddRequestHeaders (
                        hRequest,
                        wh,
                        (DWORD) -1,
                        WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE
                    );
                    free ( wh );
                }
                free ( hline );
            }
        }

        bool transport_ok = restrict_redirects ( hRequest, headers, header_count, false )
                         && WinHttpSendRequest ( hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0 )
                         && WinHttpReceiveResponse ( hRequest, nullptr );
        if ( !transport_ok )
        {
            DWORD error = GetLastError ();
            http_transport_error ( err_buf, err_cap, error );
            WinHttpCloseHandle ( hRequest );
            WinHttpCloseHandle ( hConnect );
            WinHttpCloseHandle ( hSession );
            if ( attempt < 2 && http_transient ( error ) )
            {
                Sleep ( 500u << attempt );
                continue;
            }
            return false;
        }

        bool  ok     = false;
        DWORD status = 0, ssz = sizeof ( status );
        WinHttpQueryHeaders (
            hRequest,
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX,
            &status,
            &ssz,
            WINHTTP_NO_HEADER_INDEX
        );
        if ( out_status_code )
            *out_status_code = (int) status;
        if ( retry_after_ms )
            *retry_after_ms = http_retry_after ( hRequest );

        bool retry_body = false;
        if ( status == 200 )
        {
            char parent[ SV_MAX_PATH ];
            sv_path_dirname ( parent, sizeof ( parent ), dest_path );
            if ( parent[ 0 ] )
                sv_ensure_dir ( parent );
            char tmp_path[ SV_MAX_PATH + 32 ];
            snprintf (
                tmp_path,
                sizeof ( tmp_path ),
                "%s.%lu.%lu.dl",
                dest_path,
                (unsigned long) GetCurrentProcessId (),
                (unsigned long) GetCurrentThreadId ()
            );
            wchar_t* wt = sv_utf8_to_wide ( tmp_path );
            wchar_t* wf = sv_utf8_to_wide ( dest_path );
            HANDLE hf = wt
                          ? CreateFileW ( wt, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr )
                          : INVALID_HANDLE_VALUE;
            if ( hf != INVALID_HANDLE_VALUE )
            {
                SvHttpResponse result = { 0 };
                ok                    = http_read_body ( hRequest, hf, &result, true, &retry_body, SIZE_MAX );
                if ( !CloseHandle ( hf ) && ok )
                    ok = false;
                if ( ok )
                    ok = wf && MoveFileExW ( wt, wf, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH );
                if ( ok && err_buf && err_cap )
                    err_buf[ 0 ] = 0;
                if ( !ok )
                {
                    DWORD error = GetLastError ();
                    if ( err_buf )
                    {
                        if ( result.error_msg[ 0 ] )
                            sv_strlcpy ( err_buf, result.error_msg, err_cap );
                        else
                            snprintf ( err_buf, err_cap, "无法提交本地下载文件 (%lu)", error );
                    }
                    DeleteFileW ( wt );
                }
            }
            else if ( err_buf )
            {
                snprintf ( err_buf, err_cap, "无法创建下载临时文件 (%lu)", GetLastError () );
            }
            free ( wt );
            free ( wf );
        }
        else if ( err_buf )
        {
            char   detail[ 4097 ];
            DWORD  used = 0, got = 0;
            cJSON* j = nullptr;
            while (
                used < sizeof ( detail ) - 1
                && WinHttpReadData ( hRequest, detail + used, (DWORD) sizeof ( detail ) - 1 - used, &got ) && got
            )
            {
                used += got;
            }
            detail[ used ]            = 0;
            j                         = cJSON_Parse ( detail );
            const cJSON* server_error = cJSON_GetObjectItemCaseSensitive ( j, "error" );
            const cJSON* first  = cJSON_GetArrayItem ( cJSON_GetObjectItemCaseSensitive ( server_error, "errors" ), 0 );
            const char*  reason = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( first, "reason" ) );
            const char* message = cJSON_GetStringValue ( cJSON_GetObjectItemCaseSensitive ( server_error, "message" ) );
            snprintf (
                err_buf,
                err_cap,
                "HTTP %lu%s%.80s%s%.150s",
                status,
                reason ? ": " : "",
                reason ? reason : "",
                message ? ": " : "",
                message ? message : ""
            );
            cJSON_Delete ( j );
        }

        WinHttpCloseHandle ( hRequest );
        WinHttpCloseHandle ( hConnect );
        WinHttpCloseHandle ( hSession );
        if ( retry_body && attempt < 2 )
        {
            Sleep ( 500u << attempt );
            continue;
        }
        return ok;
    }
    return false;
}
