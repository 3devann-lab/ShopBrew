#pragma once
#include "common.h"

typedef enum { DLK_URL, DLK_FILE_INSTALL, DLK_SCRIPT, DLK_SELF_UPDATE } DlKind;
typedef enum { DLS_QUEUED, DLS_RUNNING, DLS_PAUSED, DLS_DONE, DLS_FAILED, DLS_CANCELLED } DlState;

typedef struct DlItem {
    u32 id;
    DlKind kind;
    volatile DlState state;
    char title[96];
    char status[128];
    char url[512];
    char path[512];
    bool delete_after;
    char* script_json;
    char entry_key[160];
    char version[40];
    volatile u64 done_bytes, total_bytes;
    volatile float speed;
    int step, steps;
    Result result;
    char error[160];
    volatile bool pause_req, cancel_req;
    u32 batch;
    u64 expected_size;
    u8 sha256[32];
    bool has_sha;
    u64 installed_title;
    struct DlItem* next;
} DlItem;

void dlq_init(void);
void dlq_exit(void);

u32 dlq_add_url(const char* url, const char* title, u32 batch);
u32 dlq_add_file_install(const char* path, bool delete_after);
u32 dlq_add_script(const char* title, const char* script_json, const char* entry_key, const char* version);
u32 dlq_add_self_update(const char* url, u64 size, const u8* sha256, const char* version);
u32 dlq_new_batch(void);
bool dlq_batch_finished(u32 batch);

int dlq_snapshot(DlItem* out, int max);
bool dlq_get(u32 id, DlItem* out);
u32 dlq_find_key(const char* entry_key);
// Overall progress 0..1 (multi-step scripts count each step).
float dlq_fraction(const DlItem* it);
void dlq_pause(u32 id, bool pause);
void dlq_cancel(u32 id);
void dlq_retry(u32 id);
void dlq_clear_finished(void);
int dlq_active_count(void);
void dlq_system_pause(bool paused);

// Called on the main thread when an install finishes (for chimes / refreshes).
typedef void (*DlqDoneFn)(const DlItem* item);
void dlq_set_done_callback(DlqDoneFn fn);

// ---- helpers used by the script runner (worker thread only) ----
void dl_set_status(DlItem* it, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
Result dl_to_file(DlItem* it, const char* url, const char* path);
Result dl_install_url(DlItem* it, const char* url);
Result dl_install_file(DlItem* it, const char* path);
Result dl_github_asset(DlItem* it, const char* repo, const char* pattern, bool prerelease, char* out_url, size_t n);
bool dl_prompt(DlItem* it, const char* message);
bool dl_should_stop(DlItem* it);
