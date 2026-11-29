#include "screens/screens.h"
#include "audio/audio.h"
#include "net/dlqueue.h"
#include "store/store.h"
#include "ui/blockfill.h"
#include "theme/theme.h"
#include "ui/dialog.h"
#include "ui/gfx.h"
#include "ui/input.h"
#include "ui/widgets.h"
#include "util/errors.h"
#include "util/util.h"

#define MAXI 48
#define ROW 62.0f
#define TOP (HEADER_H + 4.0f)
#define FOOT 26.0f

typedef struct {
    DlItem items[MAXI];
    int count;
    int sel;
    Scroller sc;
    float anim[MAXI];
} Downloads;

static const char* state_text(const DlItem* it) {
    switch (it->state) {
        case DLS_QUEUED: return "Waiting";
        case DLS_PAUSED: return "Paused";
        case DLS_DONE: return "Complete";
        case DLS_FAILED: return "Failed";
        case DLS_CANCELLED: return "Cancelled";
        default: return it->status;
    }
}

static void cancel_cb(int choice, void* user) {
    if (choice == 1) dlq_cancel((u32)(uintptr_t)user);
}

static void toggle(DlItem* it) {
    if (it->state == DLS_RUNNING || it->state == DLS_QUEUED) dlq_pause(it->id, true);
    else if (it->state == DLS_PAUSED) dlq_pause(it->id, false);
    else if (it->state == DLS_FAILED || it->state == DLS_CANCELLED) dlq_retry(it->id);
    audio_play(SFX_CLICK);
}

static void ask_cancel(DlItem* it) {
    if (it->state == DLS_DONE || it->state == DLS_FAILED || it->state == DLS_CANCELLED) return;
    char msg[160];
    snprintf(msg, sizeof(msg), "Cancel \"%s\"? Partial installs are rolled back safely.", it->title);
    dialog_confirm("Cancel download", msg, "Cancel it", true, cancel_cb, (void*)(uintptr_t)it->id);
}

static void update(Screen* s) {
    Downloads* d = s->data;
    d->count = dlq_snapshot(d->items, MAXI);
    if (d->sel >= d->count) d->sel = MAX(0, d->count - 1);
    float view = SCR_H - TOP - FOOT;
    scroller_set_max(&d->sc, d->count * ROW + 6, view);
    scroller_update(&d->sc, 0, TOP, BOT_W, view, false);
    if (!d->count) return;
    int old = d->sel;
    if (g_in.repeat & KEY_DOWN) d->sel = MIN(d->count - 1, d->sel + 1);
    if (g_in.repeat & KEY_UP) d->sel = MAX(0, d->sel - 1);
    if (old != d->sel) {
        audio_play(SFX_MOVE);
        scroller_ensure_visible(&d->sc, d->sel * ROW, (d->sel + 1) * ROW + 6, view);
    }
    DlItem* it = &d->items[d->sel];
    if (g_in.down & KEY_A) toggle(it);
    if (g_in.down & KEY_R) ask_cancel(it);
    if (g_in.down & KEY_L) {
        dlq_clear_finished();
        audio_play(SFX_CLICK);
    }
    if (g_in.down & KEY_SELECT && (it->state == DLS_FAILED)) {
        char msg[300];
        snprintf(msg, sizeof(msg), "%s\n\n%s", it->title, it->error);
        dialog_error(msg, it->result);
    }
    for (int i = 0; i < d->count; i++) {
        float y = TOP + 4 + i * ROW - d->sc.pos;
        if (y > SCR_H - FOOT || y + ROW < TOP) continue;
        DlItem* x = &d->items[i];
        if (tap_inside(BOT_W - 76, y + 8, 30, 30)) {
            d->sel = i;
            toggle(x);
        } else if (tap_inside(BOT_W - 42, y + 8, 30, 30)) {
            d->sel = i;
            ask_cancel(x);
        } else if (tap_inside(8, y, BOT_W - 90, ROW - 4)) {
            d->sel = i;
            if (x->state == DLS_FAILED) {
                char msg[300];
                snprintf(msg, sizeof(msg), "%s\n\n%s", x->title, x->error);
                dialog_error(msg, x->result);
            }
        }
    }
    if (tap_inside(8, SCR_H - FOOT + 3, 120, 20)) {
        dlq_clear_finished();
        audio_play(SFX_CLICK);
    }
}

static void draw_bottom(Screen* s) {
    Downloads* d = s->data;
    bg_bottom_draw();
    gfx_scissor(0, TOP, BOT_W, SCR_H - TOP - FOOT, false);
    if (!d->count) {
        draw_sprite_c(sprites_download_idx, BOT_W / 2, 110, 44, color_alpha(g_theme.text_dim, 0.5f));
        draw_text("No downloads yet", BOT_W / 2, 138, 0.52f, g_theme.text_dim, ALIGN_CENTER);
        draw_text("Installs keep running while you browse.", BOT_W / 2, 158, 0.42f, g_theme.text_dim, ALIGN_CENTER);
    }
    for (int i = 0; i < d->count; i++) {
        float y = TOP + 4 + i * ROW - d->sc.pos;
        if (y > SCR_H || y + ROW < TOP) continue;
        DlItem* it = &d->items[i];
        float target = it->total_bytes ? (float)it->done_bytes / it->total_bytes : (it->state == DLS_DONE ? 1.0f : 0.0f);
        if (it->kind == DLK_SCRIPT && it->steps > 1 && it->state == DLS_RUNNING)
            target = ((it->step - 1) + (it->total_bytes ? (float)it->done_bytes / it->total_bytes : 0)) / it->steps;
        d->anim[i] += (target - d->anim[i]) * MIN(1.0f, g_dt * 8);
        bool sel = i == d->sel;
        if (sel) draw_rrect(5, y - 3, BOT_W - 10, ROW, 14, color_alpha(g_theme.accent, 0.5f));
        draw_shadow(8, y, BOT_W - 16, ROW - 6, 12, 0.6f);
        draw_rrect(8, y, BOT_W - 16, ROW - 6, 12, g_theme.card);
        int icon = it->kind == DLK_SELF_UPDATE ? sprites_update_idx : it->kind == DLK_FILE_INSTALL ? sprites_cia_idx : sprites_download_idx;
        u32 ic = it->state == DLS_FAILED ? g_theme.bad : it->state == DLS_DONE ? g_theme.good : g_theme.accent;
        int entry = it->kind == DLK_SCRIPT && it->entry_key[0] ? store_find_key(it->entry_key) : -1;
        const C2D_Image* app = entry >= 0 ? store_icon(&g_catalog.entries[entry]) : NULL;
        BlockFill* bf = blockfill_get(it->id * 2654435761u);
        bool active = it->state == DLS_RUNNING || it->state == DLS_QUEUED || it->state == DLS_PAUSED;
        if (app && (active || blockfill_celebrating(bf) || it->state == DLS_DONE)) {
            blockfill_draw(bf, app, 13, y + 5, 32, d->anim[i], ic, i == d->sel);
            if (it->state == DLS_DONE && !blockfill_celebrating(bf)) {
                draw_circle(42, y + 6, 7, g_theme.good);
                draw_sprite_c(sprites_check_idx, 42, y + 6, 9, C2D_Color32(255, 255, 255, 255));
            }
        } else if (active && it->kind != DLK_SELF_UPDATE) {
            blockfill_draw(bf, NULL, 15, y + 7, 28, d->anim[i], g_theme.accent, i == d->sel);
        } else {
            draw_circle(28, y + 20, 13, ic);
            draw_sprite_c(it->state == DLS_DONE ? sprites_check_idx : icon, 28, y + 20, 15, C2D_Color32(255, 255, 255, 255));
        }
        draw_text_clip(it->title, 48, y + 5, 0.48f, g_theme.text, BOT_W - 136, ALIGN_LEFT);
        char line[160];
        if (it->state == DLS_RUNNING && it->speed > 0) {
            char done[24], total[24], eta[24] = "";
            format_size(done, sizeof(done), it->done_bytes);
            format_size(total, sizeof(total), it->total_bytes);
            if (it->total_bytes > it->done_bytes) format_eta(eta, sizeof(eta), (u64)((it->total_bytes - it->done_bytes) / MAX(1.0f, it->speed)));
            if (it->total_bytes) snprintf(line, sizeof(line), "%s / %s  %.0f KB/s  %s", done, total, it->speed / 1024.0f, eta);
            else snprintf(line, sizeof(line), "%s  %.0f KB/s", done, it->speed / 1024.0f);
        } else if (it->state == DLS_RUNNING && it->steps > 1) {
            snprintf(line, sizeof(line), "Step %d/%d: %s", it->step, it->steps, it->status);
        } else {
            str_copy(line, state_text(it), sizeof(line));
        }
        draw_text_clip(line, 48, y + 22, 0.38f, it->state == DLS_FAILED ? g_theme.bad : g_theme.text_dim, BOT_W - 136, ALIGN_LEFT);
        u32 bar = it->state == DLS_FAILED ? g_theme.bad : it->state == DLS_PAUSED ? g_theme.warn : g_theme.accent;
        draw_progress(48, y + 40, BOT_W - 136, 7, d->anim[i], g_theme.bg_stripe, bar);
        bool finished = it->state == DLS_DONE || it->state == DLS_FAILED || it->state == DLS_CANCELLED;
        if (!finished || it->state != DLS_DONE) {
            int t = it->state == DLS_PAUSED ? sprites_play_idx : (finished ? sprites_update_idx : sprites_pause_idx);
            float bx = BOT_W - 61;
            draw_circle(bx, y + 23, 14, press_inside(bx - 14, y + 9, 28, 28) ? g_theme.accent_light : g_theme.bg_stripe);
            draw_sprite_c(t, bx, y + 23, 14, g_theme.accent);
        }
        if (!finished) {
            float bx = BOT_W - 27;
            draw_circle(bx, y + 23, 14, press_inside(bx - 14, y + 9, 28, 28) ? g_theme.accent_light : g_theme.bg_stripe);
            draw_sprite_c(sprites_cross_idx, bx, y + 23, 12, g_theme.bad);
        }
    }
    gfx_scissor_off();
    draw_rect(0, SCR_H - FOOT, BOT_W, FOOT, g_theme.card);
    draw_rrect(8, SCR_H - FOOT + 3, 120, 20, 10, g_theme.bg_stripe);
    draw_text("L: Clear finished", 68, SCR_H - FOOT + 5, 0.4f, g_theme.text, ALIGN_CENTER);
    draw_text("A: Pause/Resume  R: Cancel", BOT_W - 8, SCR_H - FOOT + 6, 0.38f, g_theme.text_dim, ALIGN_RIGHT);
    header_bar("Downloads", true);
}

static void draw_top(Screen* s) {
    Downloads* d = s->data;
    int active = 0;
    float speed = 0;
    DlItem* cur = NULL;
    for (int i = 0; i < d->count; i++) {
        if (d->items[i].state == DLS_RUNNING) {
            cur = &d->items[i];
            speed += d->items[i].speed;
        }
        if (d->items[i].state == DLS_RUNNING || d->items[i].state == DLS_QUEUED || d->items[i].state == DLS_PAUSED) active++;
    }
    char sub[200];
    if (cur) {
        char done[24], total[24];
        format_size(done, sizeof(done), cur->done_bytes);
        format_size(total, sizeof(total), cur->total_bytes);
        snprintf(sub, sizeof(sub), "%s\n%s of %s at %.0f KB/s\n%d in queue", cur->title, done, total, speed / 1024.0f, active);
    } else {
        snprintf(sub, sizeof(sub), active ? "%d waiting" : "All done! Nothing in the queue.", active);
    }
    tool_top("Downloads", sub, sprites_download_idx);
    if (cur && cur->total_bytes) {
        float p = (float)cur->done_bytes / cur->total_bytes;
        draw_progress(140 + stereo(3), 160, 220, 10, p, C2D_Color32(255, 255, 255, 90), C2D_Color32(255, 255, 255, 255));
    }
}

Screen* downloads_screen_new(void) {
    Screen* s = screen_new("Downloads", sizeof(Downloads));
    if (!s) return NULL;
    s->update = update;
    s->draw_top = draw_top;
    s->draw_bottom = draw_bottom;
    return s;
}
