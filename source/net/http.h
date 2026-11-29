#pragma once
#include "common.h"

// Return the number of bytes consumed; anything else aborts the transfer.
typedef size_t (*HttpWriteFn)(const void* data, size_t len, void* user);

typedef struct {
    const char* url;
    u64 resume_from;           // sends Range: bytes=N- when > 0
    HttpWriteFn write;
    void* user;
    volatile bool* cancel;
    const char* accept;
    bool compressed;           // allow gzip (metadata only; file downloads are size-checked)
    // filled in by http_perform
    long status;
    volatile long last_status;   // status line of the response currently streaming
    s64 content_length;        // of this response body, -1 if unknown
    s64 total_size;            // full resource size when known (from Content-Range)
    bool range_honoured;
    u64 received;
    char error[128];
} HttpRequest;

Result http_init(void);
void http_exit(void);
bool http_online(void);
Result http_perform(HttpRequest* req);
// Downloads into a NUL-terminated malloc'd buffer.
Result http_get_buffer(const char* url, char** out, size_t* out_size, size_t max_size, volatile bool* cancel);
// Same, but also reports a human-readable error (curl message or HTTP status).
Result http_get_buffer_ex(const char* url, char** out, size_t* out_size, size_t max_size, volatile bool* cancel, char* err, size_t errn);
Result http_get_file(const char* url, const char* path, volatile bool* cancel);
const char* http_user_agent(void);
// Step-by-step connectivity check (Wi-Fi, DNS, TCP, HTTPS via curl and the system service).
void http_diagnose(char* out, size_t n);
