#include "screens/screens.h"
#include "audio/audio.h"
#include "net/dlqueue.h"
#include "store/store.h"
#include "theme/theme.h"
#include "ui/gfx.h"
#include "ui/input.h"
#include "ui/toast.h"
#include "ui/widgets.h"
#include "util/util.h"

typedef struct {
    int* idx;
    int count;
    u32 gen;
    ListView lv;
    int updates;
} Installed;

static void rebuild(Installed* s) {
    free(s->idx);
    s->idx = malloc(sizeof(int) * MAX(1, g_catalog.count));
    s->count = 0;
    s->updates = 0;
    if (!s->idx) return;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < g_catalog.count; i++) {
            StoreEntry* e = &g_catalog.entries[i];
            if (!e->installed) continue;
            if ((pass == 0) == e->update) s->idx[s->count++] = i;
        }
    for (int i = 0; i < s->count; i++) s->updates += g_catalog.entries[s->idx[i]].update;
    listview_set_count(&s->lv, s->count);
    s->gen = store_generation();
}

static void row(ListView* lv, int i, ListRow* r) {
    Installed* s = lv->user;
    StoreEntry* e = &g_catalog.entries[s->idx[i]];
    r->title = e->title;
    r->subtitle = e->author;
    r->right = e->version;
    r->image = store_icon(e);
    r->icon = r->image ? -1 : sprites_app_idx;
    if (e->update) {
        r->badge = g_theme.warn;
        r->badge_text = "Update";
    }
}

static void update_all(Installed* s) {
    int n = 0;
    for (int i = 0; i < s->count; i++) {
        StoreEntry* e = &g_catalog.entries[s->idx[i]];
        if (e->update && e->download_count) {
            dlq_add_script(e->title, e->downloads[0].script_json, e->key, e->version);
            n++;
        }
    }
    toast(sprites_update_idx, n ? "Queued %d update(s)" : "Everything is up to date", n);
}

static void update(Screen* sc) {
    Installed* s = sc->data;
    static int frame;
    if (s->gen != store_generation() || (++frame % 60) == 0) {
        int keep = s->lv.sel;
        rebuild(s);
        s->lv.sel = MIN(keep, MAX(0, s->count - 1));
    }
    if ((g_in.down & KEY_R) || tap_inside(BOT_W - 112, SCR_H - 26, 104, 22)) {
        audio_play(SFX_SELECT);
        update_all(s);
    }
    int a = listview_update(&s->lv);
    if (a >= 0) screen_push(detail_screen_new(s->idx[a]));
}

static void draw_top(Screen* sc) {
    Installed* s = sc->data;
    char sub[128];
    snprintf(sub, sizeof(sub), "%d app%s installed from your stores\n%d update%s available", s->count, s->count == 1 ? "" : "s", s->updates,
             s->updates == 1 ? "" : "s");
    tool_top("Installed", sub, sprites_check_idx);
}

static void draw_bottom(Screen* sc) {
    Installed* s = sc->data;
    bg_bottom_draw();
    listview_draw(&s->lv);
    draw_rect(0, SCR_H - 30, BOT_W, 30, g_theme.card);
    draw_text("Updates first", 10, SCR_H - 24, 0.42f, g_theme.text_dim, ALIGN_LEFT);
    bool p = press_inside(BOT_W - 112, SCR_H - 26, 104, 22);
    draw_rrect(BOT_W - 112, SCR_H - 26, 104, 22, 11, p ? g_theme.accent_dark : g_theme.accent);
    draw_text("R: Update all", BOT_W - 60, SCR_H - 23, 0.42f, C2D_Color32(255, 255, 255, 255), ALIGN_CENTER);
    header_bar("Installed", true);
}

static void destroy(Screen* sc) {
    Installed* s = sc->data;
    listview_free(&s->lv);
    free(s->idx);
}

Screen* installed_screen_new(void) {
    Screen* sc = screen_new("Installed", sizeof(Installed));
    if (!sc) return NULL;
    Installed* s = sc->data;
    listview_init(&s->lv, HEADER_H + 2, SCR_H - HEADER_H - 34, 46, row, s);
    s->lv.empty_text = "Nothing from the store installed yet";
    s->gen = (u32)-1;
    sc->update = update;
    sc->draw_top = draw_top;
    sc->draw_bottom = draw_bottom;
    sc->destroy = destroy;
    return sc;
}
