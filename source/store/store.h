#pragma once
#include "common.h"
#include "util/settings.h"

typedef enum { CAT_GAMES, CAT_EMULATORS, CAT_UTILITIES, CAT_THEMES, CAT_COUNT } Category;

typedef struct {
    char* name;
    char* script_json;
    char* size;
} StoreDownload;

typedef struct {
    char* title;
    char* author;
    char* description;
    char* version;
    char* license;
    char* updated;
    char* notes;
    char* installed_file;
    char** screenshots;
    int screenshot_count;
    u32* title_ids;
    int title_id_count;
    StoreDownload* downloads;
    int download_count;
    u32 cat_mask;
    int icon_index, sheet_index;
    int source;
    int stars;
    u32 color;
    bool is_3ds;
    bool installed, update;
    char key[160];
} StoreEntry;

typedef struct {
    char url[REPO_URL_MAX];
    char title[96];
    char author[64];
    int revision;
    int sheet_count;
    C2D_SpriteSheet sheets[4];
    bool ok;
} StoreSource;

typedef struct {
    StoreEntry* entries;
    int count;
    StoreSource sources[MAX_REPOS];
    int source_count;
    int* by_cat[CAT_COUNT];
    int cat_count[CAT_COUNT];
    int featured[12];
    int featured_count;
} Catalog;

extern Catalog g_catalog;

const char* category_name(Category c);
int category_icon(Category c);

void store_init(void);
void store_exit(void);
// Async refresh from all repositories (network if available, otherwise cache).
void store_refresh(void);
bool store_loading(void);
void store_tick(void);
const char* store_status(void);
u32 store_generation(void);

const C2D_Image* store_icon(const StoreEntry* e);
void store_mark_installed(const char* key, const char* version);
void store_recheck_installed(void);
int store_search(const char* query, int* out, int max);
int store_find_key(const char* key);
