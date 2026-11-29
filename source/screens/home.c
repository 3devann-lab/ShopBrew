#include "screens/screens.h"
#include "audio/audio.h"
#include "gfx3d/bag3d.h"
#include "net/dlqueue.h"
#include "ui/blockfill.h"
#include "store/store.h"
#include "theme/theme.h"
#include "ui/anim.h"
#include "ui/gfx.h"
#include "ui/input.h"
#include "ui/widgets.h"
#include "util/settings.h"
#include "util/util.h"

#define ROW_H 100.0f
#define TILE 60.0f
#define TILE_GAP 76.0f
#define ROW_TOP (HEADER_H + 30.0f)

typedef struct {
    Scroller v;
    Scroller h[CAT_COUNT];
    int row, col;
    Pop pop;
    int pop_row, pop_col;
    float open_timer;
    int open_entry;
    float carousel_t;
    int carousel_idx;
    float carousel_slide;
    int focus_entry;      // entry the user is pointing at (-1 = auto carousel)
    float focus_timer;
    u32 gen;
    float sel_anim_x, sel_anim_y;
} Home;

static int row_count_visible(int* rows) {
    int n = 0;
    for (int c = 0; c < CAT_COUNT; c++)
        if (g_catalog.cat_count[c] > 0) rows[n++] = c;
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

static void home_draw_top(Screen* s) {
    Home* h = s->data;
    bg_top_draw();

    // wordmark
    draw_text("ShopBrew", 12 + stereo(1), 8, 0.62f, g_theme.accent_dark, ALIGN_LEFT);
    draw_text("homebrew shop", 14 + stereo(1), 28, 0.4f, g_theme.text_dim, ALIGN_LEFT);

    if (store_loading() && g_catalog.count == 0) {
        // first launch: friendly loading screen with a hopping bag
        float hop = fabsf(sinf(g_time * 3.6f));
        if (g_sprites) {
            C2D_Image blob = C2D_SpriteSheetGetImage(g_sprites, sprites_blob_idx);
            C2D_ImageTint t;
            C2D_PlainImageTint(&t, C2D_Color32(120, 60, 0, 255), 1.0f);
            float sw = 110 - hop * 40, sh = 20;
            C2D_DrawImageAt(blob, 200 - sw / 2, 168 - sh / 2, 0.5f, &t, sw / 64.0f, sh / 64.0f);
        }
        bag3d_draw(200, 112 - hop * 34, 104, g_time * 1.4f, 0.0f, 0.4f);
        char dots[4] = "...";
        dots[(int)(g_time * 3) % 4 < 3 ? (int)(g_time * 3) % 4 + 1 : 3] = 0;
        float tw = text_width("Loading the shop...", 0.62f);
        draw_text("Loading the shop", 200 - tw / 2 + stereo(2), 190, 0.62f, g_theme.accent_dark, ALIGN_LEFT);
        draw_text(dots, 200 - tw / 2 + text_width("Loading the shop", 0.62f) + stereo(2), 190, 0.62f, g_theme.accent_dark, ALIGN_LEFT);
        draw_text_clip(store_status(), 200 + stereo(1), 214, 0.4f, g_theme.text_dim, TOP_W - 40, ALIGN_CENTER);
        return;
    }

    // 3D bag
    float yaw = g_settings.bag_anim ? g_time * 0.9f : 0.5f;
    float bob = g_settings.bag_anim ? sinf(g_time * 2.2f) * 0.04f : 0.0f;
    if (g_sprites) {
        C2D_Image blob = C2D_SpriteSheetGetImage(g_sprites, sprites_blob_idx);
        C2D_ImageTint t;
        C2D_PlainImageTint(&t, C2D_Color32(120, 60, 0, 255), 1.0f);
        float sw = 90 - bob * 120, sh = 18;
        C2D_DrawImageAt(blob, 200 - sw / 2, 104 - sh / 2, 0.5f, &t, sw / 64.0f, sh / 64.0f);
    }
    bag3d_draw(200, 64, 84, yaw, bob, 0.25f);

    // featured carousel card
    float cx = 18, cy = 122, cw = TOP_W - 36, ch = 104;
    float d = 3.0f;
    if (g_catalog.featured_count == 0 && h->focus_entry < 0) {
        draw_shadow(cx + stereo(d), cy, cw, ch, 16, 1.2f);
        draw_rrect(cx + stereo(d), cy, cw, ch, 16, g_theme.card);
        if (store_loading()) {
            draw_shimmer(cx + 12 + stereo(d), cy + 16, 72, 72, 16);
            draw_shimmer(cx + 96 + stereo(d), cy + 22, 180, 16, 8);
            draw_shimmer(cx + 96 + stereo(d), cy + 48, 240, 12, 6);
            draw_text_clip(store_status(), cx + cw / 2 + stereo(d), cy + ch - 24, 0.45f, g_theme.text_dim, cw - 20, ALIGN_CENTER);
        } else {
            draw_sprite_c(sprites_info_idx, cx + 24 + stereo(d + 1), cy + 22, 20, g_theme.warn);
            draw_text("Store unavailable", cx + 42 + stereo(d), cy + 12, 0.55f, g_theme.text, ALIGN_LEFT);
            draw_text_wrap(store_status(), cx + 14 + stereo(d), cy + 38, 0.42f, g_theme.text_dim, cw - 28, 3);
            draw_text("Details are saved in /3ds/ShopBrew/log.txt", cx + 14 + stereo(d), cy + ch - 18, 0.36f, g_theme.text_dim, ALIGN_LEFT);
        }
        return;
    }
    int idx = h->focus_entry >= 0 ? h->focus_entry : g_catalog.featured[h->carousel_idx % g_catalog.featured_count];
    if (idx < 0 || idx >= g_catalog.count) return;
    StoreEntry* e = &g_catalog.entries[idx];
    float slide = h->carousel_slide;  // 1 -> 0 as a new card slides in
    float ox = slide * 60.0f;
    float alpha = 1.0f - slide;
    u32 col = e->color ? e->color : g_theme.accent;
    u32 top = color_lerp(col, C2D_Color32(255, 255, 255, 255), 0.25f);
    draw_shadow(cx + ox + stereo(d), cy, cw, ch, 16, 1.4f * alpha);
    draw_rrect_grad(cx + ox + stereo(d), cy, cw, ch, 16, color_alpha(top, alpha), color_alpha(col, alpha));
    draw_rrect(cx + ox + stereo(d) + 4, cy + 4, cw - 8, ch * 0.42f, 13, color_alpha(C2D_Color32(255, 255, 255, 255), 0.16f * alpha));
    float ix = cx + 14 + ox + stereo(d + 2.5f);
    draw_shadow(ix, cy + 16, 72, 72, 16, alpha);
    draw_rrect(ix, cy + 16, 72, 72, 16, color_alpha(g_theme.card, alpha));
    const C2D_Image* img = store_icon(e);
    if (img) draw_image(img, ix + 6, cy + 22, 60, 60, alpha);
    float tx = cx + 100 + ox + stereo(d + 1.5f);
    u32 white = color_alpha(C2D_Color32(255, 255, 255, 255), alpha);
    draw_text_clip(e->title, tx, cy + 12, 0.7f, white, cw - 120, ALIGN_LEFT);
    char tag[200];
    first_sentence(e->description, tag, sizeof(tag));
    draw_text_wrap(tag, tx, cy + 38, 0.43f, color_alpha(C2D_Color32(255, 250, 240, 255), alpha), cw - 118, 2);
    float py = cy + ch - 26;
    float fw = text_width("Free", 0.48f) + 18;
    draw_rrect(tx, py, fw, 20, 10, color_alpha(C2D_Color32(255, 255, 255, 255), alpha));
    draw_text("Free", tx + fw / 2, py + 2, 0.48f, color_alpha(col, alpha), ALIGN_CENTER);
    if (e->author) draw_text_clip(e->author, tx + fw + 8, py + 3, 0.42f, white, cw - 130 - fw, ALIGN_LEFT);
    if (e->installed) draw_pill(e->update ? "Update" : "Installed", cx + cw - 80 + ox + stereo(d), py, 0.4f, color_alpha(e->update ? g_theme.warn : g_theme.good, alpha), white);

    // page dots
    if (h->focus_entry < 0) {
        for (int i = 0; i < g_catalog.featured_count; i++) {
            bool on = i == h->carousel_idx % g_catalog.featured_count;
            float dx = TOP_W / 2 + (i - g_catalog.featured_count / 2.0f) * 10 + 5;
            draw_circle(dx + stereo(1), cy + ch + 7, on ? 3.2f : 2.2f, on ? g_theme.accent : color_alpha(g_theme.text_dim, 0.5f));
        }
    }
}

static float row_y(int r) {
    return ROW_TOP + r * ROW_H;
}

static void home_draw_bottom(Screen* s) {
    Home* h = s->data;
    bg_bottom_draw();
    int rows[CAT_COUNT];
    int nrows = row_count_visible(rows);

    gfx_scissor(0, HEADER_H, BOT_W, SCR_H - HEADER_H, false);
    float pop = pop_scale(&h->pop, g_dt);

    // quick chips
    float chip_y = HEADER_H + 6 - h->v.pos;
    const char* chips[] = {"Installed", "Updates", "Refresh"};
    int chip_icons[] = {sprites_check_idx, sprites_update_idx, sprites_update_idx};
    float chx = 8;
    for (int i = 0; i < 3; i++) {
        char label[32];
        if (i == 1) {
            int n = 0;
            for (int k = 0; k < g_catalog.count; k++) n += g_catalog.entries[k].update;
            snprintf(label, sizeof(label), "Updates (%d)", n);
        } else {
            str_copy(label, chips[i], sizeof(label));
        }
        float w = text_width(label, 0.42f) + 30;
        bool pressed = press_inside(chx, chip_y, w, 20);
        draw_rrect(chx, chip_y, w, 20, 10, pressed ? g_theme.accent_light : g_theme.card);
        draw_sprite_c(chip_icons[i], chx + 11, chip_y + 10, 12, g_theme.accent);
        draw_text(label, chx + 20, chip_y + 3, 0.42f, g_theme.text, ALIGN_LEFT);
        chx += w + 6;
    }
    if (store_loading()) draw_spinner(BOT_W - 18, chip_y + 10, 6, g_theme.accent);

    if (nrows == 0 && store_loading()) {
        float cy = 140;
        draw_rrect(30, cy - 44, BOT_W - 60, 96, 18, g_theme.card);
        for (int i = 0; i < 3; i++) {
            float b = fabsf(sinf(g_time * 5.0f - i * 0.6f));
            draw_circle(BOT_W / 2 - 22 + i * 22, cy - 6 - b * 10, 7, color_lerp(g_theme.accent, g_theme.accent_light, i / 2.0f));
        }
        draw_text("Getting the latest apps", BOT_W / 2, cy + 18, 0.5f, g_theme.text, ALIGN_CENTER);
    } else if (nrows == 0) {
        float y = HEADER_H + 60;
        for (int r = 0; r < 2; r++) {
            draw_shimmer(10, y + r * ROW_H, 90, 12, 6);
            for (int k = 0; k < 4; k++) draw_shimmer(10 + k * TILE_GAP, y + 20 + r * ROW_H, TILE, TILE, 13);
        }
        draw_text_clip(store_status(), BOT_W / 2, SCR_H - 26, 0.45f, g_theme.text_dim, BOT_W - 20, ALIGN_CENTER);
    }

    for (int r = 0; r < nrows; r++) {
        int c = rows[r];
        float y = row_y(r) - h->v.pos;
        if (y > SCR_H || y + ROW_H < HEADER_H) continue;
        draw_sprite_c(category_icon(c), 18, y + 8, 14, g_theme.accent);
        draw_text(category_name(c), 30, y, 0.52f, g_theme.text, ALIGN_LEFT);
        char cnt[16];
        snprintf(cnt, sizeof(cnt), "%d", g_catalog.cat_count[c]);
        draw_text(cnt, BOT_W - 12, y + 2, 0.42f, g_theme.text_dim, ALIGN_RIGHT);

        Scroller* hs = &h->h[c];
        int n = g_catalog.cat_count[c];
        int first = MAX(0, (int)((hs->pos - 10) / TILE_GAP));
        int last = MIN(n - 1, (int)((hs->pos + BOT_W) / TILE_GAP) + 1);
        for (int k = first; k <= last; k++) {
            StoreEntry* e = &g_catalog.entries[g_catalog.by_cat[c][k]];
            float tx = 12 + k * TILE_GAP - hs->pos;
            float ty = y + 20;
            bool sel = r == h->row && k == h->col;
            float sc = (r == h->pop_row && k == h->pop_col) ? pop : 1.0f;
            if (sel) sc *= 1.0f + 0.03f * sinf(g_time * 5.0f);
            float sz = TILE * sc;
            float ox = tx + (TILE - sz) / 2, oy = ty + (TILE - sz) / 2;
            if (sel) draw_rrect(ox - 4, oy - 4, sz + 8, sz + 8, sz * 0.26f, color_alpha(g_theme.accent, 0.8f));
            draw_tile_icon(e, ox, oy, sz);
            draw_text_clip(e->title, tx + TILE / 2, ty + TILE + 3, 0.38f, sel ? g_theme.accent_dark : g_theme.text, TILE_GAP - 6, ALIGN_CENTER);
        }
    }
    gfx_scissor_off();
    header_bar("ShopBrew", false);
}

static void open_selected(Home* h, int entry) {
    h->open_entry = entry;
    h->open_timer = 0.16f;
}

static void home_update(Screen* s) {
    Home* h = s->data;
    if (h->gen != store_generation()) {
        h->gen = store_generation();
        h->row = h->col = 0;
        memset(h->h, 0, sizeof(h->h));
        h->carousel_idx = 0;
    }
    int rows[CAT_COUNT];
    int nrows = row_count_visible(rows);

    // carousel timing
    h->carousel_slide = approach(h->carousel_slide, 0.0f, 9.0f, g_dt);
    if (h->focus_entry >= 0) {
        h->focus_timer -= g_dt;
        if (h->focus_timer <= 0) {
            h->focus_entry = -1;
            h->carousel_slide = 1.0f;
        }
    } else if (g_catalog.featured_count > 0) {
        h->carousel_t += g_dt;
        if (h->carousel_t > 4.5f) {
            h->carousel_t = 0;
            h->carousel_idx = (h->carousel_idx + 1) % g_catalog.featured_count;
            h->carousel_slide = 1.0f;
        }
    }

    if (h->open_timer > 0) {
        h->open_timer -= g_dt;
        if (h->open_timer <= 0) screen_push(detail_screen_new(h->open_entry));
        return;
    }

    scroller_set_max(&h->v, ROW_TOP - HEADER_H + nrows * ROW_H + 6, SCR_H - HEADER_H);
    scroller_update(&h->v, 0, HEADER_H, BOT_W, SCR_H - HEADER_H, false);
    for (int r = 0; r < nrows; r++) {
        int c = rows[r];
        float y = row_y(r) - h->v.pos;
        scroller_set_max(&h->h[c], 12 + g_catalog.cat_count[c] * TILE_GAP, BOT_W);
        scroller_update(&h->h[c], 0, y + 16, BOT_W, TILE + 22, true);
    }

    // chips
    float chip_y = HEADER_H + 6 - h->v.pos;
    float chx = 8;
    for (int i = 0; i < 3; i++) {
        char label[32];
        if (i == 1) {
            int n = 0;
            for (int k = 0; k < g_catalog.count; k++) n += g_catalog.entries[k].update;
            snprintf(label, sizeof(label), "Updates (%d)", n);
        } else {
            str_copy(label, i == 0 ? "Installed" : "Refresh", sizeof(label));
        }
        float w = text_width(label, 0.42f) + 30;
        if (chip_y > HEADER_H - 10 && tap_inside(chx, chip_y, w, 20)) {
            audio_play(SFX_SELECT);
            if (i == 2) store_refresh();
            else screen_push(installed_screen_new());
            return;
        }
        chx += w + 6;
    }

    if (nrows == 0) return;
    h->row = CLAMP(h->row, 0, nrows - 1);
    int old_r = h->row, old_c = h->col;
    if (g_in.repeat & KEY_DOWN) h->row = MIN(nrows - 1, h->row + 1);
    if (g_in.repeat & KEY_UP) h->row = MAX(0, h->row - 1);
    if (g_in.repeat & KEY_R) h->row = (h->row + 1) % nrows;
    if (g_in.repeat & KEY_L) h->row = (h->row + nrows - 1) % nrows;
    int c = rows[h->row];
    if (old_r != h->row) {
        // keep the column roughly under the same screen position
        float sx = 12 + old_c * TILE_GAP - h->h[rows[old_r]].pos;
        h->col = (int)((sx + h->h[c].pos - 12 + TILE_GAP / 2) / TILE_GAP);
    }
    if (g_in.repeat & KEY_RIGHT) h->col++;
    if (g_in.repeat & KEY_LEFT) h->col--;
    h->col = CLAMP(h->col, 0, g_catalog.cat_count[c] - 1);
    bool moved = old_r != h->row || old_c != h->col;
    if (moved) {
        audio_play(SFX_MOVE);
        scroller_ensure_visible(&h->v, row_y(h->row) - HEADER_H - 6, row_y(h->row) + ROW_H - HEADER_H, SCR_H - HEADER_H);
        scroller_ensure_visible(&h->h[c], h->col * TILE_GAP, 24 + (h->col + 1) * TILE_GAP, BOT_W);
        h->focus_entry = g_catalog.by_cat[c][h->col];
        h->focus_timer = 6.0f;
        h->carousel_slide = 0.6f;
    }

    if (g_in.down & KEY_A) {
        h->pop_row = h->row;
        h->pop_col = h->col;
        pop_start(&h->pop);
        audio_play(SFX_SELECT);
        open_selected(h, g_catalog.by_cat[c][h->col]);
        return;
    }

    if (g_in.tap && !g_in.consumed && g_in.y > HEADER_H) {
        for (int r = 0; r < nrows; r++) {
            int cc = rows[r];
            float ty = row_y(r) - h->v.pos + 20;
            if (g_in.y < ty || g_in.y > ty + TILE + 14) continue;
            int k = (int)((g_in.x - 12 + h->h[cc].pos) / TILE_GAP);
            float within = g_in.x - 12 + h->h[cc].pos - k * TILE_GAP;
            if (k >= 0 && k < g_catalog.cat_count[cc] && within <= TILE + 4) {
                g_in.tap = false;
                h->row = r;
                h->col = k;
                h->pop_row = r;
                h->pop_col = k;
                pop_start(&h->pop);
                audio_play(SFX_POP);
                h->focus_entry = g_catalog.by_cat[cc][k];
                h->focus_timer = 6.0f;
                open_selected(h, g_catalog.by_cat[cc][k]);
            }
            break;
        }
    }
}

Screen* home_screen_new(void) {
    Screen* s = screen_new("Home", sizeof(Home));
    if (!s) return NULL;
    Home* h = s->data;
    h->focus_entry = -1;
    h->pop_row = h->pop_col = -1;
    h->gen = (u32)-1;
    s->update = home_update;
    s->draw_top = home_draw_top;
    s->draw_bottom = home_draw_bottom;
    return s;
}
