#pragma once
#include "common.h"

typedef struct {
    u32 accent, accent_dark, accent_light;
    u32 bg_top, bg_top2;
    u32 bg_bottom, bg_stripe;
    u32 card, card_border;
    u32 header, header_text;
    u32 text, text_dim, text_on_accent;
    u32 good, warn, bad;
    u32 shadow;
    float radius;
    char bgm_path[256];       // music while browsing apps
    char bgm_menu_path[256];  // music in settings/tools ('' = same as bgm)
    char loading_path[256];   // music while the shop loads ('' = loading.wav loop)
    char sfx_dir[256];
} Theme;

typedef struct {
    const char* name;
    u32 color;
} AccentPreset;

extern Theme g_theme;
extern const AccentPreset g_accents[];
extern const int g_accent_count;

void theme_load(void);
void theme_apply_accent(int idx);
u32 color_lerp(u32 a, u32 b, float t);
u32 color_alpha(u32 c, float a);
u32 color_scale(u32 c, float k);
