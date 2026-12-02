#pragma once

#include "sv_types.h"

typedef struct SvHttpHeader {
    const char *name;
    const char *value;
} SvHttpHeader;

typedef struct SvHttpResponse {
    int status_code;
    char *body;
    size_t body_len;
    char error_msg[256];
} SvHttpResponse;

void sv_http_response_free(SvHttpResponse *resp);

bool sv_http_request(const char *method, const char *url,
                     const SvHttpHeader *headers, size_t header_count,
                     const void *body, size_t body_len,
                     SvHttpResponse *out_resp);

bool sv_http_download_to_file(const char *url,
                              const SvHttpHeader *headers, size_t header_count,
                              const char *dest_path,
                              int *out_status_code, char *err_buf, size_t err_cap);
