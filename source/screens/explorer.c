#include "screens/screens.h"
#include "audio/audio.h"
#include "fbi/fbi_common.h"
#include "fbi/fbi_fs.h"
#include "net/dlqueue.h"
#include "theme/theme.h"
#include "ui/dialog.h"
#include "ui/gfx.h"
#include "ui/input.h"
#include "ui/kbd.h"
#include "ui/toast.h"
#include "ui/widgets.h"
#include "util/errors.h"
#include "util/alive.h"
#include "util/jobs.h"
#include "util/settings.h"
#include "util/texcache.h"
#include "util/util.h"

#include <dirent.h>
#include <sys/stat.h>

// ---------------------------------------------------------------- shared clipboard

#define CLIP_MAX 64
static char* s_clip[CLIP_MAX];
static int s_clip_count;

static void clip_clear(void) {
    for (int i = 0; i < s_clip_count; i++) free(s_clip[i]);
    s_clip_count = 0;
}

static void clip_add(const char* p) {
    if (s_clip_count < CLIP_MAX) s_clip[s_clip_count++] = sb_strdup(p);
}

// ---------------------------------------------------------------- browser

typedef enum { FT_DIR, FT_FILE, FT_CIA, FT_TIK, FT_3DSX, FT_SMDH, FT_ARCHIVE } FileType;

typedef struct {
    char name[256];
    FileType type;
    u64 size;
} FEntry;

typedef struct {
    char root[32];
    char path[768];
    char title[64];
    bool writable;
    bool nand;
    FS_SystemMediaType space_media;
    bool has_space;
    FEntry* entries;
    int count;
    ListView lv;
    bool loading;
    int list_gen;
    // selected-file info
    int info_sel;
    char info_path[800];
    bool info_ready;
    bool info_has_smdh;
    Smdh* info_smdh;
    SmdhText info_text;
    char info_line[160];
    u64 free_bytes, total_bytes;
    float space_t;
    u32 token;
    void* job;  // in-flight ListJob (progress); cleared before it is freed
} Browser;

typedef struct {
    Browser* b;
    u32 token;
    int gen;
    char path[768];
    FEntry* entries;
    volatile int count;
} ListJob;

static FileType type_of(const char* name, bool dir) {
    if (dir) return FT_DIR;
    if (str_iends_with(name, ".cia")) return FT_CIA;
    if (str_iends_with(name, ".tik")) return FT_TIK;
    if (str_iends_with(name, ".3dsx")) return FT_3DSX;
    if (str_iends_with(name, ".smdh")) return FT_SMDH;
    if (str_iends_with(name, ".zip") || str_iends_with(name, ".7z") || str_iends_with(name, ".rar")) return FT_ARCHIVE;
    return FT_FILE;
}

static int cmp_entries(const void* a, const void* b) {
    const FEntry *x = a, *y = b;
    if ((x->type == FT_DIR) != (y->type == FT_DIR)) return x->type == FT_DIR ? -1 : 1;
    return strcasecmp(x->name, y->name);
}

static void list_work(void* arg) {
    ListJob* j = arg;
    DIR* d = opendir(j->path);
    if (!d) return;
    int cap = 64;
    j->entries = malloc(cap * sizeof(FEntry));
    struct dirent* e;
    char full[1024];
    while (j->entries && (e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (j->count == cap) {
            cap *= 2;
            FEntry* n = realloc(j->entries, cap * sizeof(FEntry));
            if (!n) break;
            j->entries = n;
        }
        FEntry* fe = &j->entries[j->count];
        str_copy(fe->name, e->d_name, sizeof(fe->name));
        path_join(full, sizeof(full), j->path, e->d_name);
        struct stat st;
        bool dir = e->d_type == DT_DIR;
        fe->size = 0;
        if (stat(full, &st) == 0) {
            dir = S_ISDIR(st.st_mode);
            fe->size = st.st_size;
        }
        fe->type = type_of(fe->name, dir);
        j->count++;
    }
    closedir(d);
    if (j->entries) qsort(j->entries, j->count, sizeof(FEntry), cmp_entries);
}

static void list_done(void* arg) {
    ListJob* j = arg;
    Browser* b = j->b;
    if (alive_check(j->token) && b->job == j) b->job = NULL;
    if (alive_check(j->token) && j->gen == b->list_gen) {
        free(b->entries);
        b->entries = j->entries;
        b->count = j->count;
        b->loading = false;
        listview_set_count(&b->lv, b->count);
        listview_mark_all(&b->lv, false);
        b->info_sel = -1;
    } else {
        free(j->entries);
    }
    free(j);
}

static void refresh(Browser* b) {
    ListJob* j = calloc(1, sizeof(ListJob));
    if (!j) return;
    j->b = b;
    j->token = b->token;
    j->gen = ++b->list_gen;
    str_copy(j->path, b->path, sizeof(j->path));
    b->loading = true;
    b->job = j;
    jobs_submit(list_work, list_done, j);
}

static void full_path(Browser* b, int i, char* out, size_t n) {
    path_join(out, n, b->path, b->entries[i].name);
}

static void row(ListView* lv, int i, ListRow* r) {
    Browser* b = lv->user;
    FEntry* e = &b->entries[i];
    static char sub[48];
    r->title = e->name;
    static const int icons[] = {sprites_folder_idx, sprites_file_idx, sprites_cia_idx, sprites_ticket_idx, sprites_app_idx, sprites_app_idx, sprites_file_idx};
    static const u32 hues[] = {0xFF1C9FFF, 0xFF8C8C8C, 0xFF2D8BFF, 0xFFD95B8E, 0xFF4BB23D, 0xFF4BB23D, 0xFF00A9F2};
    r->icon = icons[e->type];
    r->icon_bg = hues[e->type];
    if (e->type == FT_DIR) r->subtitle = "Folder";
    else {
        format_size(sub, sizeof(sub), e->size);
        r->subtitle = sub;
    }
}

// --- selected item info (top screen) ---

typedef struct {
    Browser* b;
    u32 token;
    int gen;
    char path[800];
    FileType type;
    Smdh* smdh;
    bool has_smdh;
    char line[160];
} InfoJob;

static void info_work(void* arg) {
    InfoJob* j = arg;
    if (j->type == FT_CIA) {
        CiaInfo ci;
        if (R_SUCCEEDED(fbi_cia_info(j->path, &ci))) {
            char sz[24];
            format_size(sz, sizeof(sz), ci.size);
            snprintf(j->line, sizeof(j->line), "Title ID %016llX  v%u  %s", ci.title_id, ci.version, sz);
            j->smdh = ci.smdh;
            j->has_smdh = ci.has_smdh;
        } else {
            str_copy(j->line, "Couldn't read CIA header", sizeof(j->line));
        }
    } else if (j->type == FT_TIK) {
        u64 tid = 0;
        if (R_SUCCEEDED(fbi_ticket_info(j->path, &tid))) snprintf(j->line, sizeof(j->line), "Ticket for %016llX", tid);
    } else if (j->type == FT_3DSX || j->type == FT_SMDH) {
        Smdh* s = malloc(sizeof(Smdh));
        bool ok = false;
        if (s) {
            if (j->type == FT_3DSX) ok = fbi_3dsx_smdh(j->path, s);
            else {
                FILE* f = fopen(j->path, "rb");
                if (f) {
                    ok = fread(s, 1, sizeof(Smdh), f) == sizeof(Smdh) && smdh_valid(s);
                    fclose(f);
                }
            }
        }
        if (ok) {
            j->smdh = s;
            j->has_smdh = true;
        } else {
            free(s);
        }
        str_copy(j->line, j->type == FT_3DSX ? "Homebrew application" : "SMDH icon file", sizeof(j->line));
    }
}

static void info_done(void* arg) {
    InfoJob* j = arg;
    Browser* b = j->b;
    if (alive_check(j->token) && j->gen == b->list_gen && !strcmp(j->path, b->info_path)) {
        free(b->info_smdh);
        b->info_smdh = j->smdh;
        b->info_has_smdh = j->has_smdh;
        if (j->has_smdh) {
            smdh_text(j->smdh, &b->info_text);
            texcache_smdh(j->path, j->smdh->large_icon);
        }
        str_copy(b->info_line, j->line, sizeof(b->info_line));
        b->info_ready = true;
    } else {
        free(j->smdh);
    }
    free(j);
}

static void request_info(Browser* b) {
    if (b->lv.sel == b->info_sel || b->count == 0) return;
    b->info_sel = b->lv.sel;
    FEntry* e = &b->entries[b->lv.sel];
    full_path(b, b->lv.sel, b->info_path, sizeof(b->info_path));
    b->info_ready = false;
    b->info_has_smdh = false;
    b->info_line[0] = 0;
    if (e->type != FT_CIA && e->type != FT_TIK && e->type != FT_3DSX && e->type != FT_SMDH) {
        b->info_ready = true;
        return;
    }
    InfoJob* j = calloc(1, sizeof(InfoJob));
    if (!j) return;
    j->b = b;
    j->token = b->token;
    j->gen = b->list_gen;
    j->type = e->type;
    str_copy(j->path, b->info_path, sizeof(j->path));
    jobs_submit(info_work, info_done, j);
}

// --- file operations on a worker with a progress dialog ---

typedef enum { OP_COPY, OP_DELETE } OpKind;

typedef struct {
    Browser* b;
    u32 token;
    OpKind kind;
    char** paths;
    int count;
    char dest[768];
    Result res;
    int done_items;
} OpJob;

static bool op_progress(void* user, const char* cur, u64 done, u64 total) {
    char t[128];
    snprintf(t, sizeof(t), "%s", cur);
    dialog_progress_set(total ? (float)done / total : -1.0f, t);
    return !dialog_progress_cancelled();
}

static void op_work(void* arg) {
    OpJob* j = arg;
    for (int i = 0; i < j->count && R_SUCCEEDED(j->res); i++) {
        if (j->kind == OP_COPY) {
            if (!fbi_path_is_mounted(j->paths[i])) {
                j->res = R_SB_NOT_FOUND;
                break;
            }
            j->res = fbi_copy(j->paths[i], j->dest, op_progress, NULL);
        } else {
            j->res = fbi_delete(j->paths[i], op_progress, NULL);
        }
        if (R_SUCCEEDED(j->res)) j->done_items++;
    }
}

static void op_done(void* arg) {
    OpJob* j = arg;
    dialog_progress_close();
    if (R_FAILED(j->res) && j->res != R_SB_CANCELLED)
        dialog_error(j->kind == OP_COPY ? "Paste failed." : "Delete failed.", j->res);
    else if (R_SUCCEEDED(j->res))
        toast(j->kind == OP_COPY ? sprites_paste_idx : sprites_trash_idx, "%s %d item(s)", j->kind == OP_COPY ? "Pasted" : "Deleted", j->done_items);
    for (int i = 0; i < j->count; i++) free(j->paths[i]);
    free(j->paths);
    if (alive_check(j->token)) refresh(j->b);
    free(j);
}

static void run_op(Browser* b, OpKind kind, char** paths, int count) {
    OpJob* j = calloc(1, sizeof(OpJob));
    if (!j) return;
    j->b = b;
    j->token = b->token;
    j->kind = kind;
    j->paths = paths;
    j->count = count;
    str_copy(j->dest, b->path, sizeof(j->dest));
    dialog_progress_open(kind == OP_COPY ? "Pasting" : "Deleting", true);
    jobs_submit(op_work, op_done, j);
}

static char** collect(Browser* b, int* out_count, bool marked) {
    char** list = malloc(sizeof(char*) * MAX(1, b->count));
    int n = 0;
    if (!list) return NULL;
    char p[1024];
    for (int i = 0; i < b->count; i++) {
        bool take = marked ? (i < b->lv.marks_cap && b->lv.marks[i]) : i == b->lv.sel;
        if (!take) continue;
        full_path(b, i, p, sizeof(p));
        list[n++] = sb_strdup(p);
    }
    *out_count = n;
    return list;
}

static bool require_writable(Browser* b) {
    if (b->writable) return true;
    dialog_error("This location is read-only.", R_SB_READ_ONLY);
    return false;
}

// --- menus ---

static Browser* s_menu_b;
static int s_menu_ids[24];

enum {
    A_OPEN, A_INSTALL, A_INSTALL_DEL, A_CIA_INFO, A_TIK_INSTALL, A_TIK_INSTALL_DEL, A_TIK_INFO, A_LAUNCH, A_COPY, A_DELETE, A_RENAME,
    A_INFO, A_PASTE, A_NEWDIR, A_INSTALL_ALL, A_INSTALL_ALL_TIK, A_SELECT_ALL, A_REFRESH, A_BATCH_INSTALL, A_BATCH_DELETE, A_BATCH_COPY,
    A_CLEAR_MARKS,
};

static void delete_cb(int choice, void* user) {
    Browser* b = user;
    if (choice != 1 || s_menu_b != b) return;
    bool marked = b->lv.multi && listview_marked_count(&b->lv) > 0;
    int n = 0;
    char** list = collect(b, &n, marked);
    if (list && n) run_op(b, OP_DELETE, list, n);
    else free(list);
}

static void install_folder(Browser* b, bool tickets) {
    int n = 0;
    char p[1024];
    for (int i = 0; i < b->count; i++) {
        FileType t = b->entries[i].type;
        if ((tickets && t == FT_TIK) || (!tickets && t == FT_CIA)) {
            full_path(b, i, p, sizeof(p));
            dlq_add_file_install(p, false);
            n++;
        }
    }
    if (n) toast(sprites_download_idx, "Queued %d install(s)", n);
    else toast(sprites_info_idx, "No %s in this folder", tickets ? "tickets" : "CIAs");
}

static void install_all_cb(int choice, void* user) {
    Browser* b = user;
    if (choice == 1 && s_menu_b == b) install_folder(b, false);
}

static void install_all_tik_cb(int choice, void* user) {
    Browser* b = user;
    if (choice == 1 && s_menu_b == b) install_folder(b, true);
}

static void show_info(Browser* b, int i) {
    char p[1024], msg[600], sz[24];
    full_path(b, i, p, sizeof(p));
    FEntry* e = &b->entries[i];
    int files = 0;
    u64 size = e->type == FT_DIR ? fbi_tree_size(p, &files) : e->size;
    format_size(sz, sizeof(sz), size);
    char date[48] = "Unknown";
    u64 mtime = 0;
    if (R_SUCCEEDED(archive_getmtime(p, &mtime)) && mtime) {
        time_t t = (time_t)mtime;
        struct tm* tm = gmtime(&t);
        if (tm) strftime(date, sizeof(date), "%Y-%m-%d %H:%M", tm);
    }
    if (e->type == FT_DIR) snprintf(msg, sizeof(msg), "%s\n\nFolder with %d file(s)\nTotal size: %s\nModified: %s", p, files, sz, date);
    else snprintf(msg, sizeof(msg), "%s\n\nSize: %s (%llu bytes)\nModified: %s", p, sz, size, date);
    dialog_message(e->name, msg);
}

static void cia_info(Browser* b, int i) {
    char p[1024], msg[700], sz[24], req[24];
    full_path(b, i, p, sizeof(p));
    CiaInfo ci;
    Result res = fbi_cia_info(p, &ci);
    if (R_FAILED(res)) {
        dialog_error("Couldn't read the CIA.", res);
        return;
    }
    format_size(sz, sizeof(sz), ci.size);
    format_size(req, sizeof(req), ci.required);
    SmdhText t = {0};
    if (ci.has_smdh) smdh_text(ci.smdh, &t);
    snprintf(msg, sizeof(msg), "%s\n%s\n%s\n\nTitle ID: %016llX\nVersion: %u\nInstalled size: %s\nRequired space: %s\nDestination: %s",
             t.name[0] ? t.name : b->entries[i].name, t.desc, t.publisher, ci.title_id, ci.version, sz, req,
             fbi_title_destination(ci.title_id) == MEDIATYPE_NAND ? "NAND" : "SD card");
    free(ci.smdh);
    dialog_message("CIA info", msg);
}

static void tik_info(Browser* b, int i) {
    char p[1024], msg[300];
    full_path(b, i, p, sizeof(p));
    u64 tid = 0;
    Result res = fbi_ticket_info(p, &tid);
    if (R_FAILED(res)) {
        dialog_error("Couldn't read the ticket.", res);
        return;
    }
    AM_TitleInfo ti;
    bool installed = R_SUCCEEDED(AM_GetTitleInfo(MEDIATYPE_SD, 1, &tid, &ti)) || R_SUCCEEDED(AM_GetTitleInfo(MEDIATYPE_NAND, 1, &tid, &ti));
    snprintf(msg, sizeof(msg), "Title ID: %016llX\nTitle installed: %s", tid, installed ? "Yes" : "No");
    dialog_message("Ticket info", msg);
}

static void open_entry(Browser* b, int i);

static void menu_cb(int choice, void* user) {
    Browser* b = user;
    if (choice < 0 || s_menu_b != b) return;
    int act = s_menu_ids[choice];
    int i = b->lv.sel;
    char p[1024];
    if (b->count) full_path(b, i, p, sizeof(p));
    else p[0] = 0;
    switch (act) {
        case A_OPEN: open_entry(b, i); break;
        case A_INSTALL:
        case A_TIK_INSTALL:
            dlq_add_file_install(p, false);
            toast(sprites_download_idx, "Queued %s", b->entries[i].name);
            break;
        case A_INSTALL_DEL:
        case A_TIK_INSTALL_DEL:
            if (!require_writable(b)) break;
            dlq_add_file_install(p, true);
            toast(sprites_download_idx, "Queued %s (delete after)", b->entries[i].name);
            break;
        case A_CIA_INFO: cia_info(b, i); break;
        case A_TIK_INFO: tik_info(b, i); break;
        case A_LAUNCH: {
            Result r = fbi_launch_3dsx(p);
            if (R_FAILED(r))
                dialog_error("Launching .3dsx files needs ShopBrew to be running from the Homebrew Launcher (Luma3DS / Rosalina).", r);
            break;
        }
        case A_COPY:
            clip_clear();
            clip_add(p);
            toast(sprites_copy_idx, "Copied %s", b->entries[i].name);
            break;
        case A_BATCH_COPY: {
            clip_clear();
            for (int k = 0; k < b->count; k++)
                if (k < b->lv.marks_cap && b->lv.marks[k]) {
                    full_path(b, k, p, sizeof(p));
                    clip_add(p);
                }
            toast(sprites_copy_idx, "Copied %d item(s)", s_clip_count);
            break;
        }
        case A_DELETE:
        case A_BATCH_DELETE: {
            if (!require_writable(b)) break;
            char msg[400];
            if (act == A_DELETE) snprintf(msg, sizeof(msg), "Delete \"%s\"? This can't be undone.", b->entries[i].name);
            else snprintf(msg, sizeof(msg), "Delete %d selected item(s)? This can't be undone.", listview_marked_count(&b->lv));
            dialog_confirm("Delete", msg, "Delete", true, delete_cb, b);
            break;
        }
        case A_RENAME: {
            if (!require_writable(b)) break;
            char name[256];
            if (kbd_input("New name", b->entries[i].name, name, sizeof(name), false)) {
                char dst[1024];
                path_join(dst, sizeof(dst), b->path, name);
                if (rename(p, dst) != 0) dialog_error("Rename failed.", R_SB_IO);
                fbi_commit(dst);
                refresh(b);
            }
            break;
        }
        case A_INFO: show_info(b, i); break;
        case A_PASTE: {
            if (!require_writable(b)) break;
            if (!s_clip_count) {
                toast(sprites_info_idx, "Clipboard is empty");
                break;
            }
            char** list = malloc(sizeof(char*) * s_clip_count);
            if (!list) break;
            for (int k = 0; k < s_clip_count; k++) list[k] = sb_strdup(s_clip[k]);
            run_op(b, OP_COPY, list, s_clip_count);
            break;
        }
        case A_NEWDIR: {
            if (!require_writable(b)) break;
            char name[256];
            if (kbd_input("Folder name", "New Folder", name, sizeof(name), false)) {
                char dst[1024];
                path_join(dst, sizeof(dst), b->path, name);
                if (mkdir(dst, 0777) != 0) dialog_error("Couldn't create the folder.", R_SB_IO);
                fbi_commit(dst);
                refresh(b);
            }
            break;
        }
        case A_INSTALL_ALL:
            dialog_confirm("Install all CIAs", "Install every .cia file in this folder?", "Install", false, install_all_cb, b);
            break;
        case A_INSTALL_ALL_TIK:
            dialog_confirm("Install all tickets", "Install every .tik file in this folder?", "Install", false, install_all_tik_cb, b);
            break;
        case A_SELECT_ALL:
            b->lv.multi = true;
            listview_mark_all(&b->lv, true);
            break;
        case A_CLEAR_MARKS:
            listview_mark_all(&b->lv, false);
            b->lv.multi = false;
            break;
        case A_REFRESH: refresh(b); break;
        case A_BATCH_INSTALL: {
            int n = 0;
            for (int k = 0; k < b->count; k++)
                if (k < b->lv.marks_cap && b->lv.marks[k] && (b->entries[k].type == FT_CIA || b->entries[k].type == FT_TIK)) {
                    full_path(b, k, p, sizeof(p));
                    dlq_add_file_install(p, false);
                    n++;
                }
            toast(sprites_download_idx, "Queued %d install(s)", n);
            break;
        }
    }
}

static void show_menu(Browser* b, const char* title, const int* ids, int n) {
    static const char* labels[] = {
        "Open", "Install", "Install and delete", "CIA info", "Install ticket", "Install ticket and delete", "Ticket info",
        "Launch", "Copy", "Delete", "Rename", "Info", "Paste here", "New folder", "Install all CIAs here",
        "Install all tickets here", "Select all", "Refresh", "Install selected", "Delete selected", "Copy selected", "Clear selection",
    };
    static const int icons[] = {
        sprites_folder_idx, sprites_download_idx, sprites_download_idx, sprites_info_idx, sprites_ticket_idx, sprites_ticket_idx,
        sprites_info_idx, sprites_play_idx, sprites_copy_idx, sprites_trash_idx, sprites_rename_idx, sprites_info_idx,
        sprites_paste_idx, sprites_plus_idx, sprites_cia_idx, sprites_ticket_idx, sprites_select_idx, sprites_update_idx,
        sprites_download_idx, sprites_trash_idx, sprites_copy_idx, sprites_cross_idx,
    };
    MenuItem items[24];
    for (int k = 0; k < n && k < 24; k++) {
        s_menu_ids[k] = ids[k];
        bool destructive = ids[k] == A_DELETE || ids[k] == A_BATCH_DELETE || ids[k] == A_INSTALL_DEL || ids[k] == A_TIK_INSTALL_DEL;
        items[k] = (MenuItem){labels[ids[k]], icons[ids[k]], destructive};
    }
    s_menu_b = b;
    dialog_menu(title, items, n, menu_cb, b);
}

static void file_menu(Browser* b, int i) {
    FEntry* e = &b->entries[i];
    int ids[16], n = 0;
    switch (e->type) {
        case FT_CIA:
            ids[n++] = A_INSTALL;
            ids[n++] = A_INSTALL_DEL;
            ids[n++] = A_CIA_INFO;
            break;
        case FT_TIK:
            ids[n++] = A_TIK_INSTALL;
            ids[n++] = A_TIK_INSTALL_DEL;
            ids[n++] = A_TIK_INFO;
            break;
        case FT_3DSX:
            ids[n++] = A_LAUNCH;
            break;
        default:
            break;
    }
    ids[n++] = A_COPY;
    ids[n++] = A_RENAME;
    ids[n++] = A_DELETE;
    ids[n++] = A_INFO;
    show_menu(b, e->name, ids, n);
}

static void folder_menu(Browser* b) {
    int ids[16], n = 0;
    if (b->lv.multi && listview_marked_count(&b->lv) > 0) {
        ids[n++] = A_BATCH_INSTALL;
        ids[n++] = A_BATCH_COPY;
        ids[n++] = A_BATCH_DELETE;
        ids[n++] = A_SELECT_ALL;
        ids[n++] = A_CLEAR_MARKS;
        show_menu(b, "Selected items", ids, n);
        return;
    }
    if (b->count && b->entries[b->lv.sel].type == FT_DIR) {
        ids[n++] = A_COPY;
        ids[n++] = A_RENAME;
        ids[n++] = A_DELETE;
        ids[n++] = A_INFO;
    }
    ids[n++] = A_PASTE;
    ids[n++] = A_NEWDIR;
    ids[n++] = A_INSTALL_ALL;
    ids[n++] = A_INSTALL_ALL_TIK;
    ids[n++] = A_SELECT_ALL;
    ids[n++] = A_REFRESH;
    show_menu(b, b->count && b->entries[b->lv.sel].type == FT_DIR ? b->entries[b->lv.sel].name : "This folder", ids, n);
}

static void open_entry(Browser* b, int i) {
    if (i < 0 || i >= b->count) return;
    if (b->entries[i].type == FT_DIR) {
        char p[768];
        path_join(p, sizeof(p), b->path, b->entries[i].name);
        str_copy(b->path, p, sizeof(b->path));
        if (b->path[strlen(b->path) - 1] != '/') strncat(b->path, "/", sizeof(b->path) - strlen(b->path) - 1);
        b->lv.sel = 0;
        b->lv.sc.pos = 0;
        b->lv.multi = false;
        refresh(b);
    } else {
        file_menu(b, i);
    }
}

static bool go_up(Browser* b) {
    if (!strcmp(b->path, b->root)) return false;
    char parent[768];
    path_parent(parent, b->path, sizeof(parent));
    if (parent[strlen(parent) - 1] != '/') strncat(parent, "/", sizeof(parent) - strlen(parent) - 1);
    char prev[256];
    char tmp[768];
    str_copy(tmp, b->path, sizeof(tmp));
    size_t l = strlen(tmp);
    if (l && tmp[l - 1] == '/') tmp[l - 1] = 0;
    str_copy(prev, path_filename(tmp), sizeof(prev));
    str_copy(b->path, parent, sizeof(b->path));
    refresh(b);
    return true;
}

#define FOOT 26.0f

static void b_update(Screen* s) {
    Browser* b = s->data;
    if (!b->loading) {
        int a = listview_update(&b->lv);
        if (a >= 0) open_entry(b, a);
        request_info(b);
    }
    if ((g_in.down & KEY_R) || tap_inside(BOT_W - 92, SCR_H - FOOT + 3, 84, 20)) {
        audio_play(SFX_POP);
        folder_menu(b);
    }
    if (g_in.down & KEY_L) {
        b->lv.multi = true;
        bool all = listview_marked_count(&b->lv) == b->count;
        listview_mark_all(&b->lv, !all);
        audio_play(SFX_CLICK);
    }
    if (tap_inside(8, SCR_H - FOOT + 3, 60, 20)) {
        audio_play(SFX_BACK);
        if (!go_up(b)) screen_pop();
    }
    if (tap_inside(74, SCR_H - FOOT + 3, 74, 20)) {
        b->lv.multi = !b->lv.multi;
        if (!b->lv.multi) listview_mark_all(&b->lv, false);
        audio_play(SFX_CLICK);
    }
    b->space_t -= g_dt;
    if (b->has_space && b->space_t <= 0) {
        b->space_t = 3.0f;
        fbi_free_space(b->space_media, &b->free_bytes, &b->total_bytes);
    }
}

static bool b_header(Screen* s, int action) {
    Browser* b = s->data;
    if (action == HDR_BACK) return go_up(b);
    return false;
}

static void b_draw_top(Screen* s) {
    Browser* b = s->data;
    bg_top_draw();
    float d = 2.0f;
    draw_shadow(16 + stereo(d), 14, TOP_W - 32, 46, 14, 1.0f);
    draw_rrect(16 + stereo(d), 14, TOP_W - 32, 46, 14, g_theme.card);
    draw_sprite_c(b->nand ? sprites_nand_idx : sprites_sd_idx, 38 + stereo(d + 1), 37, 22, g_theme.accent);
    draw_text_clip(b->title, 56 + stereo(d), 18, 0.5f, g_theme.text, 200, ALIGN_LEFT);
    draw_text_clip(b->path, 56 + stereo(d), 38, 0.4f, g_theme.text_dim, TOP_W - 90, ALIGN_LEFT);
    if (!b->writable) draw_pill("Read-only", TOP_W - 100 + stereo(d), 20, 0.38f, g_theme.warn, C2D_Color32(255, 255, 255, 255));
    if (b->has_space && b->total_bytes) {
        char fs[24], ts[24], line[64];
        format_size(fs, sizeof(fs), b->free_bytes);
        format_size(ts, sizeof(ts), b->total_bytes);
        snprintf(line, sizeof(line), "%s free of %s", fs, ts);
        float used = 1.0f - (float)b->free_bytes / b->total_bytes;
        draw_progress(30 + stereo(1), 70, TOP_W - 60, 8, used, color_alpha(g_theme.card, 0.9f), g_theme.accent);
        draw_text(line, TOP_W / 2 + stereo(1), 80, 0.4f, g_theme.text_dim, ALIGN_CENTER);
    }
    // selection card
    if (!b->count) {
        draw_text(b->loading ? "Loading..." : "Empty folder", TOP_W / 2, 150, 0.55f, g_theme.text_dim, ALIGN_CENTER);
        return;
    }
    FEntry* e = &b->entries[b->lv.sel];
    float cy = 104, ch = 120;
    draw_shadow(16 + stereo(d), cy, TOP_W - 32, ch, 16, 1.2f);
    draw_rrect(16 + stereo(d), cy, TOP_W - 32, ch, 16, g_theme.card);
    const C2D_Image* icon = b->info_ready && b->info_has_smdh ? texcache_smdh(b->info_path, NULL) : NULL;
    float ix = 30 + stereo(d + 2);
    if (icon) draw_image(icon, ix, cy + 14, 64, 64, 1.0f);
    else {
        static const int icons[] = {sprites_folder_idx, sprites_file_idx, sprites_cia_idx, sprites_ticket_idx, sprites_app_idx, sprites_app_idx, sprites_file_idx};
        draw_rrect(ix, cy + 14, 64, 64, 14, g_theme.accent);
        draw_sprite_c(icons[e->type], ix + 32, cy + 46, 36, C2D_Color32(255, 255, 255, 255));
    }
    float tx = 108 + stereo(d + 1);
    const char* name = b->info_has_smdh && b->info_text.name[0] ? b->info_text.name : e->name;
    draw_text_clip(name, tx, cy + 14, 0.58f, g_theme.text, TOP_W - 140, ALIGN_LEFT);
    if (b->info_has_smdh) {
        draw_text_clip(b->info_text.publisher, tx, cy + 36, 0.42f, g_theme.text_dim, TOP_W - 140, ALIGN_LEFT);
        draw_text_wrap(b->info_text.desc, tx, cy + 54, 0.4f, g_theme.text_dim, TOP_W - 140, 2);
    } else if (e->type != FT_DIR) {
        char sz[24];
        format_size(sz, sizeof(sz), e->size);
        draw_text(sz, tx, cy + 36, 0.44f, g_theme.text_dim, ALIGN_LEFT);
    } else {
        draw_text("Folder", tx, cy + 36, 0.44f, g_theme.text_dim, ALIGN_LEFT);
    }
    if (b->info_line[0]) draw_text_clip(b->info_line, 30 + stereo(d), cy + ch - 26, 0.4f, g_theme.accent_dark, TOP_W - 60, ALIGN_LEFT);
    if (s_clip_count) {
        char c[48];
        snprintf(c, sizeof(c), "Clipboard: %d item(s)", s_clip_count);
        draw_text(c, TOP_W / 2, 228, 0.38f, g_theme.text_dim, ALIGN_CENTER);
    }
}

static void b_draw_bottom(Screen* s) {
    Browser* b = s->data;
    bg_bottom_draw();
    if (b->loading && !b->count) loading_card("Reading folder", b->job ? ((ListJob*)b->job)->count : 0, 0);
    else listview_draw(&b->lv);
    draw_rect(0, SCR_H - FOOT, BOT_W, FOOT, g_theme.card);
    struct {
        float x, w;
        const char* t;
        bool on;
    } btns[] = {{8, 60, "Up", false}, {74, 74, "SELECT", b->lv.multi}, {BOT_W - 92, 84, "R: Actions", true}};
    for (int i = 0; i < 3; i++) {
        bool p = press_inside(btns[i].x, SCR_H - FOOT + 3, btns[i].w, 20);
        u32 bg = i == 2 ? (p ? g_theme.accent_dark : g_theme.accent) : (btns[i].on ? g_theme.accent_light : g_theme.bg_stripe);
        draw_rrect(btns[i].x, SCR_H - FOOT + 3, btns[i].w, 20, 10, bg);
        draw_text(btns[i].t, btns[i].x + btns[i].w / 2, SCR_H - FOOT + 5, 0.4f, i == 2 ? C2D_Color32(255, 255, 255, 255) : g_theme.text, ALIGN_CENTER);
    }
    if (b->lv.multi) draw_text("L: all", 196, SCR_H - FOOT + 6, 0.38f, g_theme.text_dim, ALIGN_CENTER);
    header_bar(b->title, true);
}

static void b_destroy(Screen* s) {
    Browser* b = s->data;
    alive_unregister(b->token);
    listview_free(&b->lv);
    free(b->entries);
    free(b->info_smdh);
    if (s_menu_b == b) s_menu_b = NULL;
}

static Screen* browser_new(const char* root, const char* title, bool writable, bool nand, bool has_space, FS_SystemMediaType media) {
    Screen* s = screen_new("Files", sizeof(Browser));
    if (!s) return NULL;
    Browser* b = s->data;
    str_copy(b->root, root, sizeof(b->root));
    str_copy(b->path, root, sizeof(b->path));
    str_copy(b->title, title, sizeof(b->title));
    b->writable = writable;
    b->nand = nand;
    b->has_space = has_space;
    b->space_media = media;
    b->info_sel = -1;
    b->token = alive_register();
    listview_init(&b->lv, HEADER_H + 2, SCR_H - HEADER_H - FOOT - 2, 42, row, b);
    b->lv.empty_text = "This folder is empty";
    b->lv.allow_multi = true;
    s->update = b_update;
    s->draw_top = b_draw_top;
    s->draw_bottom = b_draw_bottom;
    s->destroy = b_destroy;
    s->header = b_header;
    refresh(b);
    return s;
}

Screen* explorer_browse_new(FS_ArchiveID id, FS_Path path, const char* name, bool writable_save) {
    Result res = 0;
    const char* prefix = fbi_mount(id, path, NULL, &res);
    if (!prefix) {
        dialog_error("Couldn't open this save data.", res);
        return NULL;
    }
    char root[32];
    snprintf(root, sizeof(root), "%s/", prefix);
    return browser_new(root, name, writable_save, false, false, 0);
}

// ---------------------------------------------------------------- locations

typedef struct {
    const char* name;
    const char* sub;
    FS_ArchiveID id;
    const char* dev;
    bool nand;
} Location;

static const Location s_locations[] = {
    {"SD card", "sdmc:/", ARCHIVE_SDMC, "sdmc", false},
    {"CTR NAND", "3DS system storage", ARCHIVE_NAND_CTR_FS, "ctrnand", true},
    {"TWL NAND", "DSi system storage", ARCHIVE_NAND_TWL_FS, "twln", true},
    {"TWL Photo", "DSi camera photos", ARCHIVE_TWL_PHOTO, "twlp", true},
    {"TWL Sound", "DSi sound recordings", ARCHIVE_TWL_SOUND, "twls", true},
};

typedef struct {
    ListView lv;
    char sd_space[48], nand_space[48];
    int pending;
} Locations;

static void loc_row(ListView* lv, int i, ListRow* r) {
    Locations* l = lv->user;
    r->title = s_locations[i].name;
    r->subtitle = i == 0 && l->sd_space[0] ? l->sd_space : (i == 1 && l->nand_space[0] ? l->nand_space : s_locations[i].sub);
    r->icon = s_locations[i].nand ? sprites_nand_idx : sprites_sd_idx;
    r->icon_bg = s_locations[i].nand ? g_theme.text_dim : g_theme.accent;
    if (s_locations[i].nand) {
        r->right = g_settings.advanced ? "Writable" : "Read-only";
    }
}

static void open_location(int i) {
    const Location* L = &s_locations[i];
    if (L->id == ARCHIVE_SDMC) {
        screen_push(browser_new("sdmc:/", "SD card", true, false, true, SYSTEM_MEDIATYPE_SD));
        return;
    }
    Result res = 0;
    const char* prefix = fbi_mount(L->id, fsMakePath(PATH_EMPTY, ""), L->dev, &res);
    if (!prefix) {
        dialog_error("Couldn't open this location. A CIA build or Luma3DS service patches may be required.", res);
        return;
    }
    char root[32];
    snprintf(root, sizeof(root), "%s/", prefix);
    screen_push(browser_new(root, L->name, g_settings.advanced, true, L->id == ARCHIVE_NAND_CTR_FS, SYSTEM_MEDIATYPE_CTR_NAND));
}

static int s_pending_loc = -1;

static void nand_warn_cb(int choice, void* u) {
    if (choice == 1 && s_pending_loc >= 0) open_location(s_pending_loc);
    s_pending_loc = -1;
}

static void loc_update(Screen* s) {
    Locations* l = s->data;
    int a = listview_update(&l->lv);
    if (a < 0) return;
    if (s_locations[a].nand && g_settings.advanced) {
        s_pending_loc = a;
        dialog_confirm("Writable NAND",
                       "Advanced mode is on, so this NAND location is writable. Changing or deleting system files can make your "
                       "console unbootable. Continue?",
                       "Open", true, nand_warn_cb, NULL);
    } else {
        open_location(a);
    }
}

static void loc_draw_top(Screen* s) {
    tool_top("Files", "Pick a storage location. NAND is read-only unless Advanced mode is enabled in Settings.", sprites_folder_idx);
}

static void loc_draw_bottom(Screen* s) {
    Locations* l = s->data;
    bg_bottom_draw();
    listview_draw(&l->lv);
    header_bar("Files", true);
}

static void loc_destroy(Screen* s) {
    Locations* l = s->data;
    listview_free(&l->lv);
}

Screen* explorer_screen_new(void) {
    Screen* s = screen_new("Files", sizeof(Locations));
    if (!s) return NULL;
    Locations* l = s->data;
    listview_init(&l->lv, HEADER_H + 2, SCR_H - HEADER_H - 2, 48, loc_row, l);
    listview_set_count(&l->lv, ARRAY_LEN(s_locations));
    u64 f, t;
    char a[24], b[24];
    if (R_SUCCEEDED(fbi_free_space(SYSTEM_MEDIATYPE_SD, &f, &t))) {
        format_size(a, sizeof(a), f);
        format_size(b, sizeof(b), t);
        snprintf(l->sd_space, sizeof(l->sd_space), "%s free of %s", a, b);
    }
    if (R_SUCCEEDED(fbi_free_space(SYSTEM_MEDIATYPE_CTR_NAND, &f, &t))) {
        format_size(a, sizeof(a), f);
        format_size(b, sizeof(b), t);
        snprintf(l->nand_space, sizeof(l->nand_space), "%s free of %s", a, b);
    }
    s->update = loc_update;
    s->draw_top = loc_draw_top;
    s->draw_bottom = loc_draw_bottom;
    s->destroy = loc_destroy;
    return s;
}
