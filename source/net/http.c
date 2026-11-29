#include "net/http.h"
#include "util/errors.h"
#include "util/settings.h"
#include "util/util.h"
#include "util/log.h"

#include <curl/curl.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>

#define SOC_BUFFER_SIZE 0x100000
#define CURL_BUFFER_SIZE (256 * 1024)
// The 3DS socket service carves socket buffers out of the shared SOC buffer, so keep this modest.
#define SOCK_RCVBUF (64 * 1024)
#define POOL_SIZE 4

static u32* s_soc_buf;
static bool s_soc_ok;
static bool s_sslc_ok;
static char* s_ca;
static size_t s_ca_size;
static char s_ua[64];

static LightLock s_pool_lock;
static CURL* s_pool[POOL_SIZE];
static bool s_pool_used[POOL_SIZE];

const char* http_user_agent(void) {
    return s_ua;
}

Result http_init(void) {
    snprintf(s_ua, sizeof(s_ua), "ShopBrew/%s (Nintendo 3DS)", APP_VERSION);
    LightLock_Init(&s_pool_lock);
    s_soc_buf = memalign(0x1000, SOC_BUFFER_SIZE);
    if (!s_soc_buf) return R_SB_NO_MEMORY;
    Result res = socInit(s_soc_buf, SOC_BUFFER_SIZE);
    if (R_FAILED(res)) {
        free(s_soc_buf);
        s_soc_buf = NULL;
        return res;
    }
    s_soc_ok = true;
    // mbedTLS on 3DS gets its entropy from sslcGenerateRandomData(), which needs an ssl:C session
    s_sslc_ok = R_SUCCEEDED(sslcInit(0));
    if (!s_sslc_ok) log_write("sslcInit failed: TLS randomness unavailable");
    curl_global_init(CURL_GLOBAL_DEFAULT);
    s_ca = file_read_all("romfs:/cacert.pem", &s_ca_size);
    return 0;
}

void http_exit(void) {
    for (int i = 0; i < POOL_SIZE; i++) {
        if (s_pool[i]) curl_easy_cleanup(s_pool[i]);
        s_pool[i] = NULL;
    }
    curl_global_cleanup();
    if (s_sslc_ok) sslcExit();
    if (s_soc_ok) socExit();
    free(s_soc_buf);
    free(s_ca);
    s_soc_ok = false;
}

bool http_online(void) {
    u32 wifi = 0;
    return R_SUCCEEDED(ACU_GetWifiStatus(&wifi)) && wifi != 0;
}

static CURL* acquire(void) {
    LightLock_Lock(&s_pool_lock);
    for (int i = 0; i < POOL_SIZE; i++) {
        if (!s_pool_used[i]) {
            s_pool_used[i] = true;
            if (!s_pool[i]) s_pool[i] = curl_easy_init();
            CURL* c = s_pool[i];
            LightLock_Unlock(&s_pool_lock);
            return c;
        }
    }
    LightLock_Unlock(&s_pool_lock);
    return curl_easy_init();
}

static void release(CURL* c) {
    LightLock_Lock(&s_pool_lock);
    for (int i = 0; i < POOL_SIZE; i++) {
        if (s_pool[i] == c) {
            curl_easy_reset(c);  // keeps the connection cache alive for keep-alive reuse
            s_pool_used[i] = false;
            LightLock_Unlock(&s_pool_lock);
            return;
        }
    }
    LightLock_Unlock(&s_pool_lock);
    curl_easy_cleanup(c);
}

static int sockopt_cb(void* user, curl_socket_t fd, curlsocktype purpose) {
    int sz = SOCK_RCVBUF;
    setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &sz, sizeof(sz));
    return CURL_SOCKOPT_OK;
}

static size_t write_cb(char* ptr, size_t size, size_t nmemb, void* user) {
    HttpRequest* req = user;
    size_t n = size * nmemb;
    if (req->cancel && *req->cancel) return 0;
    if (!req->write) return n;
    size_t done = req->write(ptr, n, req->user);
    req->received += done;
    return done;
}

static size_t header_cb(char* buf, size_t size, size_t nitems, void* user) {
    HttpRequest* req = user;
    size_t n = size * nitems;
    if (n > 5 && !strncasecmp(buf, "HTTP/", 5)) {
        // new response (redirect hop): reset per-response state
        req->total_size = -1;
        const char* sp = memchr(buf, ' ', n);
        if (sp) req->last_status = strtol(sp + 1, NULL, 10);
    } else if (n > 14 && !strncasecmp(buf, "Content-Range:", 14)) {
        const char* slash = memchr(buf, '/', n);
        if (slash && slash[1] != '*') req->total_size = strtoll(slash + 1, NULL, 10);
    } else if (n > 15 && !strncasecmp(buf, "Content-Length:", 15) && req->total_size < 0) {
        s64 cl = strtoll(buf + 15, NULL, 10);
        if (req->last_status == 200) req->total_size = cl;
        else if (req->last_status == 206) req->total_size = (s64)req->resume_from + cl;
    }
    return n;
}

static int xfer_cb(void* user, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow) {
    HttpRequest* req = user;
    return (req->cancel && *req->cancel) ? 1 : 0;
}

Result http_perform(HttpRequest* req) {
    if (!s_soc_ok) return R_SB_NETWORK;
    if (!http_online()) return R_SB_NO_WIFI;
    CURL* c = acquire();
    if (!c) return R_SB_NO_MEMORY;
    req->status = 0;
    req->content_length = -1;
    req->total_size = -1;
    req->range_honoured = false;
    req->received = 0;
    req->last_status = 0;
    req->error[0] = 0;

    char errbuf[CURL_ERROR_SIZE] = {0};
    curl_easy_setopt(c, CURLOPT_URL, req->url);
    curl_easy_setopt(c, CURLOPT_USERAGENT, s_ua);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 10L);
    curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
    if (req->compressed) curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(c, CURLOPT_BUFFERSIZE, (long)CURL_BUFFER_SIZE);
    curl_easy_setopt(c, CURLOPT_TCP_KEEPALIVE, 1L);
    curl_easy_setopt(c, CURLOPT_SOCKOPTFUNCTION, sockopt_cb);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 20L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 64L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 30L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, write_cb);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, req);
    curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, header_cb);
    curl_easy_setopt(c, CURLOPT_HEADERDATA, req);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, xfer_cb);
    curl_easy_setopt(c, CURLOPT_XFERINFODATA, req);
    curl_easy_setopt(c, CURLOPT_ERRORBUFFER, errbuf);
    if (g_settings.verify_tls && s_ca) {
        struct curl_blob blob = {s_ca, s_ca_size, CURL_BLOB_NOCOPY};
        curl_easy_setopt(c, CURLOPT_CAINFO_BLOB, &blob);
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
    } else {
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 0L);
    }
    struct curl_slist* headers = NULL;
    if (req->accept) {
        char h[128];
        snprintf(h, sizeof(h), "Accept: %s", req->accept);
        headers = curl_slist_append(headers, h);
        curl_easy_setopt(c, CURLOPT_HTTPHEADER, headers);
    }
    if (req->resume_from > 0) curl_easy_setopt(c, CURLOPT_RESUME_FROM_LARGE, (curl_off_t)req->resume_from);

    CURLcode cc = curl_easy_perform(c);
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &req->status);
    curl_off_t cl = -1;
    curl_easy_getinfo(c, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &cl);
    req->content_length = cl;
    req->range_honoured = req->resume_from > 0 && req->status == 206;
    if (req->total_size < 0 && cl >= 0) req->total_size = req->range_honoured ? (s64)req->resume_from + cl : cl;
    if (headers) curl_slist_free_all(headers);
    release(c);

    if (cc == CURLE_OK) return 0;
    str_copy(req->error, errbuf[0] ? errbuf : curl_easy_strerror(cc), sizeof(req->error));
    if (req->cancel && *req->cancel) return R_SB_CANCELLED;
    log_write("HTTP %s -> curl %d (HTTP %ld): %s", req->url, (int)cc, req->status, req->error);
    if (cc == CURLE_PEER_FAILED_VERIFICATION || cc == CURLE_SSL_CONNECT_ERROR || cc == CURLE_SSL_CERTPROBLEM ||
        cc == CURLE_SSL_CACERT_BADFILE || cc == CURLE_SSL_CIPHER)
        return R_SB_TLS;
    if (cc == CURLE_HTTP_RETURNED_ERROR) return R_SB_HTTP;
    if (cc == CURLE_WRITE_ERROR) return R_SB_IO;
    if (cc == CURLE_RANGE_ERROR) return R_SB_UNSUPPORTED;
    return R_SB_NETWORK;
}

typedef struct {
    char* buf;
    size_t len, cap, max;
} MemSink;

static size_t mem_write(const void* data, size_t len, void* user) {
    MemSink* m = user;
    if (m->len + len + 1 > m->max) return 0;
    if (m->len + len + 1 > m->cap) {
        size_t ncap = MAX(m->cap * 2, m->len + len + 1 + 16384);
        char* nb = realloc(m->buf, ncap);
        if (!nb) return 0;
        m->buf = nb;
        m->cap = ncap;
    }
    memcpy(m->buf + m->len, data, len);
    m->len += len;
    return len;
}

Result http_get_buffer(const char* url, char** out, size_t* out_size, size_t max_size, volatile bool* cancel) {
    return http_get_buffer_ex(url, out, out_size, max_size, cancel, NULL, 0);
}

Result http_get_buffer_ex(const char* url, char** out, size_t* out_size, size_t max_size, volatile bool* cancel, char* err, size_t errn) {
    MemSink m = {0};
    m.max = max_size ? max_size : 32 * 1024 * 1024;
    Result res = 0;
    for (int attempt = 0; attempt < 3; attempt++) {
        m.len = 0;
        HttpRequest req = {.url = url, .write = mem_write, .user = &m, .cancel = cancel, .compressed = true};
        res = http_perform(&req);
        if (err && errn) {
            if (req.status >= 400) snprintf(err, errn, "HTTP %ld", req.status);
            else str_copy(err, req.error, errn);
        }
        if (R_SUCCEEDED(res) || res == R_SB_CANCELLED || res == R_SB_HTTP || res == R_SB_NO_WIFI || res == R_SB_TLS) break;
        svcSleepThread((500000000LL) << attempt);
    }
    if (R_FAILED(res)) {
        free(m.buf);
        return res;
    }
    if (!m.buf) m.buf = calloc(1, 1);
    m.buf[m.len] = 0;
    *out = m.buf;
    if (out_size) *out_size = m.len;
    return 0;
}

static size_t file_write(const void* data, size_t len, void* user) {
    return fwrite(data, 1, len, (FILE*)user);
}

Result http_get_file(const char* url, const char* path, volatile bool* cancel) {
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s.part", path);
    char dir[512];
    path_parent(dir, path, sizeof(dir));
    mkdirs(dir);
    FILE* f = fopen(tmp, "wb");
    if (!f) return R_SB_IO;
    setvbuf(f, NULL, _IOFBF, 64 * 1024);
    HttpRequest req = {.url = url, .write = file_write, .user = f, .cancel = cancel};
    Result res = http_perform(&req);
    fclose(f);
    if (R_FAILED(res)) {
        remove(tmp);
        return res;
    }
    remove(path);
    if (rename(tmp, path) != 0) return R_SB_IO;
    return 0;
}
