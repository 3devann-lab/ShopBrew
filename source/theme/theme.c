#include "theme/theme.h"
#include "util/settings.h"
#include "util/util.h"
#include "cJSON.h"

Theme g_theme;

// C2D colours are ABGR in memory: build them with C2D_Color32(r,g,b,a).
#define RGB(h) ((u32)((((h) >> 16) & 0xFF) | ((((h) >> 8) & 0xFF) << 8) | (((h) & 0xFF) << 16) | 0xFF000000u))

const AccentPreset g_accents[] = {
    {"Shop Orange", RGB(0xF7811E)},
    {"Berry", RGB(0xE8457C)},
    {"Ocean", RGB(0x1E9BE8)},
    {"Leaf", RGB(0x3DB24B)},
    {"Grape", RGB(0x8E5BD9)},
    {"Cocoa", RGB(0x9A6A45)},
};
const int g_accent_count = ARRAY_LEN(g_accents);

static bool s_json_accent;

u32 color_lerp(u32 a, u32 b, float t) {
    t = CLAMP(t, 0.0f, 1.0f);
    u32 out = 0;
    for (int i = 0; i < 4; i++) {
        float ca = (a >> (i * 8)) & 0xFF, cb = (b >> (i * 8)) & 0xFF;
        out |= ((u32)(ca + (cb - ca) * t) & 0xFF) << (i * 8);
    }
    return out;
}

u32 color_alpha(u32 c, float a) {
    u32 al = (u32)(((c >> 24) & 0xFF) * CLAMP(a, 0.0f, 1.0f));
    return (c & 0x00FFFFFF) | (al << 24);
}

u32 color_scale(u32 c, float k) {
    u32 out = c & 0xFF000000;
    for (int i = 0; i < 3; i++) {
        float v = ((c >> (i * 8)) & 0xFF) * k;
        out |= ((u32)CLAMP(v, 0.0f, 255.0f)) << (i * 8);
    }
    return out;
}

static void set_accent(u32 c) {
    g_theme.accent = c;
    g_theme.accent_dark = color_scale(c, 0.82f);
    g_theme.accent_light = color_lerp(c, RGB(0xFFFFFF), 0.6f);
    g_theme.header = RGB(0xFFFFFF);
    g_theme.header_text = g_theme.accent_dark;
}

void theme_apply_accent(int idx) {
    if (s_json_accent) return;
    if (idx < 0 || idx >= g_accent_count) idx = 0;
    set_accent(g_accents[idx].color);
}

static bool parse_hex(const char* s, u32* out) {
    if (!s) return false;
    if (*s == '#') s++;
    size_t l = strlen(s);
    if (l != 6 && l != 8) return false;
    unsigned long v = strtoul(s, NULL, 16);
    u8 a = 0xFF;
    if (l == 8) {
        a = v & 0xFF;
        v >>= 8;
    }
    *out = C2D_Color32((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF, a);
    return true;
}

static void json_color(cJSON* root, const char* key, u32* dst) {
    cJSON* v = cJSON_GetObjectItemCaseSensitive(root, key);
    if (cJSON_IsString(v)) parse_hex(v->valuestring, dst);
}

static void find_music(const char* stem, char* out, size_t n) {
    static const char* dirs[] = {THEME_DIR, "romfs:/audio"};
    static const char* exts[] = {"ogg", "mp3"};
    out[0] = 0;
    char p[256];
    for (int d = 0; d < 2; d++)
        for (int e = 0; e < 2; e++) {
            snprintf(p, sizeof(p), "%s/%s.%s", dirs[d], stem, exts[e]);
            if (file_exists(p)) {
                str_copy(out, p, n);
                return;
            }
        }
}

void theme_load(void) {
    memset(&g_theme, 0, sizeof(g_theme));
    // bright white / light grey shop look with orange accents
    g_theme.bg_top = RGB(0xFFFFFF);
    g_theme.bg_top2 = RGB(0xE9E9EB);
    g_theme.bg_bottom = RGB(0xFAFAFA);
    g_theme.bg_stripe = RGB(0xEDEDEF);
    g_theme.card = RGB(0xFFFFFF);
    g_theme.card_border = RGB(0xDDDDE0);
    g_theme.text = RGB(0x333333);
    g_theme.text_dim = RGB(0x8C8C90);
    g_theme.text_on_accent = RGB(0xFFFFFF);
    g_theme.good = RGB(0x3DB24B);
    g_theme.warn = RGB(0xF2A900);
    g_theme.bad = RGB(0xE04848);
    g_theme.shadow = C2D_Color32(60, 40, 20, 255);
    g_theme.radius = 12.0f;
    s_json_accent = false;
    set_accent(g_accents[CLAMP(g_settings.accent, 0, g_accent_count - 1)].color);

    // music: SD theme folder first, then romfs (which may hold custom files packaged at build time)
    find_music("bgm", g_theme.bgm_path, sizeof(g_theme.bgm_path));
    find_music("bgm_menu", g_theme.bgm_menu_path, sizeof(g_theme.bgm_menu_path));
    find_music("loading", g_theme.loading_path, sizeof(g_theme.loading_path));
    if (!g_theme.bgm_path[0]) str_copy(g_theme.bgm_path, "romfs:/audio/bgm.ogg", sizeof(g_theme.bgm_path));
    str_copy(g_theme.sfx_dir, "romfs:/audio/sfx", sizeof(g_theme.sfx_dir));
    if (dir_exists(THEME_DIR "/sfx")) str_copy(g_theme.sfx_dir, THEME_DIR "/sfx", sizeof(g_theme.sfx_dir));

    char* txt = file_read_all(THEME_DIR "/theme.json", NULL);
    if (txt) {
        cJSON* root = cJSON_Parse(txt);
        free(txt);
        if (root) {
            u32 acc;
            cJSON* a = cJSON_GetObjectItemCaseSensitive(root, "accent");
            if (cJSON_IsString(a) && parse_hex(a->valuestring, &acc)) {
                set_accent(acc);
                s_json_accent = true;
            }
            json_color(root, "accent_dark", &g_theme.accent_dark);
            json_color(root, "accent_light", &g_theme.accent_light);
            json_color(root, "header", &g_theme.header);
            json_color(root, "header_text", &g_theme.header_text);
            json_color(root, "bg_top", &g_theme.bg_top);
            json_color(root, "bg_top2", &g_theme.bg_top2);
            json_color(root, "bg_bottom", &g_theme.bg_bottom);
            json_color(root, "bg_stripe", &g_theme.bg_stripe);
            json_color(root, "card", &g_theme.card);
            json_color(root, "card_border", &g_theme.card_border);
            json_color(root, "text", &g_theme.text);
            json_color(root, "text_dim", &g_theme.text_dim);
            json_color(root, "text_on_accent", &g_theme.text_on_accent);
            json_color(root, "good", &g_theme.good);
            json_color(root, "warn", &g_theme.warn);
            json_color(root, "bad", &g_theme.bad);
            cJSON* r = cJSON_GetObjectItemCaseSensitive(root, "radius");
            if (cJSON_IsNumber(r)) g_theme.radius = CLAMP((float)r->valuedouble, 0.0f, 24.0f);
            cJSON_Delete(root);
        }
    }
}
