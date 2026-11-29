#include "screens/screens.h"
static Screen* stub(const char* t) { return screen_new(t, 0); }
Screen* search_screen_new(void) { return stub("Search"); }
Screen* detail_screen_new(int entry) { return stub("Detail"); }
Screen* downloads_screen_new(void) { return stub("Downloads"); }
Screen* installed_screen_new(void) { return stub("Installed"); }
Screen* manage_screen_new(void) { return stub("Manage"); }
Screen* settings_screen_new(void) { return stub("Settings"); }
