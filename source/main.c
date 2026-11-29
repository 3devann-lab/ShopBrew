#include "common.h"
#include "audio/audio.h"
#include "gfx3d/bag3d.h"
#include "net/dlqueue.h"
#include "net/http.h"
#include "net/update.h"
#include "screens/screens.h"
#include "store/store.h"
#include "theme/theme.h"
#include "ui/dialog.h"
#include "ui/gfx.h"
#include "ui/input.h"
#include "ui/toast.h"
#include "util/jobs.h"
#include "util/log.h"
#include "util/settings.h"
#include "util/texcache.h"
#include "util/util.h"

bool g_is_new3ds;
bool g_is_cia;
bool g_running = true;
char g_self_path[256];

static aptHookCookie s_hook;

static void apt_hook(APT_HookType hook, void* param) {
    switch (hook) {
        case APTHOOK_ONSUSPEND:
        case APTHOOK_ONSLEEP:
            dlq_system_pause(true);
            audio_pause(true);
            break;
        case APTHOOK_ONRESTORE:
        case APTHOOK_ONWAKEUP:
            dlq_system_pause(false);
            audio_pause(false);
            break;
        case APTHOOK_ONEXIT:
            g_running = false;
            break;
        default:
            break;
    }
}

static void on_download_done(const DlItem* it) {
    if (it->state == DLS_DONE) {
        audio_play(SFX_CHIME);
        toast(sprites_check_idx, "%s is ready!", it->title);
        if (it->kind == DLK_SCRIPT) store_mark_installed(it->entry_key, it->version);
        if (it->kind == DLK_SELF_UPDATE)
            dialog_message("Update installed", "ShopBrew was updated. Close and reopen ShopBrew to start the new version.");
        store_recheck_installed();
    } else if (it->state == DLS_FAILED) {
        toast(sprites_cross_idx, "%s failed", it->title);
    }
}

#ifdef SB_DEBUG
static void debug_overlay(void) {
    static float fps = 60.0f;
    fps = fps * 0.95f + (1.0f / g_dt) * 0.05f;
    char buf[128];
    snprintf(buf, sizeof(buf), "%.1f fps  cpu %.1fms gpu %.1fms  lin %luK  app %luK", fps, C3D_GetProcessingTime(),
             C3D_GetDrawingTime(), (unsigned long)(linearSpaceFree() / 1024),
             (unsigned long)(osGetMemRegionFree(MEMREGION_APPLICATION) / 1024));
    draw_rect(0, SCR_H - 14, TOP_W, 14, C2D_Color32(0, 0, 0, 160));
    draw_text(buf, 4, SCR_H - 14, 0.4f, C2D_Color32(255, 255, 255, 255), ALIGN_LEFT);
}
#endif

int main(int argc, char** argv) {
    osSetSpeedupEnable(true);
    APT_CheckNew3DS(&g_is_new3ds);
    g_is_cia = !envIsHomebrew();
    if (argc > 0 && argv[0] && strncmp(argv[0], "sdmc:", 5) == 0) str_copy(g_self_path, argv[0], sizeof(g_self_path));
    APT_SetAppCpuTimeLimit(30);

    romfsInit();
    cfguInit();
    amInit();
    acInit();
    mkdirs(APP_DIR);
    mkdirs(CACHE_DIR);
    mkdirs(THEME_DIR);

    log_init();
    settings_load();
    theme_load();
    gfx_init();
    toast_init();
    dialog_init();
    jobs_init();
    texcache_init();
    audio_init();
    http_init();
    dlq_init();
    bag3d_init();
    aptHook(&s_hook, apt_hook, NULL);
    dlq_set_done_callback(on_download_done);
    store_init();

    screen_set_nav_handler(nav_handle);
    screen_push(home_screen_new());
    if (g_settings.check_updates) update_check(false);

    while (g_running && aptMainLoop()) {
        input_update();
        jobs_poll();
        store_tick();
        {
            // music follows what's on screen: loading tune while the shop loads, menu music in Settings
            static bool was_loading;
            bool loading = store_loading() && g_catalog.count == 0;
            Screen* top = screen_top();
            bool menu = top && top->title && (!strcmp(top->title, "Settings") || !strcmp(top->title, "Repositories"));
            if (loading && audio_has_track(TRACK_LOADING)) audio_set_track(TRACK_LOADING);
            else if (menu && audio_has_track(TRACK_MENU)) audio_set_track(TRACK_MENU);
            else audio_set_track(TRACK_SHOP);
            audio_loop(SFX_LOADING, loading && !audio_has_track(TRACK_LOADING));
            bool busy = store_loading();
            if (was_loading && !busy && g_catalog.count) audio_play(SFX_LOADED);
            was_loading = busy;
            audio_update();
        }
        gfx_begin_frame();

        dialog_update();
        screens_update();

        for (int eye = 0; eye < (g_slider > 0.0f ? 2 : 1); eye++) {
            gfx_begin_top(eye);
            screens_draw_top();
            dialog_draw_top();
#ifdef SB_DEBUG
            debug_overlay();
#endif
        }
        gfx_begin_bottom();
        screens_draw_bottom();
        dialog_draw_bottom();
        toast_draw();
        gfx_end_frame();
    }

    aptUnhook(&s_hook);
    dlq_exit();
    screens_destroy_all();
    store_exit();
    jobs_exit();
    texcache_exit();
    bag3d_exit();
    http_exit();
    audio_exit();
    gfx_exit();
    acExit();
    amExit();
    cfguExit();
    romfsExit();
    return 0;
}
