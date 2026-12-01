#pragma once
#include "common.h"

typedef struct Screen Screen;
struct Screen {
    const char* title;
    void (*update)(Screen* s);
    void (*draw_top)(Screen* s);
    void (*draw_bottom)(Screen* s);
    void (*resume)(Screen* s);   // became the top screen again
    void (*destroy)(Screen* s);  // free data
    bool (*header)(Screen* s, int action);  // optional: handle header actions itself
    void* data;
};

Screen* screen_new(const char* title, size_t data_size);
void screen_push(Screen* s);
void screen_pop(void);
void screen_pop_to_root(void);
// If a screen with this title is open, go back to it (no-op if it's on top). False if none.
bool screen_return_to(const char* title);
Screen* screen_top(void);
int screen_depth(void);
bool screen_transitioning(void);
void screens_update(void);
void screens_draw_top(void);
void screens_draw_bottom(void);
void screens_destroy_all(void);

// Header actions are latched while drawing and dispatched before the next update.
void screen_post_header_action(int action);
void screen_set_nav_handler(void (*fn)(int action));
