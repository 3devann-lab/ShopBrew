#include "ui/scroll.h"
#include "ui/input.h"
#include "ui/gfx.h"

void scroller_set_max(Scroller* s, float content, float view) {
    s->max = MAX(0.0f, content - view);
}

void scroller_update(Scroller* s, float rx, float ry, float rw, float rh, bool horizontal) {
    float dt = g_dt;
    bool started = touch_started_inside(rx, ry, rw, rh);
    if (g_in.touching && started && g_in.dragging && !g_in.consumed) {
        float primary = horizontal ? fabsf(g_in.x - g_in.sx) : fabsf(g_in.y - g_in.sy);
        float other = horizontal ? fabsf(g_in.y - g_in.sy) : fabsf(g_in.x - g_in.sx);
        if (s->grabbed || primary >= other) {
            s->grabbed = true;
            s->has_target = false;
            float d = horizontal ? g_in.dx : g_in.dy;
            if (s->pos < 0 || s->pos > s->max) d *= 0.45f;
            s->pos -= d;
            s->vel = -(horizontal ? g_in.vx : g_in.vy);
            return;
        }
    }
    if (s->grabbed && !g_in.touching) s->grabbed = false;

    if (s->has_target) {
        float t = CLAMP(s->target, 0.0f, s->max);
        s->pos += (t - s->pos) * (1.0f - expf(-14.0f * dt));
        s->vel = 0;
        if (fabsf(t - s->pos) < 0.3f) {
            s->pos = t;
            s->has_target = false;
        }
        return;
    }

    s->pos += s->vel * dt;
    s->vel *= expf(-3.2f * dt);
    if (fabsf(s->vel) < 4.0f) s->vel = 0;
    if (s->pos < 0) {
        s->pos += (0 - s->pos) * (1.0f - expf(-16.0f * dt));
        s->vel *= 0.5f;
        if (s->pos > -0.3f) s->pos = 0;
    } else if (s->pos > s->max) {
        s->pos += (s->max - s->pos) * (1.0f - expf(-16.0f * dt));
        s->vel *= 0.5f;
        if (s->pos - s->max < 0.3f) s->pos = s->max;
    }
}

void scroller_ensure_visible(Scroller* s, float start, float end, float view) {
    float cur = s->has_target ? s->target : s->pos;
    float t = cur;
    if (start < cur) t = start;
    else if (end > cur + view) t = end - view;
    if (t != cur) {
        s->target = CLAMP(t, 0.0f, s->max);
        s->has_target = true;
    }
}

bool scroller_is_moving(const Scroller* s) {
    return s->grabbed || s->has_target || fabsf(s->vel) > 1.0f;
}
