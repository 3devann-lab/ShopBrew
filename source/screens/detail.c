#include "screens/screens.h"
#include "audio/audio.h"
#include "net/dlqueue.h"
#include "store/store.h"
#include "theme/theme.h"
#include "ui/anim.h"
#include "ui/blockfill.h"
#include "ui/dialog.h"
#include "ui/gfx.h"
#include "ui/input.h"
#include "ui/toast.h"
#include "ui/widgets.h"
#include "util/texcache.h"
#include "util/util.h"

#define BTN_H 40.0f
#define CONTENT_TOP (HEADER_H + 2.0f)
#define CONTENT_BOTTOM (SCR_H - BTN_H - 12.0f)

typedef struct {
    int entry;
    char key[160];
    u32 gen;
    Scroller sc;
    WrappedText desc, notes;
    bool wrapped;
    float content_h;
    int shot;
    float shot_t, shot_slide;
    u32 dl_id;
    DlItem dl;
    bool have_dl;
    float fill;     // animated progress fill 0..1
    Pop btn_pop;
} Detail;

static StoreEntry* entry(Detail* d) {
    if (d->gen != store_generation()) {
        d->gen = store_generation();
        d->entry = store_find_key(d->key);
    }
    return d->entry >= 0 && d->entry < g_catalog.count ? &g_catalog.entries[d->entry] : NULL;
}

static void info_row(const char* k, const char* v, float x, float* y, float w) {
    if (!v || !*v) return;
    (void)w;
    float label_w = text_width(k, 0.44f) + 12;
    draw_text(k, x, *y, 0.44f, g_theme.text_dim, ALIGN_LEFT);
    draw_text_clip(v, BOT_W - 18, *y, 0.44f, g_theme.text, BOT_W - 18 - x - label_w, ALIGN_RIGHT);
    *y += 18;
}

static void detail_draw_top(Screen* s) {
    Detail* d = s->data;
    StoreEntry* e = entry(d);
    bg_top_draw();
    if (!e) return;
    u32 col = e->color ? e->color : g_theme.accent;
    float dp = 3.0f;
    // header card
    draw_shadow(14 + stereo(dp), 12, TOP_W - 28, 92, 18, 1.2f);
    draw_rrect_grad(14 + stereo(dp), 12, TOP_W - 28, 92, 18, color_lerp(col, C2D_Color32(255, 255, 255, 255), 0.3f), col);
    float ix = 24 + stereo(dp + 2);
    draw_shadow(ix, 20, 76, 76, 16, 1.0f);
    draw_rrect(ix, 20, 76, 76, 16, g_theme.card);
    const C2D_Image* icon = store_icon(e);
    BlockFill* bf = blockfill_get(str_hash(e->key));
    bool busy = d->have_dl && (d->dl.state == DLS_RUNNING || d->dl.state == DLS_QUEUED || d->dl.state == DLS_PAUSED);
    if (busy || (d->have_dl && d->dl.state == DLS_DONE && blockfill_celebrating(bf)))
        blockfill_draw(bf, icon, ix + 6, 26, 64, dlq_fraction(&d->dl), col, g_eye <= 0.0f);
    else if (icon)
        draw_image(icon, ix + 6, 26, 64, 64, 1.0f);
    u32 white = C2D_Color32(255, 255, 255, 255);
    float tx = 112 + stereo(dp + 1);
    draw_text_clip(e->title, tx, 20, 0.72f, white, TOP_W - 140, ALIGN_LEFT);
    draw_text_clip(e->author ? e->author : "Unknown author", tx, 46, 0.46f, C2D_Color32(255, 246, 232, 255), TOP_W - 140, ALIGN_LEFT);
    float px = tx;
    char buf[64];
    if (e->version) {
        snprintf(buf, sizeof(buf), "v%s", e->version[0] == 'v' ? e->version + 1 : e->version);
        draw_pill(buf, px, 72, 0.4f, C2D_Color32(255, 255, 255, 70), white);
        px += text_width(buf, 0.4f) + 18;
    }
    draw_pill("Free", px, 72, 0.4f, white, col);
    px += text_width("Free", 0.4f) + 18;
    if (e->update) draw_pill("Update available", px, 72, 0.4f, g_theme.warn, white);
    else if (e->installed) draw_pill("Installed", px, 72, 0.4f, g_theme.good, white);

    // screenshot carousel
    float sy = 114, sh = 120;
    if (e->screenshot_count > 0) {
        int n = e->screenshot_count;
        for (int k = -1; k <= 1; k++) {
            int i = (d->shot + k + n) % n;
            if (n == 1 && k != 0) continue;
            float w = 200, h = 120;
            float x = TOP_W / 2 - w / 2 + k * 216 + d->shot_slide * 216;
            float depth = k == 0 ? 1.5f : 0.0f;
            const C2D_Image* img = texcache_image(e->screenshots[i]);
            draw_shadow(x + stereo(depth), sy, w, h, 10, 0.8f);
            if (img) {
                draw_rrect(x - 2 + stereo(depth), sy - 2, w + 4, h + 4, 10, g_theme.card);
                float iw = img->subtex->width, ih = img->subtex->height;
                float scale = MIN(w / iw, h / ih);
                draw_image(img, x + (w - iw * scale) / 2 + stereo(depth), sy + (h - ih * scale) / 2, iw * scale, ih * scale, k == 0 ? 1.0f : 0.6f);
            } else if (texcache_failed(e->screenshots[i])) {
                draw_rrect(x + stereo(depth), sy, w, h, 10, g_theme.card_border);
                draw_sprite_c(sprites_cross_idx, x + w / 2 + stereo(depth), sy + h / 2, 24, g_theme.text_dim);
            } else {
                draw_shimmer(x + stereo(depth), sy, w, h, 10);
            }
        }
        if (n > 1) {
            for (int i = 0; i < n && i < 12; i++)
                draw_circle(TOP_W / 2 + (i - n / 2.0f) * 9 + 4, sy + sh + 4, i == d->shot ? 3 : 2, i == d->shot ? g_theme.accent : g_theme.text_dim);
        }
    } else {
        draw_rrect(20 + stereo(1), sy, TOP_W - 40, sh, 14, color_alpha(g_theme.card, 0.85f));
        draw_sprite_c(sprites_star_idx, 52 + stereo(2), sy + 30, 28, col);
        draw_text("About this app", 76 + stereo(1), sy + 20, 0.55f, g_theme.text, ALIGN_LEFT);
        if (e->description) draw_text_wrap(e->description, 34 + stereo(1), sy + 50, 0.44f, g_theme.text_dim, TOP_W - 68, 4);
    }
}

static const char* button_label(Detail* d, StoreEntry* e, char* buf, size_t n) {
    if (d->have_dl) {
        switch (d->dl.state) {
            case DLS_QUEUED: return "Waiting...";
            case DLS_RUNNING:
                if (d->dl.total_bytes) snprintf(buf, n, "%s %d%%", d->dl.kind == DLK_SCRIPT && d->dl.steps > 1 ? "Installing" : "Downloading",
                                                (int)(100.0 * d->dl.done_bytes / d->dl.total_bytes));
                else snprintf(buf, n, "Installing...");
                return buf;
            case DLS_PAUSED: return "Paused";
            case DLS_DONE: return e->update ? "Update" : "Installed! Download again";
            case DLS_FAILED: return "Failed - try again";
            case DLS_CANCELLED: break;
        }
    }
    if (!e->download_count) return "No downloads";
    if (e->update) return "Update";
    if (e->installed) return "Download again";
    return "Free Download";
}

static void detail_draw_bottom(Screen* s) {
    Detail* d = s->data;
    StoreEntry* e = entry(d);
    bg_bottom_draw();
    if (!e) {
        header_bar("Details", true);
        return;
    }
    if (!d->wrapped) {
        wrap_text(&d->desc, e->description ? e->description : "No description.", 0.46f, BOT_W - 36);
        if (e->notes) wrap_text(&d->notes, e->notes, 0.42f, BOT_W - 36);
        d->wrapped = true;
    }
    gfx_scissor(0, CONTENT_TOP, BOT_W, CONTENT_BOTTOM - CONTENT_TOP + 4, false);
    float y = CONTENT_TOP + 8 - d->sc.pos;
    float cardh = 18 + d->desc.count * d->desc.line_h + 10;
    draw_rrect(8, y, BOT_W - 16, cardh, 12, g_theme.card);
    draw_text("Description", 18, y + 4, 0.44f, g_theme.accent, ALIGN_LEFT);
    draw_wrapped(&d->desc, 18, y + 22, g_theme.text, CONTENT_TOP - 20, CONTENT_BOTTOM + 10);
    y += cardh + 8;

    float infoh = 20;
    float iy = y + 22;
    float before = iy;
    char size[48] = "";
    if (e->download_count && e->downloads[0].size) str_copy(size, e->downloads[0].size, sizeof(size));
    char cats[64] = "";
    for (int c = 0; c < CAT_COUNT; c++)
        if (e->cat_mask & (1 << c)) {
            if (cats[0]) strcat(cats, ", ");
            strcat(cats, category_name(c));
        }
    float lines = 0;
    const char* vals[] = {e->version, size, e->author, e->license, e->updated, cats, g_catalog.sources[e->source].title};
    for (size_t i = 0; i < ARRAY_LEN(vals); i++) lines += vals[i] && *vals[i] ? 1 : 0;
    infoh += lines * 18 + 6;
    draw_rrect(8, y, BOT_W - 16, infoh, 12, g_theme.card);
    draw_text("Information", 18, y + 4, 0.44f, g_theme.accent, ALIGN_LEFT);
    float half = (BOT_W - 36) / 2.6f;
    info_row("Version", e->version, 18, &iy, half);
    info_row("Size", size, 18, &iy, half);
    info_row("Author", e->author, 18, &iy, half);
    info_row("License", e->license, 18, &iy, half);
    info_row("Updated", e->updated, 18, &iy, half);
    info_row("Category", cats, 18, &iy, half);
    info_row("Source", g_catalog.sources[e->source].title, 18, &iy, half);
    (void)before;
    y += infoh + 8;
    if (d->notes.count) {
        float nh = 18 + d->notes.count * d->notes.line_h + 10;
        draw_rrect(8, y, BOT_W - 16, nh, 12, g_theme.card);
        draw_text("What's new", 18, y + 4, 0.44f, g_theme.accent, ALIGN_LEFT);
        draw_wrapped(&d->notes, 18, y + 22, g_theme.text_dim, CONTENT_TOP - 20, CONTENT_BOTTOM + 10);
        y += nh + 8;
    }
    d->content_h = y + d->sc.pos - CONTENT_TOP;
    gfx_scissor_off();

    // big download button with progress fill
    float bx = 16, by = SCR_H - BTN_H - 8, bw = BOT_W - 32;
    draw_grad_v(0, by - 10, BOT_W, 10, color_alpha(g_theme.bg_bottom, 0.0f), g_theme.bg_bottom);
    draw_rect(0, by, BOT_W, SCR_H - by, g_theme.bg_bottom);
    float sc = pop_scale(&d->btn_pop, g_dt) * (press_inside(bx, by, bw, BTN_H) ? 0.96f : 1.0f);
    float cx = bx + bw / 2, cy = by + BTN_H / 2;
    float w = bw * sc, h = BTN_H * sc;
    float x0 = cx - w / 2, y0 = cy - h / 2;
    bool busy = d->have_dl && (d->dl.state == DLS_RUNNING || d->dl.state == DLS_QUEUED || d->dl.state == DLS_PAUSED);
    draw_shadow(x0, y0, w, h, h / 2, 1.3f);
    u32 base = e->download_count ? g_theme.accent : g_theme.text_dim;
    if (busy) {
        draw_rrect(x0, y0, w, h, h / 2, g_theme.accent_light);
        if (d->fill > 0.01f) draw_rrect_grad(x0, y0, MAX(h, w * d->fill), h, h / 2, color_lerp(base, C2D_Color32(255, 255, 255, 255), 0.15f), base);
        // moving sheen to show activity
        float sx = x0 + fmodf(g_time * 120.0f, w + 60) - 30;
        if (sx > x0 + 8 && sx < x0 + w * MAX(d->fill, 0.1f) - 8) draw_rect(sx, y0 + 3, 10, h - 6, C2D_Color32(255, 255, 255, 50));
    } else {
        u32 c = d->have_dl && d->dl.state == DLS_FAILED ? g_theme.bad : base;
        draw_rrect_grad(x0, y0, w, h, h / 2, color_lerp(c, C2D_Color32(255, 255, 255, 255), 0.18f), c);
    }
    char lb[64];
    const char* label = button_label(d, e, lb, sizeof(lb));
    int icon = busy ? (d->dl.state == DLS_PAUSED ? sprites_pause_idx : sprites_download_idx) : (e->installed && !e->update ? sprites_check_idx : sprites_download_idx);
    float tw = text_width(label, 0.6f) + 26;
    draw_sprite_c(icon, cx - tw / 2 + 9, cy, 18, C2D_Color32(255, 255, 255, 255));
    draw_text(label, cx - tw / 2 + 24, cy - 10, 0.6f, C2D_Color32(255, 255, 255, 255), ALIGN_LEFT);

    header_bar(e->title, true);
}

typedef struct {
    Detail* d;
} PickCtx;

static void start_download(Detail* d, int which) {
    StoreEntry* e = entry(d);
    if (!e || which < 0 || which >= e->download_count) return;
    char title[96];
    if (e->download_count > 1) snprintf(title, sizeof(title), "%s (%s)", e->title, e->downloads[which].name);
    else str_copy(title, e->title, sizeof(title));
    d->dl_id = dlq_add_script(title, e->downloads[which].script_json, e->key, e->version);
    pop_start(&d->btn_pop);
    audio_play(SFX_POP);
    toast(sprites_download_idx, "Added %s to downloads", e->title);
}

static Detail* s_pick_target;

static void pick_cb(int choice, void* user) {
    if (choice >= 0 && s_pick_target == user) start_download(user, choice);
}

static void on_button(Detail* d) {
    StoreEntry* e = entry(d);
    if (!e || !e->download_count) return;
    if (d->have_dl && (d->dl.state == DLS_RUNNING || d->dl.state == DLS_QUEUED)) {
        screen_push(downloads_screen_new());
        return;
    }
    if (d->have_dl && d->dl.state == DLS_PAUSED) {
        dlq_pause(d->dl_id, false);
        return;
    }
    if (e->download_count == 1) {
        start_download(d, 0);
        return;
    }
    MenuItem items[16];
    char labels[16][48];
    int n = MIN(e->download_count, 16);
    for (int i = 0; i < n; i++) {
        if (e->downloads[i].size) snprintf(labels[i], sizeof(labels[i]), "%s  (%s)", e->downloads[i].name, e->downloads[i].size);
        else str_copy(labels[i], e->downloads[i].name, sizeof(labels[i]));
        int ic = str_iends_with(e->downloads[i].name, ".cia") ? sprites_cia_idx : str_iends_with(e->downloads[i].name, ".3dsx") ? sprites_app_idx : sprites_download_idx;
        items[i] = (MenuItem){labels[i], ic, false};
    }
    s_pick_target = d;
    dialog_menu("Choose a download", items, n, pick_cb, d);
}

static void detail_update(Screen* s) {
    Detail* d = s->data;
    StoreEntry* e = entry(d);
    if (!e) return;
    if (!d->dl_id) d->dl_id = dlq_find_key(e->key);
    d->have_dl = d->dl_id && dlq_get(d->dl_id, &d->dl);
    float target = 0;
    if (d->have_dl) {
        if (d->dl.state == DLS_DONE) target = 1;
        else if (d->dl.total_bytes) {
            float step = d->dl.steps > 1 ? (float)(d->dl.step - 1) / d->dl.steps : 0;
            float per = d->dl.steps > 1 ? 1.0f / d->dl.steps : 1.0f;
            target = step + per * ((float)d->dl.done_bytes / d->dl.total_bytes);
        }
    }
    d->fill = approach(d->fill, target, 6.0f, g_dt);

    if (e->screenshot_count > 1) {
        d->shot_t += g_dt;
        if (d->shot_t > 3.5f || (g_in.repeat & KEY_R)) {
            d->shot_t = 0;
            d->shot = (d->shot + 1) % e->screenshot_count;
            d->shot_slide = 1.0f;
        } else if (g_in.repeat & KEY_L) {
            d->shot_t = 0;
            d->shot = (d->shot + e->screenshot_count - 1) % e->screenshot_count;
            d->shot_slide = -1.0f;
        }
    }
    d->shot_slide = approach(d->shot_slide, 0, 10.0f, g_dt);

    float view = CONTENT_BOTTOM - CONTENT_TOP;
    scroller_set_max(&d->sc, d->content_h + 8, view);
    scroller_update(&d->sc, 0, CONTENT_TOP, BOT_W, view, false);
    if (g_in.held & KEY_DOWN) d->sc.pos = MIN(d->sc.max, d->sc.pos + 240 * g_dt);
    if (g_in.held & KEY_UP) d->sc.pos = MAX(0, d->sc.pos - 240 * g_dt);
    circlePosition cp;
    hidCircleRead(&cp);
    if (abs(cp.dy) > 20) d->sc.pos = CLAMP(d->sc.pos - cp.dy * 2.4f * g_dt, 0, d->sc.max);

    float bx = 16, by = SCR_H - BTN_H - 8, bw = BOT_W - 32;
    if (tap_inside(bx, by, bw, BTN_H) || (g_in.down & KEY_A)) {
        audio_play(SFX_SELECT);
        pop_start(&d->btn_pop);
        on_button(d);
    }
}

static void detail_destroy(Screen* s) {
    Detail* d = s->data;
    if (s_pick_target == d) s_pick_target = NULL;
    if (d->wrapped) {
        wrap_free(&d->desc);
        wrap_free(&d->notes);
    }
}

Screen* detail_screen_new(int idx) {
    Screen* s = screen_new("Details", sizeof(Detail));
    if (!s) return NULL;
    Detail* d = s->data;
    d->entry = idx;
    d->gen = store_generation();
    if (idx >= 0 && idx < g_catalog.count) str_copy(d->key, g_catalog.entries[idx].key, sizeof(d->key));
    s->update = detail_update;
    s->draw_top = detail_draw_top;
    s->draw_bottom = detail_draw_bottom;
    s->destroy = detail_destroy;
    return s;
}
