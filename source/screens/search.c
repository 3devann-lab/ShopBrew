#include "screens/screens.h"
#include "audio/audio.h"
#include "store/store.h"
#include "theme/theme.h"
#include "ui/gfx.h"
#include "ui/input.h"
#include "ui/kbd.h"
#include "ui/widgets.h"
#include "util/util.h"

#define MAX_RESULTS 400

typedef struct {
    char query[96];
    int results[MAX_RESULTS];
    int all[MAX_RESULTS];
    int all_count;
    int count;
    int filter;  // 0 = all, otherwise category + 1
    ListView lv;
    bool asked;
    u32 gen;
} Search;

static const char* const s_filters[] = {"All", "Games", "Emus", "Utils", "Themes"};

static void apply(Search* s) {
    s->all_count = s->query[0] ? store_search(s->query, s->all, MAX_RESULTS) : 0;
    s->count = 0;
    for (int i = 0; i < s->all_count; i++) {
        StoreEntry* e = &g_catalog.entries[s->all[i]];
        if (s->filter == 0 || (e->cat_mask & (1 << (s->filter - 1)))) s->results[s->count++] = s->all[i];
    }
    listview_set_count(&s->lv, s->count);
    s->lv.sel = 0;
    s->lv.sc.pos = 0;
    s->gen = store_generation();
}

static void row(ListView* lv, int i, ListRow* r) {
    Search* s = lv->user;
    StoreEntry* e = &g_catalog.entries[s->results[i]];
    static char sub[128];
    snprintf(sub, sizeof(sub), "%s", e->author ? e->author : "");
    r->title = e->title;
    r->subtitle = sub;
    r->right = e->version;
    r->image = store_icon(e);
    r->icon = r->image ? -1 : sprites_app_idx;
    r->icon_bg = e->color;
    if (e->update) {
        r->badge = g_theme.warn;
        r->badge_text = "Update";
    } else if (e->installed) {
        r->badge = g_theme.good;
        r->badge_text = "Installed";
    }
}

static void ask(Search* s) {
    char buf[96];
    if (kbd_input("Search apps, games, emulators...", s->query, buf, sizeof(buf), false)) {
        str_trim(buf);
        str_copy(s->query, buf, sizeof(s->query));
        apply(s);
    }
}

static void update(Screen* sc) {
    Search* s = sc->data;
    if (!s->asked && !screen_transitioning()) {
        s->asked = true;
        ask(s);
        return;
    }
    if (s->gen != store_generation()) apply(s);
    if (tabs(8, HEADER_H + 6, BOT_W - 16, s_filters, 5, &s->filter)) apply(s);
    int act = listview_update(&s->lv);
    if (act >= 0) screen_push(detail_screen_new(s->results[act]));
}

static bool header(Screen* sc, int action) {
    if (action == HDR_SEARCH) {
        ask(sc->data);
        return true;
    }
    return false;
}

static void draw_top(Screen* sc) {
    Search* s = sc->data;
    if (s->count == 0) {
        tool_top("Search", s->query[0] ? "No matches. Press X to try another search." : "Press X or tap the magnifier to search the store.", sprites_search_idx);
        return;
    }
    StoreEntry* e = &g_catalog.entries[s->results[s->lv.sel]];
    bg_top_draw();
    float d = 2.0f;
    draw_shadow(20 + stereo(d), 30, TOP_W - 40, 180, 18, 1.3f);
    draw_rrect(20 + stereo(d), 30, TOP_W - 40, 180, 18, g_theme.card);
    const C2D_Image* img = store_icon(e);
    draw_rrect(36 + stereo(d + 2), 46, 72, 72, 16, color_alpha(e->color ? e->color : g_theme.accent, 0.25f));
    if (img) draw_image(img, 40 + stereo(d + 2), 50, 64, 64, 1.0f);
    draw_text_clip(e->title, 122 + stereo(d + 1), 52, 0.66f, g_theme.text, TOP_W - 160, ALIGN_LEFT);
    draw_text_clip(e->author, 122 + stereo(d + 1), 78, 0.45f, g_theme.text_dim, TOP_W - 160, ALIGN_LEFT);
    draw_pill("Free", 122 + stereo(d + 1), 98, 0.42f, g_theme.accent, C2D_Color32(255, 255, 255, 255));
    if (e->description) draw_text_wrap(e->description, 36 + stereo(d), 130, 0.44f, g_theme.text_dim, TOP_W - 72, 4);
    char res[64];
    snprintf(res, sizeof(res), "%d result%s for \"%s\"", s->count, s->count == 1 ? "" : "s", s->query);
    draw_text_clip(res, TOP_W / 2, 216, 0.42f, g_theme.text_dim, TOP_W - 20, ALIGN_CENTER);
}

static void draw_bottom(Screen* sc) {
    Search* s = sc->data;
    bg_bottom_draw();
    listview_draw(&s->lv);
    draw_rect(0, HEADER_H, BOT_W, 34, g_theme.bg_bottom);
    int f = s->filter;
    tabs(8, HEADER_H + 6, BOT_W - 16, s_filters, 5, &f);
    header_bar(s->query[0] ? s->query : "Search", true);
}

static void destroy(Screen* sc) {
    Search* s = sc->data;
    listview_free(&s->lv);
}

Screen* search_screen_new(void) {
    Screen* sc = screen_new("Search", sizeof(Search));
    if (!sc) return NULL;
    Search* s = sc->data;
    listview_init(&s->lv, HEADER_H + 36, SCR_H - HEADER_H - 36, 46, row, s);
    s->lv.empty_text = "Search for homebrew with X";
    sc->update = update;
    sc->draw_top = draw_top;
    sc->draw_bottom = draw_bottom;
    sc->destroy = destroy;
    sc->header = header;
    return sc;
}
