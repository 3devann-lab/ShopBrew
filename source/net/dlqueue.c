#include "net/dlqueue.h"
#include "net/http.h"
#include "fbi/fbi_common.h"
#include "store/script.h"
#include "ui/dialog.h"
#include "util/errors.h"
#include "util/jobs.h"
#include "util/settings.h"
#include "util/util.h"
#include "util/relite.h"
#include "cJSON.h"

#include <mbedtls/sha256.h>

#define RING 4
#define CHUNK (256 * 1024)
#define PROBE_SIZE (128 * 1024)
#define MAX_RETRIES 6

enum { SINK_PROBE, SINK_FILE, SINK_CIA, SINK_TICKET };

typedef struct {
    int type;
    DlItem* it;
    FILE* f;
    char path[512];
    char part[520];
    Handle h;
    u64 written;
    u64 title_id;
    FS_MediaType media;
    u8* probe;
    u32 probe_len;
    bool cia_only;
    bool hashing;
    mbedtls_sha256_context sha;
    char url_name[128];
} Sink;

static LightLock s_lock;
static DlItem* s_items;
static u32 s_next_id = 1, s_next_batch = 1;
static Thread s_thread, s_writer;
static LightEvent s_wake;
static volatile bool s_quit, s_sys_paused;
static DlqDoneFn s_done_cb;

static u8* s_ring[RING];
static u32 s_ring_len[RING];
static LightSemaphore s_filled, s_free;
static int s_prod, s_cons;
static Sink* volatile s_wsink;
static volatile Result s_werr;

// ---------------------------------------------------------------- sinks

static Result sink_open_file(Sink* s, const char* path, bool resume) {
    s->type = SINK_FILE;
    str_copy(s->path, path, sizeof(s->path));
    snprintf(s->part, sizeof(s->part), "%s.part", path);
    char dir[512];
    path_parent(dir, path, sizeof(dir));
    mkdirs(dir);
    s->f = fopen(s->part, resume ? "ab" : "wb");
    if (!s->f) return R_SB_IO;
    setvbuf(s->f, NULL, _IOFBF, 128 * 1024);
    s->written = resume ? (u64)MAX(0, ftell(s->f)) : 0;
    return 0;
}

static Result sink_start_cia(Sink* s) {
    s->media = fbi_title_destination(s->title_id);
    Result res = AM_StartCiaInstall(s->media, &s->h);
    if (R_SUCCEEDED(res)) s->type = SINK_CIA;
    return res;
}

static Result sink_write_raw(Sink* s, const void* data, u32 len) {
    if (s->hashing) mbedtls_sha256_update_ret(&s->sha, data, len);
    if (s->type == SINK_FILE) {
        if (fwrite(data, 1, len, s->f) != len) return R_SB_IO;
        s->written += len;
        return 0;
    }
    u32 bw = 0;
    Result res = FSFILE_Write(s->h, &bw, s->written, data, len, 0);
    if (R_FAILED(res)) return res;
    s->written += bw;
    return bw == len ? 0 : R_SB_IO;
}

static Result sink_resolve(Sink* s) {
    u8* p = s->probe;
    u32 n = s->probe_len;
    Result res;
    if (n >= 0x20 && fbi_is_cia(p, n)) {
        if (R_FAILED(res = fbi_cia_title_id(p, n, &s->title_id))) return res;
        if (R_FAILED(res = sink_start_cia(s))) return res;
        dl_set_status(s->it, "Installing %016llX", s->title_id);
    } else if (s->cia_only) {
        return R_SB_BAD_DATA;
    } else if (n >= 4 && fbi_is_ticket(p, n)) {
        u64 tid = 0;
        if (R_FAILED(res = fbi_ticket_title_id(p, n, &tid))) return res;
        AM_DeleteTicket(tid);
        if (R_FAILED(res = AMNET_InstallTicketBegin(&s->h))) return res;
        s->type = SINK_TICKET;
        s->title_id = tid;
        dl_set_status(s->it, "Installing ticket %016llX", tid);
    } else {
        char name[128], base[128], path[512];
        str_copy(name, s->url_name, sizeof(name));
        bool is3dsx = n >= 4 && !memcmp(p, "3DSX", 4);
        bool smdh = n >= 4 && !memcmp(p, "SMDH", 4);
        if (is3dsx || smdh) {
            str_copy(base, name, sizeof(base));
            char* dot = strrchr(base, '.');
            if (dot) *dot = 0;
            snprintf(path, sizeof(path), "%s/%s/%s.%s", g_settings.path_3dsx, base, base, is3dsx ? "3dsx" : "smdh");
        } else {
            snprintf(path, sizeof(path), APP_DIR "/downloads/%s", name);
        }
        if (R_FAILED(res = sink_open_file(s, path, false))) return res;
        dl_set_status(s->it, "Saving %s", path_filename(path));
    }
    s->written = 0;
    res = sink_write_raw(s, p, n);
    free(s->probe);
    s->probe = NULL;
    return res;
}

static Result sink_write(Sink* s, const void* data, u32 len) {
    if (s->type != SINK_PROBE) return sink_write_raw(s, data, len);
    if (!s->probe) s->probe = malloc(PROBE_SIZE);
    if (!s->probe) return R_SB_NO_MEMORY;
    // hash on arrival; the buffered probe bytes are written later with hashing off
    if (s->hashing) mbedtls_sha256_update_ret(&s->sha, data, len);
    u32 take = MIN(len, PROBE_SIZE - s->probe_len);
    memcpy(s->probe + s->probe_len, data, take);
    s->probe_len += take;
    s->written += take;
    if (s->probe_len < PROBE_SIZE) return 0;
    bool h = s->hashing;
    s->hashing = false;
    Result res = sink_resolve(s);
    if (R_SUCCEEDED(res) && take < len) res = sink_write_raw(s, (const u8*)data + take, len - take);
    s->hashing = h;
    return res;
}

static bool sink_can_resume(Sink* s) {
    return s->type != SINK_PROBE || s->probe_len > 0;
}

static Result sink_reset(Sink* s) {
    if (s->hashing) {
        mbedtls_sha256_free(&s->sha);
        mbedtls_sha256_init(&s->sha);
        mbedtls_sha256_starts_ret(&s->sha, 0);
    }
    switch (s->type) {
        case SINK_PROBE:
            s->probe_len = 0;
            s->written = 0;
            return 0;
        case SINK_FILE:
            fclose(s->f);
            s->f = fopen(s->part, "wb");
            s->written = 0;
            return s->f ? 0 : R_SB_IO;
        case SINK_CIA:
            AM_CancelCIAInstall(s->h);
            s->written = 0;
            return sink_start_cia(s);
        case SINK_TICKET:
            AMNET_InstallTicketAbort(s->h);
            s->written = 0;
            return AMNET_InstallTicketBegin(&s->h);
    }
    return 0;
}

static Result sink_finish(Sink* s, bool ok) {
    Result res = 0;
    if (ok && s->type == SINK_PROBE) {
        // small payload that never filled the probe buffer
        if (s->probe_len == 0) return R_SB_BAD_DATA;
        bool h = s->hashing;
        s->hashing = false;
        res = sink_resolve(s);
        s->hashing = h;
        if (R_FAILED(res)) ok = false;
    }
    switch (s->type) {
        case SINK_PROBE:
            break;
        case SINK_FILE:
            if (s->f) {
                if (fclose(s->f) != 0 && ok) res = R_SB_IO;
                s->f = NULL;
            }
            if (ok && R_SUCCEEDED(res)) {
                remove(s->path);
                if (rename(s->part, s->path) != 0) res = R_SB_IO;
            } else {
                remove(s->part);
            }
            break;
        case SINK_CIA:
            if (ok) {
                res = AM_FinishCiaInstall(s->h);
                if (R_SUCCEEDED(res) && (s->title_id == 0x0004013800000002ULL || s->title_id == 0x0004013820000002ULL))
                    res = AM_InstallFirm(s->title_id);
                if (R_SUCCEEDED(res)) s->it->installed_title = s->title_id;
            } else {
                AM_CancelCIAInstall(s->h);
            }
            break;
        case SINK_TICKET:
            res = ok ? AMNET_InstallTicketFinish(s->h) : AMNET_InstallTicketAbort(s->h);
            break;
    }
    free(s->probe);
    s->probe = NULL;
    if (s->hashing) mbedtls_sha256_free(&s->sha);
    return res;
}

// ---------------------------------------------------------------- writer thread

static void writer_thread(void* arg) {
    while (true) {
        LightSemaphore_Acquire(&s_filled, 1);
        if (s_quit && !s_wsink) break;
        int i = s_cons;
        s_cons = (s_cons + 1) % RING;
        if (s_ring_len[i] && s_wsink && R_SUCCEEDED(s_werr)) {
            Result r = sink_write(s_wsink, s_ring[i], s_ring_len[i]);
            if (R_FAILED(r)) s_werr = r;
        }
        s_ring_len[i] = 0;
        LightSemaphore_Release(&s_free, 1);
    }
}

typedef struct {
    DlItem* it;
    Sink* sink;
    HttpRequest* req;
    u32 fill;
    bool have_buf;
    bool checked;
    bool paused;
    u64 base;
    u64 sample_bytes;
    u64 sample_time;
} Pipe;

static void pipe_drain(Pipe* p) {
    if (p->have_buf) {
        s_ring_len[s_prod] = p->fill;
        s_prod = (s_prod + 1) % RING;
        p->have_buf = false;
        p->fill = 0;
        LightSemaphore_Release(&s_filled, 1);
    }
    for (int i = 0; i < RING; i++) LightSemaphore_Acquire(&s_free, 1);
    LightSemaphore_Release(&s_free, RING);
}

static size_t pipe_write(const void* data, size_t len, void* user) {
    Pipe* p = user;
    DlItem* it = p->it;
    if (it->cancel_req || s_quit) return 0;
    if (it->pause_req || s_sys_paused) {
        p->paused = true;
        return 0;
    }
    if (R_FAILED(s_werr)) return 0;
    if (!p->checked) {
        p->checked = true;
        if (p->req->resume_from > 0 && p->req->last_status != 206) {
            // server ignored the Range header: start the sink over
            pipe_drain(p);
            if (R_FAILED(s_werr = sink_reset(p->sink))) return 0;
            p->base = 0;
        }
        if (p->req->total_size > 0) it->total_bytes = p->req->total_size;
        else if (p->req->last_status == 200 && it->expected_size) it->total_bytes = it->expected_size;
    }
    const u8* src = data;
    size_t left = len;
    while (left) {
        if (!p->have_buf) {
            LightSemaphore_Acquire(&s_free, 1);
            p->have_buf = true;
            p->fill = 0;
        }
        u32 take = MIN(left, (size_t)(CHUNK - p->fill));
        memcpy(s_ring[s_prod] + p->fill, src, take);
        p->fill += take;
        src += take;
        left -= take;
        if (p->fill == CHUNK) {
            s_ring_len[s_prod] = CHUNK;
            s_prod = (s_prod + 1) % RING;
            p->have_buf = false;
            LightSemaphore_Release(&s_filled, 1);
        }
    }
    p->base += len;
    it->done_bytes = p->base;
    u64 now = osGetTime();
    if (now - p->sample_time >= 500) {
        float inst = (p->base - p->sample_bytes) * 1000.0f / (float)(now - p->sample_time);
        it->speed = it->speed <= 0 ? inst : it->speed * 0.6f + inst * 0.4f;
        p->sample_time = now;
        p->sample_bytes = p->base;
    }
    return len;
}

static void wait_while_paused(DlItem* it) {
    if (!(it->pause_req || s_sys_paused) || it->cancel_req) return;
    it->state = DLS_PAUSED;
    it->speed = 0;
    while ((it->pause_req || s_sys_paused) && !it->cancel_req && !s_quit) svcSleepThread(100000000LL);
    it->state = DLS_RUNNING;
}

static Result pipe_run(DlItem* it, const char* url, Sink* sink) {
    Result res = 0;
    int attempt = 0;
    while (true) {
        wait_while_paused(it);
        if (it->cancel_req || s_quit) return R_SB_CANCELLED;
        it->state = DLS_RUNNING;

        HttpRequest req = {0};
        req.url = url;
        req.cancel = &it->cancel_req;
        Pipe p = {0};
        p.it = it;
        p.sink = sink;
        p.req = &req;
        p.base = sink_can_resume(sink) ? sink->written : 0;
        p.sample_bytes = p.base;
        p.sample_time = osGetTime();
        if (!sink_can_resume(sink) && sink->written) sink_reset(sink);
        req.resume_from = p.base;
        req.write = pipe_write;
        req.user = &p;
        s_werr = 0;
        s_wsink = sink;

        res = http_perform(&req);
        pipe_drain(&p);
        s_wsink = NULL;
        if (R_FAILED(s_werr)) return s_werr;  // storage / AM failure is fatal

        if (R_SUCCEEDED(res)) {
            if (req.total_size > 0 && sink->written != (u64)req.total_size) res = R_SB_SIZE_MISMATCH;
            else if (it->expected_size && sink->written != it->expected_size) res = R_SB_SIZE_MISMATCH;
            else return 0;
        }
        if (it->cancel_req || s_quit) return R_SB_CANCELLED;
        if (p.paused) continue;
        if (res == R_SB_HTTP && req.status == 416 && sink->written) {
            sink_reset(sink);
            continue;
        }
        if (res == R_SB_HTTP && req.status < 500 && req.status != 429) {
            snprintf(it->error, sizeof(it->error), "HTTP %ld", req.status);
            return res;
        }
        if (res == R_SB_SIZE_MISMATCH && attempt >= 2) return res;
        if (++attempt > MAX_RETRIES) {
            if (req.error[0]) str_copy(it->error, req.error, sizeof(it->error));
            return res;
        }
        // exponential backoff, interruptible
        u64 wait_ms = MIN(30000ULL, 1000ULL << (attempt - 1));
        dl_set_status(it, "Connection lost, retrying in %llus (%d/%d)", wait_ms / 1000, attempt, MAX_RETRIES);
        it->speed = 0;
        for (u64 t = 0; t < wait_ms && !it->cancel_req && !s_quit; t += 100) svcSleepThread(100000000LL);
    }
}

static void sink_init(Sink* s, DlItem* it, const char* url) {
    memset(s, 0, sizeof(*s));
    s->type = SINK_PROBE;
    s->it = it;
    url_filename(s->url_name, sizeof(s->url_name), url);
    if (it->has_sha) {
        s->hashing = true;
        mbedtls_sha256_init(&s->sha);
        mbedtls_sha256_starts_ret(&s->sha, 0);
    }
}

// ---------------------------------------------------------------- helpers for scripts

void dl_set_status(DlItem* it, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char tmp[128];
    vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    LightLock_Lock(&s_lock);
    str_copy(it->status, tmp, sizeof(it->status));
    LightLock_Unlock(&s_lock);
}

bool dl_should_stop(DlItem* it) {
    return it->cancel_req || s_quit;
}

Result dl_to_file(DlItem* it, const char* url, const char* path) {
    Sink s;
    sink_init(&s, it, url);
    it->done_bytes = it->total_bytes = 0;
    Result res = sink_open_file(&s, path, false);
    if (R_FAILED(res)) return res;
    dl_set_status(it, "Downloading %s", path_filename(path));
    res = pipe_run(it, url, &s);
    Result fr = sink_finish(&s, R_SUCCEEDED(res));
    return R_SUCCEEDED(res) ? fr : res;
}

Result dl_install_url(DlItem* it, const char* url) {
    Sink s;
    sink_init(&s, it, url);
    s.cia_only = true;
    it->done_bytes = it->total_bytes = 0;
    dl_set_status(it, "Downloading & installing");
    Result res = pipe_run(it, url, &s);
    Result fr = sink_finish(&s, R_SUCCEEDED(res));
    return R_SUCCEEDED(res) ? fr : res;
}

Result dl_install_file(DlItem* it, const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return R_SB_NOT_FOUND;
    u8* buf = malloc(CHUNK);
    if (!buf) {
        fclose(f);
        return R_SB_NO_MEMORY;
    }
    fseek(f, 0, SEEK_END);
    it->total_bytes = ftell(f);
    fseek(f, 0, SEEK_SET);
    it->done_bytes = 0;
    Sink s;
    memset(&s, 0, sizeof(s));
    s.it = it;
    Result res = 0;
    size_t n = fread(buf, 1, CHUNK, f);
    if (fbi_is_cia(buf, n)) {
        res = fbi_cia_title_id(buf, n, &s.title_id);
        if (R_SUCCEEDED(res)) res = sink_start_cia(&s);
        dl_set_status(it, "Installing %016llX", s.title_id);
    } else if (fbi_is_ticket(buf, n)) {
        res = fbi_ticket_title_id(buf, n, &s.title_id);
        if (R_SUCCEEDED(res)) {
            AM_DeleteTicket(s.title_id);
            res = AMNET_InstallTicketBegin(&s.h);
            s.type = SINK_TICKET;
        }
        dl_set_status(it, "Installing ticket %016llX", s.title_id);
    } else {
        res = R_SB_UNSUPPORTED;
    }
    if (R_SUCCEEDED(res)) {
        u64 t0 = osGetTime(), sb = 0;
        while (n > 0) {
            if (it->cancel_req || s_quit) {
                res = R_SB_CANCELLED;
                break;
            }
            wait_while_paused(it);
            if (R_FAILED(res = sink_write_raw(&s, buf, n))) break;
            it->done_bytes += n;
            u64 now = osGetTime();
            if (now - t0 >= 500) {
                it->speed = (it->done_bytes - sb) * 1000.0f / (now - t0);
                t0 = now;
                sb = it->done_bytes;
            }
            n = fread(buf, 1, CHUNK, f);
        }
        if (ferror(f) && R_SUCCEEDED(res)) res = R_SB_IO;
        Result fr = sink_finish(&s, R_SUCCEEDED(res));
        if (R_SUCCEEDED(res)) res = fr;
    }
    free(buf);
    fclose(f);
    return res;
}

Result dl_github_asset(DlItem* it, const char* repo, const char* pattern, bool prerelease, char* out_url, size_t n) {
    char api[300];
    snprintf(api, sizeof(api), "https://api.github.com/repos/%s/releases%s", repo, prerelease ? "?per_page=5" : "/latest");
    char* body = NULL;
    dl_set_status(it, "Looking up %s", repo);
    Result res = http_get_buffer(api, &body, NULL, 4 * 1024 * 1024, &it->cancel_req);
    if (R_FAILED(res)) return res;
    cJSON* root = cJSON_Parse(body);
    free(body);
    if (!root) return R_SB_BAD_DATA;
    cJSON* rel = cJSON_IsArray(root) ? cJSON_GetArrayItem(root, 0) : root;
    cJSON* assets = rel ? cJSON_GetObjectItemCaseSensitive(rel, "assets") : NULL;
    res = R_SB_NOT_FOUND;
    cJSON* a;
    cJSON_ArrayForEach(a, assets) {
        cJSON* name = cJSON_GetObjectItemCaseSensitive(a, "name");
        cJSON* dl = cJSON_GetObjectItemCaseSensitive(a, "browser_download_url");
        if (!cJSON_IsString(name) || !cJSON_IsString(dl)) continue;
        bool match = re_full_match(pattern, name->valuestring) || !strcmp(name->valuestring, pattern);
        if (match) {
            str_copy(out_url, dl->valuestring, n);
            res = 0;
            break;
        }
    }
    cJSON_Delete(root);
    return res;
}

typedef struct {
    const char* msg;
    LightEvent ev;
    bool answer;
} Prompt;

static void prompt_cb(int choice, void* user) {
    Prompt* p = user;
    p->answer = choice == 1;
    LightEvent_Signal(&p->ev);
}

static void prompt_open(void* arg) {
    Prompt* p = arg;
    dialog_confirm("Install step", p->msg, "Yes", false, prompt_cb, p);
}

bool dl_prompt(DlItem* it, const char* message) {
    Prompt p = {.msg = message};
    LightEvent_Init(&p.ev, RESET_ONESHOT);
    jobs_run_on_main(prompt_open, &p);
    while (LightEvent_WaitTimeout(&p.ev, 100000000LL) && !s_quit) {
    }
    return p.answer;
}

// ---------------------------------------------------------------- item execution

static Result run_url(DlItem* it) {
    Sink s;
    sink_init(&s, it, it->url);
    dl_set_status(it, "Downloading");
    Result res = pipe_run(it, it->url, &s);
    if (R_SUCCEEDED(res) && s.hashing) {
        u8 digest[32];
        mbedtls_sha256_finish_ret(&s.sha, digest);
        if (memcmp(digest, it->sha256, 32) != 0) res = R_SB_HASH_MISMATCH;
    }
    Result fr = sink_finish(&s, R_SUCCEEDED(res));
    return R_SUCCEEDED(res) ? fr : res;
}

static Result run_self_update(DlItem* it) {
    if (g_is_cia) return run_url(it);
    // 3dsx build: replace the running .3dsx in place (atomically via .part rename)
    char path[256];
    str_copy(path, g_self_path[0] ? g_self_path : "sdmc:/3ds/ShopBrew.3dsx", sizeof(path));
    Sink s;
    sink_init(&s, it, it->url);
    Result res = sink_open_file(&s, path, false);
    if (R_FAILED(res)) return res;
    res = pipe_run(it, it->url, &s);
    if (R_SUCCEEDED(res) && s.hashing) {
        u8 digest[32];
        mbedtls_sha256_finish_ret(&s.sha, digest);
        if (memcmp(digest, it->sha256, 32) != 0) res = R_SB_HASH_MISMATCH;
    }
    Result fr = sink_finish(&s, R_SUCCEEDED(res));
    return R_SUCCEEDED(res) ? fr : res;
}

static void done_main(void* arg) {
    DlItem* copy = arg;
    if (s_done_cb) s_done_cb(copy);
    free(copy);
}

static void run_item(DlItem* it) {
    Result res = 0;
    it->state = DLS_RUNNING;
    switch (it->kind) {
        case DLK_URL:
            res = run_url(it);
            break;
        case DLK_SELF_UPDATE:
            res = run_self_update(it);
            break;
        case DLK_FILE_INSTALL:
            res = dl_install_file(it, it->path);
            if (R_SUCCEEDED(res) && it->delete_after) remove(it->path);
            break;
        case DLK_SCRIPT:
            res = script_run(it, it->script_json);
            break;
    }
    it->result = res;
    it->speed = 0;
    if (res == R_SB_CANCELLED || it->cancel_req) {
        it->state = DLS_CANCELLED;
        dl_set_status(it, "Cancelled");
    } else if (R_FAILED(res)) {
        it->state = DLS_FAILED;
        if (!it->error[0]) str_copy(it->error, result_explain(res), sizeof(it->error));
        dl_set_status(it, "Failed (0x%08lX)", res);
    } else {
        it->state = DLS_DONE;
        if (it->total_bytes) it->done_bytes = it->total_bytes;
        dl_set_status(it, "Complete");
    }
    DlItem* copy = malloc(sizeof(DlItem));
    if (copy) {
        LightLock_Lock(&s_lock);
        *copy = *it;
        copy->script_json = NULL;
        copy->next = NULL;
        LightLock_Unlock(&s_lock);
        jobs_run_on_main(done_main, copy);
    }
}

static void worker_thread(void* arg) {
    while (!s_quit) {
        DlItem* next = NULL;
        LightLock_Lock(&s_lock);
        for (DlItem* it = s_items; it; it = it->next) {
            if (it->state == DLS_QUEUED && !it->pause_req) {
                next = it;
                break;
            }
        }
        if (next) next->state = DLS_RUNNING;
        LightLock_Unlock(&s_lock);
        if (!next) {
            LightEvent_WaitTimeout(&s_wake, 250000000LL);
            continue;
        }
        run_item(next);
    }
}

// ---------------------------------------------------------------- public API

void dlq_init(void) {
    LightLock_Init(&s_lock);
    LightEvent_Init(&s_wake, RESET_ONESHOT);
    LightSemaphore_Init(&s_filled, 0, RING);
    LightSemaphore_Init(&s_free, RING, RING);
    for (int i = 0; i < RING; i++) s_ring[i] = malloc(CHUNK);
    mkdirs(APP_DIR "/downloads");
    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    s_writer = thread_spawn(writer_thread, NULL, 0x8000, prio - 2, true);
    s_thread = thread_spawn(worker_thread, NULL, 0x40000, prio - 1, true);
}

void dlq_exit(void) {
    s_quit = true;
    LightLock_Lock(&s_lock);
    for (DlItem* it = s_items; it; it = it->next) it->cancel_req = true;
    LightLock_Unlock(&s_lock);
    LightEvent_Signal(&s_wake);
    if (s_thread) {
        threadJoin(s_thread, U64_MAX);
        threadFree(s_thread);
    }
    s_wsink = NULL;
    LightSemaphore_Release(&s_filled, 1);
    if (s_writer) {
        threadJoin(s_writer, U64_MAX);
        threadFree(s_writer);
    }
    while (s_items) {
        DlItem* n = s_items->next;
        free(s_items->script_json);
        free(s_items);
        s_items = n;
    }
    for (int i = 0; i < RING; i++) free(s_ring[i]);
}

static u32 add(DlItem* it) {
    LightLock_Lock(&s_lock);
    it->id = s_next_id++;
    it->state = DLS_QUEUED;
    DlItem** tail = &s_items;
    while (*tail) tail = &(*tail)->next;
    *tail = it;
    LightLock_Unlock(&s_lock);
    LightEvent_Signal(&s_wake);
    return it->id;
}

u32 dlq_new_batch(void) {
    return s_next_batch++;
}

u32 dlq_add_url(const char* url, const char* title, u32 batch) {
    DlItem* it = calloc(1, sizeof(DlItem));
    if (!it) return 0;
    it->kind = DLK_URL;
    str_copy(it->url, url, sizeof(it->url));
    if (title && *title) str_copy(it->title, title, sizeof(it->title));
    else url_filename(it->title, sizeof(it->title), url);
    it->batch = batch;
    str_copy(it->status, "Waiting", sizeof(it->status));
    return add(it);
}

u32 dlq_add_file_install(const char* path, bool delete_after) {
    DlItem* it = calloc(1, sizeof(DlItem));
    if (!it) return 0;
    it->kind = DLK_FILE_INSTALL;
    str_copy(it->path, path, sizeof(it->path));
    str_copy(it->title, path_filename(path), sizeof(it->title));
    it->delete_after = delete_after;
    str_copy(it->status, "Waiting", sizeof(it->status));
    return add(it);
}

u32 dlq_add_script(const char* title, const char* script_json, const char* entry_key, const char* version) {
    DlItem* it = calloc(1, sizeof(DlItem));
    if (!it) return 0;
    it->kind = DLK_SCRIPT;
    str_copy(it->title, title, sizeof(it->title));
    it->script_json = sb_strdup(script_json);
    str_copy(it->entry_key, entry_key ? entry_key : "", sizeof(it->entry_key));
    str_copy(it->version, version ? version : "", sizeof(it->version));
    str_copy(it->status, "Waiting", sizeof(it->status));
    return add(it);
}

u32 dlq_add_self_update(const char* url, u64 size, const u8* sha256, const char* version) {
    DlItem* it = calloc(1, sizeof(DlItem));
    if (!it) return 0;
    it->kind = DLK_SELF_UPDATE;
    str_copy(it->url, url, sizeof(it->url));
    snprintf(it->title, sizeof(it->title), "ShopBrew %s", version);
    str_copy(it->version, version, sizeof(it->version));
    it->expected_size = size;
    if (sha256) {
        memcpy(it->sha256, sha256, 32);
        it->has_sha = true;
    }
    str_copy(it->status, "Waiting", sizeof(it->status));
    return add(it);
}

bool dlq_batch_finished(u32 batch) {
    bool done = true;
    LightLock_Lock(&s_lock);
    for (DlItem* it = s_items; it; it = it->next)
        if (it->batch == batch && (it->state == DLS_QUEUED || it->state == DLS_RUNNING || it->state == DLS_PAUSED)) done = false;
    LightLock_Unlock(&s_lock);
    return done;
}

int dlq_snapshot(DlItem* out, int max) {
    int n = 0;
    LightLock_Lock(&s_lock);
    for (DlItem* it = s_items; it && n < max; it = it->next) {
        out[n] = *it;
        out[n].script_json = NULL;
        out[n].next = NULL;
        n++;
    }
    LightLock_Unlock(&s_lock);
    return n;
}

static DlItem* find(u32 id);

bool dlq_get(u32 id, DlItem* out) {
    bool ok = false;
    LightLock_Lock(&s_lock);
    DlItem* it = find(id);
    if (it) {
        *out = *it;
        out->script_json = NULL;
        out->next = NULL;
        ok = true;
    }
    LightLock_Unlock(&s_lock);
    return ok;
}

float dlq_fraction(const DlItem* it) {
    if (it->state == DLS_DONE) return 1.0f;
    float part = it->total_bytes ? (float)it->done_bytes / it->total_bytes : 0.0f;
    if (it->kind == DLK_SCRIPT && it->steps > 1) return CLAMP(((it->step - 1) + part) / it->steps, 0.0f, 1.0f);
    return CLAMP(part, 0.0f, 1.0f);
}

u32 dlq_find_key(const char* key) {
    u32 id = 0;
    LightLock_Lock(&s_lock);
    for (DlItem* it = s_items; it; it = it->next)
        if (it->kind == DLK_SCRIPT && !strcmp(it->entry_key, key)) id = it->id;
    LightLock_Unlock(&s_lock);
    return id;
}

static DlItem* find(u32 id) {
    for (DlItem* it = s_items; it; it = it->next)
        if (it->id == id) return it;
    return NULL;
}

void dlq_pause(u32 id, bool pause) {
    LightLock_Lock(&s_lock);
    DlItem* it = find(id);
    if (it) {
        it->pause_req = pause;
        if (it->state == DLS_QUEUED && pause) it->state = DLS_PAUSED;
        else if (it->state == DLS_PAUSED && !pause && it->done_bytes == 0 && it->status[0] == 'W') it->state = DLS_QUEUED;
    }
    LightLock_Unlock(&s_lock);
    LightEvent_Signal(&s_wake);
}

void dlq_cancel(u32 id) {
    LightLock_Lock(&s_lock);
    DlItem* it = find(id);
    if (it) {
        it->cancel_req = true;
        if (it->state == DLS_QUEUED || (it->state == DLS_PAUSED && it->status[0] == 'W')) it->state = DLS_CANCELLED;
    }
    LightLock_Unlock(&s_lock);
}

void dlq_retry(u32 id) {
    LightLock_Lock(&s_lock);
    DlItem* it = find(id);
    if (it && (it->state == DLS_FAILED || it->state == DLS_CANCELLED)) {
        it->cancel_req = it->pause_req = false;
        it->done_bytes = it->total_bytes = 0;
        it->error[0] = 0;
        it->result = 0;
        str_copy(it->status, "Waiting", sizeof(it->status));
        it->state = DLS_QUEUED;
    }
    LightLock_Unlock(&s_lock);
    LightEvent_Signal(&s_wake);
}

void dlq_clear_finished(void) {
    LightLock_Lock(&s_lock);
    DlItem** pp = &s_items;
    while (*pp) {
        DlItem* it = *pp;
        if (it->state == DLS_DONE || it->state == DLS_FAILED || it->state == DLS_CANCELLED) {
            *pp = it->next;
            free(it->script_json);
            free(it);
        } else {
            pp = &it->next;
        }
    }
    LightLock_Unlock(&s_lock);
}

int dlq_active_count(void) {
    int n = 0;
    LightLock_Lock(&s_lock);
    for (DlItem* it = s_items; it; it = it->next)
        if (it->state == DLS_QUEUED || it->state == DLS_RUNNING || it->state == DLS_PAUSED) n++;
    LightLock_Unlock(&s_lock);
    return n;
}

void dlq_system_pause(bool paused) {
    s_sys_paused = paused;
}

void dlq_set_done_callback(DlqDoneFn fn) {
    s_done_cb = fn;
}
