#include "ui/screen.h"
#include "ui/gfx.h"
#include "ui/anim.h"
#include "theme/theme.h"

#define MAX_SCREENS 16

static Screen* s_stack[MAX_SCREENS];
static int s_count;
static Screen* s_leaving;   // screen sliding out after a pop
static float s_t = 1.0f;    // transition progress
static bool s_pushing;
static int s_header_action;
static void (*s_nav)(int action);

void screen_post_header_action(int action) {
    if (s_t >= 1.0f) s_header_action = action;
}

void screen_set_nav_handler(void (*fn)(int action)) {
    s_nav = fn;
}

Screen* screen_new(const char* title, size_t data_size) {
    Screen* s = calloc(1, sizeof(Screen));
    if (!s) return NULL;
    s->title = title;
    if (data_size) {
        s->data = calloc(1, data_size);
        if (!s->data) {
            free(s);
            return NULL;
        }
    }
    return s;
}

static void destroy(Screen* s) {
    if (!s) return;
    if (s->destroy) s->destroy(s);
    free(s->data);
    free(s);
}

void screen_push(Screen* s) {
    if (!s) return;
    if (s_count >= MAX_SCREENS) {
        destroy(s);
        return;
    }
    if (s_leaving) {
        destroy(s_leaving);
        s_leaving = NULL;
    }
    s_stack[s_count++] = s;
    s_t = s_count > 1 ? 0.0f : 1.0f;
    s_pushing = true;
}

void screen_pop(void) {
    if (s_count <= 1) return;
    if (s_leaving) destroy(s_leaving);
    s_leaving = s_stack[--s_count];
    s_t = 0.0f;
    s_pushing = false;
    Screen* top = s_stack[s_count - 1];
    if (top->resume) top->resume(top);
}

bool screen_return_to(const char* title) {
    int i = s_count - 1;
    while (i >= 0 && !(s_stack[i]->title && !strcmp(s_stack[i]->title, title))) i--;
    if (i < 0) return false;
    if (i == s_count - 1) return true;  // already there
    // drop the screens in between, then animate the last pop
    while (s_count - 1 > i + 1) {
        Screen* mid = s_stack[s_count - 2];
        s_stack[s_count - 2] = s_stack[s_count - 1];
        s_count--;
        destroy(mid);
    }
    screen_pop();
    return true;
}

void screen_pop_to_root(void) {
    while (s_count > 2) destroy(s_stack[--s_count]);
    screen_pop();
}

Screen* screen_top(void) {
    return s_count ? s_stack[s_count - 1] : NULL;
}

int screen_depth(void) {
    return s_count;
}

bool screen_transitioning(void) {
    return s_t < 1.0f;
}

void screens_update(void) {
    if (s_t < 1.0f) {
        s_t = MIN(1.0f, s_t + g_dt / 0.28f);
        if (s_t >= 1.0f && s_leaving) {
            destroy(s_leaving);
            s_leaving = NULL;
        }
    }
    Screen* top = screen_top();
    if (s_header_action) {
        int a = s_header_action;
        s_header_action = 0;
        if (!(top && top->header && top->header(top, a)) && s_nav) s_nav(a);
        return;
    }
    if (top && top->update) top->update(top);
}

static Screen* below(void) {
    return s_count >= 2 ? s_stack[s_count - 2] : NULL;
}

void screens_draw_top(void) {
    Screen* top = screen_top();
    if (top && top->draw_top) top->draw_top(top);
    if (s_t < 1.0f) {
        float a = 1.0f - ease_out_cubic(s_t);
        draw_rect(0, 0, TOP_W, SCR_H, color_alpha(g_theme.bg_top, a * 0.85f));
    }
}

void screens_draw_bottom(void) {
    Screen* top = screen_top();
    if (s_t >= 1.0f || !top) {
        if (top && top->draw_bottom) top->draw_bottom(top);
        return;
    }
    float e = ease_out_cubic(s_t);
    Screen* back = s_pushing ? below() : top;
    Screen* front = s_pushing ? top : s_leaving;
    float back_x = s_pushing ? -80.0f * e : -80.0f * (1.0f - e);
    float front_x = s_pushing ? BOT_W * (1.0f - e) : BOT_W * e;
    if (back && back->draw_bottom) {
        C2D_ViewTranslate(back_x, 0);
        back->draw_bottom(back);
        C2D_ViewReset();
        float dim = s_pushing ? e : 1.0f - e;
        draw_rect(0, 0, BOT_W, SCR_H, C2D_Color32(0, 0, 0, (u8)(70 * dim)));
    }
    if (front && front->draw_bottom) {
        draw_rect(front_x - 6, 0, 6, SCR_H, C2D_Color32(0, 0, 0, 30));
        C2D_ViewTranslate(front_x, 0);
        draw_rect(0, 0, BOT_W, SCR_H, g_theme.bg_bottom);
        front->draw_bottom(front);
        C2D_ViewReset();
    }
}

void screens_destroy_all(void) {
    if (s_leaving) destroy(s_leaving);
    s_leaving = NULL;
    while (s_count) destroy(s_stack[--s_count]);
}
