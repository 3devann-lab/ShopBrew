#include "screens/screens.h"
#include "audio/audio.h"
#include "theme/theme.h"
#include "ui/anim.h"
#include "ui/gfx.h"
#include "ui/input.h"
#include "ui/widgets.h"

typedef struct {
    const char* name;
    const char* desc;
    int icon;
    u32 color;
} Tool;

#define C(h) ((u32)((((h) >> 16) & 0xFF) | ((((h) >> 8) & 0xFF) << 8) | (((h) & 0xFF) << 16) | 0xFF000000u))

static const Tool s_tools[] = {
    {"Files", "Browse the SD card, NAND and save data. Copy, paste, rename and install CIAs and tickets.", sprites_folder_idx, C(0xFF9F1C)},
    {"Titles", "Every installed title on SD, NAND and the game card. Launch, delete, manage saves and secure values.", sprites_titles_idx, C(0x2EC4B6)},
    {"Pending", "Incomplete or interrupted installs waiting to be finished or removed.", sprites_pending_idx, C(0xE71D36)},
    {"Tickets", "Installed tickets. Delete them or clean up tickets without a matching title.", sprites_ticket_idx, C(0x8E5BD9)},
    {"Ext Saves", "Extra save data (ExtData) on the SD card and NAND.", sprites_save_idx, C(0x3D8BE8)},
    {"Sys Saves", "System save data stored on NAND.", sprites_lock_idx, C(0x6C757D)},
    {"Scan QR", "Point the outer camera at a QR code with one or more download links.", sprites_qr_idx, C(0x3DB24B)},
    {"From URL", "Type one or more URLs to download and install.", sprites_url_idx, C(0xF2A900)},
    {"Network", "Receive URLs from a PC with FBI's servefiles.py / sendurls.py on port 5000.", sprites_network_idx, C(0xFF6F91)},
};

#define N ((int)ARRAY_LEN(s_tools))
#define COLS 3
#define CW 96.0f
#define CH 58.0f
#define GX 10.0f
#define GY 6.0f

typedef struct {
    int sel;
    Pop pop;
    float open_t;
} Manage;

static void open_tool(int i) {
    switch (i) {
        case 0: screen_push(explorer_screen_new()); break;
        case 1: screen_push(titles_screen_new()); break;
        case 2: screen_push(pending_screen_new()); break;
        case 3: screen_push(tickets_screen_new()); break;
        case 4: screen_push(extsave_screen_new()); break;
        case 5: screen_push(syssave_screen_new()); break;
        case 6: screen_push(qr_screen_new()); break;
        case 7: urlinstall_prompt(); break;
        case 8: screen_push(netrecv_screen_new()); break;
    }
}

static void cell(int i, float* x, float* y) {
    *x = 10 + (i % COLS) * (CW + GX) - 2;
    *y = HEADER_H + 12 + (i / COLS) * (CH + GY);
}

static void update(Screen* s) {
    Manage* m = s->data;
    if (m->open_t > 0) {
        m->open_t -= g_dt;
        if (m->open_t <= 0) open_tool(m->sel);
        return;
    }
    int old = m->sel;
    if (g_in.repeat & KEY_RIGHT) m->sel = MIN(N - 1, m->sel + 1);
    if (g_in.repeat & KEY_LEFT) m->sel = MAX(0, m->sel - 1);
    if (g_in.repeat & KEY_DOWN && m->sel + COLS < N) m->sel += COLS;
    if (g_in.repeat & KEY_UP && m->sel - COLS >= 0) m->sel -= COLS;
    if (old != m->sel) audio_play(SFX_MOVE);
    bool go = (g_in.down & KEY_A) != 0;
    for (int i = 0; i < N; i++) {
        float x, y;
        cell(i, &x, &y);
        if (tap_inside(x, y, CW, CH)) {
            m->sel = i;
            go = true;
        }
    }
    if (go) {
        audio_play(SFX_SELECT);
        pop_start(&m->pop);
        m->open_t = 0.15f;
    }
}

static void draw_bottom(Screen* s) {
    Manage* m = s->data;
    bg_bottom_draw();
    float pop = pop_scale(&m->pop, g_dt);
    for (int i = 0; i < N; i++) {
        float x, y;
        cell(i, &x, &y);
        bool sel = i == m->sel;
        float sc = (sel ? pop : 1.0f) * (press_inside(x, y, CW, CH) ? 0.95f : 1.0f);
        float w = CW * sc, h = CH * sc;
        float cx = x + CW / 2, cy = y + CH / 2;
        if (sel) draw_rrect(cx - w / 2 - 3, cy - h / 2 - 3, w + 6, h + 6, 15, color_alpha(g_theme.accent, 0.7f));
        draw_shadow(cx - w / 2, cy - h / 2, w, h, 12, 0.8f);
        draw_rrect(cx - w / 2, cy - h / 2, w, h, 12, g_theme.card);
        float bob = sel ? sinf(g_time * 4) * 1.5f : 0;
        draw_circle(cx, cy - 8 + bob, 15 * sc, s_tools[i].color);
        draw_sprite_c(s_tools[i].icon, cx, cy - 8 + bob, 18 * sc, C2D_Color32(255, 255, 255, 255));
        draw_text(s_tools[i].name, cx, cy + 10, 0.44f * sc, sel ? g_theme.accent_dark : g_theme.text, ALIGN_CENTER);
    }
    header_bar("Manage", true);
}

static void draw_top(Screen* s) {
    Manage* m = s->data;
    tool_top(s_tools[m->sel].name, s_tools[m->sel].desc, s_tools[m->sel].icon);
}

Screen* manage_screen_new(void) {
    Screen* s = screen_new("Manage", sizeof(Manage));
    if (!s) return NULL;
    s->update = update;
    s->draw_top = draw_top;
    s->draw_bottom = draw_bottom;
    return s;
}
