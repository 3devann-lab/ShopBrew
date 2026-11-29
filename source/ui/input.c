#include "ui/input.h"
#include "ui/gfx.h"

Input g_in;

#define TAP_SLOP 10.0f
#define REPEAT_DELAY 0.35f
#define REPEAT_RATE 0.08f

static float s_repeat_timer;
static u32 s_repeat_keys;

void input_update(void) {
    hidScanInput();
    g_in.down = hidKeysDown();
    g_in.held = hidKeysHeld();
    g_in.up = hidKeysUp();
    g_in.consumed = false;

    const u32 rep_mask = KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT | KEY_L | KEY_R;
    g_in.repeat = g_in.down & rep_mask;
    u32 held = g_in.held & rep_mask;
    if (held != s_repeat_keys || g_in.down) {
        s_repeat_keys = held;
        s_repeat_timer = REPEAT_DELAY;
    } else if (held) {
        s_repeat_timer -= g_dt;
        if (s_repeat_timer <= 0) {
            g_in.repeat |= held;
            s_repeat_timer = REPEAT_RATE;
        }
    }

    touchPosition tp;
    hidTouchRead(&tp);
    bool now = (g_in.held & KEY_TOUCH) != 0;
    g_in.touch_down = now && !g_in.touching;
    g_in.touch_up = !now && g_in.touching;
    g_in.tap = false;
    g_in.dx = g_in.dy = 0;

    if (g_in.touch_down) {
        g_in.x = g_in.sx = tp.px;
        g_in.y = g_in.sy = tp.py;
        g_in.vx = g_in.vy = 0;
        g_in.dragging = false;
        g_in.hold_time = 0;
    } else if (now) {
        g_in.dx = tp.px - g_in.x;
        g_in.dy = tp.py - g_in.y;
        g_in.x = tp.px;
        g_in.y = tp.py;
        g_in.hold_time += g_dt;
        float ivx = g_in.dx / g_dt, ivy = g_in.dy / g_dt;
        g_in.vx = g_in.vx * 0.6f + ivx * 0.4f;
        g_in.vy = g_in.vy * 0.6f + ivy * 0.4f;
        if (!g_in.dragging && (fabsf(g_in.x - g_in.sx) > TAP_SLOP || fabsf(g_in.y - g_in.sy) > TAP_SLOP)) {
            g_in.dragging = true;
        }
    } else if (g_in.touch_up) {
        if (!g_in.dragging) g_in.tap = true;
    }
    g_in.touching = now;
    if (g_in.touch_up && g_in.dragging) {
        // keep dragging true for this frame so scrollers see the release
    } else if (!now && !g_in.touch_up) {
        g_in.dragging = false;
    }
}

bool touch_inside(float x, float y, float w, float h) {
    return g_in.touching && g_in.x >= x && g_in.x < x + w && g_in.y >= y && g_in.y < y + h;
}

bool touch_started_inside(float x, float y, float w, float h) {
    return (g_in.touching || g_in.touch_up) && g_in.sx >= x && g_in.sx < x + w && g_in.sy >= y && g_in.sy < y + h;
}

bool tap_inside(float x, float y, float w, float h) {
    if (!g_in.tap || g_in.consumed) return false;
    if (g_in.x >= x && g_in.x < x + w && g_in.y >= y && g_in.y < y + h && g_in.sx >= x && g_in.sx < x + w &&
        g_in.sy >= y && g_in.sy < y + h) {
        g_in.tap = false;
        return true;
    }
    return false;
}

bool press_inside(float x, float y, float w, float h) {
    return g_in.touching && !g_in.dragging && touch_inside(x, y, w, h) && touch_started_inside(x, y, w, h);
}

void input_consume(void) {
    g_in.consumed = true;
    g_in.tap = false;
    g_in.down = 0;
    g_in.repeat = 0;
}
