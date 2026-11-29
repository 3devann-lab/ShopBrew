#include "fbi/fbi_fs.h"
#include "util/errors.h"
#include "util/util.h"

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_MOUNTS 8

typedef struct {
    bool used;
    char dev[16];
    FS_ArchiveID id;
    u8 path[16];
    u32 path_size;
    u64 last;
    bool save;
} Mount;

static Mount s_mounts[MAX_MOUNTS];

static bool is_save(FS_ArchiveID id) {
    return id == ARCHIVE_USER_SAVEDATA || id == ARCHIVE_SYSTEM_SAVEDATA || id == ARCHIVE_EXTDATA || id == ARCHIVE_SHARED_EXTDATA ||
           id == ARCHIVE_BOSS_EXTDATA || id == ARCHIVE_SAVEDATA;
}

const char* fbi_mount(FS_ArchiveID id, FS_Path path, const char* fixed, Result* res) {
    static char prefix[24];
    if (res) *res = 0;
    for (int i = 0; i < MAX_MOUNTS; i++) {
        Mount* m = &s_mounts[i];
        if (m->used && m->id == id && m->path_size == path.size && (path.size == 0 || !memcmp(m->path, path.data, path.size))) {
            m->last = osGetTime();
            snprintf(prefix, sizeof(prefix), "%s:", m->dev);
            return prefix;
        }
    }
    Mount* slot = NULL;
    for (int i = 0; i < MAX_MOUNTS; i++)
        if (!s_mounts[i].used) {
            slot = &s_mounts[i];
            break;
        }
    if (!slot) {
        slot = &s_mounts[0];
        for (int i = 1; i < MAX_MOUNTS; i++)
            if (s_mounts[i].last < slot->last) slot = &s_mounts[i];
        archiveUnmount(slot->dev);
        slot->used = false;
    }
    char dev[16];
    if (fixed) str_copy(dev, fixed, sizeof(dev));
    else snprintf(dev, sizeof(dev), "arc%d", (int)(slot - s_mounts));
    Result r = archiveMount(id, path, dev);
    if (R_FAILED(r)) {
        if (res) *res = r;
        return NULL;
    }
    slot->used = true;
    str_copy(slot->dev, dev, sizeof(slot->dev));
    slot->id = id;
    slot->path_size = MIN(path.size, sizeof(slot->path));
    if (path.size) memcpy(slot->path, path.data, slot->path_size);
    slot->last = osGetTime();
    slot->save = is_save(id);
    snprintf(prefix, sizeof(prefix), "%s:", dev);
    return prefix;
}

void fbi_unmount_all(void) {
    for (int i = 0; i < MAX_MOUNTS; i++)
        if (s_mounts[i].used) {
            archiveUnmount(s_mounts[i].dev);
            s_mounts[i].used = false;
        }
}

static Mount* mount_for(const char* path) {
    for (int i = 0; i < MAX_MOUNTS; i++) {
        size_t l = strlen(s_mounts[i].dev);
        if (s_mounts[i].used && !strncmp(path, s_mounts[i].dev, l) && path[l] == ':') return &s_mounts[i];
    }
    return NULL;
}

bool fbi_path_is_mounted(const char* path) {
    return str_starts_with(path, "sdmc:") || str_starts_with(path, "romfs:") || mount_for(path) != NULL;
}

void fbi_commit(const char* path) {
    Mount* m = mount_for(path);
    if (m && m->save) archiveCommitSaveData(m->dev);
}

u64 fbi_tree_size(const char* path, int* files) {
    struct stat st;
    if (stat(path, &st) != 0) return 0;
    if (!S_ISDIR(st.st_mode)) {
        if (files) (*files)++;
        return st.st_size;
    }
    u64 total = 0;
    DIR* d = opendir(path);
    if (!d) return 0;
    struct dirent* e;
    char child[1024];
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        path_join(child, sizeof(child), path, e->d_name);
        total += fbi_tree_size(child, files);
    }
    closedir(d);
    return total;
}

typedef struct {
    FsProgress cb;
    void* user;
    u64 done, total;
    u8* buf;
} CopyCtx;

static Result copy_rec(CopyCtx* c, const char* src, const char* dst) {
    struct stat st;
    if (stat(src, &st) != 0) return R_SB_NOT_FOUND;
    if (S_ISDIR(st.st_mode)) {
        mkdir(dst, 0777);
        DIR* d = opendir(src);
        if (!d) return R_SB_IO;
        Result res = 0;
        struct dirent* e;
        char cs[1024], cd[1024];
        while (R_SUCCEEDED(res) && (e = readdir(d))) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            path_join(cs, sizeof(cs), src, e->d_name);
            path_join(cd, sizeof(cd), dst, e->d_name);
            res = copy_rec(c, cs, cd);
        }
        closedir(d);
        return res;
    }
    FILE* in = fopen(src, "rb");
    if (!in) return R_SB_IO;
    FILE* out = fopen(dst, "wb");
    if (!out) {
        fclose(in);
        return R_SB_IO;
    }
    Result res = 0;
    size_t n;
    while ((n = fread(c->buf, 1, 256 * 1024, in)) > 0) {
        if (fwrite(c->buf, 1, n, out) != n) {
            res = R_SB_IO;
            break;
        }
        c->done += n;
        if (c->cb && !c->cb(c->user, path_filename(src), c->done, c->total)) {
            res = R_SB_CANCELLED;
            break;
        }
    }
    fclose(in);
    if (fclose(out) != 0 && R_SUCCEEDED(res)) res = R_SB_IO;
    if (R_FAILED(res)) remove(dst);
    return res;
}

Result fbi_copy(const char* src, const char* dst_dir, FsProgress cb, void* user) {
    CopyCtx c = {cb, user, 0, 0, malloc(256 * 1024)};
    if (!c.buf) return R_SB_NO_MEMORY;
    c.total = fbi_tree_size(src, NULL);
    char dst[1024];
    char name[256];
    str_copy(name, path_filename(src), sizeof(name));
    size_t l = strlen(name);
    if (l && name[l - 1] == '/') name[l - 1] = 0;
    path_join(dst, sizeof(dst), dst_dir, name);
    if (!strcmp(src, dst)) {
        // pasting into the same folder: make "name (copy)"
        char* dot = strrchr(name, '.');
        char tmp[300];
        if (dot && dot != name) snprintf(tmp, sizeof(tmp), "%.*s (copy)%s", (int)(dot - name), name, dot);
        else snprintf(tmp, sizeof(tmp), "%s (copy)", name);
        path_join(dst, sizeof(dst), dst_dir, tmp);
    }
    Result res = copy_rec(&c, src, dst);
    free(c.buf);
    fbi_commit(dst);
    return res;
}

static Result delete_rec(const char* path, FsProgress cb, void* user, u64* done, u64 total) {
    struct stat st;
    if (stat(path, &st) != 0) return R_SB_NOT_FOUND;
    if (S_ISDIR(st.st_mode)) {
        DIR* d = opendir(path);
        if (d) {
            struct dirent* e;
            char child[1024];
            Result res = 0;
            while (R_SUCCEEDED(res) && (e = readdir(d))) {
                if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
                path_join(child, sizeof(child), path, e->d_name);
                res = delete_rec(child, cb, user, done, total);
            }
            closedir(d);
            if (R_FAILED(res)) return res;
        }
        return rmdir(path) == 0 ? 0 : R_SB_IO;
    }
    (*done)++;
    if (cb && !cb(user, path_filename(path), *done, total)) return R_SB_CANCELLED;
    return remove(path) == 0 ? 0 : R_SB_IO;
}

Result fbi_delete(const char* path, FsProgress cb, void* user) {
    int files = 0;
    fbi_tree_size(path, &files);
    u64 done = 0;
    char p[1024];
    str_copy(p, path, sizeof(p));
    size_t l = strlen(p);
    if (l > 1 && p[l - 1] == '/' && p[l - 2] != ':') p[l - 1] = 0;
    Result res = delete_rec(p, cb, user, &done, files);
    fbi_commit(p);
    return res;
}
