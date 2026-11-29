#include "store/store.h"
#include "store/script.h"
#include "net/http.h"
#include "ui/gfx.h"
#include "util/jobs.h"
#include "util/util.h"
#include "util/errors.h"
#include "util/log.h"
#include "cJSON.h"

#define INSTALLED_PATH APP_DIR "/installed.json"

Catalog g_catalog;

static volatile bool s_loading;
static char s_status[128] = "Loading store...";
static u32 s_generation;
static u64 s_last_attempt;
static cJSON* s_installed;  // key -> version, owned by main thread

typedef struct {
    Catalog cat;
    void* sheet_data[MAX_REPOS][4];
    size_t sheet_size[MAX_REPOS][4];
    int repo_count;
    char repos[MAX_REPOS][REPO_URL_MAX];
    char error[200];
    Result error_res;
} RefreshJob;

const char* category_name(Category c) {
    static const char* n[] = {"Games", "Emulators", "Utilities", "Themes"};
    return c < CAT_COUNT ? n[c] : "";
}

int category_icon(Category c) {
    switch (c) {
        case CAT_GAMES: return sprites_games_idx;
        case CAT_EMULATORS: return sprites_emulators_idx;
        case CAT_UTILITIES: return sprites_utilities_idx;
        default: return sprites_themes_idx;
    }
}

static char* jstr(cJSON* o, const char* k) {
    cJSON* v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) && v->valuestring[0] ? sb_strdup(v->valuestring) : NULL;
}

static int jint(cJSON* o, const char* k, int def) {
    cJSON* v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? v->valueint : def;
}

static void free_entry(StoreEntry* e) {
    free(e->title);
    free(e->author);
    free(e->description);
    free(e->version);
    free(e->license);
    free(e->updated);
    free(e->notes);
    free(e->installed_file);
    for (int i = 0; i < e->screenshot_count; i++) free(e->screenshots[i]);
    free(e->screenshots);
    free(e->title_ids);
    for (int i = 0; i < e->download_count; i++) {
        free(e->downloads[i].name);
        free(e->downloads[i].script_json);
        free(e->downloads[i].size);
    }
    free(e->downloads);
}

static void free_catalog(Catalog* c, bool sheets) {
    for (int i = 0; i < c->count; i++) free_entry(&c->entries[i]);
    free(c->entries);
    for (int i = 0; i < CAT_COUNT; i++) free(c->by_cat[i]);
    if (sheets) {
        for (int s = 0; s < c->source_count; s++)
            for (int k = 0; k < c->sources[s].sheet_count; k++)
                if (c->sources[s].sheets[k]) C2D_SpriteSheetFree(c->sources[s].sheets[k]);
    }
    memset(c, 0, sizeof(*c));
}

static u32 categorize(cJSON* info, const char* title, const char* desc) {
    u32 mask = 0;
    cJSON* cats = cJSON_GetObjectItemCaseSensitive(info, "category");
    cJSON* c;
    cJSON_ArrayForEach(c, cats) {
        if (!cJSON_IsString(c)) continue;
        const char* s = c->valuestring;
        if (!strcasecmp(s, "game") || !strcasecmp(s, "games")) mask |= 1 << CAT_GAMES;
        else if (!strcasecmp(s, "emulator") || !strcasecmp(s, "emulators")) mask |= 1 << CAT_EMULATORS;
        else if (!strncasecmp(s, "theme", 5)) mask |= 1 << CAT_THEMES;
        else mask |= 1 << CAT_UTILITIES;
    }
    if ((title && str_icontains(title, "theme")) || (desc && str_icontains(desc, " themes")) || (desc && str_icontains(desc, "theme manager")))
        mask |= 1 << CAT_THEMES;
    if (!mask) mask = 1 << CAT_UTILITIES;
    return mask;
}

static u32 parse_color(const char* s) {
    if (!s || *s != '#' || strlen(s) < 7) return 0;
    unsigned long v = strtoul(s + 1, NULL, 16);
    return C2D_Color32((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF, 0xFF);
}

static void parse_store(Catalog* cat, int src, cJSON* root) {
    cJSON* info = cJSON_GetObjectItemCaseSensitive(root, "storeInfo");
    StoreSource* so = &cat->sources[src];
    char* t = jstr(info, "title");
    char* a = jstr(info, "author");
    str_copy(so->title, t ? t : "Store", sizeof(so->title));
    str_copy(so->author, a ? a : "", sizeof(so->author));
    free(t);
    free(a);
    so->revision = jint(info, "revision", 0);
    so->ok = true;
    u32 src_hash = str_hash(so->url);

    cJSON* content = cJSON_GetObjectItemCaseSensitive(root, "storeContent");
    int n = cJSON_GetArraySize(content);
    StoreEntry* grown = realloc(cat->entries, (cat->count + n) * sizeof(StoreEntry));
    if (!grown) return;
    cat->entries = grown;
    cJSON* item;
    cJSON_ArrayForEach(item, content) {
        cJSON* ei = cJSON_GetObjectItemCaseSensitive(item, "info");
        if (!cJSON_IsObject(ei)) continue;
        StoreEntry* e = &cat->entries[cat->count];
        memset(e, 0, sizeof(*e));
        e->title = jstr(ei, "title");
        if (!e->title) continue;
        e->author = jstr(ei, "author");
        e->description = jstr(ei, "description");
        e->version = jstr(ei, "version");
        e->license = jstr(ei, "license");
        e->updated = jstr(ei, "last_updated");
        e->notes = jstr(ei, "releasenotes");
        e->icon_index = jint(ei, "icon_index", -1);
        e->sheet_index = jint(ei, "sheet_index", 0);
        e->stars = jint(ei, "stars", 0);
        char* col = jstr(ei, "color");
        e->color = parse_color(col);
        free(col);
        e->source = src;
        e->cat_mask = categorize(ei, e->title, e->description);
        snprintf(e->key, sizeof(e->key), "%08lX/%s", src_hash, e->title);

        cJSON* consoles = cJSON_GetObjectItemCaseSensitive(ei, "console");
        cJSON* con;
        e->is_3ds = !cJSON_IsArray(consoles) || cJSON_GetArraySize(consoles) == 0;
        cJSON_ArrayForEach(con, consoles) if (cJSON_IsString(con) && !strcasecmp(con->valuestring, "3DS")) e->is_3ds = true;

        cJSON* shots = cJSON_GetObjectItemCaseSensitive(ei, "screenshots");
        int sc = cJSON_GetArraySize(shots);
        if (sc > 0) {
            e->screenshots = calloc(sc, sizeof(char*));
            cJSON* s;
            cJSON_ArrayForEach(s, shots) {
                char* url = cJSON_IsObject(s) ? jstr(s, "url") : (cJSON_IsString(s) ? sb_strdup(s->valuestring) : NULL);
                if (url && e->screenshots) e->screenshots[e->screenshot_count++] = url;
                else free(url);
            }
        }
        cJSON* tids = cJSON_GetObjectItemCaseSensitive(ei, "title_ids");
        int tc = cJSON_GetArraySize(tids);
        if (tc > 0) {
            e->title_ids = calloc(tc, sizeof(u32));
            cJSON* tv;
            cJSON_ArrayForEach(tv, tids) if (cJSON_IsNumber(tv) && e->title_ids) e->title_ids[e->title_id_count++] = (u32)tv->valuedouble;
        }
        cJSON* files = cJSON_GetObjectItemCaseSensitive(ei, "installed_files");
        cJSON* f0 = cJSON_GetArrayItem(files, 0);
        if (cJSON_IsString(f0)) e->installed_file = sb_strdup(f0->valuestring);

        int dc = cJSON_GetArraySize(item) - 1;
        if (dc > 0) e->downloads = calloc(dc, sizeof(StoreDownload));
        cJSON* d;
        cJSON_ArrayForEach(d, item) {
            if (!d->string || !strcmp(d->string, "info") || !e->downloads) continue;
            cJSON* script = cJSON_IsArray(d) ? d : cJSON_GetObjectItemCaseSensitive(d, "script");
            if (!cJSON_IsArray(script)) continue;
            StoreDownload* sd = &e->downloads[e->download_count++];
            sd->name = sb_strdup(d->string);
            sd->script_json = cJSON_PrintUnformatted(script);
            sd->size = cJSON_IsObject(d) ? jstr(d, "size") : NULL;
        }
        cat->count++;
    }
}

static void build_indexes(Catalog* cat) {
    for (int c = 0; c < CAT_COUNT; c++) {
        cat->by_cat[c] = malloc(sizeof(int) * MAX(1, cat->count));
        cat->cat_count[c] = 0;
    }
    // 3DS titles first, then by stars
    int* order = malloc(sizeof(int) * MAX(1, cat->count));
    if (!order) return;
    for (int i = 0; i < cat->count; i++) order[i] = i;
    for (int i = 1; i < cat->count; i++) {
        int v = order[i], j = i - 1;
        StoreEntry* ev = &cat->entries[v];
        while (j >= 0) {
            StoreEntry* ej = &cat->entries[order[j]];
            bool before = (ev->is_3ds && !ej->is_3ds) || (ev->is_3ds == ej->is_3ds && ev->stars > ej->stars);
            if (!before) break;
            order[j + 1] = order[j];
            j--;
        }
        order[j + 1] = v;
    }
    for (int k = 0; k < cat->count; k++) {
        int i = order[k];
        for (int c = 0; c < CAT_COUNT; c++)
            if ((cat->entries[i].cat_mask & (1 << c)) && cat->by_cat[c]) cat->by_cat[c][cat->cat_count[c]++] = i;
    }
    cat->featured_count = 0;
    for (int k = 0; k < cat->count && cat->featured_count < 12; k++) {
        StoreEntry* e = &cat->entries[order[k]];
        if (e->is_3ds && e->download_count > 0 && e->description) cat->featured[cat->featured_count++] = order[k];
    }
    free(order);
}

static void store_paths(const char* url, char* json_path, size_t n) {
    snprintf(json_path, n, STORES_DIR "/%08lX.unistore", str_hash(url));
}

static int cached_revision(const char* path) {
    char* txt = file_read_all(path, NULL);
    if (!txt) return -1;
    // cheap scan instead of a full parse
    const char* r = strstr(txt, "\"revision\"");
    int rev = -1;
    if (r) {
        r = strchr(r, ':');
        if (r) rev = atoi(r + 1);
    }
    free(txt);
    return rev;
}

static void fetch_sheet(const char* url, const char* store_url, int k, bool changed) {
    char sp[256];
    snprintf(sp, sizeof(sp), STORES_DIR "/%08lX-%d.t3x", str_hash(store_url), k);
    if (changed || !file_exists(sp)) {
        Result r = http_get_file(url, sp, NULL);
        if (R_FAILED(r)) log_write("Store sheet %s failed: 0x%08lX", url, r);
    }
}

static void refresh_work(void* arg) {
    RefreshJob* j = arg;
    mkdirs(STORES_DIR);
    bool online = http_online();
    if (!online) log_write("Store refresh: not connected to Wi-Fi, using cache");
    for (int r = 0; r < j->repo_count; r++) {
        const char* url = j->repos[r];
        StoreSource* so = &j->cat.sources[j->cat.source_count];
        memset(so, 0, sizeof(*so));
        str_copy(so->url, url, sizeof(so->url));
        char path[256];
        store_paths(url, path, sizeof(path));
        snprintf(s_status, sizeof(s_status), "Updating %s...", path_filename(url));

        cJSON* root = NULL;
        if (online) {
            char* body = NULL;
            size_t len = 0;
            char err[128] = "";
            Result res = http_get_buffer_ex(url, &body, &len, 16 * 1024 * 1024, NULL, err, sizeof(err));
            if (R_SUCCEEDED(res)) {
                root = cJSON_Parse(body);
                if (root && cJSON_GetObjectItemCaseSensitive(root, "storeInfo")) {
                    int new_rev = jint(cJSON_GetObjectItemCaseSensitive(root, "storeInfo"), "revision", 0);
                    bool changed = new_rev != cached_revision(path);
                    if (!file_write_all(path, body, len)) log_write("Store: couldn't write cache %s", path);
                    free(body);
                    body = NULL;
                    cJSON* info = cJSON_GetObjectItemCaseSensitive(root, "storeInfo");
                    cJSON* sheets = cJSON_GetObjectItemCaseSensitive(info, "sheetURL");
                    if (cJSON_IsString(sheets)) {
                        fetch_sheet(sheets->valuestring, url, 0, changed);
                    } else {
                        int k = 0;
                        cJSON* sh;
                        cJSON_ArrayForEach(sh, sheets) {
                            if (k >= 4 || !cJSON_IsString(sh)) break;
                            fetch_sheet(sh->valuestring, url, k++, changed);
                        }
                    }
                } else {
                    log_write("Store %s: response is not a UniStore file (%u bytes)", url, (unsigned)len);
                    snprintf(j->error, sizeof(j->error), "%s isn't a valid UniStore file", path_filename(url));
                    cJSON_Delete(root);
                    root = NULL;
                }
                free(body);
            } else {
                log_write("Store %s: download failed 0x%08lX %s", url, res, err);
                snprintf(j->error, sizeof(j->error), "Couldn't download %s: %s (0x%08lX)", path_filename(url), err[0] ? err : result_explain(res), res);
                j->error_res = res;
            }
        }
        if (!root) {
            char* txt = file_read_all(path, NULL);
            if (txt) {
                root = cJSON_Parse(txt);
                free(txt);
            }
        }
        if (!root) continue;
        snprintf(s_status, sizeof(s_status), "Reading %s...", path_filename(url));
        int src = j->cat.source_count++;
        parse_store(&j->cat, src, root);
        cJSON_Delete(root);
        for (int k = 0; k < 4; k++) {
            char sp[256];
            snprintf(sp, sizeof(sp), STORES_DIR "/%08lX-%d.t3x", str_hash(url), k);
            j->sheet_data[src][k] = file_read_all(sp, &j->sheet_size[src][k]);
            if (!j->sheet_data[src][k]) break;
        }
    }
    build_indexes(&j->cat);
    log_write("Store refresh: %d apps from %d source(s)", j->cat.count, j->cat.source_count);
}

static void check_installed_work(void* arg);

static void refresh_done(void* arg) {
    RefreshJob* j = arg;
    free_catalog(&g_catalog, true);
    g_catalog = j->cat;
    for (int s = 0; s < g_catalog.source_count; s++) {
        StoreSource* so = &g_catalog.sources[s];
        so->sheet_count = 0;
        for (int k = 0; k < 4 && j->sheet_data[s][k]; k++) {
            so->sheets[k] = C2D_SpriteSheetLoadFromMem(j->sheet_data[s][k], j->sheet_size[s][k]);
            if (so->sheets[k]) {
                for (size_t i = 0; i < C2D_SpriteSheetCount(so->sheets[k]); i++) {
                    C2D_Image img = C2D_SpriteSheetGetImage(so->sheets[k], i);
                    C3D_TexSetFilter(img.tex, GPU_LINEAR, GPU_LINEAR);
                    break;
                }
            }
            so->sheet_count = k + 1;
            free(j->sheet_data[s][k]);
        }
    }
    s_loading = false;
    s_generation++;
    s_last_attempt = osGetTime();
    if (g_catalog.count) snprintf(s_status, sizeof(s_status), "%d apps", g_catalog.count);
    else if (j->error[0]) str_copy(s_status, j->error, sizeof(s_status));
    else if (!http_online()) str_copy(s_status, "Not connected to Wi-Fi. The store will load once you're online.", sizeof(s_status));
    else str_copy(s_status, "No store data. Tap Refresh to try again.", sizeof(s_status));
    free(j);
    store_recheck_installed();
}

void store_refresh(void) {
    if (s_loading) return;
    RefreshJob* j = calloc(1, sizeof(RefreshJob));
    if (!j) return;
    j->repo_count = g_settings.repo_count;
    memcpy(j->repos, g_settings.repos, sizeof(j->repos));
    s_loading = true;
    jobs_submit(refresh_work, refresh_done, j);
}

void store_tick(void) {
    // empty store (e.g. started before Wi-Fi connected): retry every 15 s while online
    if (s_loading || g_catalog.count || !s_last_attempt) return;
    if (osGetTime() - s_last_attempt < 15000 || !http_online()) return;
    log_write("Store empty, retrying refresh");
    store_refresh();
}

bool store_loading(void) {
    return s_loading;
}

const char* store_status(void) {
    return s_status;
}

u32 store_generation(void) {
    return s_generation;
}

const C2D_Image* store_icon(const StoreEntry* e) {
    static C2D_Image img;
    if (e->source < 0 || e->source >= g_catalog.source_count || e->icon_index < 0) return NULL;
    StoreSource* so = &g_catalog.sources[e->source];
    if (e->sheet_index < 0 || e->sheet_index >= so->sheet_count || !so->sheets[e->sheet_index]) return NULL;
    if ((size_t)e->icon_index >= C2D_SpriteSheetCount(so->sheets[e->sheet_index])) return NULL;
    img = C2D_SpriteSheetGetImage(so->sheets[e->sheet_index], e->icon_index);
    return &img;
}

// ---------------------------------------------------------------- installed tracking

typedef struct {
    int count;
    u32 gen;
    bool* installed;
    bool* update;
    char** keys;
    char** versions;     // recorded versions (from installed.json)
    char** cur_versions; // store versions
    u32** tids;
    int* tid_counts;
    char** files;
} InstallCheck;

static void check_installed_work(void* arg) {
    InstallCheck* c = arg;
    u32 n = 0;
    u64* ids = NULL;
    u32 total = 0;
    FS_MediaType media[2] = {MEDIATYPE_SD, MEDIATYPE_NAND};
    for (int m = 0; m < 2; m++) {
        if (R_FAILED(AM_GetTitleCount(media[m], &n)) || !n) continue;
        u64* grown = realloc(ids, (total + n) * sizeof(u64));
        if (!grown) break;
        ids = grown;
        u32 read = 0;
        if (R_SUCCEEDED(AM_GetTitleList(&read, media[m], n, ids + total))) total += read;
    }
    for (int i = 0; i < c->count; i++) {
        bool inst = false;
        for (int t = 0; t < c->tid_counts[i] && !inst; t++)
            for (u32 k = 0; k < total; k++)
                if (((ids[k] >> 8) & 0xFFFFF) == c->tids[i][t] && (ids[k] >> 32) == 0x00040000) {
                    inst = true;
                    break;
                }
        if (!inst && c->versions[i]) inst = true;
        if (!inst && c->files[i]) {
            char p[512];
            script_resolve_path(c->files[i], p, sizeof(p));
            inst = file_exists(p) || dir_exists(p);
        }
        c->installed[i] = inst;
        c->update[i] = inst && c->versions[i] && c->cur_versions[i] && strcmp(c->versions[i], c->cur_versions[i]) != 0;
    }
    free(ids);
}

static void check_installed_done(void* arg) {
    InstallCheck* c = arg;
    if (c->gen == s_generation && c->count == g_catalog.count) {
        for (int i = 0; i < c->count; i++) {
            g_catalog.entries[i].installed = c->installed[i];
            g_catalog.entries[i].update = c->update[i];
        }
    }
    for (int i = 0; i < c->count; i++) {
        free(c->versions[i]);
        free(c->cur_versions[i]);
        free(c->files[i]);
        free(c->tids[i]);
    }
    free(c->installed);
    free(c->update);
    free(c->versions);
    free(c->cur_versions);
    free(c->files);
    free(c->tids);
    free(c->tid_counts);
    free(c->keys);
    free(c);
}

void store_recheck_installed(void) {
    int n = g_catalog.count;
    if (!n) return;
    InstallCheck* c = calloc(1, sizeof(InstallCheck));
    if (!c) return;
    c->count = n;
    c->gen = s_generation;
    c->installed = calloc(n, sizeof(bool));
    c->update = calloc(n, sizeof(bool));
    c->versions = calloc(n, sizeof(char*));
    c->cur_versions = calloc(n, sizeof(char*));
    c->files = calloc(n, sizeof(char*));
    c->tids = calloc(n, sizeof(u32*));
    c->tid_counts = calloc(n, sizeof(int));
    c->keys = calloc(n, sizeof(char*));
    if (!c->installed || !c->update || !c->versions || !c->cur_versions || !c->files || !c->tids || !c->tid_counts) {
        c->count = 0;
        check_installed_done(c);
        return;
    }
    for (int i = 0; i < n; i++) {
        StoreEntry* e = &g_catalog.entries[i];
        cJSON* v = s_installed ? cJSON_GetObjectItemCaseSensitive(s_installed, e->key) : NULL;
        c->versions[i] = cJSON_IsString(v) ? sb_strdup(v->valuestring) : NULL;
        c->cur_versions[i] = sb_strdup(e->version);
        c->files[i] = sb_strdup(e->installed_file);
        if (e->title_id_count) {
            c->tids[i] = malloc(e->title_id_count * sizeof(u32));
            if (c->tids[i]) {
                memcpy(c->tids[i], e->title_ids, e->title_id_count * sizeof(u32));
                c->tid_counts[i] = e->title_id_count;
            }
        }
    }
    jobs_submit(check_installed_work, check_installed_done, c);
}

void store_mark_installed(const char* key, const char* version) {
    if (!key || !*key) return;
    if (!s_installed) s_installed = cJSON_CreateObject();
    cJSON_DeleteItemFromObjectCaseSensitive(s_installed, key);
    cJSON_AddStringToObject(s_installed, key, version ? version : "");
    char* txt = cJSON_Print(s_installed);
    if (txt) {
        file_write_all(INSTALLED_PATH, txt, strlen(txt));
        free(txt);
    }
    int idx = store_find_key(key);
    if (idx >= 0) {
        g_catalog.entries[idx].installed = true;
        g_catalog.entries[idx].update = false;
    }
}

int store_find_key(const char* key) {
    for (int i = 0; i < g_catalog.count; i++)
        if (!strcmp(g_catalog.entries[i].key, key)) return i;
    return -1;
}

int store_search(const char* q, int* out, int max) {
    int n = 0;
    // title matches first, then author/description matches
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < g_catalog.count && n < max; i++) {
            StoreEntry* e = &g_catalog.entries[i];
            bool t = str_icontains(e->title, q);
            bool o = str_icontains(e->author, q) || str_icontains(e->description, q);
            if ((pass == 0 && t) || (pass == 1 && !t && o)) out[n++] = i;
        }
    }
    return n;
}

void store_init(void) {
    char* txt = file_read_all(INSTALLED_PATH, NULL);
    if (txt) {
        s_installed = cJSON_Parse(txt);
        free(txt);
    }
    store_refresh();
}

void store_exit(void) {
    free_catalog(&g_catalog, true);
    cJSON_Delete(s_installed);
    s_installed = NULL;
}
