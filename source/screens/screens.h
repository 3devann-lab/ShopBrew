#pragma once
#include "common.h"
#include "ui/screen.h"

Screen* home_screen_new(void);
Screen* search_screen_new(void);
Screen* detail_screen_new(int entry);
Screen* downloads_screen_new(void);
Screen* installed_screen_new(void);
Screen* manage_screen_new(void);
Screen* settings_screen_new(void);
Screen* explorer_screen_new(void);
Screen* explorer_browse_new(FS_ArchiveID id, FS_Path path, const char* name, bool writable_save);
Screen* titles_screen_new(void);
Screen* tickets_screen_new(void);
Screen* pending_screen_new(void);
Screen* extsave_screen_new(void);
Screen* syssave_screen_new(void);
Screen* qr_screen_new(void);
Screen* netrecv_screen_new(void);
void urlinstall_prompt(void);

// Handles the shared header actions (search, downloads, manage, settings, back).
void nav_handle(int header_action);
// Standard top screen for tool pages: background, title card and optional text.
void tool_top(const char* title, const char* subtitle, int icon);
