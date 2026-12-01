#include "ui/widgets.h"
#include "ui/gfx.h"
#include "ui/input.h"
#include "theme/theme.h"
#include "audio/audio.h"
#include "net/dlqueue.h"
#include "util/util.h"
#include "ui/screen.h"

typedef struct {
    float x, y, z, r, speed, phase;
} Bubble;

static Bubble s_bubbles[14];
static bool s_bubbles_init;

void bg_top_draw(void) {
    draw_grad_v(0, 0, TOP_W, SCR_H, g_theme.bg_top, g_theme.bg_top2);
    if (!s_bubbles_init) {
        for (int i = 0; i < (int)ARRAY_LEN(s_bubbles); i++) {
            Bubble* b = &s_bubbles[i];
            b->x = (i * 97) % TOP_W;
            b->y = (i * 53) % SCR_H;
            b->z = (i % 3) - 1;
            b->r = 10 + (i * 7) % 26;
            b->speed = 5 + (i % 5) * 2;
            b->phase = i * 0.7f;
        }
        s_bubbles_init = true;
    }
    for (int i = 0; i < (int)ARRAY_LEN(s_bubbles); i++) {
        Bubble* b = &s_bubbles[i];
        float y = fmodf(b->y - g_time * b->speed + SCR_H * 10, SCR_H + 80) - 40;
        float x = b->x + sinf(g_time * 0.5f + b->phase) * 12 + stereo(b->z * 4.0f);
        draw_circle(x, y, b->r, color_alpha(g_theme.accent, 0.035f + 0.015f * b->z));
    }
}

void bg_bottom_draw(void) {
    draw_grad_v(0, 0, BOT_W, SCR_H, g_theme.bg_bottom, color_lerp(g_theme.bg_bottom, g_theme.bg_stripe, 0.8f));
    // fine horizontal pinstripes
    for (float y = 1; y < SCR_H; y += 4) draw_rect(0, y, BOT_W, 1, color_alpha(g_theme.bg_stripe, 0.55f));
}

bool icon_button(float cx, float cy, float r, int icon, u32 bg, u32 fg) {
    bool pressed = press_inside(cx - r, cy - r, 2 * r, 2 * r);
    float s = pressed ? 0.9f : 1.0f;
    if (bg) draw_circle(cx, cy, r * s, bg);
    draw_sprite_c(icon, cx, cy, r * 1.15f * s, fg);
    if (tap_inside(cx - r, cy - r, 2 * r, 2 * r)) {
        audio_play(SFX_CLICK);
        return true;
    }
    return false;
}

int header_bar(const char* title, bool back) {
    int action = HDR_NONE;
    bool live = !screen_transitioning() && !g_in.consumed;
    draw_rect(0, HEADER_H + 2, BOT_W, 3, C2D_Color32(0, 0, 0, 16));
    draw_grad_v(0, 0, BOT_W, HEADER_H, g_theme.header, color_lerp(g_theme.header, g_theme.bg_stripe, 0.9f));
    draw_rect(0, HEADER_H, BOT_W, 2, g_theme.accent);
    u32 fg = g_theme.header_text;
    u32 bbg = color_alpha(g_theme.accent, 0.13f);
    float x = 6;
    if (back) {
        if (icon_button(18, HEADER_H / 2, 13, sprites_back_idx, bbg, g_theme.accent)) action = HDR_BACK;
        x = 36;
    } else {
        draw_sprite_c(sprites_bag_idx, 18, HEADER_H / 2, 20, g_theme.accent);
        x = 34;
    }
    draw_text_clip(title, x, 7, 0.55f, fg, 150, ALIGN_LEFT);

    float bx = BOT_W - 18;
    fg = g_theme.accent;
    if (icon_button(bx, HEADER_H / 2, 12, sprites_manage_idx, bbg, fg)) action = HDR_MANAGE;
    bx -= 30;
    if (icon_button(bx, HEADER_H / 2, 12, sprites_download_idx, bbg, fg)) action = HDR_DOWNLOADS;
    int active = dlq_active_count();
    if (active > 0) {
        char b[8];
        snprintf(b, sizeof(b), "%d", active);
        float bw = MAX(14.0f, text_width(b, 0.38f) + 8);
        float pulse = 1.0f + 0.08f * sinf(g_time * 6);
        draw_rrect(bx + 4, 2, bw * pulse, 14, 7, g_theme.bad);
        draw_text(b, bx + 4 + bw * pulse / 2, 2, 0.38f, C2D_Color32(255, 255, 255, 255), ALIGN_CENTER);
    }
    bx -= 30;
    if (icon_button(bx, HEADER_H / 2, 12, sprites_search_idx, bbg, fg)) action = HDR_SEARCH;

    if (action == HDR_NONE && live) {
        if (g_in.down & KEY_X) action = HDR_SEARCH;
        else if (g_in.down & KEY_Y) action = HDR_DOWNLOADS;
        else if (g_in.down & KEY_START) action = HDR_SETTINGS;
        else if (back && (g_in.down & KEY_B)) action = HDR_BACK;
        if (action == HDR_BACK) audio_play(SFX_BACK);
        else if (action != HDR_NONE) audio_play(SFX_SELECT);
    }
    if (action != HDR_NONE && !screen_transitioning()) screen_post_header_action(action);
    return action;
}

void loading_card(const char* label, int done, int total) {
    float w = 250, h = total > 0 ? 92 : 72;
    float x = (BOT_W - w) / 2, y = HEADER_H + (SCR_H - HEADER_H - h) / 2;
    draw_shadow(x, y, w, h, 16, 1.0f);
    draw_rrect(x, y, w, h, 16, g_theme.card);
    draw_spinner_ticking(x + 32, y + 34, 16, g_theme.accent);
    draw_text_clip(label, x + 58, y + 18, 0.5f, g_theme.text, w - 70, ALIGN_LEFT);
    char sub[48];
    if (total > 0) snprintf(sub, sizeof(sub), "%d of %d", MIN(done, total), total);
    else if (done > 0) snprintf(sub, sizeof(sub), "%d found", done);
    else str_copy(sub, "Please wait", sizeof(sub));
    draw_text(sub, x + 58, y + 38, 0.42f, g_theme.text_dim, ALIGN_LEFT);
    if (total > 0) {
        static float shown;
        float p = (float)MIN(done, total) / total;
        shown = p < shown ? p : approach(shown, p, 10.0f, g_dt);
        draw_progress(x + 16, y + h - 24, w - 32, 10, shown, g_theme.bg_stripe, g_theme.accent);
    }
}

bool button(float x, float y, float w, float h, const char* label, int icon, u32 bg, u32 fg) {
    bool pressed = press_inside(x, y, w, h);
    float s = pressed ? 0.95f : 1.0f;
    float cx = x + w / 2, cy = y + h / 2;
    float sw = w * s, sh = h * s;
    draw_shadow(cx - sw / 2, cy - sh / 2, sw, sh, sh / 2, pressed ? 0.5f : 1.0f);
    draw_rrect_grad(cx - sw / 2, cy - sh / 2, sw, sh, MIN(sh / 2, g_theme.radius), color_lerp(bg, C2D_Color32(255, 255, 255, 255), 0.12f), bg);
    float tw = text_width(label, 0.52f) + (icon >= 0 ? 22 : 0);
    float tx = cx - tw / 2;
    if (icon >= 0) {
        draw_sprite_c(icon, tx + 8, cy, 16, fg);
        tx += 22;
    }
    draw_text(label, tx, cy - 8, 0.52f, fg, ALIGN_LEFT);
    if (tap_inside(x, y, w, h)) {
        audio_play(SFX_SELECT);
        return true;
    }
    return false;
}

bool tabs_input(float x, float y, float w, int count, int* sel) {
    bool changed = false;
    float tw = w / count;
    for (int i = 0; i < count; i++) {
        if (tap_inside(x + i * tw, y, tw, 24) && *sel != i) {
            *sel = i;
            changed = true;
        }
    }
    if (g_in.repeat & KEY_L) {
        *sel = (*sel + count - 1) % count;
        changed = true;
    } else if (g_in.repeat & KEY_R) {
        *sel = (*sel + 1) % count;
        changed = true;
    }
    if (changed) audio_play(SFX_CLICK);
    return changed;
}

void tabs_draw(float x, float y, float w, const char* const* labels, int count, int sel) {
    float tw = w / count;
    draw_rrect(x, y, w, 24, 12, g_theme.bg_stripe);
    static float anim_x = -1;
    float target = x + sel * tw;
    if (anim_x < 0 || fabsf(anim_x - target) > w) anim_x = target;
    anim_x = approach(anim_x, target, 18.0f, g_dt);
    draw_rrect(anim_x + 2, y + 2, tw - 4, 20, 10, g_theme.card);
    for (int i = 0; i < count; i++) {
        u32 c = i == sel ? g_theme.accent : g_theme.text_dim;
        draw_text_clip(labels[i], x + i * tw + tw / 2, y + 4, 0.44f, c, tw - 8, ALIGN_CENTER);
    }
}

// ---------------------------------------------------------------- list view

void listview_init(ListView* lv, float y, float h, float row_h, ListGetFn get, void* user) {
    memset(lv, 0, sizeof(*lv));
    lv->y = y;
    lv->h = h;
    lv->row_h = row_h;
    lv->get = get;
    lv->user = user;
    lv->focus = true;
    lv->page_keys = true;
    lv->pop_index = -1;
    lv->empty_text = "Nothing here yet";
}

void listview_set_count(ListView* lv, int count) {
    lv->count = count;
    if (lv->marks_cap < count) {
        bool* m = realloc(lv->marks, count * sizeof(bool));
        if (m) {
            memset(m + lv->marks_cap, 0, (count - lv->marks_cap) * sizeof(bool));
            lv->marks = m;
            lv->marks_cap = count;
        }
    }
    if (lv->sel >= count) lv->sel = MAX(0, count - 1);
    scroller_set_max(&lv->sc, count * lv->row_h + 8, lv->h);
}

void listview_free(ListView* lv) {
    free(lv->marks);
    lv->marks = NULL;
    lv->marks_cap = 0;
}

int listview_marked_count(ListView* lv) {
    int n = 0;
    for (int i = 0; i < lv->count && i < lv->marks_cap; i++) n += lv->marks[i];
    return n;
}

void listview_mark_all(ListView* lv, bool on) {
    for (int i = 0; i < lv->count && i < lv->marks_cap; i++) lv->marks[i] = on;
}

int listview_update(ListView* lv) {
    int activated = LIST_NONE;
    scroller_set_max(&lv->sc, lv->count * lv->row_h + 8, lv->h);
    scroller_update(&lv->sc, 0, lv->y, BOT_W, lv->h, false);
    if (!lv->count || !lv->focus) return LIST_NONE;

    int old = lv->sel;
    if (g_in.repeat & KEY_DOWN) lv->sel = MIN(lv->count - 1, lv->sel + 1);
    if (g_in.repeat & KEY_UP) lv->sel = MAX(0, lv->sel - 1);
    if (lv->page_keys && (g_in.repeat & KEY_RIGHT)) lv->sel = MIN(lv->count - 1, lv->sel + (int)(lv->h / lv->row_h));
    if (lv->page_keys && (g_in.repeat & KEY_LEFT)) lv->sel = MAX(0, lv->sel - (int)(lv->h / lv->row_h));
    if (old != lv->sel) {
        audio_play(SFX_MOVE);
        scroller_ensure_visible(&lv->sc, lv->sel * lv->row_h, (lv->sel + 1) * lv->row_h + 8, lv->h);
    }

    if (lv->allow_multi && (g_in.down & KEY_SELECT)) {
        lv->multi = !lv->multi;
        if (!lv->multi) listview_mark_all(lv, false);
        audio_play(SFX_CLICK);
    }

    if (g_in.tap && !g_in.consumed && g_in.y >= lv->y && g_in.y < lv->y + lv->h) {
        int idx = (int)((g_in.y - lv->y + lv->sc.pos - 4) / lv->row_h);
        if (idx >= 0 && idx < lv->count) {
            g_in.tap = false;
            lv->sel = idx;
            activated = idx;
        }
    } else if (g_in.down & KEY_A) {
        activated = lv->sel;
    }
    if (activated != LIST_NONE) {
        pop_start(&lv->pop);
        lv->pop_index = activated;
        if (lv->multi && activated < lv->marks_cap) {
            lv->marks[activated] = !lv->marks[activated];
            audio_play(SFX_CLICK);
            activated = LIST_NONE;
        } else {
            audio_play(SFX_SELECT);
        }
    }
    return activated;
}

void listview_draw(ListView* lv) {
    if (!lv->count) {
        draw_sprite_c(sprites_bag_idx, BOT_W / 2, lv->y + lv->h / 2 - 16, 40, color_alpha(g_theme.text_dim, 0.5f));
        draw_text(lv->empty_text, BOT_W / 2, lv->y + lv->h / 2 + 10, 0.5f, g_theme.text_dim, ALIGN_CENTER);
        return;
    }
    float pop = pop_scale(&lv->pop, g_dt);
    int first = MAX(0, (int)((lv->sc.pos - 4) / lv->row_h));
    int last = MIN(lv->count - 1, (int)((lv->sc.pos + lv->h) / lv->row_h) + 1);
    float rh = lv->row_h - 4;
    gfx_scissor(0, lv->y, BOT_W, lv->h, false);
    for (int i = first; i <= last; i++) {
        float ry = lv->y + 4 + i * lv->row_h - lv->sc.pos;
        ListRow row = {0};
        row.icon = -1;
        lv->get(lv, i, &row);
        bool sel = i == lv->sel && lv->focus;
        float s = (i == lv->pop_index) ? pop : 1.0f;
        float x = 8, w = BOT_W - 16;
        float cx = x + w / 2, cy = ry + rh / 2;
        float sw = w * s, sh = rh * s;
        float rx = cx - sw / 2, ry2 = cy - sh / 2;
        if (sel) draw_rrect(rx - 3, ry2 - 3, sw + 6, sh + 6, 14, color_alpha(g_theme.accent, 0.55f + 0.2f * sinf(g_time * 5)));
        draw_shadow(rx, ry2, sw, sh, 11, 0.6f);
        draw_rrect(rx, ry2, sw, sh, 11, g_theme.card);

        float ix = rx + 6;
        float isz = sh - 10;
        if (lv->multi) {
            draw_check(ix, cy - 9, 18, i < lv->marks_cap && lv->marks[i]);
            ix += 24;
        }
        if (row.shimmer) {
            draw_shimmer(ix, ry2 + 5, isz, isz, 8);
            ix += isz + 8;
        } else if (row.image) {
            draw_image(row.image, ix, ry2 + 5, isz, isz, 1.0f);
            ix += isz + 8;
        } else if (row.icon >= 0) {
            u32 bg = row.icon_bg ? row.icon_bg : g_theme.accent;
            draw_rrect(ix, ry2 + 5, isz, isz, 8, bg);
            draw_sprite_c(row.icon, ix + isz / 2, cy, isz * 0.6f, C2D_Color32(255, 255, 255, 255));
            ix += isz + 8;
        }
        float right_w = 0;
        if (row.right) {
            right_w = text_width(row.right, 0.42f) + 6;
            draw_text(row.right, rx + sw - 10, cy - 7, 0.42f, g_theme.text_dim, ALIGN_RIGHT);
        }
        float tw = rx + sw - ix - 10 - right_w;
        if (row.subtitle && *row.subtitle) {
            draw_text_clip(row.title, ix, ry2 + sh / 2 - 17, 0.5f, g_theme.text, tw, ALIGN_LEFT);
            draw_text_clip(row.subtitle, ix, ry2 + sh / 2 + 1, 0.4f, g_theme.text_dim, tw, ALIGN_LEFT);
        } else {
            draw_text_clip(row.title, ix, cy - 8, 0.5f, g_theme.text, tw, ALIGN_LEFT);
        }
        if (row.badge) {
            if (row.badge_text) {
                float bw = text_width(row.badge_text, 0.36f) + 10;
                draw_rrect(rx + sw - bw - 6, ry2 + 3, bw, 13, 6.5f, row.badge);
                draw_text(row.badge_text, rx + sw - bw / 2 - 6, ry2 + 3, 0.36f, C2D_Color32(255, 255, 255, 255), ALIGN_CENTER);
            } else {
                draw_circle(rx + sw - 8, ry2 + 8, 4, row.badge);
            }
        }
    }
    gfx_scissor_off();
    if (lv->sc.max > 0) {
        float frac = lv->h / (lv->h + lv->sc.max);
        float bh = MAX(16.0f, lv->h * frac);
        float by = lv->y + (lv->h - bh) * CLAMP(lv->sc.pos / lv->sc.max, 0.0f, 1.0f);
        draw_rrect(BOT_W - 4, by, 3, bh, 1.5f, color_alpha(g_theme.text_dim, 0.5f));
    }
    if (lv->multi) {
        char b[48];
        snprintf(b, sizeof(b), "%d selected", listview_marked_count(lv));
        draw_pill(b, 8, lv->y + lv->h - 20, 0.4f, g_theme.accent, C2D_Color32(255, 255, 255, 255));
    }
}
