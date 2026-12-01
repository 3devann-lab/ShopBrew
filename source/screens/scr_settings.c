#include "screens/screens.h"
#include "audio/audio.h"
#include "net/http.h"
#include "net/update.h"
#include "store/store.h"
#include "theme/theme.h"
#include "ui/dialog.h"
#include "ui/gfx.h"
#include "ui/input.h"
#include "ui/kbd.h"
#include "ui/toast.h"
#include "ui/widgets.h"
#include "util/jobs.h"
#include "util/settings.h"
#include "util/util.h"

enum {
    S_MUSIC,
    S_SFX,
    S_ACCENT,
    S_BAG,
    S_REPOS,
    S_ADVANCED,
    S_AUTOUPDATE,
    S_UPDATE_NOW,
    S_TLS,
    S_FOLDER3DSX,
    S_REFRESH,
    S_NETTEST,
    S_ABOUT,
    S_COUNT
};

typedef struct {
    ListView lv;
    char values[S_COUNT][48];
} Settings_;

static const char* s_names[S_COUNT] = {
    "Music volume", "Sound effects", "Theme colour", "3D bag animation", "Repositories", "Advanced mode",
    "Check for updates on start", "Check for updates now", "Verify TLS certificates", "Put .3dsx in own folder",
    "Refresh store", "Network test", "About & credits",
};
static const int s_icons[S_COUNT] = {
    sprites_music_idx, sprites_music_idx, sprites_themes_idx, sprites_bag_idx, sprites_url_idx, sprites_shield_idx,
    sprites_update_idx, sprites_update_idx, sprites_lock_idx, sprites_folder_idx, sprites_update_idx, sprites_network_idx,
    sprites_info_idx,
};

static void row(ListView* lv, int i, ListRow* r) {
    Settings_* s = lv->user;
    char* v = s->values[i];
    switch (i) {
        case S_MUSIC: snprintf(v, 48, "%d%%", g_settings.music_volume); break;
        case S_SFX: snprintf(v, 48, "%d%%", g_settings.sfx_volume); break;
        case S_ACCENT: str_copy(v, g_accents[CLAMP(g_settings.accent, 0, g_accent_count - 1)].name, 48); break;
        case S_BAG: str_copy(v, g_settings.bag_anim ? "On" : "Off", 48); break;
        case S_REPOS: snprintf(v, 48, "%d", g_settings.repo_count); break;
        case S_ADVANCED: str_copy(v, g_settings.advanced ? "On" : "Off", 48); break;
        case S_AUTOUPDATE: str_copy(v, g_settings.check_updates ? "On" : "Off", 48); break;
        case S_TLS: str_copy(v, g_settings.verify_tls ? "On" : "Off", 48); break;
        case S_FOLDER3DSX: str_copy(v, g_settings.folder_3dsx ? "On" : "Off", 48); break;
        case S_UPDATE_NOW: str_copy(v, update_checking() ? "Checking..." : APP_VERSION, 48); break;
        default: v[0] = 0;
    }
    r->title = s_names[i];
    r->right = v;
    r->icon = s_icons[i];
    if (i == S_ADVANCED && g_settings.advanced) r->icon_bg = g_theme.bad;
    if (i == S_ACCENT) r->icon_bg = g_theme.accent;
}

static void advanced_cb(int choice, void* u) {
    if (choice != 1) return;
    g_settings.advanced = true;
    settings_save();
    toast(sprites_shield_idx, "Advanced mode on: be careful!");
}

static void about(void) {
    dialog_message("About ShopBrew " APP_VERSION,
                   "A homebrew app store and title manager for the Nintendo 3DS.\n\n"
                   "Title manager features are based on FBI by Steveice10 (MIT). Store format: UniStore by Universal-Team; "
                   "default catalogue: Universal-DB.\n\n"
                   "Built with devkitARM, libctru, citro2d/citro3d, libcurl, mbedTLS, libarchive, cJSON, quirc, "
                   "stb_image and stb_vorbis. HOME Menu banner converted with pycgfx and packaged with bannertool/makerom.\n\n"
                   "All art, music and sounds are original and generated from code in this repository.");
}

typedef struct {
    char text[900];
} NetTest;

static void nettest_work(void* arg) {
    NetTest* t = arg;
    http_diagnose(t->text, sizeof(t->text));
}

static void nettest_done(void* arg) {
    NetTest* t = arg;
    dialog_progress_close();
    dialog_message("Network test", t->text);
    free(t);
}

static void nettest(void) {
    NetTest* t = calloc(1, sizeof(NetTest));
    if (!t) return;
    dialog_progress_open("Testing network", false);
    dialog_progress_set(-1.0f, "Checking Wi-Fi, DNS and HTTPS...");
    jobs_submit(nettest_work, nettest_done, t);
}

static void adjust(int i, int dir) {
    switch (i) {
        case S_MUSIC:
            g_settings.music_volume = CLAMP(g_settings.music_volume + dir * 10, 0, 100);
            audio_set_volumes(g_settings.music_volume, g_settings.sfx_volume);
            break;
        case S_SFX:
            g_settings.sfx_volume = CLAMP(g_settings.sfx_volume + dir * 10, 0, 100);
            audio_set_volumes(g_settings.music_volume, g_settings.sfx_volume);
            audio_play(SFX_CLICK);
            break;
        case S_ACCENT:
            g_settings.accent = (g_settings.accent + dir + g_accent_count) % g_accent_count;
            theme_apply_accent(g_settings.accent);
            break;
        default:
            return;
    }
    settings_save();
}

static void activate(int i) {
    switch (i) {
        case S_MUSIC:
        case S_SFX:
        case S_ACCENT:
            adjust(i, 1);
            return;
        case S_BAG: g_settings.bag_anim = !g_settings.bag_anim; break;
        case S_REPOS: {
            extern Screen* repos_screen_new(void);
            screen_push(repos_screen_new());
            return;
        }
        case S_ADVANCED:
            if (!g_settings.advanced) {
                dialog_confirm("Enable Advanced mode?",
                               "Advanced mode allows writing to CTR/TWL NAND and shows system titles. Deleting or changing system "
                               "files can make your console unbootable. Only continue if you know what you're doing.",
                               "Enable", true, advanced_cb, NULL);
                return;
            }
            g_settings.advanced = false;
            break;
        case S_AUTOUPDATE: g_settings.check_updates = !g_settings.check_updates; break;
        case S_UPDATE_NOW: update_check(true); return;
        case S_TLS: g_settings.verify_tls = !g_settings.verify_tls; break;
        case S_FOLDER3DSX: g_settings.folder_3dsx = !g_settings.folder_3dsx; break;
        case S_REFRESH:
            store_refresh();
            toast(sprites_update_idx, "Refreshing store...");
            return;
        case S_NETTEST: nettest(); return;
        case S_ABOUT: about(); return;
    }
    settings_save();
}

static void update(Screen* sc) {
    Settings_* s = sc->data;
    int a = listview_update(&s->lv);
    if (a >= 0) activate(a);
    if (g_in.repeat & KEY_RIGHT) adjust(s->lv.sel, 1);
    if (g_in.repeat & KEY_LEFT) adjust(s->lv.sel, -1);
}

static void draw_top(Screen* sc) {
    tool_top("Settings", "Sound, colours, repositories and more.\nLeft/Right adjust values, A toggles.", sprites_settings_idx);
    draw_text("ShopBrew " APP_VERSION, TOP_W / 2, 214, 0.42f, g_theme.text_dim, ALIGN_CENTER);
}

static void draw_bottom(Screen* sc) {
    Settings_* s = sc->data;
    bg_bottom_draw();
    listview_draw(&s->lv);
    header_bar("Settings", true);
}

static void destroy(Screen* sc) {
    Settings_* s = sc->data;
    listview_free(&s->lv);
}

Screen* settings_screen_new(void) {
    Screen* sc = screen_new("Settings", sizeof(Settings_));
    if (!sc) return NULL;
    Settings_* s = sc->data;
    listview_init(&s->lv, HEADER_H + 2, SCR_H - HEADER_H - 2, 38, row, s);
    listview_set_count(&s->lv, S_COUNT);
    s->lv.page_keys = false;  // Left/Right change values here
    sc->update = update;
    sc->draw_top = draw_top;
    sc->draw_bottom = draw_bottom;
    sc->destroy = destroy;
    return sc;
}

// ---------------------------------------------------------------- repositories

typedef struct {
    ListView lv;
    bool dirty;
} Repos;

static void repo_row(ListView* lv, int i, ListRow* r) {
    r->title = path_filename(g_settings.repos[i]);
    r->subtitle = g_settings.repos[i];
    r->icon = sprites_url_idx;
    for (int s = 0; s < g_catalog.source_count; s++)
        if (!strcmp(g_catalog.sources[s].url, g_settings.repos[i])) {
            r->title = g_catalog.sources[s].title;
            break;
        }
}

static Repos* s_repo_ctx;

static void repo_menu_cb(int choice, void* u) {
    Repos* r = u;
    if (s_repo_ctx != r) return;
    int i = r->lv.sel;
    switch (choice) {
        case 0:
            settings_move_repo(i, -1);
            r->lv.sel = MAX(0, i - 1);
            break;
        case 1:
            settings_move_repo(i, 1);
            r->lv.sel = MIN(g_settings.repo_count - 1, i + 1);
            break;
        case 2:
            settings_remove_repo(i);
            break;
        default:
            return;
    }
    listview_set_count(&r->lv, g_settings.repo_count);
    settings_save();
    r->dirty = true;
}

static void add_repo(Repos* r) {
    char url[REPO_URL_MAX];
    if (!kbd_input("UniStore URL (https://...unistore)", "https://", url, sizeof(url), false)) return;
    str_trim(url);
    if (!str_starts_with(url, "http")) {
        dialog_message("Invalid URL", "Repository URLs must start with http:// or https://");
        return;
    }
    if (settings_add_repo(url)) {
        listview_set_count(&r->lv, g_settings.repo_count);
        settings_save();
        r->dirty = true;
        toast(sprites_plus_idx, "Repository added");
    } else {
        dialog_message("Not added", "That repository is already in the list, or the list is full.");
    }
}

static void reset_cb(int choice, void* u) {
    Repos* r = u;
    if (choice != 1 || s_repo_ctx != r) return;
    settings_reset_repos();
    listview_set_count(&r->lv, g_settings.repo_count);
    settings_save();
    r->dirty = true;
}

static void repos_update(Screen* sc) {
    Repos* r = sc->data;
    s_repo_ctx = r;
    int a = listview_update(&r->lv);
    if (a >= 0) {
        static const MenuItem items[] = {
            {"Move up", sprites_up_idx, false},
            {"Move down", sprites_down_idx, false},
            {"Remove", sprites_trash_idx, true},
        };
        dialog_menu(g_settings.repos[a], items, 3, repo_menu_cb, r);
    }
    if ((g_in.down & KEY_R) || tap_inside(BOT_W - 100, SCR_H - 26, 92, 22)) add_repo(r);
    if ((g_in.down & KEY_L) || tap_inside(8, SCR_H - 26, 92, 22))
        dialog_confirm("Reset repositories", "Replace your list with just Universal-DB?", "Reset", true, reset_cb, r);
}

static void repos_draw_bottom(Screen* sc) {
    Repos* r = sc->data;
    bg_bottom_draw();
    listview_draw(&r->lv);
    draw_rect(0, SCR_H - 30, BOT_W, 30, g_theme.card);
    draw_rrect(8, SCR_H - 26, 92, 22, 11, g_theme.bg_stripe);
    draw_text("L: Reset", 54, SCR_H - 23, 0.42f, g_theme.text, ALIGN_CENTER);
    draw_rrect(BOT_W - 100, SCR_H - 26, 92, 22, 11, g_theme.accent);
    draw_text("R: Add", BOT_W - 54, SCR_H - 23, 0.42f, C2D_Color32(255, 255, 255, 255), ALIGN_CENTER);
    header_bar("Repositories", true);
}

static void repos_draw_top(Screen* sc) {
    tool_top("Repositories", "UniStore sources shown in the store, in order.\nA: move/remove  R: add a URL  L: reset", sprites_url_idx);
}

static void repos_destroy(Screen* sc) {
    Repos* r = sc->data;
    if (r->dirty) store_refresh();
    if (s_repo_ctx == r) s_repo_ctx = NULL;
    listview_free(&r->lv);
}

Screen* repos_screen_new(void) {
    Screen* sc = screen_new("Repositories", sizeof(Repos));
    if (!sc) return NULL;
    Repos* r = sc->data;
    listview_init(&r->lv, HEADER_H + 2, SCR_H - HEADER_H - 34, 46, repo_row, r);
    listview_set_count(&r->lv, g_settings.repo_count);
    r->lv.empty_text = "No repositories. Press R to add one.";
    sc->update = repos_update;
    sc->draw_top = repos_draw_top;
    sc->draw_bottom = repos_draw_bottom;
    sc->destroy = repos_destroy;
    return sc;
}
