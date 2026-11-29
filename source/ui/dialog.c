#include "ui/dialog.h"
#include "ui/gfx.h"
#include "ui/anim.h"
#include "ui/input.h"
#include "theme/theme.h"
#include "audio/audio.h"
#include "util/errors.h"
#include "util/util.h"

enum { D_CONFIRM, D_MESSAGE, D_MENU, D_PROGRESS };

#define MAX_DIALOGS 6
#define MAX_ITEMS 16
#define MENU_ROW 26

typedef struct {
    int type;
    char title[96];
    char msg[640];
    char yes[32];
    bool destructive;
    MenuItem items[MAX_ITEMS];
    char item_labels[MAX_ITEMS][48];
    int item_count;
    int sel;
    int first;
    float drag;
    float t;
    bool closing;
    int result;
    DialogCb cb;
    void* user;
    bool is_error;
    WrappedText wrapped;
    bool wrapped_ready;
} Dialog;

static Dialog s_stack[MAX_DIALOGS];
static int s_count;

static LightLock s_prog_lock;
static volatile bool s_prog_open, s_prog_cancel, s_prog_request_close;
static float s_prog_value;
static char s_prog_text[128];

void dialog_init(void) {
    LightLock_Init(&s_prog_lock);
}

static Dialog* push(int type, const char* title) {
    if (s_count >= MAX_DIALOGS) return NULL;
    Dialog* d = &s_stack[s_count++];
    memset(d, 0, sizeof(*d));
    d->type = type;
    str_copy(d->title, title ? title : "", sizeof(d->title));
    return d;
}

void dialog_confirm(const char* title, const char* msg, const char* yes_label, bool destructive, DialogCb cb, void* user) {
    Dialog* d = push(D_CONFIRM, title);
    if (!d) return;
    str_copy(d->msg, msg, sizeof(d->msg));
    str_copy(d->yes, yes_label ? yes_label : "OK", sizeof(d->yes));
    d->destructive = destructive;
    d->cb = cb;
    d->user = user;
    d->sel = 0;
    audio_play(destructive ? SFX_ERROR : SFX_POP);
}

void dialog_message(const char* title, const char* msg) {
    Dialog* d = push(D_MESSAGE, title);
    if (!d) return;
    str_copy(d->msg, msg, sizeof(d->msg));
    audio_play(SFX_POP);
}

void dialog_error(const char* msg, Result res) {
    Dialog* d = push(D_MESSAGE, "Something went wrong");
    if (!d) return;
    char tmp[300];
    result_format(tmp, sizeof(tmp), res);
    snprintf(d->msg, sizeof(d->msg), "%s\n\n%s", msg, tmp);
    d->is_error = true;
    audio_play(SFX_ERROR);
}

void dialog_menu(const char* title, const MenuItem* items, int count, DialogCb cb, void* user) {
    Dialog* d = push(D_MENU, title);
    if (!d) return;
    d->item_count = MIN(count, MAX_ITEMS);
    for (int i = 0; i < d->item_count; i++) {
        d->items[i] = items[i];
        str_copy(d->item_labels[i], items[i].label, sizeof(d->item_labels[i]));
        d->items[i].label = d->item_labels[i];
    }
    d->cb = cb;
    d->user = user;
    audio_play(SFX_POP);
}

void dialog_progress_open(const char* title, bool cancellable) {
    LightLock_Lock(&s_prog_lock);
    s_prog_open = true;
    s_prog_cancel = false;
    s_prog_request_close = false;
    s_prog_value = 0;
    s_prog_text[0] = 0;
    LightLock_Unlock(&s_prog_lock);
    Dialog* d = push(D_PROGRESS, title);
    if (d) d->destructive = cancellable;
}

void dialog_progress_set(float progress, const char* text) {
    LightLock_Lock(&s_prog_lock);
    s_prog_value = progress;
    if (text) str_copy(s_prog_text, text, sizeof(s_prog_text));
    LightLock_Unlock(&s_prog_lock);
}

bool dialog_progress_cancelled(void) {
    return s_prog_cancel;
}

void dialog_progress_close(void) {
    s_prog_request_close = true;
}

bool dialog_active(void) {
    return s_count > 0;
}

static void close_top(int result) {
    Dialog* d = &s_stack[s_count - 1];
    if (d->closing) return;
    d->closing = true;
    d->result = result;
    d->t = MIN(d->t, 1.0f);
}

static void finish_top(void) {
    Dialog d = s_stack[s_count - 1];
    if (d.wrapped_ready) wrap_free(&s_stack[s_count - 1].wrapped);
    s_count--;
    if (d.type == D_PROGRESS) s_prog_open = false;
    if (d.cb) d.cb(d.result, d.user);
}

// Layout helpers shared by update & draw.
static void card_rect(Dialog* d, float* x, float* y, float* w, float* h) {
    *w = 280;
    if (d->type == D_MENU) {
        *h = 36 + d->item_count * MENU_ROW + 42;
        *h = MIN(*h, 234);
    } else if (d->type == D_PROGRESS) {
        *h = 110;
    } else {
        float th = d->wrapped_ready ? d->wrapped.count * d->wrapped.line_h : 40;
        *h = CLAMP(56 + th + 50, 100, 228);
    }
    *x = (BOT_W - *w) * 0.5f;
    *y = (SCR_H - *h) * 0.5f;
}

void dialog_update(void) {
    if (!s_count) return;
    Dialog* d = &s_stack[s_count - 1];
    if (!d->wrapped_ready && (d->type == D_CONFIRM || d->type == D_MESSAGE)) {
        wrap_text(&d->wrapped, d->msg, 0.48f, 252);
        d->wrapped_ready = true;
    }
    if (d->closing) {
        d->t -= g_dt / 0.14f;
        if (d->t <= 0) finish_top();
        input_consume();
        return;
    }
    d->t = MIN(1.0f, d->t + g_dt / 0.22f);

    float x, y, w, h;
    card_rect(d, &x, &y, &w, &h);
    float by = y + h - 40;

    if (d->type == D_PROGRESS) {
        if (s_prog_request_close) {
            s_prog_request_close = false;
            close_top(0);
        } else if (d->destructive && ((g_in.down & KEY_B) || tap_inside(x + w / 2 - 60, by + 4, 120, 30))) {
            s_prog_cancel = true;
            audio_play(SFX_BACK);
        }
        input_consume();
        return;
    }

    if ((d->type == D_MESSAGE || d->type == D_CONFIRM) && d->wrapped_ready) {
        // long messages scroll by line (D-pad or swipe)
        int visible = (int)((by - 14 - (y + 46)) / d->wrapped.line_h);
        int max_first = MAX(0, d->wrapped.count - visible);
        if ((g_in.repeat & KEY_DOWN) && d->first < max_first) d->first++;
        if ((g_in.repeat & KEY_UP) && d->first > 0) d->first--;
        if (g_in.touching && g_in.dragging && touch_started_inside(x, y + 40, w, by - y - 50)) {
            d->drag += g_in.dy;
            while (d->drag <= -d->wrapped.line_h && d->first < max_first) {
                d->first++;
                d->drag += d->wrapped.line_h;
            }
            while (d->drag >= d->wrapped.line_h && d->first > 0) {
                d->first--;
                d->drag -= d->wrapped.line_h;
            }
        } else {
            d->drag = 0;
        }
    }

    if (d->type == D_MESSAGE) {
        if ((g_in.down & (KEY_A | KEY_B)) || tap_inside(x + 20, by, w - 40, 32)) {
            audio_play(SFX_CLICK);
            close_top(1);
        }
    } else if (d->type == D_CONFIRM) {
        if (g_in.repeat & (KEY_LEFT | KEY_RIGHT)) {
            d->sel ^= 1;
            audio_play(SFX_MOVE);
        }
        float bw = (w - 36) / 2;
        if (tap_inside(x + 12, by, bw, 32)) {
            audio_play(SFX_BACK);
            close_top(0);
        } else if (tap_inside(x + 24 + bw, by, bw, 32)) {
            audio_play(SFX_SELECT);
            close_top(1);
        } else if (g_in.down & KEY_A) {
            audio_play(d->sel ? SFX_SELECT : SFX_BACK);
            close_top(d->sel);
        } else if (g_in.down & KEY_B) {
            audio_play(SFX_BACK);
            close_top(0);
        }
    } else if (d->type == D_MENU) {
        int visible = (int)((h - 78) / MENU_ROW);
        if (g_in.repeat & KEY_DOWN) {
            d->sel = (d->sel + 1) % d->item_count;
            audio_play(SFX_MOVE);
        } else if (g_in.repeat & KEY_UP) {
            d->sel = (d->sel + d->item_count - 1) % d->item_count;
            audio_play(SFX_MOVE);
        }
        if (g_in.repeat & (KEY_UP | KEY_DOWN)) {
            if (d->sel < d->first) d->first = d->sel;
            if (d->sel >= d->first + visible) d->first = d->sel - visible + 1;
        }
        // swipe to scroll long menus
        if (g_in.touching && g_in.dragging && touch_started_inside(x, y + 34, w, visible * MENU_ROW)) {
            d->drag += g_in.dy;
            while (d->drag <= -MENU_ROW && d->first + visible < d->item_count) {
                d->first++;
                d->drag += MENU_ROW;
            }
            while (d->drag >= MENU_ROW && d->first > 0) {
                d->first--;
                d->drag -= MENU_ROW;
            }
        } else {
            d->drag = 0;
        }
        int first = d->first;
        for (int i = 0; i < visible && first + i < d->item_count; i++) {
            if (tap_inside(x + 8, y + 34 + i * MENU_ROW, w - 16, MENU_ROW - 2)) {
                d->sel = first + i;
                audio_play(SFX_SELECT);
                close_top(d->sel);
                break;
            }
        }
        if (!d->closing) {
            if (g_in.down & KEY_A) {
                audio_play(SFX_SELECT);
                close_top(d->sel);
            } else if ((g_in.down & KEY_B) || tap_inside(x + 8, by + 4, w - 16, 30)) {
                audio_play(SFX_BACK);
                close_top(-1);
            } else if (g_in.tap && !(g_in.x >= x && g_in.x < x + w && g_in.y >= y && g_in.y < y + h)) {
                audio_play(SFX_BACK);
                close_top(-1);
            }
        }
    }
    input_consume();
}

static void button(float x, float y, float w, float h, const char* label, u32 bg, u32 fg, bool focused) {
    float s = press_inside(x, y, w, h) ? 0.95f : 1.0f;
    float cx = x + w / 2, cy = y + h / 2;
    w *= s;
    h *= s;
    if (focused) draw_rrect(cx - w / 2 - 3, cy - h / 2 - 3, w + 6, h + 6, h / 2 + 3, color_alpha(g_theme.accent, 0.35f));
    draw_rrect(cx - w / 2, cy - h / 2, w, h, h / 2, bg);
    draw_text(label, cx, cy - 8, 0.52f, fg, ALIGN_CENTER);
}

void dialog_draw_bottom(void) {
    for (int i = 0; i < s_count; i++) {
        Dialog* d = &s_stack[i];
        float a = d->closing ? ease_out_cubic(d->t) : ease_out_cubic(d->t * 1.3f);
        float sc = d->closing ? 0.9f + 0.1f * d->t : 0.85f + 0.15f * ease_out_back(d->t);
        if (i == s_count - 1 || i == 0) draw_rect(0, 0, BOT_W, SCR_H, C2D_Color32(20, 12, 4, (u8)(110 * a)));
        float x, y, w, h;
        card_rect(d, &x, &y, &w, &h);
        C2D_ViewReset();
        C2D_ViewTranslate(x + w / 2, y + h / 2);
        C2D_ViewScale(sc, sc);
        C2D_ViewTranslate(-(x + w / 2), -(y + h / 2));
        draw_shadow(x, y, w, h, 16, 2.0f * a);
        draw_rrect(x, y, w, h, 16, color_alpha(g_theme.card, a));
        u32 text = color_alpha(g_theme.text, a), dim = color_alpha(g_theme.text_dim, a);
        if (d->type != D_MENU) {
            int icon = d->is_error ? sprites_shield_idx : (d->type == D_PROGRESS ? sprites_download_idx : sprites_info_idx);
            u32 ic = d->is_error || d->destructive ? g_theme.bad : g_theme.accent;
            if (d->type == D_PROGRESS) ic = g_theme.accent;
            draw_circle(x + 26, y + 24, 13, color_alpha(ic, a));
            draw_sprite_c(icon, x + 26, y + 24, 16, color_alpha(C2D_Color32(255, 255, 255, 255), a));
            draw_text_clip(d->title, x + 46, y + 14, 0.6f, text, w - 56, ALIGN_LEFT);
        } else {
            draw_text_clip(d->title, x + w / 2, y + 10, 0.58f, text, w - 24, ALIGN_CENTER);
        }
        float by = y + h - 40;
        if (d->type == D_CONFIRM || d->type == D_MESSAGE) {
            if (d->wrapped_ready) {
                float top = y + 46, bottom = by - 14;
                int visible = (int)((bottom - top) / d->wrapped.line_h);
                for (int k = 0; k < visible && d->first + k < d->wrapped.count; k++)
                    draw_text(d->wrapped.lines[d->first + k], x + 14, top + k * d->wrapped.line_h, d->wrapped.size, dim, ALIGN_LEFT);
                if (d->first > 0) draw_sprite_c(sprites_up_idx, x + w - 16, top + 4, 10, color_alpha(g_theme.accent, a));
                if (d->first + visible < d->wrapped.count) draw_sprite_c(sprites_down_idx, x + w - 16, bottom - 4, 10, color_alpha(g_theme.accent, a));
            }
            if (d->type == D_MESSAGE) {
                button(x + 20, by, w - 40, 30, "OK", color_alpha(g_theme.accent, a), color_alpha(g_theme.text_on_accent, a), true);
            } else {
                float bw = (w - 36) / 2;
                button(x + 12, by, bw, 30, "Cancel", color_alpha(g_theme.bg_stripe, a), text, d->sel == 0);
                u32 yc = d->destructive ? g_theme.bad : g_theme.accent;
                button(x + 24 + bw, by, bw, 30, d->yes, color_alpha(yc, a), color_alpha(g_theme.text_on_accent, a), d->sel == 1);
            }
        } else if (d->type == D_MENU) {
            int visible = (int)((h - 78) / MENU_ROW);
            int first = d->first;
            for (int k = 0; k < visible && first + k < d->item_count; k++) {
                int idx = first + k;
                float iy = y + 34 + k * MENU_ROW;
                bool sel = idx == d->sel;
                if (sel) draw_rrect(x + 8, iy, w - 16, MENU_ROW - 2, 10, color_alpha(g_theme.accent_light, a * 0.6f));
                u32 c = d->items[idx].destructive ? g_theme.bad : g_theme.text;
                if (d->items[idx].icon >= 0) draw_sprite_c(d->items[idx].icon, x + 26, iy + (MENU_ROW - 2) / 2, 15, color_alpha(d->items[idx].destructive ? g_theme.bad : g_theme.accent, a));
                draw_text_clip(d->items[idx].label, x + 42, iy + 4, 0.48f, color_alpha(c, a), w - 60, ALIGN_LEFT);
            }
            if (first > 0) draw_sprite_c(sprites_up_idx, x + w - 18, y + 22, 12, color_alpha(g_theme.accent, a));
            if (first + visible < d->item_count) draw_sprite_c(sprites_down_idx, x + w - 18, by - 6, 12, color_alpha(g_theme.accent, a));
            button(x + 8, by + 4, w - 16, 30, "Cancel", color_alpha(g_theme.bg_stripe, a), text, false);
        } else if (d->type == D_PROGRESS) {
            float p;
            char txt[128];
            LightLock_Lock(&s_prog_lock);
            p = s_prog_value;
            str_copy(txt, s_prog_text, sizeof(txt));
            LightLock_Unlock(&s_prog_lock);
            draw_text_clip(txt, x + 14, y + 44, 0.45f, dim, w - 28, ALIGN_LEFT);
            if (p >= 0) draw_progress(x + 14, y + 66, w - 28, 10, p, color_alpha(g_theme.bg_stripe, a), color_alpha(g_theme.accent, a));
            else draw_spinner_ticking(x + w / 2, y + 72, 10, g_theme.accent);
            if (d->destructive) button(x + w / 2 - 60, by + 4, 120, 28, s_prog_cancel ? "Cancelling" : "Cancel", color_alpha(g_theme.bg_stripe, a), text, false);
        }
        C2D_ViewReset();
    }
}

void dialog_draw_top(void) {
    if (!s_count) return;
    Dialog* d = &s_stack[s_count - 1];
    float a = d->closing ? d->t : MIN(1.0f, d->t * 1.5f);
    draw_rect(0, 0, TOP_W, SCR_H, C2D_Color32(20, 12, 4, (u8)(70 * a)));
}
