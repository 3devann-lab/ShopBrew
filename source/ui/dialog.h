#pragma once
#include "common.h"

typedef void (*DialogCb)(int choice, void* user);

typedef struct {
    const char* label;
    int icon;
    bool destructive;
} MenuItem;

// choice: 1 = confirmed, 0 = declined
void dialog_confirm(const char* title, const char* msg, const char* yes_label, bool destructive, DialogCb cb, void* user);
void dialog_message(const char* title, const char* msg);
void dialog_error(const char* msg, Result res);
// choice: item index, -1 = cancelled
void dialog_menu(const char* title, const MenuItem* items, int count, DialogCb cb, void* user);

// Progress dialog driven from worker threads (thread-safe setters).
void dialog_progress_open(const char* title, bool cancellable);
void dialog_progress_set(float progress, const char* text);
bool dialog_progress_cancelled(void);
void dialog_progress_close(void);

bool dialog_active(void);
void dialog_init(void);
void dialog_update(void);
void dialog_draw_bottom(void);
void dialog_draw_top(void);
