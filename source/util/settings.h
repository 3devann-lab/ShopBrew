#pragma once
#include "common.h"

#define MAX_REPOS 16
#define REPO_URL_MAX 256

typedef struct {
    int music_volume;  // 0..100
    int sfx_volume;    // 0..100
    int accent;        // index into theme accent presets
    bool bag_anim;
    bool advanced;
    bool check_updates;
    bool verify_tls;
    bool folder_3dsx;
    int repo_count;
    char repos[MAX_REPOS][REPO_URL_MAX];
    char path_3dsx[64];
    char path_nds[64];
    char path_firm[64];
    char path_archive[64];
} Settings;

extern Settings g_settings;

void settings_load(void);
void settings_save(void);
void settings_reset_repos(void);
bool settings_add_repo(const char* url);
void settings_remove_repo(int idx);
void settings_move_repo(int idx, int dir);

#define DEFAULT_REPO "https://db.universal-team.net/unistore/universal-db.unistore"
