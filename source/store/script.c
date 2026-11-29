#include "store/script.h"
#include "util/errors.h"
#include "util/settings.h"
#include "util/util.h"
#include "util/relite.h"
#include "cJSON.h"

#include <archive.h>
#include <archive_entry.h>
#include <sys/stat.h>

static void replace(char* s, size_t n, const char* what, const char* with) {
    char* p = strstr(s, what);
    if (!p) return;
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%.*s%s%s", (int)(p - s), s, with, p + strlen(what));
    str_copy(s, tmp, n);
}

void script_resolve_path(const char* in, char* out, size_t n) {
    char s[512];
    str_copy(s, in, sizeof(s));
    // %3DSX%/name.ext optionally goes into its own folder
    const char* tag = "%3DSX%/";
    char* p = strstr(s, tag);
    if (p && g_settings.folder_3dsx) {
        const char* file = p + strlen(tag);
        const char* dot = strrchr(file, '.');
        if (dot && !strchr(file, '/')) {
            char tmp[512];
            snprintf(tmp, sizeof(tmp), "%.*s%s/%.*s/%s", (int)(p - s), s, g_settings.path_3dsx, (int)(dot - file), file, file);
            str_copy(s, tmp, sizeof(s));
        }
    }
    replace(s, sizeof(s), "%3DSX%", g_settings.path_3dsx);
    replace(s, sizeof(s), "%NDS%", g_settings.path_nds);
    replace(s, sizeof(s), "%FIRM%", g_settings.path_firm);
    replace(s, sizeof(s), "%ARCHIVE_DEFAULT%", g_settings.path_archive);
    if (s[0] == '/') snprintf(out, n, "sdmc:%s", s);
    else str_copy(out, s, n);
}

static const char* jget(cJSON* o, const char* k) {
    cJSON* v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}

static bool same_path(const char* a, const char* b) {
    if (!a || !b) return false;
    char pa[512], pb[512];
    script_resolve_path(a, pa, sizeof(pa));
    script_resolve_path(b, pb, sizeof(pb));
    return !strcasecmp(pa, pb);
}

static Result copy_file(const char* src, const char* dst) {
    FILE* in = fopen(src, "rb");
    if (!in) return R_SB_NOT_FOUND;
    char dir[512];
    path_parent(dir, dst, sizeof(dir));
    mkdirs(dir);
    FILE* out = fopen(dst, "wb");
    if (!out) {
        fclose(in);
        return R_SB_IO;
    }
    u8* buf = malloc(128 * 1024);
    Result res = buf ? 0 : R_SB_NO_MEMORY;
    size_t n;
    while (buf && (n = fread(buf, 1, 128 * 1024, in)) > 0)
        if (fwrite(buf, 1, n, out) != n) {
            res = R_SB_IO;
            break;
        }
    free(buf);
    fclose(in);
    if (fclose(out) != 0) res = R_SB_IO;
    return res;
}

static Result extract(DlItem* it, const char* archive_path, const char* pattern, const char* out_dir) {
    struct archive* a = archive_read_new();
    archive_read_support_format_all(a);
    archive_read_support_filter_all(a);
    if (archive_read_open_filename(a, archive_path, 0x10000) != ARCHIVE_OK) {
        archive_read_free(a);
        return R_SB_EXTRACT;
    }
    Result res = 0;
    int extracted = 0;
    u8* buf = malloc(0x30000);
    struct archive_entry* e;
    it->done_bytes = 0;
    it->total_bytes = file_size(archive_path);
    while (buf && archive_read_next_header(a, &e) == ARCHIVE_OK) {
        if (dl_should_stop(it)) {
            res = R_SB_CANCELLED;
            break;
        }
        const char* name = archive_entry_pathname(e);
        int ms = 0, me = 0;
        if (!re_search(pattern ? pattern : "", name, &ms, &me)) continue;
        char dst[768];
        snprintf(dst, sizeof(dst), "%s%s", out_dir, name + me);
        dl_set_status(it, "Extracting %s", path_filename(name));
        if (S_ISDIR(archive_entry_mode(e))) {
            mkdirs(dst);
            continue;
        }
        char dir[768];
        path_parent(dir, dst, sizeof(dir));
        mkdirs(dir);
        FILE* f = fopen(dst, "wb");
        if (!f) {
            res = R_SB_IO;
            break;
        }
        la_ssize_t r;
        while ((r = archive_read_data(a, buf, 0x30000)) > 0) {
            if (fwrite(buf, 1, r, f) != (size_t)r) {
                res = R_SB_IO;
                break;
            }
        }
        if (fclose(f) != 0 && R_SUCCEEDED(res)) res = R_SB_IO;
        if (r < 0) res = R_SB_EXTRACT;
        if (R_FAILED(res)) break;
        extracted++;
        la_int64_t pos = archive_filter_bytes(a, -1);
        if (pos > 0) it->done_bytes = pos;
    }
    free(buf);
    archive_read_free(a);
    if (R_SUCCEEDED(res) && extracted == 0) res = R_SB_NOT_FOUND;
    return res;
}

Result script_run(DlItem* it, const char* json) {
    cJSON* steps = cJSON_Parse(json);
    if (!cJSON_IsArray(steps)) {
        cJSON_Delete(steps);
        return R_SB_BAD_DATA;
    }
    int count = cJSON_GetArraySize(steps);
    it->steps = count;
    Result res = 0;
    char p1[512], p2[512], url[512];
    for (int i = 0; i < count && R_SUCCEEDED(res); i++) {
        if (dl_should_stop(it)) {
            res = R_SB_CANCELLED;
            break;
        }
        it->step = i + 1;
        cJSON* s = cJSON_GetArrayItem(steps, i);
        const char* type = jget(s, "type");
        if (!type) continue;

        if (!strcmp(type, "downloadFile") || !strcmp(type, "downloadRelease")) {
            const char* out = jget(s, "output");
            if (!out) {
                res = R_SB_BAD_DATA;
                break;
            }
            if (!strcmp(type, "downloadRelease")) {
                const char* repo = jget(s, "repo");
                const char* file = jget(s, "file");
                cJSON* pre = cJSON_GetObjectItemCaseSensitive(s, "includePrereleases");
                if (!repo || !file) {
                    res = R_SB_BAD_DATA;
                    break;
                }
                if (R_FAILED(res = dl_github_asset(it, repo, file, cJSON_IsTrue(pre), url, sizeof(url)))) break;
            } else {
                const char* f = jget(s, "file");
                if (!f) {
                    res = R_SB_BAD_DATA;
                    break;
                }
                str_copy(url, f, sizeof(url));
            }
            // download -> installCia -> deleteFile of the same file: stream straight into AM
            cJSON* next = cJSON_GetArrayItem(steps, i + 1);
            const char* nt = next ? jget(next, "type") : NULL;
            if (nt && !strcmp(nt, "installCia") && same_path(jget(next, "file"), out)) {
                res = dl_install_url(it, url);
                if (R_SUCCEEDED(res)) {
                    i++;
                    cJSON* after = cJSON_GetArrayItem(steps, i + 1);
                    const char* at = after ? jget(after, "type") : NULL;
                    if (at && !strcmp(at, "deleteFile") && same_path(jget(after, "file"), out)) i++;
                    continue;
                }
                if (res != R_SB_BAD_DATA) break;
                res = 0;  // not a CIA stream after all: fall back to temp file + install
            }
            script_resolve_path(out, p1, sizeof(p1));
            res = dl_to_file(it, url, p1);
        } else if (!strcmp(type, "installCia")) {
            const char* f = jget(s, "file");
            if (!f) continue;
            script_resolve_path(f, p1, sizeof(p1));
            res = dl_install_file(it, p1);
        } else if (!strcmp(type, "extractFile")) {
            const char* f = jget(s, "file");
            const char* out = jget(s, "output");
            if (!f || !out) {
                res = R_SB_BAD_DATA;
                break;
            }
            script_resolve_path(f, p1, sizeof(p1));
            script_resolve_path(out, p2, sizeof(p2));
            res = extract(it, p1, jget(s, "input"), p2);
        } else if (!strcmp(type, "deleteFile")) {
            const char* f = jget(s, "file");
            if (f) {
                script_resolve_path(f, p1, sizeof(p1));
                remove(p1);
            }
        } else if (!strcmp(type, "rmdir") || !strcmp(type, "deleteDir")) {
            const char* d = jget(s, "directory");
            if (d) {
                script_resolve_path(d, p1, sizeof(p1));
                dl_set_status(it, "Removing %s", path_filename(p1));
                delete_recursive(p1);
            }
        } else if (!strcmp(type, "mkdir")) {
            const char* d = jget(s, "directory");
            if (d) {
                script_resolve_path(d, p1, sizeof(p1));
                mkdirs(p1);
            }
        } else if (!strcmp(type, "move") || !strcmp(type, "copy")) {
            const char* o = jget(s, "old");
            const char* n = jget(s, "new");
            if (!o || !n) continue;
            script_resolve_path(o, p1, sizeof(p1));
            script_resolve_path(n, p2, sizeof(p2));
            char dir[512];
            path_parent(dir, p2, sizeof(dir));
            mkdirs(dir);
            if (!strcmp(type, "move")) {
                remove(p2);
                if (rename(p1, p2) != 0) {
                    res = copy_file(p1, p2);
                    if (R_SUCCEEDED(res)) remove(p1);
                }
            } else {
                res = copy_file(p1, p2);
            }
        } else if (!strcmp(type, "promptMessage") || !strcmp(type, "promptMsg")) {
            const char* msg = jget(s, "message");
            int skip = 0;
            cJSON* c = cJSON_GetObjectItemCaseSensitive(s, "count");
            if (cJSON_IsNumber(c)) skip = c->valueint;
            if (!dl_prompt(it, msg ? msg : "Continue?")) {
                if (skip > 0) i += skip;
                else res = R_SB_CANCELLED;
            }
        } else if (!strcmp(type, "skip")) {
            cJSON* c = cJSON_GetObjectItemCaseSensitive(s, "count");
            if (cJSON_IsNumber(c)) i += c->valueint;
        } else if (!strcmp(type, "exit")) {
            break;
        }
    }
    cJSON_Delete(steps);
    return res;
}
