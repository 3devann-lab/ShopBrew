#include "net/update.h"
#include "net/dlqueue.h"
#include "net/http.h"
#include "ui/dialog.h"
#include "ui/gfx.h"
#include "ui/toast.h"
#include "util/jobs.h"
#include "util/util.h"
#include "cJSON.h"

typedef struct {
    bool manual;
    Result res;
    bool newer;
    char version[40];
    char url[512];
    char notes[400];
    u64 size;
    u8 sha[32];
    bool has_sha;
} UpdateJob;

static volatile bool s_checking;
static UpdateJob* s_pending;

static int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void work(void* arg) {
    UpdateJob* j = arg;
    char* body = NULL;
    j->res = http_get_buffer("https://api.github.com/repos/" GITHUB_REPO "/releases/latest", &body, NULL, 2 * 1024 * 1024, NULL);
    if (R_FAILED(j->res)) return;
    cJSON* root = cJSON_Parse(body);
    free(body);
    if (!root) return;
    cJSON* tag = cJSON_GetObjectItemCaseSensitive(root, "tag_name");
    cJSON* notes = cJSON_GetObjectItemCaseSensitive(root, "body");
    if (cJSON_IsString(tag)) {
        str_copy(j->version, tag->valuestring, sizeof(j->version));
        j->newer = version_compare(tag->valuestring, APP_VERSION) > 0;
    }
    if (cJSON_IsString(notes)) str_copy(j->notes, notes->valuestring, sizeof(j->notes));
    const char* want = g_is_cia ? ".cia" : ".3dsx";
    cJSON* a;
    cJSON_ArrayForEach(a, cJSON_GetObjectItemCaseSensitive(root, "assets")) {
        cJSON* name = cJSON_GetObjectItemCaseSensitive(a, "name");
        cJSON* url = cJSON_GetObjectItemCaseSensitive(a, "browser_download_url");
        if (!cJSON_IsString(name) || !cJSON_IsString(url) || !str_iends_with(name->valuestring, want)) continue;
        str_copy(j->url, url->valuestring, sizeof(j->url));
        cJSON* size = cJSON_GetObjectItemCaseSensitive(a, "size");
        if (cJSON_IsNumber(size)) j->size = (u64)size->valuedouble;
        cJSON* digest = cJSON_GetObjectItemCaseSensitive(a, "digest");
        if (cJSON_IsString(digest) && str_starts_with(digest->valuestring, "sha256:") && strlen(digest->valuestring) == 7 + 64) {
            const char* h = digest->valuestring + 7;
            j->has_sha = true;
            for (int i = 0; i < 32; i++) {
                int hi = hexval(h[i * 2]), lo = hexval(h[i * 2 + 1]);
                if (hi < 0 || lo < 0) {
                    j->has_sha = false;
                    break;
                }
                j->sha[i] = hi << 4 | lo;
            }
        }
        break;
    }
    cJSON_Delete(root);
}

static void on_confirm(int choice, void* user) {
    UpdateJob* j = user;
    if (choice == 1) {
        dlq_add_self_update(j->url, j->size, j->has_sha ? j->sha : NULL, j->version);
        toast(sprites_download_idx, "Downloading ShopBrew %s", j->version);
    }
    free(j);
    s_pending = NULL;
}

static void done(void* arg) {
    UpdateJob* j = arg;
    s_checking = false;
    if (R_FAILED(j->res)) {
        if (j->manual) dialog_error("Couldn't check for updates.", j->res);
        free(j);
        return;
    }
    if (j->newer && j->url[0]) {
        char msg[600];
        snprintf(msg, sizeof(msg), "ShopBrew %s is available (you have %s).\n\n%s", j->version, APP_VERSION, j->notes);
        s_pending = j;
        dialog_confirm("Update available", msg, "Update", false, on_confirm, j);
        return;
    }
    if (j->manual) {
        char msg[128];
        snprintf(msg, sizeof(msg), "You're on the latest version (%s).", APP_VERSION);
        dialog_message("No updates", msg);
    }
    free(j);
}

void update_check(bool manual) {
    if (s_checking || s_pending) return;
    UpdateJob* j = calloc(1, sizeof(UpdateJob));
    if (!j) return;
    j->manual = manual;
    s_checking = true;
    jobs_submit(work, done, j);
}

bool update_checking(void) {
    return s_checking;
}
