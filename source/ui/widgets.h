#pragma once
#include "common.h"
#include "ui/scroll.h"
#include "ui/anim.h"

enum {
    HDR_NONE = 0,
    HDR_BACK,
    HDR_SEARCH,
    HDR_DOWNLOADS,
    HDR_MANAGE,
    HDR_SETTINGS,
};

#define HEADER_H 32

void bg_top_draw(void);
void bg_bottom_draw(void);

// Draws the header bar and handles taps/shortcuts. Returns an HDR_* action.
int header_bar(const char* title, bool back);

// Centered card with a ticking spinner, a label and (when total > 0) a progress bar.
void loading_card(const char* label, int done, int total);

bool button(float x, float y, float w, float h, const char* label, int icon, u32 bg, u32 fg);
bool icon_button(float cx, float cy, float r, int icon, u32 bg, u32 fg);

// Segmented tabs: input (taps, L/R) during update, drawing during draw.
bool tabs_input(float x, float y, float w, int count, int* sel);
void tabs_draw(float x, float y, float w, const char* const* labels, int count, int sel);

// ---------------------------------------------------------------- list view
typedef struct {
    const char* title;
    const char* subtitle;
    const char* right;
    int icon;                // sprite index or -1
    const C2D_Image* image;  // optional image icon (takes precedence)
    u32 icon_bg;
    u32 badge;               // 0 = none, otherwise colour of a small badge dot
    const char* badge_text;
    bool shimmer;            // draw a loading placeholder instead of the icon
} ListRow;

typedef struct ListView ListView;
typedef void (*ListGetFn)(ListView* lv, int index, ListRow* row);

struct ListView {
    int count;
    int sel;
    float y, h;            // viewport
    float row_h;
    Scroller sc;
    ListGetFn get;
    void* user;
    bool multi;            // multi-select mode
    bool* marks;
    int marks_cap;
    Pop pop;
    int pop_index;
    bool focus;
    bool page_keys;        // Left/Right jump a page (off where Left/Right adjust values)
    bool allow_multi;      // SELECT toggles multi-select (only lists with batch actions)
    const char* empty_text;
};

enum { LIST_NONE = -1 };

void listview_init(ListView* lv, float y, float h, float row_h, ListGetFn get, void* user);
void listview_set_count(ListView* lv, int count);
void listview_free(ListView* lv);
// Returns the activated index (A / tap) or LIST_NONE. Handles SELECT for multi-select.
int listview_update(ListView* lv);
void listview_draw(ListView* lv);
int listview_marked_count(ListView* lv);
void listview_mark_all(ListView* lv, bool on);
