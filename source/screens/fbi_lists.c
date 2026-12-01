// Tickets, pending titles, ext save data and system save data screens.
#include "screens/screens.h"
#include "audio/audio.h"
#include "fbi/fbi_common.h"
#include "theme/theme.h"
#include "ui/dialog.h"
#include "ui/gfx.h"
#include "ui/input.h"
#include "ui/toast.h"
#include "ui/widgets.h"
#include "util/alive.h"
#include "util/errors.h"
#include "util/jobs.h"
#include "util/settings.h"
#include "util/texcache.h"
#include "util/util.h"

typedef struct {
    u64 id;
    u32 aux;            // media type / save id
    bool flag;          // ticket in use / shared ext save
    char name[96];
    u16* icon;
    char key[40];
    char sub[64];
} Item;

typedef enum { K_TICKETS, K_PENDING, K_EXTSAVE, K_SYSSAVE } Kind;

typedef struct ItemJob ItemJob;

typedef struct {
    Kind kind;
    Item* items;
    int count;
    ListView lv;
    bool loading;
    u32 token;
    char status[96];
    ItemJob* job;  // in-flight listing (progress); cleared before it is freed
} ItemScreen;

struct ItemJob {
    u32 token;
    ItemScreen* s;
    Kind kind;
    Item* items;
    int count, cap;
    volatile int done, total;
};

static Item* push(ItemJob* j) {
    if (j->count == j->cap) {
        int nc = j->cap ? j->cap * 2 : 64;
        Item* n = realloc(j->items, nc * sizeof(Item));
        if (!n) return NULL;
        j->items = n;
        j->cap = nc;
    }
    Item* it = &j->items[j->count++];
    memset(it, 0, sizeof(*it));
    return it;
}

static void name_from_title(Item* it, u64 tid, Smdh* smdh) {
    FS_MediaType media[2] = {MEDIATYPE_SD, MEDIATYPE_NAND};
    for (int m = 0; m < 2; m++) {
        if (R_SUCCEEDED(fbi_title_smdh(tid, media[m], smdh))) {
            SmdhText t;
            smdh_text(smdh, &t);
            str_copy(it->name, t.name, sizeof(it->name));
            it->icon = malloc(sizeof(smdh->large_icon));
            if (it->icon) memcpy(it->icon, smdh->large_icon, sizeof(smdh->large_icon));
            return;
        }
    }
}

static int cmp_u64(const void* a, const void* b) {
    u64 x = *(const u64*)a, y = *(const u64*)b;
    return x < y ? -1 : x > y;
}

static void work(void* arg) {
    ItemJob* j = arg;
    Smdh* smdh = malloc(sizeof(Smdh));
    if (!smdh) return;
    if (j->kind == K_TICKETS) {
        u32 n = 0;
        if (R_SUCCEEDED(AM_GetTicketCount(&n)) && n) {
            u64* ids = calloc(n, sizeof(u64));
            u32 read = 0;
            if (ids && R_SUCCEEDED(AM_GetTicketList(&read, n, 0, ids))) {
                qsort(ids, read, sizeof(u64), cmp_u64);
                j->total = read;
                for (u32 i = 0; i < read; i++) {
                    j->done = i + 1;
                    Item* it = push(j);
                    if (!it) break;
                    it->id = ids[i];
                    AM_TitleInfo ti;
                    for (FS_MediaType m = MEDIATYPE_NAND; m <= MEDIATYPE_SD; m++)
                        if (R_SUCCEEDED(AM_GetTitleInfo(m, 1, &it->id, &ti))) it->flag = true;
                    if (it->flag && ((it->id >> 32) & 0x8000) == 0) name_from_title(it, it->id, smdh);
                    if (!it->name[0]) snprintf(it->name, sizeof(it->name), "%016llX", it->id);
                    snprintf(it->sub, sizeof(it->sub), "%016llX - %s", it->id, it->flag ? "in use" : "no matching title");
                }
            }
            free(ids);
        }
    } else if (j->kind == K_PENDING) {
        FS_MediaType media[2] = {MEDIATYPE_SD, MEDIATYPE_NAND};
        for (int m = 0; m < 2; m++) {
            u32 n = 0;
            if (R_FAILED(AM_GetNumPendingTitles(&n, media[m])) || !n) continue;
            u64* ids = calloc(n, sizeof(u64));
            AM_PendingTitleInfo* info = calloc(n, sizeof(AM_PendingTitleInfo));
            u32 read = 0;
            if (ids && info && R_SUCCEEDED(AM_GetPendingTitleList(&read, ids, n, media[m]))) {
                AM_GetPendingTitleInfo(read, media[m], ids, info);
                j->total += read;
                for (u32 i = 0; i < read; i++) {
                    j->done++;
                    Item* it = push(j);
                    if (!it) break;
                    it->id = ids[i];
                    it->aux = media[m];
                    snprintf(it->name, sizeof(it->name), "%016llX", ids[i]);
                    snprintf(it->sub, sizeof(it->sub), "%s - version %u", media[m] == MEDIATYPE_SD ? "SD" : "NAND", info[i].version);
                }
            }
            free(ids);
            free(info);
        }
    } else if (j->kind == K_EXTSAVE) {
        FS_MediaType media[2] = {MEDIATYPE_SD, MEDIATYPE_NAND};
        for (int m = 0; m < 2; m++) {
            u64* ids = calloc(512, sizeof(u64));
            u32 n = 0;
            if (ids && R_SUCCEEDED(FSUSER_EnumerateExtSaveData(&n, 512 * 8, media[m], 8, media[m] == MEDIATYPE_NAND, (u8*)ids))) {
                qsort(ids, n, sizeof(u64), cmp_u64);
                j->total += n;
                for (u32 i = 0; i < n; i++) {
                    j->done++;
                    Item* it = push(j);
                    if (!it) break;
                    it->id = ids[i];
                    it->aux = media[m];
                    it->flag = media[m] == MEDIATYPE_NAND;
                    FS_ExtSaveDataInfo info = {.mediaType = media[m], .saveId = ids[i]};
                    u32 rd = 0;
                    if (R_SUCCEEDED(FSUSER_ReadExtSaveDataIcon(&rd, info, sizeof(Smdh), (u8*)smdh)) && rd == sizeof(Smdh) && smdh_valid(smdh)) {
                        SmdhText t;
                        smdh_text(smdh, &t);
                        str_copy(it->name, t.name, sizeof(it->name));
                        it->icon = malloc(sizeof(smdh->large_icon));
                        if (it->icon) memcpy(it->icon, smdh->large_icon, sizeof(smdh->large_icon));
                    }
                    if (!it->name[0]) snprintf(it->name, sizeof(it->name), "%016llX", ids[i]);
                    snprintf(it->sub, sizeof(it->sub), "%016llX - %s", ids[i], it->flag ? "shared (NAND)" : "SD card");
                }
            }
            free(ids);
        }
    } else {
        u32* ids = calloc(512, sizeof(u32));
        u32 n = 0;
        if (ids && R_SUCCEEDED(FSUSER_EnumerateSystemSaveData(&n, 512 * 4, ids))) {
            j->total = n;
            for (u32 i = 0; i < n; i++) {
                j->done = i + 1;
                Item* it = push(j);
                if (!it) break;
                it->id = ids[i];
                snprintf(it->name, sizeof(it->name), "%08lX", (unsigned long)ids[i]);
                snprintf(it->sub, sizeof(it->sub), "System save data");
            }
        }
        free(ids);
    }
    for (int i = 0; i < j->count; i++) snprintf(j->items[i].key, sizeof(j->items[i].key), "it%d:%016llX:%lu", j->kind, j->items[i].id, (unsigned long)j->items[i].aux);
    free(smdh);
}

static void free_items(Item* items, int n) {
    for (int i = 0; i < n; i++) free(items[i].icon);
    free(items);
}

static void done(void* arg) {
    ItemJob* j = arg;
    if (alive_check(j->token)) {
        ItemScreen* s = j->s;
        if (s->job == j) s->job = NULL;
        free_items(s->items, s->count);
        s->items = j->items;
        s->count = j->count;
        s->loading = false;
        listview_set_count(&s->lv, s->count);
        listview_mark_all(&s->lv, false);
    } else {
        free_items(j->items, j->count);
    }
    free(j);
}

static void reload(ItemScreen* s) {
    ItemJob* j = calloc(1, sizeof(ItemJob));
    if (!j) return;
    j->token = s->token;
    j->s = s;
    j->kind = s->kind;
    s->loading = true;
    s->job = j;
    jobs_submit(work, done, j);
}

static void row(ListView* lv, int i, ListRow* r) {
    ItemScreen* s = lv->user;
    Item* it = &s->items[i];
    r->title = it->name;
    r->subtitle = it->sub;
    if (it->icon) r->image = texcache_smdh(it->key, it->icon);
    static const int icons[] = {sprites_ticket_idx, sprites_pending_idx, sprites_save_idx, sprites_lock_idx};
    if (!r->image) r->icon = icons[s->kind];
    if (s->kind == K_TICKETS && !it->flag) {
        r->badge = g_theme.warn;
        r->badge_text = "Unused";
    }
}

// ---- actions ----

static ItemScreen* s_ctx;
static Item s_target;

typedef struct {
    u32 token;
    ItemScreen* s;
    Kind kind;
    Item* targets;
    int count;
    Result res;
    int done;
} DelJob;

static void del_work(void* arg) {
    DelJob* j = arg;
    for (int i = 0; i < j->count; i++) {
        Item* it = &j->targets[i];
        Result r = 0;
        dialog_progress_set((float)i / j->count, it->name);
        if (dialog_progress_cancelled()) {
            j->res = R_SB_CANCELLED;
            break;
        }
        switch (j->kind) {
            case K_TICKETS: r = AM_DeleteTicket(it->id); break;
            case K_PENDING: r = AM_DeletePendingTitle((FS_MediaType)it->aux, it->id); break;
            case K_EXTSAVE: {
                FS_ExtSaveDataInfo info = {.mediaType = (FS_MediaType)it->aux, .saveId = it->id};
                r = FSUSER_DeleteExtSaveData(info);
                break;
            }
            case K_SYSSAVE: {
                FS_SystemSaveDataInfo info = {.mediaType = MEDIATYPE_NAND, .saveId = (u32)it->id};
                r = FSUSER_DeleteSystemSaveData(info);
                break;
            }
        }
        if (R_FAILED(r)) j->res = r;
        else j->done++;
    }
}

static void del_done(void* arg) {
    DelJob* j = arg;
    dialog_progress_close();
    if (R_FAILED(j->res) && j->res != R_SB_CANCELLED) dialog_error("Some items couldn't be deleted.", j->res);
    else toast(sprites_trash_idx, "Deleted %d item(s)", j->done);
    if (alive_check(j->token)) reload(j->s);
    free(j->targets);
    free(j);
}

static void delete_items(ItemScreen* s, Item* targets, int n) {
    DelJob* j = calloc(1, sizeof(DelJob));
    if (!j) {
        free(targets);
        return;
    }
    j->token = s->token;
    j->s = s;
    j->kind = s->kind;
    j->targets = targets;
    j->count = n;
    dialog_progress_open("Deleting", true);
    jobs_submit(del_work, del_done, j);
}

static Item* copy_items(ItemScreen* s, int mode, int* n) {
    // mode 0: selected, 1: marked, 2: all, 3: unused tickets
    Item* out = malloc(sizeof(Item) * MAX(1, s->count));
    *n = 0;
    if (!out) return NULL;
    for (int i = 0; i < s->count; i++) {
        bool take = mode == 0 ? i == s->lv.sel : mode == 1 ? (i < s->lv.marks_cap && s->lv.marks[i]) : mode == 2 ? true : !s->items[i].flag;
        if (!take) continue;
        out[*n] = s->items[i];
        out[*n].icon = NULL;
        (*n)++;
    }
    return out;
}

static int s_pending_mode;

static void confirm_delete_cb(int choice, void* u) {
    ItemScreen* s = u;
    if (choice != 1 || s_ctx != s) return;
    int n = 0;
    Item* list = copy_items(s, s_pending_mode, &n);
    if (n) delete_items(s, list, n);
    else free(list);
}

static void ask_delete(ItemScreen* s, int mode) {
    int n = 0;
    Item* list = copy_items(s, mode, &n);
    free(list);
    if (!n) {
        toast(sprites_info_idx, mode == 3 ? "No unused tickets" : "Nothing selected");
        return;
    }
    s_ctx = s;
    s_pending_mode = mode;
    static const char* what[] = {"ticket(s)", "pending title(s)", "ext save data", "system save data"};
    char msg[300];
    if (mode == 0) snprintf(msg, sizeof(msg), "Delete \"%s\"?%s", s->items[s->lv.sel].name, s->kind == K_SYSSAVE ? " Deleting system saves can break system features." : "");
    else snprintf(msg, sizeof(msg), "Delete %d %s? This can't be undone.", n, what[s->kind]);
    dialog_confirm("Delete", msg, "Delete", true, confirm_delete_cb, s);
}

enum { M_BROWSE, M_BROWSE_BOSS, M_INFO, M_DELETE, M_DELETE_MARKED, M_DELETE_UNUSED, M_DELETE_ALL };
static int s_ids[8];

static void menu_cb(int choice, void* u) {
    ItemScreen* s = u;
    if (choice < 0 || s_ctx != s) return;
    Item* it = &s_target;
    switch (s_ids[choice]) {
        case M_BROWSE: {
            Screen* sc = NULL;
            if (s->kind == K_EXTSAVE) {
                u32 path[3] = {it->aux, (u32)(it->id & 0xFFFFFFFF), (u32)(it->id >> 32)};
                FS_Path p = {PATH_BINARY, sizeof(path), path};
                sc = explorer_browse_new(it->flag ? ARCHIVE_SHARED_EXTDATA : ARCHIVE_EXTDATA, p, it->name, true);
            } else if (s->kind == K_SYSSAVE) {
                u32 path[2] = {MEDIATYPE_NAND, (u32)it->id};
                FS_Path p = {PATH_BINARY, sizeof(path), path};
                sc = explorer_browse_new(ARCHIVE_SYSTEM_SAVEDATA, p, it->name, g_settings.advanced);
            }
            if (sc) screen_push(sc);
            break;
        }
        case M_BROWSE_BOSS: {
            u32 path[3] = {it->aux, (u32)(it->id & 0xFFFFFFFF), (u32)(it->id >> 32)};
            FS_Path p = {PATH_BINARY, sizeof(path), path};
            Screen* sc = explorer_browse_new(ARCHIVE_BOSS_EXTDATA, p, "BOSS ext data", true);
            if (sc) screen_push(sc);
            break;
        }
        case M_INFO: {
            char msg[256];
            snprintf(msg, sizeof(msg), "%s\n\nID: %016llX\n%s", it->name, it->id, it->sub);
            dialog_message("Info", msg);
            break;
        }
        case M_DELETE: ask_delete(s, 0); break;
        case M_DELETE_MARKED: ask_delete(s, 1); break;
        case M_DELETE_UNUSED: ask_delete(s, 3); break;
        case M_DELETE_ALL: ask_delete(s, 2); break;
    }
}

static void item_menu(ItemScreen* s) {
    if (!s->count) return;
    s_target = s->items[s->lv.sel];
    static const char* labels[] = {"Browse", "Browse BOSS data", "Info", "Delete", "Delete selected", "Delete unused tickets", "Delete all"};
    static const int icons[] = {sprites_folder_idx, sprites_folder_idx, sprites_info_idx, sprites_trash_idx, sprites_trash_idx, sprites_trash_idx, sprites_trash_idx};
    int n = 0;
    if (s->kind == K_EXTSAVE || s->kind == K_SYSSAVE) s_ids[n++] = M_BROWSE;
    if (s->kind == K_EXTSAVE && !s_target.flag) s_ids[n++] = M_BROWSE_BOSS;
    s_ids[n++] = M_INFO;
    s_ids[n++] = M_DELETE;
    MenuItem items[8];
    for (int i = 0; i < n; i++) items[i] = (MenuItem){labels[s_ids[i]], icons[s_ids[i]], s_ids[i] >= M_DELETE};
    s_ctx = s;
    dialog_menu(s_target.name, items, n, menu_cb, s);
}

static void bulk_menu(ItemScreen* s) {
    static const char* labels[] = {"Browse", "Browse BOSS data", "Info", "Delete", "Delete selected", "Delete unused tickets", "Delete all"};
    int n = 0;
    if (s->lv.multi) s_ids[n++] = M_DELETE_MARKED;
    if (s->kind == K_TICKETS) s_ids[n++] = M_DELETE_UNUSED;
    if (s->kind == K_PENDING || s->kind == K_TICKETS) s_ids[n++] = M_DELETE_ALL;
    if (!n) {
        toast(sprites_info_idx, "Press SELECT to pick several items");
        return;
    }
    MenuItem items[8];
    for (int i = 0; i < n; i++) items[i] = (MenuItem){labels[s_ids[i]], sprites_trash_idx, true};
    s_ctx = s;
    dialog_menu("Bulk actions", items, n, menu_cb, s);
}

#define FOOT 26.0f

static void update(Screen* sc) {
    ItemScreen* s = sc->data;
    if (s->loading) return;
    int a = listview_update(&s->lv);
    if (a >= 0) item_menu(s);
    if ((g_in.down & KEY_R) || tap_inside(BOT_W - 112, SCR_H - FOOT + 3, 104, 20)) {
        audio_play(SFX_POP);
        bulk_menu(s);
    }
    if (g_in.down & KEY_L) {
        s->lv.multi = true;
        listview_mark_all(&s->lv, listview_marked_count(&s->lv) != s->count);
    }
    if (tap_inside(8, SCR_H - FOOT + 3, 74, 20)) {
        s->lv.multi = !s->lv.multi;
        if (!s->lv.multi) listview_mark_all(&s->lv, false);
        audio_play(SFX_CLICK);
    }
}

static const char* s_titles[] = {"Tickets", "Pending Titles", "Ext Save Data", "System Save Data"};
static const char* s_descs[] = {
    "Installed tickets. Unused tickets have no matching title.\nA: actions  R: bulk delete  SELECT: multi-select",
    "Installs that were interrupted or never finished.\nA: delete one  R: delete all",
    "Extra save data on SD (per title) and NAND (shared).\nA: browse or delete",
    "System save data on NAND. Be careful: deleting it can break system features.",
};
static const int s_icons[] = {sprites_ticket_idx, sprites_pending_idx, sprites_save_idx, sprites_lock_idx};

static void draw_top(Screen* sc) {
    ItemScreen* s = sc->data;
    char sub[256];
    snprintf(sub, sizeof(sub), "%s\n%s%d item(s)", s_descs[s->kind], s->loading ? "Loading... " : "", s->count);
    tool_top(s_titles[s->kind], sub, s_icons[s->kind]);
    if (s->count && !s->loading) {
        Item* it = &s->items[s->lv.sel];
        const C2D_Image* img = it->icon ? texcache_smdh(it->key, it->icon) : NULL;
        draw_rrect(30 + stereo(1), 192, TOP_W - 60, 36, 12, g_theme.card);
        if (img) draw_image(img, 36 + stereo(2), 194, 32, 32, 1.0f);
        draw_text_clip(it->name, 76 + stereo(1), 196, 0.48f, g_theme.text, TOP_W - 120, ALIGN_LEFT);
        draw_text_clip(it->sub, 76 + stereo(1), 212, 0.38f, g_theme.text_dim, TOP_W - 120, ALIGN_LEFT);
    }
}

static void draw_bottom(Screen* sc) {
    ItemScreen* s = sc->data;
    bg_bottom_draw();
    static const char* what[] = {"Reading tickets", "Reading pending titles", "Reading ext save data", "Reading system save data"};
    if (s->loading) loading_card(what[s->kind], s->job ? s->job->done : 0, s->job ? s->job->total : 0);
    else listview_draw(&s->lv);
    draw_rect(0, SCR_H - FOOT, BOT_W, FOOT, g_theme.card);
    draw_rrect(8, SCR_H - FOOT + 3, 74, 20, 10, s->lv.multi ? g_theme.accent_light : g_theme.bg_stripe);
    draw_text("SELECT", 45, SCR_H - FOOT + 5, 0.4f, g_theme.text, ALIGN_CENTER);
    draw_rrect(BOT_W - 112, SCR_H - FOOT + 3, 104, 20, 10, g_theme.accent);
    draw_text("R: Bulk actions", BOT_W - 60, SCR_H - FOOT + 5, 0.4f, C2D_Color32(255, 255, 255, 255), ALIGN_CENTER);
    header_bar(s_titles[s->kind], true);
}

static void destroy(Screen* sc) {
    ItemScreen* s = sc->data;
    alive_unregister(s->token);
    if (s_ctx == s) s_ctx = NULL;
    listview_free(&s->lv);
    free_items(s->items, s->count);
}

static Screen* make(Kind k) {
    Screen* sc = screen_new(s_titles[k], sizeof(ItemScreen));
    if (!sc) return NULL;
    ItemScreen* s = sc->data;
    s->kind = k;
    s->token = alive_register();
    listview_init(&s->lv, HEADER_H + 2, SCR_H - HEADER_H - FOOT - 2, 46, row, s);
    s->lv.allow_multi = true;
    s->lv.empty_text = k == K_PENDING ? "No pending titles - all clean!" : "Nothing found";
    sc->update = update;
    sc->draw_top = draw_top;
    sc->draw_bottom = draw_bottom;
    sc->destroy = destroy;
    reload(s);
    return sc;
}

Screen* tickets_screen_new(void) {
    return make(K_TICKETS);
}

Screen* pending_screen_new(void) {
    return make(K_PENDING);
}

Screen* extsave_screen_new(void) {
    return make(K_EXTSAVE);
}

Screen* syssave_screen_new(void) {
    return make(K_SYSSAVE);
}
