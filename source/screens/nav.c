#include "screens/screens.h"
#include "theme/theme.h"
#include "ui/gfx.h"
#include "ui/widgets.h"

void nav_handle(int action) {
    switch (action) {
        case HDR_BACK:
            screen_pop();
            break;
        case HDR_SEARCH:
            if (!screen_return_to("Search")) screen_push(search_screen_new());
            break;
        case HDR_DOWNLOADS:
            if (!screen_return_to("Downloads")) screen_push(downloads_screen_new());
            break;
        case HDR_MANAGE:
            if (!screen_return_to("Manage")) screen_push(manage_screen_new());
            break;
        case HDR_SETTINGS:
            if (!screen_return_to("Settings")) screen_push(settings_screen_new());
            break;
    }
}

void tool_top(const char* title, const char* subtitle, int icon) {
    bg_top_draw();
    float d = 2.0f;
    float x = 30, y = 60, w = TOP_W - 60, h = 120;
    draw_shadow(x + stereo(d), y, w, h, 18, 1.4f);
    draw_rrect_grad(x + stereo(d), y, w, h, 18, color_lerp(g_theme.accent, C2D_Color32(255, 255, 255, 255), 0.2f), g_theme.accent);
    draw_rrect(x + 4 + stereo(d), y + 4, w - 8, h * 0.45f, 15, C2D_Color32(255, 255, 255, 38));
    float bob = sinf(g_time * 2.0f) * 3.0f;
    draw_circle(x + 60 + stereo(d + 2), y + h / 2 + bob, 36, C2D_Color32(255, 255, 255, 60));
    draw_sprite_c(icon, x + 60 + stereo(d + 3), y + h / 2 + bob, 40, C2D_Color32(255, 255, 255, 255));
    draw_text_clip(title, x + 110 + stereo(d + 1), y + 30, 0.75f, C2D_Color32(255, 255, 255, 255), w - 120, ALIGN_LEFT);
    if (subtitle) draw_text_wrap(subtitle, x + 110 + stereo(d + 1), y + 62, 0.45f, C2D_Color32(255, 248, 238, 255), w - 124, 3);
}
