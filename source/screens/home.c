#include "screens/screens.h"
#include "audio/audio.h"
#include "gfx3d/bag3d.h"
#include "net/dlqueue.h"
#include "store/store.h"
#include "theme/theme.h"
#include "ui/anim.h"
#include "ui/blockfill.h"
#include "ui/gfx.h"
#include "ui/input.h"
#include "ui/widgets.h"
#include "util/settings.h"
#include "util/texcache.h"
#include "util/util.h"

// eShop-style home: category tabs, one big snapping shelf of tiles, a toolbar at the bottom,
// and a large info panel for the selected app on the top screen.

#define MAX_SHELVES (CAT_COUNT + 1)
#define TAB_H 30.0f
#define BAR_H 34.0f
#define SPACING 104.0f
#define TILE_BIG 100.0f
#define TILE_SMALL 78.0f
#define SHELF_CY 106.0f

typedef struct {
    int shelf;
    int sel[MAX_SHELVES];
    float pos[MAX_SHELVES];
    bool grabbed;
    float idle;
    Pop pop;
    float open_timer;
    int open_entry;
    int info_entry;
    float info_t;
    float tab_x;
    u32 gen;
} Home;

static const char* shelf_name(int s) {
    return s == 0 ? "Featured" : category_name((Category)(s - 1));
}

static int shelf_count(int s) {
    return s == 0 ? g_catalog.featured_count : g_catalog.cat_count[s - 1];
}

static int shelf_entry(int s, int i) {
    if (i < 0 || i >= shelf_count(s)) return -1;
    return s == 0 ? g_catalog.featured[i] : g_catalog.by_cat[s - 1][i];
}

static int shelf_list(int* out) {
    int n = 0;
    for (int s = 0; s < MAX_SHELVES; s++)
        if (shelf_count(s) > 0) out[n++] = s;
    return n;
}

static void draw_tile_icon(const StoreEntry* e, float x, float y, float s) {
    draw_shadow(x, y, s, s, s * 0.22f, 0.8f);
    draw_rrect(x, y, s, s, s * 0.22f, g_theme.card);
    const C2D_Image* img = store_icon(e);
    u32 id = dlq_find_key(e->key);
    DlItem dl;
    if (id && dlq_get(id, &dl) && dl.state != DLS_CANCELLED && dl.state != DLS_FAILED) {
        BlockFill* bf = blockfill_get(str_hash(e->key));
        bool busy = dl.state == DLS_RUNNING || dl.state == DLS_QUEUED || dl.state == DLS_PAUSED;
        if (busy || blockfill_celebrating(bf)) {
            float pad = s * 0.1f;
            blockfill_draw(bf, img, x + pad, y + pad, s - 2 * pad, dlq_fraction(&dl), e->color ? e->color : g_theme.accent, false);
            if (busy) {
                draw_circle(x + s - 4, y + 4, 9, g_theme.accent);
                draw_sprite_c(dl.state == DLS_PAUSED ? sprites_pause_idx : sprites_download_idx, x + s - 4, y + 4, 11, C2D_Color32(255, 255, 255, 255));
            }
            return;
        }
    }
    if (img) {
        float pad = s * 0.1f;
        draw_image(img, x + pad, y + pad, s - 2 * pad, s - 2 * pad, 1.0f);
    } else if (store_loading()) {
        draw_shimmer(x + 4, y + 4, s - 8, s - 8, s * 0.18f);
    } else {
        u32 c = e->color ? e->color : g_theme.accent;
        draw_rrect(x + 4, y + 4, s - 8, s - 8, s * 0.18f, c);
        char l[8] = {0};
        if (e->title) l[0] = e->title[0];
        draw_text(l, x + s / 2, y + s / 2 - s * 0.22f, s / 60.0f * 0.9f, C2D_Color32(255, 255, 255, 255), ALIGN_CENTER);
    }
    if (e->update) {
        draw_circle(x + s - 4, y + 4, 9, g_theme.warn);
        draw_sprite_c(sprites_up_idx, x + s - 4, y + 4, 12, C2D_Color32(255, 255, 255, 255));
    } else if (e->installed) {
        draw_circle(x + s - 4, y + 4, 9, g_theme.good);
        draw_sprite_c(sprites_check_idx, x + s - 4, y + 4, 12, C2D_Color32(255, 255, 255, 255));
    }
}

static void first_sentence(const char* s, char* out, size_t n) {
    if (!s) {
        out[0] = 0;
        return;
    }
    str_copy(out, s, n);
    for (char* p = out; *p; p++) {
        if (*p == '\n') *p = ' ';
        if ((*p == '.' || *p == '!') && (p[1] == ' ' || p[1] == 0) && p - out > 20) {
            p[1] = 0;
            break;
        }
    }
}


static void format_stars(int stars, char* out, size_t n) {
    if (stars >= 1000) snprintf(out, n, "%.1fk", stars / 1000.0f);
    else snprintf(out, n, "%d", stars);
}

static void draw_loading_top(void) {
    float hop = fabsf(sinf(g_time * 3.6f));
    if (g_sprites) {
        C2D_Image blob = C2D_SpriteSheetGetImage(g_sprites, sprites_blob_idx);
        C2D_ImageTint t;
        C2D_PlainImageTint(&t, C2D_Color32(90, 90, 100, 255), 1.0f);
        float sw = 110 - hop * 40, sh = 20;
        C2D_DrawImageAt(blob, 200 - sw / 2, 160 - sh / 2, 0.5f, &t, sw / 64.0f, sh / 64.0f);
    }
    bag3d_draw(200, 104 - hop * 34, 104, g_time * 1.4f, 0.0f, 0.4f);
    draw_text("Loading the shop", 200 + stereo(2), 184, 0.6f, g_theme.accent_dark, ALIGN_CENTER);
    draw_text_clip(store_status(), 200 + stereo(1), 208, 0.4f, g_theme.text_dim, TOP_W - 40, ALIGN_CENTER);
    draw_spinner(TOP_W - 24, SCR_H - 22, 12, g_theme.accent);
}

static void home_draw_top(Screen* s) {
    Home* h = s->data;
    bg_top_draw();

    // orange header band with the spinning mini 3D bag as the logo
    draw_grad_v(0, 0, TOP_W, 30, color_lerp(g_theme.accent, C2D_Color32(255, 255, 255, 255), 0.15f), g_theme.accent);
    draw_rect(0, 30, TOP_W, 3, C2D_Color32(0, 0, 0, 20));
    float yaw = g_settings.bag_anim ? g_time * 1.2f : 0.5f;
    bag3d_draw(24, 17, 21, yaw, 0.0f, 0.6f);
    draw_text("ShopBrew", 44 + stereo(1), 5, 0.58f, C2D_Color32(255, 255, 255, 255), ALIGN_LEFT);

    if (store_loading() && g_catalog.count == 0) {
        draw_loading_top();
        return;
    }
    int shelves[MAX_SHELVES];
    int ns = shelf_list(shelves);
    if (!ns) {
        draw_rrect(20 + stereo(2), 60, TOP_W - 40, 120, 16, g_theme.card);
        draw_sprite_c(sprites_info_idx, 48 + stereo(3), 88, 22, g_theme.warn);
        draw_text("Store unavailable", 68 + stereo(2), 78, 0.58f, g_theme.text, ALIGN_LEFT);
        draw_text_wrap(store_status(), 34 + stereo(2), 108, 0.42f, g_theme.text_dim, TOP_W - 68, 3);
        draw_text("Details are saved in /3ds/ShopBrew/log.txt", 34 + stereo(2), 158, 0.36f, g_theme.text_dim, ALIGN_LEFT);
        return;
    }
    draw_text(shelf_name(h->shelf), TOP_W - 12 + stereo(1), 7, 0.48f, C2D_Color32(255, 255, 255, 230), ALIGN_RIGHT);

    int idx = h->info_entry;
    if (idx < 0 || idx >= g_catalog.count) return;
    StoreEntry* e = &g_catalog.entries[idx];
    float a = ease_out_cubic(h->info_t);
    float slide = (1.0f - a) * 18.0f;
    float d = 2.0f;
    float px = 12 + stereo(d), py = 40 + slide, pw = TOP_W - 24, ph = 192;
    draw_shadow(px, py, pw, ph, 14, 1.2f);
    draw_rrect(px, py, pw, ph, 14, color_alpha(g_theme.card, 0.5f + 0.5f * a));
    u32 col = e->color ? e->color : g_theme.accent;
    u32 txt = color_alpha(g_theme.text, a), dim = color_alpha(g_theme.text_dim, a);
    const C2D_Image* icon = store_icon(e);
    const C2D_Image* shot = e->screenshot_count ? texcache_image(e->screenshots[0]) : NULL;
    char line[220];

    if (e->screenshot_count) {
        float sx = px + 10, sy = py + 10, sw = 208, sh = 125;
        draw_rrect(sx - 2, sy - 2, sw + 4, sh + 4, 10, color_alpha(g_theme.card_border, a));
        if (shot) {
            float iw = shot->subtex->width, ih = shot->subtex->height;
            float k = MIN(sw / iw, sh / ih);
            draw_rect(sx, sy, sw, sh, color_alpha(C2D_Color32(20, 20, 24, 255), a));
            draw_image(shot, sx + (sw - iw * k) / 2, sy + (sh - ih * k) / 2, iw * k, ih * k, a);
        } else {
            draw_shimmer(sx, sy, sw, sh, 8);
        }
        float cx = sx + sw + 12 + stereo(1);
        draw_rrect(cx, sy, 52, 52, 12, color_alpha(g_theme.card_border, a));
        if (icon) draw_image(icon, cx + 2, sy + 2, 48, 48, a);
        draw_text_wrap(e->title, cx, sy + 58, 0.54f, txt, pw - (cx - px) - 12, 2);
        draw_text_clip(e->author ? e->author : "", cx, sy + 102, 0.42f, dim, pw - (cx - px) - 12, ALIGN_LEFT);
        first_sentence(e->description, line, sizeof(line));
        draw_text_wrap(line, sx, sy + sh + 8, 0.42f, dim, pw - 20, 2);
    } else {
        float ix = px + 14 + stereo(2), iy = py + 14;
        draw_rrect_grad(ix, iy, 96, 96, 18, color_alpha(color_lerp(col, C2D_Color32(255, 255, 255, 255), 0.35f), a), color_alpha(col, a));
        draw_rrect(ix + 6, iy + 6, 84, 84, 14, color_alpha(g_theme.card, a));
        if (icon) draw_image(icon, ix + 10, iy + 10, 76, 76, a);
        float tx = px + 124;
        float th = MIN(text_wrap_height(e->title, 0.62f, pw - 136), 2 * text_height(0.62f));
        draw_text_wrap(e->title, tx, iy + 2, 0.62f, txt, pw - 136, 2);
        draw_text_clip(e->author ? e->author : "", tx, iy + 4 + th, 0.44f, dim, pw - 136, ALIGN_LEFT);
        char meta[96] = "";
        if (e->version) snprintf(meta, sizeof(meta), "Version %s", e->version);
        if (e->download_count && e->downloads[0].size) {
            size_t l = strlen(meta);
            snprintf(meta + l, sizeof(meta) - l, "%s%s", l ? "   " : "", e->downloads[0].size);
        }
        draw_text_clip(meta, tx, iy + 22 + th, 0.4f, dim, pw - 136, ALIGN_LEFT);
        draw_text_wrap(e->description ? e->description : "", px + 14, iy + 108, 0.42f, dim, pw - 28, 3);
    }

    // footer: stars, category, price tag
    float fy = py + ph - 28;
    draw_rect(px + 10, fy - 6, pw - 20, 1, color_alpha(g_theme.card_border, a));
    float fx = px + 14;
    if (e->stars > 0) {
        char st[16];
        format_stars(e->stars, st, sizeof(st));
        draw_sprite_c(sprites_star_idx, fx + 7, fy + 9, 13, color_alpha(g_theme.warn, a));
        fx += 18 + draw_text(st, fx + 16, fy + 1, 0.44f, txt, ALIGN_LEFT) + 10;
    }
    for (int c = 0; c < CAT_COUNT; c++)
        if (e->cat_mask & (1 << c)) {
            fx += draw_text(category_name(c), fx, fy + 1, 0.42f, dim, ALIGN_LEFT) + 10;
            break;
        }
    if (e->installed) draw_pill(e->update ? "Update available" : "Installed", fx, fy, 0.38f, color_alpha(e->update ? g_theme.warn : g_theme.good, a), C2D_Color32(255, 255, 255, 255));
    float tw = text_width("Free", 0.56f) + 28;
    float tx = px + pw - tw - 12 + stereo(1);
    draw_rrect_grad(tx, fy - 2, tw, 24, 6, color_alpha(color_lerp(g_theme.accent, C2D_Color32(255, 255, 255, 255), 0.18f), a), color_alpha(g_theme.accent, a));
    draw_text("Free", tx + tw / 2, fy + 1, 0.56f, color_alpha(C2D_Color32(255, 255, 255, 255), a), ALIGN_CENTER);
}

static const int s_bar_icons[] = {sprites_search_idx, sprites_download_idx, sprites_check_idx, sprites_manage_idx, sprites_settings_idx};
static const char* s_bar_labels[] = {"Search", "Downloads", "Installed", "Manage", "Settings"};

static void home_draw_bottom(Screen* s) {
    Home* h = s->data;
    bg_bottom_draw();
    int shelves[MAX_SHELVES];
    int ns = shelf_list(shelves);

    // tabs
    draw_grad_v(0, 0, BOT_W, TAB_H, g_theme.header, color_lerp(g_theme.header, g_theme.bg_stripe, 0.9f));
    draw_rect(0, TAB_H, BOT_W, 2, g_theme.accent);
    draw_rect(0, TAB_H + 2, BOT_W, 3, C2D_Color32(0, 0, 0, 14));
    if (ns) {
        float tw = (BOT_W - 8) / (float)ns;
        int cur = 0;
        for (int i = 0; i < ns; i++)
            if (shelves[i] == h->shelf) cur = i;
        float target = 4 + cur * tw;
        if (h->tab_x <= 0 || fabsf(h->tab_x - target) > BOT_W) h->tab_x = target;
        h->tab_x = approach(h->tab_x, target, 16.0f, g_dt);
        draw_rrect(h->tab_x + 2, 4, tw - 4, TAB_H - 8, (TAB_H - 8) / 2, g_theme.accent);
        for (int i = 0; i < ns; i++) {
            bool on = i == cur;
            draw_text_clip(shelf_name(shelves[i]), 4 + i * tw + tw / 2, 7, 0.42f, on ? C2D_Color32(255, 255, 255, 255) : g_theme.text_dim, tw - 6, ALIGN_CENTER);
        }
    }

    if (!ns) {
        if (store_loading()) loading_card("Getting the latest apps", 0, 0);
        else {
            draw_sprite_c(sprites_bag_idx, BOT_W / 2, 100, 40, color_alpha(g_theme.text_dim, 0.5f));
            draw_text("Tap Refresh to try again", BOT_W / 2, 128, 0.48f, g_theme.text_dim, ALIGN_CENTER);
            float bw = 120;
            bool p = press_inside(BOT_W / 2 - bw / 2, 148, bw, 30);
            draw_rrect(BOT_W / 2 - bw / 2, 148, bw, 30, 15, p ? g_theme.accent_dark : g_theme.accent);
            draw_text("Refresh", BOT_W / 2, 154, 0.5f, C2D_Color32(255, 255, 255, 255), ALIGN_CENTER);
        }
    } else {
        int sh = h->shelf;
        int n = shelf_count(sh);
        float pos = h->pos[sh];
        float pop = pop_scale(&h->pop, g_dt);
        int sel = h->sel[sh];
        gfx_scissor(0, TAB_H + 2, BOT_W, SCR_H - TAB_H - BAR_H - 2, false);
        for (int i = MAX(0, (int)pos - 3); i <= MIN(n - 1, (int)pos + 3); i++) {
            float dist = fabsf(i - pos);
            if (dist > 2.6f) continue;
            float size = TILE_BIG + (TILE_SMALL - TILE_BIG) * MIN(1.0f, dist);
            if (i == sel) size *= pop * (1.0f + 0.015f * sinf(g_time * 4));
            float cx = BOT_W / 2 + (i - pos) * SPACING;
            float x = cx - size / 2, y = SHELF_CY - size / 2;
            if (i == sel) {
                float glow = 0.55f + 0.25f * sinf(g_time * 4);
                draw_rrect(x - 5, y - 5, size + 10, size + 10, size * 0.25f, color_alpha(g_theme.accent, glow));
            }
            draw_tile_icon(&g_catalog.entries[shelf_entry(sh, i)], x, y, size);
        }
        gfx_scissor_off();
        int e = shelf_entry(sh, sel);
        if (e >= 0) {
            draw_text_clip(g_catalog.entries[e].title, BOT_W / 2, SHELF_CY + 58, 0.52f, g_theme.text, BOT_W - 40, ALIGN_CENTER);
            char cnt[24];
            snprintf(cnt, sizeof(cnt), "%d / %d", sel + 1, n);
            draw_text(cnt, BOT_W / 2, SHELF_CY + 78, 0.38f, g_theme.text_dim, ALIGN_CENTER);
        }
        if (sel > 0) draw_sprite_c(sprites_back_idx, 12, SHELF_CY, 14, color_alpha(g_theme.accent, 0.7f));
        if (sel < n - 1) draw_sprite_rot(sprites_back_idx, BOT_W - 12, SHELF_CY, 14, (float)M_PI, color_alpha(g_theme.accent, 0.7f));
        if (store_loading()) draw_spinner_ticking(BOT_W - 14, TAB_H + 16, 7, g_theme.accent);
    }

    // toolbar
    float by = SCR_H - BAR_H;
    draw_rect(0, by - 3, BOT_W, 3, C2D_Color32(0, 0, 0, 12));
    draw_grad_v(0, by, BOT_W, BAR_H, color_lerp(g_theme.bg_stripe, C2D_Color32(255, 255, 255, 255), 0.6f), g_theme.bg_stripe);
    float bw = BOT_W / 5.0f;
    for (int i = 0; i < 5; i++) {
        float bx = i * bw;
        bool p = press_inside(bx + 2, by + 2, bw - 4, BAR_H - 4);
        if (p) draw_rrect(bx + 3, by + 3, bw - 6, BAR_H - 6, 8, g_theme.accent_light);
        draw_sprite_c(s_bar_icons[i], bx + bw / 2, by + 11, 15, g_theme.accent);
        draw_text_clip(s_bar_labels[i], bx + bw / 2, by + 19, 0.34f, g_theme.text, bw - 4, ALIGN_CENTER);
        if (i == 1) {
            int active = dlq_active_count();
            if (active) {
                char b[8];
                snprintf(b, sizeof(b), "%d", active);
                draw_circle(bx + bw / 2 + 11, by + 5, 7, g_theme.bad);
                draw_text(b, bx + bw / 2 + 11, by - 1, 0.34f, C2D_Color32(255, 255, 255, 255), ALIGN_CENTER);
            }
        }
    }
}

static void select_entry(Home* h, int i) {
    int n = shelf_count(h->shelf);
    i = CLAMP(i, 0, MAX(0, n - 1));
    if (i != h->sel[h->shelf]) audio_play(SFX_MOVE);
    h->sel[h->shelf] = i;
}

static void open_selected(Home* h) {
    int e = shelf_entry(h->shelf, h->sel[h->shelf]);
    if (e < 0) return;
    pop_start(&h->pop);
    audio_play(SFX_SELECT);
    h->open_entry = e;
    h->open_timer = 0.16f;
}

static void change_shelf(Home* h, int dir) {
    int shelves[MAX_SHELVES];
    int ns = shelf_list(shelves);
    if (!ns) return;
    int cur = 0;
    for (int i = 0; i < ns; i++)
        if (shelves[i] == h->shelf) cur = i;
    h->shelf = shelves[(cur + dir + ns) % ns];
    h->pos[h->shelf] = h->sel[h->shelf] + (dir > 0 ? 1.5f : -1.5f);
    audio_play(SFX_CLICK);
}

static void home_update(Screen* s) {
    Home* h = s->data;
    if (h->gen != store_generation()) {
        h->gen = store_generation();
        memset(h->sel, 0, sizeof(h->sel));
        memset(h->pos, 0, sizeof(h->pos));
        h->shelf = 0;
        h->info_entry = -1;
    }
    int shelves[MAX_SHELVES];
    int ns = shelf_list(shelves);
    if (ns && shelf_count(h->shelf) == 0) h->shelf = shelves[0];

    if (h->open_timer > 0) {
        h->open_timer -= g_dt;
        if (h->open_timer <= 0) screen_push(detail_screen_new(h->open_entry));
        return;
    }
    // shortcuts (the home screen has a toolbar instead of the header bar)
    if (g_in.down & KEY_X) {
        audio_play(SFX_SELECT);
        nav_handle(HDR_SEARCH);
        return;
    }
    if (g_in.down & KEY_Y) {
        audio_play(SFX_SELECT);
        nav_handle(HDR_DOWNLOADS);
        return;
    }
    if (g_in.down & KEY_START) {
        audio_play(SFX_SELECT);
        nav_handle(HDR_SETTINGS);
        return;
    }
    float by = SCR_H - BAR_H, bw = BOT_W / 5.0f;
    for (int i = 0; i < 5; i++) {
        if (!tap_inside(i * bw + 2, by + 2, bw - 4, BAR_H - 4)) continue;
        audio_play(SFX_SELECT);
        switch (i) {
            case 0: nav_handle(HDR_SEARCH); break;
            case 1: nav_handle(HDR_DOWNLOADS); break;
            case 2: screen_push(installed_screen_new()); break;
            case 3: nav_handle(HDR_MANAGE); break;
            case 4: nav_handle(HDR_SETTINGS); break;
        }
        return;
    }
    if (!ns) {
        if (!store_loading() && tap_inside(BOT_W / 2 - 60, 148, 120, 30)) {
            audio_play(SFX_SELECT);
            store_refresh();
        }
        return;
    }

    // tabs
    float tw = (BOT_W - 8) / (float)ns;
    for (int i = 0; i < ns; i++)
        if (tap_inside(4 + i * tw, 0, tw, TAB_H) && shelves[i] != h->shelf) {
            h->shelf = shelves[i];
            audio_play(SFX_CLICK);
        }
    if (g_in.repeat & (KEY_R | KEY_DOWN)) change_shelf(h, 1);
    if (g_in.repeat & (KEY_L | KEY_UP)) change_shelf(h, -1);

    int sh = h->shelf;
    int n = shelf_count(sh);
    int old_sel = h->sel[sh];
    if (g_in.repeat & KEY_RIGHT) select_entry(h, h->sel[sh] + 1);
    if (g_in.repeat & KEY_LEFT) select_entry(h, h->sel[sh] - 1);

    // inertial drag with snapping
    float top = TAB_H + 4, height = SCR_H - TAB_H - BAR_H - 4;
    if (g_in.touching && g_in.dragging && touch_started_inside(0, top, BOT_W, height)) {
        h->grabbed = true;
        h->pos[sh] -= g_in.dx / SPACING;
        h->pos[sh] = CLAMP(h->pos[sh], -0.4f, n - 0.6f);
        int near = (int)floorf(h->pos[sh] + 0.5f);
        select_entry(h, near);
    } else if (h->grabbed) {
        h->grabbed = false;
        float fling = -g_in.vx * 0.10f / SPACING;
        select_entry(h, (int)floorf(h->pos[sh] + fling + 0.5f));
    } else {
        h->pos[sh] += (h->sel[sh] - h->pos[sh]) * (1.0f - expf(-12.0f * g_dt));
    }

    if (g_in.tap && !g_in.consumed && g_in.y >= top && g_in.y < top + height) {
        float rel = (g_in.x - BOT_W / 2) / SPACING;
        int i = (int)floorf(h->pos[sh] + rel + 0.5f);
        if (i >= 0 && i < n && fabsf(g_in.y - SHELF_CY) < TILE_BIG / 2 + 6) {
            g_in.tap = false;
            select_entry(h, i);
            open_selected(h);
            return;
        }
    }
    if (g_in.down & KEY_A) {
        open_selected(h);
        return;
    }

    // Featured shelf drifts along by itself while idle
    bool active = g_in.held || g_in.touching || h->sel[sh] != old_sel;
    h->idle = active ? 0 : h->idle + g_dt;
    if (sh == 0 && h->idle > 6.0f && n > 1) {
        h->idle = 0;
        h->sel[sh] = (h->sel[sh] + 1) % n;
    }

    int e = shelf_entry(sh, h->sel[sh]);
    if (e != h->info_entry) {
        h->info_entry = e;
        h->info_t = 0;
    }
    h->info_t = MIN(1.0f, h->info_t + g_dt / 0.25f);
}

Screen* home_screen_new(void) {
    Screen* s = screen_new("Home", sizeof(Home));
    if (!s) return NULL;
    Home* h = s->data;
    h->info_entry = -1;
    h->gen = (u32)-1;
    s->update = home_update;
    s->draw_top = home_draw_top;
    s->draw_bottom = home_draw_bottom;
    return s;
}
