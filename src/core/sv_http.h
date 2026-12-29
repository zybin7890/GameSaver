#pragma once

#include "sv_types.h"

typedef struct SvHttpHeader
{
    const char* name;
    const char* value;
} SvHttpHeader;

typedef struct SvHttpResponse
{
    int    status_code;
    DWORD  retry_after_ms;
    char*  body;
    size_t body_len;
    char   error_msg[ 256 ];
    char   location[ 2048 ];
    char   range[ 96 ];
} SvHttpResponse;

void sv_http_response_free ( SvHttpResponse* resp );

// Variant with explicit WinHTTP send/receive timeouts. Resumable chunk uploads
// need a much longer send window than ordinary JSON calls: one 64 MiB Drive chunk
// can take minutes on a slow uplink and WinHTTP aborts mid-body when the default
// 30 s send timeout expires.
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
);

// For pairing only. Reject redirects and limit the response to 32 KiB.
bool sv_http_fixed_request (
    const char*         method,
    const char*         url,
    const SvHttpHeader* headers,
    size_t              header_count,
    const void*         body,
    size_t              body_len,
    SvHttpResponse*     out_resp
);

bool sv_http_request (
    const char*         method,
    const char*         url,
    const SvHttpHeader* headers,
    size_t              header_count,
    const void*         body,
    size_t              body_len,
    SvHttpResponse*     out_resp
);

bool sv_http_upload_file (
    const char*         method,
    const char*         url,
    const SvHttpHeader* headers,
    size_t              header_count,
    const char*         file_path,
    SvHttpResponse*     out_resp
);

bool sv_http_download_to_file (
    const char*         url,
    const SvHttpHeader* headers,
    size_t              header_count,
    const char*         dest_path,
    int*                out_status_code,
    char*               err_buf,
    size_t              err_cap
);

bool sv_http_download_to_file_ex (
    const char*         url,
    const SvHttpHeader* headers,
    size_t              header_count,
    const char*         dest_path,
    int*                out_status_code,
    char*               err_buf,
    size_t              err_cap,
    DWORD*              retry_after_ms
);
