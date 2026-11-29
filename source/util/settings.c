#include "util/settings.h"
#include "util/util.h"
#include "cJSON.h"

#define SETTINGS_PATH APP_DIR "/settings.json"

Settings g_settings;

static void defaults(void) {
    memset(&g_settings, 0, sizeof(g_settings));
    g_settings.music_volume = 60;
    g_settings.sfx_volume = 80;
    g_settings.accent = 0;
    g_settings.bag_anim = true;
    g_settings.advanced = false;
    g_settings.check_updates = true;
    g_settings.verify_tls = true;
    g_settings.folder_3dsx = false;
    str_copy(g_settings.path_3dsx, "sdmc:/3ds", sizeof(g_settings.path_3dsx));
    str_copy(g_settings.path_nds, "sdmc:", sizeof(g_settings.path_nds));
    str_copy(g_settings.path_firm, "sdmc:/luma/payloads", sizeof(g_settings.path_firm));
    str_copy(g_settings.path_archive, "sdmc:", sizeof(g_settings.path_archive));
    settings_reset_repos();
}

void settings_reset_repos(void) {
    g_settings.repo_count = 1;
    str_copy(g_settings.repos[0], DEFAULT_REPO, REPO_URL_MAX);
}

static int geti(cJSON* o, const char* k, int def) {
    cJSON* v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? v->valueint : def;
}

static bool getb(cJSON* o, const char* k, bool def) {
    cJSON* v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsBool(v) ? cJSON_IsTrue(v) : def;
}

static void gets_(cJSON* o, const char* k, char* out, size_t n) {
    cJSON* v = cJSON_GetObjectItemCaseSensitive(o, k);
    if (cJSON_IsString(v) && v->valuestring[0]) str_copy(out, v->valuestring, n);
}

void settings_load(void) {
    defaults();
    char* txt = file_read_all(SETTINGS_PATH, NULL);
    if (!txt) return;
    cJSON* root = cJSON_Parse(txt);
    free(txt);
    if (!root) return;
    g_settings.music_volume = CLAMP(geti(root, "music_volume", g_settings.music_volume), 0, 100);
    g_settings.sfx_volume = CLAMP(geti(root, "sfx_volume", g_settings.sfx_volume), 0, 100);
    g_settings.accent = geti(root, "accent", 0);
    g_settings.bag_anim = getb(root, "bag_anim", true);
    g_settings.advanced = getb(root, "advanced", false);
    g_settings.check_updates = getb(root, "check_updates", true);
    g_settings.verify_tls = getb(root, "verify_tls", true);
    g_settings.folder_3dsx = getb(root, "folder_3dsx", false);
    gets_(root, "path_3dsx", g_settings.path_3dsx, sizeof(g_settings.path_3dsx));
    gets_(root, "path_nds", g_settings.path_nds, sizeof(g_settings.path_nds));
    gets_(root, "path_firm", g_settings.path_firm, sizeof(g_settings.path_firm));
    gets_(root, "path_archive", g_settings.path_archive, sizeof(g_settings.path_archive));
    cJSON* repos = cJSON_GetObjectItemCaseSensitive(root, "repos");
    if (cJSON_IsArray(repos)) {
        g_settings.repo_count = 0;
        cJSON* r;
        cJSON_ArrayForEach(r, repos) {
            if (cJSON_IsString(r) && g_settings.repo_count < MAX_REPOS)
                str_copy(g_settings.repos[g_settings.repo_count++], r->valuestring, REPO_URL_MAX);
        }
    }
    cJSON_Delete(root);
}

void settings_save(void) {
    cJSON* root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "music_volume", g_settings.music_volume);
    cJSON_AddNumberToObject(root, "sfx_volume", g_settings.sfx_volume);
    cJSON_AddNumberToObject(root, "accent", g_settings.accent);
    cJSON_AddBoolToObject(root, "bag_anim", g_settings.bag_anim);
    cJSON_AddBoolToObject(root, "advanced", g_settings.advanced);
    cJSON_AddBoolToObject(root, "check_updates", g_settings.check_updates);
    cJSON_AddBoolToObject(root, "verify_tls", g_settings.verify_tls);
    cJSON_AddBoolToObject(root, "folder_3dsx", g_settings.folder_3dsx);
    cJSON_AddStringToObject(root, "path_3dsx", g_settings.path_3dsx);
    cJSON_AddStringToObject(root, "path_nds", g_settings.path_nds);
    cJSON_AddStringToObject(root, "path_firm", g_settings.path_firm);
    cJSON_AddStringToObject(root, "path_archive", g_settings.path_archive);
    cJSON* repos = cJSON_AddArrayToObject(root, "repos");
    for (int i = 0; i < g_settings.repo_count; i++) cJSON_AddItemToArray(repos, cJSON_CreateString(g_settings.repos[i]));
    char* txt = cJSON_Print(root);
    cJSON_Delete(root);
    if (txt) {
        file_write_all(SETTINGS_PATH, txt, strlen(txt));
        free(txt);
    }
}

bool settings_add_repo(const char* url) {
    if (g_settings.repo_count >= MAX_REPOS || !url || !*url) return false;
    for (int i = 0; i < g_settings.repo_count; i++)
        if (!strcmp(g_settings.repos[i], url)) return false;
    str_copy(g_settings.repos[g_settings.repo_count++], url, REPO_URL_MAX);
    return true;
}

void settings_remove_repo(int idx) {
    if (idx < 0 || idx >= g_settings.repo_count) return;
    memmove(&g_settings.repos[idx], &g_settings.repos[idx + 1], (g_settings.repo_count - idx - 1) * REPO_URL_MAX);
    g_settings.repo_count--;
}

void settings_move_repo(int idx, int dir) {
    int j = idx + dir;
    if (idx < 0 || j < 0 || idx >= g_settings.repo_count || j >= g_settings.repo_count) return;
    char tmp[REPO_URL_MAX];
    memcpy(tmp, g_settings.repos[idx], REPO_URL_MAX);
    memcpy(g_settings.repos[idx], g_settings.repos[j], REPO_URL_MAX);
    memcpy(g_settings.repos[j], tmp, REPO_URL_MAX);
}
