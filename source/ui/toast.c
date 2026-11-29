#include "ui/toast.h"
#include "ui/gfx.h"
#include "ui/anim.h"
#include "theme/theme.h"
#include "audio/audio.h"

#define MAX_TOASTS 6

typedef struct {
    char text[128];
    int icon;
} ToastMsg;

static LightLock s_lock;
static ToastMsg s_queue[MAX_TOASTS];
static int s_count;
static ToastMsg s_cur;
static float s_t = -1.0f;

void toast_init(void) {
    LightLock_Init(&s_lock);
}

void toast(int icon, const char* fmt, ...) {
    LightLock_Lock(&s_lock);
    if (s_count < MAX_TOASTS) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(s_queue[s_count].text, sizeof(s_queue[0].text), fmt, ap);
        va_end(ap);
        s_queue[s_count].icon = icon;
        s_count++;
    }
    LightLock_Unlock(&s_lock);
}

void toast_draw(void) {
    if (s_t < 0) {
        LightLock_Lock(&s_lock);
        if (s_count) {
            s_cur = s_queue[0];
            memmove(s_queue, s_queue + 1, (s_count - 1) * sizeof(ToastMsg));
            s_count--;
            s_t = 0;
        }
        LightLock_Unlock(&s_lock);
        if (s_t < 0) return;
        audio_play(SFX_TOAST);
    }
    s_t += g_dt;
    const float dur = 2.4f;
    if (s_t > dur) {
        s_t = -1.0f;
        return;
    }
    float in = ease_out_back(s_t / 0.3f);
    float out = s_t > dur - 0.25f ? (dur - s_t) / 0.25f : 1.0f;
    float w = MIN(300.0f, text_width(s_cur.text, 0.5f) + 44);
    float x = (BOT_W - w) * 0.5f;
    float y = -40 + 76 * in * out;
    if (y < -36) return;
    draw_shadow(x, y, w, 30, 15, 1.0f);
    draw_rrect(x, y, w, 30, 15, color_alpha(C2D_Color32(50, 46, 42, 255), 0.94f));
    draw_sprite_c(s_cur.icon, x + 17, y + 15, 18, g_theme.accent_light);
    draw_text_clip(s_cur.text, x + 32, y + 7, 0.5f, C2D_Color32(255, 255, 255, 255), w - 40, ALIGN_LEFT);
}
