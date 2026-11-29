#include "screens/screens.h"
#include "audio/audio.h"
#include "fbi/fbi_common.h"
#include "theme/theme.h"
#include "ui/dialog.h"
#include "ui/gfx.h"
#include "ui/input.h"
#include "ui/kbd.h"
#include "ui/toast.h"
#include "ui/widgets.h"
#include "util/alive.h"
#include "util/errors.h"
#include "util/jobs.h"
#include "util/settings.h"
#include "util/texcache.h"
#include "util/util.h"

typedef struct {
    u64 tid;
    FS_MediaType media;
    u16 version;
    u64 size;
    char product[16];
    char name[96];
    char publisher[64];
    u16* icon;
    bool twl;
    bool system;
    char key[32];
} Title;

typedef struct TitleJob TitleJob;

typedef struct {
    Title* all;
    int all_count;
    int* view;
    int view_count;
    ListView lv;
    bool loading;
    int sort;
    char filter[64];
    u32 token;
    char card[160];
    TitleJob* job;  // in-flight listing (for the progress bar); cleared before it is freed
} Titles;

struct TitleJob {
    u32 token;
    Titles* t;
    Title* list;
    int count, cap;
    bool advanced;
    char card[160];
    volatile int done, total;
};

static bool is_user(u64 tid) {
    u32 hi = tid >> 32;
    return hi == 0x00040000 || hi == 0x00040002 || hi == 0x0004000E || hi == 0x0004008C || hi == 0x00048004;
}

static Title* push(TitleJob* j) {
    if (j->count == j->cap) {
        int nc = j->cap ? j->cap * 2 : 64;
        Title* n = realloc(j->list, nc * sizeof(Title));
        if (!n) return NULL;
        j->list = n;
        j->cap = nc;
    }
    Title* t = &j->list[j->count++];
    memset(t, 0, sizeof(*t));
    return t;
}

static void fill_ctr(Title* t, Smdh* smdh) {
    if (R_SUCCEEDED(fbi_title_smdh(t->tid, t->media, smdh))) {
        SmdhText tx;
        smdh_text(smdh, &tx);
        str_copy(t->name, tx.name, sizeof(t->name));
        str_copy(t->publisher, tx.publisher, sizeof(t->publisher));
        t->icon = malloc(sizeof(smdh->large_icon));
        if (t->icon) memcpy(t->icon, smdh->large_icon, sizeof(smdh->large_icon));
    }
}

static void fill_twl(Title* t) {
    u8* banner = malloc(0x23C0);
    if (banner && R_SUCCEEDED(FSUSER_GetLegacyBannerData(t->media, t->tid, banner))) {
        u16 name[0x80];
        memcpy(name, banner + 0x340, sizeof(name));
        for (int i = 0; i < 0x80; i++)
            if (name[i] == '\n') name[i] = ' ';
        utf16_to_utf8_str(t->name, name, sizeof(t->name));
    }
    free(banner);
}

static void list_work(void* arg) {
    TitleJob* j = arg;
    Smdh* smdh = malloc(sizeof(Smdh));
    if (!smdh) return;
    u32 c_sd = 0, c_nand = 0;
    AM_GetTitleCount(MEDIATYPE_SD, &c_sd);
    AM_GetTitleCount(MEDIATYPE_NAND, &c_nand);
    j->total = (int)(c_sd + c_nand) + 1;
    bool inserted = false;
    FS_CardType ct;
    if (R_SUCCEEDED(FSUSER_CardSlotIsInserted(&inserted)) && inserted && R_SUCCEEDED(FSUSER_GetCardType(&ct))) {
        if (ct == CARD_CTR) {
            u32 n = 0;
            u64 ids[4];
            if (R_SUCCEEDED(AM_GetTitleList(&n, MEDIATYPE_GAME_CARD, 4, ids)) && n) {
                Title* t = push(j);
                if (t) {
                    t->tid = ids[0];
                    t->media = MEDIATYPE_GAME_CARD;
                    AM_TitleInfo ti;
                    if (R_SUCCEEDED(AM_GetTitleInfo(MEDIATYPE_GAME_CARD, 1, &t->tid, &ti))) {
                        t->version = ti.version;
                        t->size = ti.size;
                    }
                    AM_GetTitleProductCode(MEDIATYPE_GAME_CARD, t->tid, t->product);
                    fill_ctr(t, smdh);
                    snprintf(j->card, sizeof(j->card), "Game card: %s (%s)", t->name[0] ? t->name : "3DS game", t->product);
                }
            }
        } else {
            u8 hdr[0x3B4];
            if (R_SUCCEEDED(FSUSER_GetLegacyRomHeader(MEDIATYPE_GAME_CARD, 0, hdr))) {
                Title* t = push(j);
                if (t) {
                    t->media = MEDIATYPE_GAME_CARD;
                    t->twl = true;
                    memcpy(t->product, hdr, 12);
                    memcpy(&t->tid, hdr + 0x230, 8);
                    t->version = hdr[0x1E];
                    u32 size;
                    memcpy(&size, (hdr[0x12] & 2) ? hdr + 0x210 : hdr + 0x80, 4);
                    t->size = size;
                    fill_twl(t);
                    if (!t->name[0]) str_copy(t->name, t->product, sizeof(t->name));
                    snprintf(j->card, sizeof(j->card), "DS game card: %s (%s)", t->name, t->product);
                }
            }
        }
    }
    j->done = 1;
    FS_MediaType media[2] = {MEDIATYPE_SD, MEDIATYPE_NAND};
    for (int m = 0; m < 2; m++) {
        u32 count = 0;
        if (R_FAILED(AM_GetTitleCount(media[m], &count)) || !count) continue;
        u64* ids = calloc(count, sizeof(u64));
        u32 read = 0;
        if (ids && R_SUCCEEDED(AM_GetTitleList(&read, media[m], count, ids))) {
            for (u32 i = 0; i < read; i++) {
                j->done++;
                bool sys = !is_user(ids[i]);
                if (sys && !j->advanced) continue;
                Title* t = push(j);
                if (!t) break;
                t->tid = ids[i];
                t->media = media[m];
                t->system = sys;
                t->twl = ((ids[i] >> 32) & 0x8000) != 0;
                AM_TitleInfo ti;
                if (R_SUCCEEDED(AM_GetTitleInfo(media[m], 1, &t->tid, &ti))) {
                    t->version = ti.version;
                    t->size = ti.size;
                }
                AM_GetTitleProductCode(media[m], t->tid, t->product);
                if (t->twl) fill_twl(t);
                else fill_ctr(t, smdh);
                if (!t->name[0]) str_copy(t->name, t->product[0] ? t->product : "Unknown title", sizeof(t->name));
            }
        }
        free(ids);
    }
    for (int i = 0; i < j->count; i++) snprintf(j->list[i].key, sizeof(j->list[i].key), "title:%016llX:%d", j->list[i].tid, j->list[i].media);
    free(smdh);
}

static void free_titles(Title* list, int n) {
    for (int i = 0; i < n; i++) free(list[i].icon);
    free(list);
}

static Titles* s_sort_ctx;

static int cmp_titles(const void* a, const void* b) {
    const Title* x = &s_sort_ctx->all[*(const int*)a];
    const Title* y = &s_sort_ctx->all[*(const int*)b];
    if ((x->media == MEDIATYPE_GAME_CARD) != (y->media == MEDIATYPE_GAME_CARD)) return x->media == MEDIATYPE_GAME_CARD ? -1 : 1;
    switch (s_sort_ctx->sort) {
        case 1: return x->tid < y->tid ? -1 : x->tid > y->tid;
        case 2: return x->size > y->size ? -1 : x->size < y->size;
        default: return strcasecmp(x->name, y->name);
    }
}

static void rebuild(Titles* t) {
    free(t->view);
    t->view = malloc(sizeof(int) * MAX(1, t->all_count));
    t->view_count = 0;
    if (!t->view) return;
    char tid[20];
    for (int i = 0; i < t->all_count; i++) {
        Title* x = &t->all[i];
        snprintf(tid, sizeof(tid), "%016llX", x->tid);
        if (t->filter[0] && !str_icontains(x->name, t->filter) && !str_icontains(tid, t->filter) && !str_icontains(x->product, t->filter)) continue;
        t->view[t->view_count++] = i;
    }
    s_sort_ctx = t;
    qsort(t->view, t->view_count, sizeof(int), cmp_titles);
    listview_set_count(&t->lv, t->view_count);
}

static void list_done(void* arg) {
    TitleJob* j = arg;
    if (alive_check(j->token)) {
        Titles* t = j->t;
        if (t->job == j) t->job = NULL;
        free_titles(t->all, t->all_count);
        t->all = j->list;
        t->all_count = j->count;
        str_copy(t->card, j->card, sizeof(t->card));
        t->loading = false;
        rebuild(t);
    } else {
        free_titles(j->list, j->count);
    }
    free(j);
}

static void reload(Titles* t) {
    TitleJob* j = calloc(1, sizeof(TitleJob));
    if (!j) return;
    j->token = t->token;
    j->t = t;
    j->advanced = g_settings.advanced;
    t->loading = true;
    t->job = j;
    jobs_submit(list_work, list_done, j);
}

static Title* sel_title(Titles* t) {
    if (!t->view_count) return NULL;
    return &t->all[t->view[t->lv.sel]];
}

static const char* media_name(FS_MediaType m) {
    return m == MEDIATYPE_SD ? "SD" : m == MEDIATYPE_NAND ? "NAND" : "Card";
}

static void row(ListView* lv, int i, ListRow* r) {
    Titles* t = lv->user;
    Title* x = &t->all[t->view[i]];
    static char sub[64], right[24];
    snprintf(sub, sizeof(sub), "%016llX  v%u", x->tid, x->version);
    format_size(right, sizeof(right), x->size);
    r->title = x->name;
    r->subtitle = sub;
    r->right = right;
    if (x->icon) r->image = texcache_smdh(x->key, x->icon);
    if (!r->image) {
        r->icon = x->twl ? sprites_cart_idx : sprites_titles_idx;
        r->icon_bg = x->system ? g_theme.text_dim : g_theme.accent;
    }
    r->badge = x->media == MEDIATYPE_GAME_CARD ? g_theme.good : (x->media == MEDIATYPE_NAND ? g_theme.text_dim : 0);
    r->badge_text = x->media == MEDIATYPE_SD ? NULL : media_name(x->media);
}

enum { T_LAUNCH, T_INFO, T_SAVE, T_EXTSAVE, T_SEED, T_SV_EXPORT, T_SV_IMPORT, T_SV_DELETE, T_DELETE, T_DELETE_TIK };

static Titles* s_menu_t;
static int s_ids[12];
static Title s_target;

static void confirm_cb(int choice, void* u) {
    int act = (int)(uintptr_t)u;
    if (choice != 1 || !s_menu_t) return;
    Title* x = &s_target;
    Result res = 0;
    switch (act) {
        case T_LAUNCH:
            res = fbi_launch_title(x->tid, x->media);
            if (R_FAILED(res)) dialog_error("Couldn't launch the title.", res);
            return;
        case T_DELETE:
        case T_DELETE_TIK:
            res = AM_DeleteTitle(x->media, x->tid);
            if (R_SUCCEEDED(res) && act == T_DELETE_TIK) AM_DeleteTicket(x->tid);
            if (R_FAILED(res)) dialog_error("Couldn't delete the title.", res);
            else {
                toast(sprites_trash_idx, "Deleted %s", x->name);
                reload(s_menu_t);
            }
            return;
        case T_SV_DELETE:
            res = fbi_secure_value_delete(x->tid);
            if (R_FAILED(res)) dialog_error("Couldn't delete the secure value.", res);
            else toast(sprites_check_idx, "Secure value deleted");
            return;
        case T_SV_IMPORT:
            res = fbi_secure_value_import(x->tid);
            if (R_FAILED(res)) dialog_error("Couldn't import the secure value (looked in /3ds/ShopBrew/securevalue and /fbi/securevalue).", res);
            else toast(sprites_check_idx, "Secure value imported");
            return;
    }
}

static void seed_work(void* arg) {
    Result* r = arg;
    r[0] = fbi_import_seed(((u64)(u32)r[1] << 32) | (u32)r[2]);
}

static void seed_done(void* arg) {
    Result* r = arg;
    dialog_progress_close();
    if (R_FAILED(r[0])) dialog_error("Couldn't import the seed.", r[0]);
    else toast(sprites_check_idx, "Seed imported");
    free(r);
}

static void menu_cb(int choice, void* u) {
    Titles* t = u;
    if (choice < 0 || s_menu_t != t) return;
    Title* x = &s_target;
    int act = s_ids[choice];
    char msg[300];
    switch (act) {
        case T_LAUNCH:
            snprintf(msg, sizeof(msg), "Launch \"%s\"? ShopBrew will close.", x->name);
            dialog_confirm("Launch title", msg, "Launch", false, confirm_cb, (void*)T_LAUNCH);
            break;
        case T_INFO: {
            char sz[24];
            format_size(sz, sizeof(sz), x->size);
            snprintf(msg, sizeof(msg), "%s\n%s\n\nTitle ID: %016llX\nProduct code: %s\nVersion: %u\nSize: %s\nLocation: %s%s", x->name,
                     x->publisher, x->tid, x->product, x->version, sz, media_name(x->media), x->system ? "\nSystem title" : "");
            dialog_message("Title info", msg);
            break;
        }
        case T_SAVE: {
            u32 path[3] = {x->media, (u32)(x->tid & 0xFFFFFFFF), (u32)(x->tid >> 32)};
            FS_Path p = {PATH_BINARY, sizeof(path), path};
            Screen* s = explorer_browse_new(ARCHIVE_USER_SAVEDATA, p, "Save data", true);
            if (s) screen_push(s);
            break;
        }
        case T_EXTSAVE: {
            u64 ext = 0;
            Result r = AM_GetTitleExtDataId(&ext, x->media, x->tid);
            if (R_FAILED(r) || !ext) ext = (x->tid >> 8) & 0xFFFFF;
            u32 path[3] = {MEDIATYPE_SD, (u32)(ext & 0xFFFFFFFF), (u32)(ext >> 32)};
            FS_Path p = {PATH_BINARY, sizeof(path), path};
            Screen* s = explorer_browse_new(ARCHIVE_EXTDATA, p, "Ext save data", true);
            if (s) screen_push(s);
            break;
        }
        case T_SEED: {
            Result* r = calloc(3, sizeof(Result));
            if (!r) break;
            r[1] = (Result)(u32)(x->tid >> 32);
            r[2] = (Result)(u32)x->tid;
            dialog_progress_open("Importing seed", false);
            dialog_progress_set(-1, x->name);
            jobs_submit(seed_work, seed_done, r);
            break;
        }
        case T_SV_EXPORT: {
            Result r = fbi_secure_value_export(x->tid);
            if (R_FAILED(r)) dialog_error("Couldn't export the secure value.", r);
            else toast(sprites_check_idx, "Saved to /3ds/ShopBrew/securevalue");
            break;
        }
        case T_SV_IMPORT:
            dialog_confirm("Import secure value", "Replace this title's secure value with the exported one?", "Import", false, confirm_cb, (void*)T_SV_IMPORT);
            break;
        case T_SV_DELETE:
            dialog_confirm("Delete secure value", "Delete this title's secure value?", "Delete", true, confirm_cb, (void*)T_SV_DELETE);
            break;
        case T_DELETE:
        case T_DELETE_TIK:
            snprintf(msg, sizeof(msg), "Delete \"%s\"%s? Its save data will be lost.", x->name, act == T_DELETE_TIK ? " and its ticket" : "");
            dialog_confirm("Delete title", msg, "Delete", true, confirm_cb, (void*)(uintptr_t)act);
            break;
    }
}

static void open_menu(Titles* t) {
    Title* x = sel_title(t);
    if (!x) return;
    s_target = *x;
    s_target.icon = NULL;
    static const char* labels[] = {"Launch", "Info", "Browse save data", "Browse ext save data", "Import seed", "Export secure value",
                                   "Import secure value", "Delete secure value", "Delete title", "Delete title and ticket"};
    static const int icons[] = {sprites_play_idx, sprites_info_idx, sprites_save_idx, sprites_save_idx, sprites_lock_idx,
                                sprites_shield_idx, sprites_shield_idx, sprites_trash_idx, sprites_trash_idx, sprites_trash_idx};
    MenuItem items[12];
    int n = 0;
    s_ids[n++] = T_LAUNCH;
    s_ids[n++] = T_INFO;
    if (!x->twl) {
        s_ids[n++] = T_SAVE;
        s_ids[n++] = T_EXTSAVE;
        s_ids[n++] = T_SEED;
        s_ids[n++] = T_SV_EXPORT;
        s_ids[n++] = T_SV_IMPORT;
        s_ids[n++] = T_SV_DELETE;
    }
    if (x->media != MEDIATYPE_GAME_CARD) {
        s_ids[n++] = T_DELETE;
        s_ids[n++] = T_DELETE_TIK;
    }
    for (int i = 0; i < n; i++) items[i] = (MenuItem){labels[s_ids[i]], icons[s_ids[i]], s_ids[i] >= T_SV_DELETE};
    s_menu_t = t;
    dialog_menu(x->name, items, n, menu_cb, t);
}

static const char* const s_sorts[] = {"Name", "Title ID", "Size"};

static void update(Screen* s) {
    Titles* t = s->data;
    if (tabs(8, HEADER_H + 6, BOT_W - 16, s_sorts, 3, &t->sort)) rebuild(t);
    if (t->loading) return;
    int a = listview_update(&t->lv);
    if (a >= 0) open_menu(t);
}

static bool header(Screen* s, int action) {
    Titles* t = s->data;
    if (action != HDR_SEARCH) return false;
    char buf[64];
    if (kbd_input("Filter by name, title ID or product code", t->filter, buf, sizeof(buf), false)) str_copy(t->filter, buf, sizeof(t->filter));
    else t->filter[0] = 0;
    rebuild(t);
    return true;
}

static void draw_top(Screen* s) {
    Titles* t = s->data;
    Title* x = sel_title(t);
    if (!x) {
        tool_top("Titles", t->loading ? "Reading installed titles..." : "No titles match.", sprites_titles_idx);
        return;
    }
    bg_top_draw();
    float d = 2.0f;
    if (t->card[0]) {
        draw_rrect(16 + stereo(1), 8, TOP_W - 32, 22, 11, g_theme.good);
        draw_sprite_c(sprites_cart_idx, 30 + stereo(1), 19, 14, C2D_Color32(255, 255, 255, 255));
        draw_text_clip(t->card, 42 + stereo(1), 11, 0.42f, C2D_Color32(255, 255, 255, 255), TOP_W - 70, ALIGN_LEFT);
    }
    draw_shadow(16 + stereo(d), 40, TOP_W - 32, 170, 18, 1.3f);
    draw_rrect(16 + stereo(d), 40, TOP_W - 32, 170, 18, g_theme.card);
    const C2D_Image* img = x->icon ? texcache_smdh(x->key, x->icon) : NULL;
    if (img) draw_image(img, 32 + stereo(d + 2), 56, 72, 72, 1.0f);
    else {
        draw_rrect(32 + stereo(d + 2), 56, 72, 72, 16, g_theme.accent);
        draw_sprite_c(x->twl ? sprites_cart_idx : sprites_titles_idx, 68 + stereo(d + 2), 92, 40, C2D_Color32(255, 255, 255, 255));
    }
    float tx = 118 + stereo(d + 1);
    draw_text_clip(x->name, tx, 58, 0.62f, g_theme.text, TOP_W - 150, ALIGN_LEFT);
    draw_text_clip(x->publisher, tx, 82, 0.44f, g_theme.text_dim, TOP_W - 150, ALIGN_LEFT);
    char line[96], sz[24];
    format_size(sz, sizeof(sz), x->size);
    snprintf(line, sizeof(line), "%016llX", x->tid);
    draw_text(line, tx, 104, 0.44f, g_theme.accent_dark, ALIGN_LEFT);
    snprintf(line, sizeof(line), "%s  -  v%u  -  %s  -  %s", x->product, x->version, sz, media_name(x->media));
    draw_text_clip(line, 32 + stereo(d), 140, 0.44f, g_theme.text, TOP_W - 64, ALIGN_LEFT);
    snprintf(line, sizeof(line), "%d titles%s%s", t->view_count, t->filter[0] ? " matching " : "", t->filter);
    draw_text_clip(line, 32 + stereo(d), 170, 0.4f, g_theme.text_dim, TOP_W - 64, ALIGN_LEFT);
    draw_text("A: actions   X: filter   L/R: sort", TOP_W / 2, 222, 0.4f, g_theme.text_dim, ALIGN_CENTER);
}

static void draw_bottom(Screen* s) {
    Titles* t = s->data;
    bg_bottom_draw();
    if (t->loading && !t->all_count) loading_card("Reading installed titles", t->job ? t->job->done : 0, t->job ? t->job->total : 0);
    else listview_draw(&t->lv);
    draw_rect(0, HEADER_H, BOT_W, 34, g_theme.bg_bottom);
    int sort = t->sort;
    tabs(8, HEADER_H + 6, BOT_W - 16, s_sorts, 3, &sort);
    header_bar("Titles", true);
}

static void destroy(Screen* s) {
    Titles* t = s->data;
    alive_unregister(t->token);
    if (s_menu_t == t) s_menu_t = NULL;
    listview_free(&t->lv);
    free_titles(t->all, t->all_count);
    free(t->view);
}

Screen* titles_screen_new(void) {
    Screen* s = screen_new("Titles", sizeof(Titles));
    if (!s) return NULL;
    Titles* t = s->data;
    t->token = alive_register();
    listview_init(&t->lv, HEADER_H + 36, SCR_H - HEADER_H - 36, 48, row, t);
    t->lv.empty_text = "No titles";
    s->update = update;
    s->draw_top = draw_top;
    s->draw_bottom = draw_bottom;
    s->destroy = destroy;
    s->header = header;
    reload(t);
    return s;
}
