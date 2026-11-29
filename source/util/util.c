#include "util/util.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>

u64 time_ms(void) {
    return osGetTime();
}

char* sb_strdup(const char* s) {
    if (!s) return NULL;
    size_t n = strlen(s) + 1;
    char* d = malloc(n);
    if (d) memcpy(d, s, n);
    return d;
}

void str_copy(char* dst, const char* src, size_t n) {
    if (!n) return;
    if (!src) src = "";
    size_t l = strlen(src);
    if (l >= n) l = n - 1;
    memcpy(dst, src, l);
    dst[l] = 0;
}

bool str_icontains(const char* hay, const char* needle) {
    if (!hay || !needle) return false;
    if (!*needle) return true;
    size_t nl = strlen(needle);
    for (; *hay; hay++) {
        if (strncasecmp(hay, needle, nl) == 0) return true;
    }
    return false;
}

bool str_iends_with(const char* s, const char* suffix) {
    size_t a = strlen(s), b = strlen(suffix);
    return a >= b && strcasecmp(s + a - b, suffix) == 0;
}

bool str_starts_with(const char* s, const char* prefix) {
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

void str_trim(char* s) {
    char* p = s;
    while (*p && isspace((unsigned char)*p)) p++;
    if (p != s) memmove(s, p, strlen(p) + 1);
    size_t l = strlen(s);
    while (l && isspace((unsigned char)s[l - 1])) s[--l] = 0;
}

void str_lower(char* s) {
    for (; *s; s++) *s = tolower((unsigned char)*s);
}

void format_size(char* out, size_t n, u64 b) {
    if (b < 1024) snprintf(out, n, "%llu B", b);
    else if (b < 1024 * 1024) snprintf(out, n, "%.1f KB", b / 1024.0);
    else if (b < 1024ULL * 1024 * 1024) snprintf(out, n, "%.1f MB", b / (1024.0 * 1024.0));
    else snprintf(out, n, "%.2f GB", b / (1024.0 * 1024.0 * 1024.0));
}

void format_eta(char* out, size_t n, u64 s) {
    if (s >= 3600) snprintf(out, n, "%lluh %02llum", s / 3600, (s / 60) % 60);
    else if (s >= 60) snprintf(out, n, "%llum %02llus", s / 60, s % 60);
    else snprintf(out, n, "%llus", s);
}

void utf16_to_utf8_str(char* out, const u16* in, size_t out_size) {
    ssize_t n = utf16_to_utf8((u8*)out, in, out_size - 1);
    if (n < 0) n = 0;
    if ((size_t)n >= out_size) n = out_size - 1;
    out[n] = 0;
}

u32 str_hash(const char* s) {
    u32 h = 2166136261u;
    for (; *s; s++) h = (h ^ (u8)*s) * 16777619u;
    return h;
}

bool file_exists(const char* path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

bool dir_exists(const char* path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

s64 file_size(const char* path) {
    struct stat st;
    if (stat(path, &st) != 0) return -1;
    return st.st_size;
}

Result mkdirs(const char* path) {
    char tmp[512];
    str_copy(tmp, path, sizeof(tmp));
    size_t len = strlen(tmp);
    if (len && tmp[len - 1] == '/') tmp[len - 1] = 0;
    char* start = strchr(tmp, ':');
    start = start ? start + 2 : tmp + 1;
    for (char* p = start; *p; p++) {
        if (*p == '/') {
            *p = 0;
            mkdir(tmp, 0777);
            *p = '/';
        }
    }
    if (mkdir(tmp, 0777) != 0 && errno != EEXIST) return -1;
    return 0;
}

void* file_read_all(const char* path, size_t* out_size) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0) {
        fclose(f);
        return NULL;
    }
    char* buf = malloc(sz + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    size_t rd = fread(buf, 1, sz, f);
    fclose(f);
    buf[rd] = 0;
    if (out_size) *out_size = rd;
    return buf;
}

bool file_write_all(const char* path, const void* data, size_t size) {
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    char dir[512];
    path_parent(dir, path, sizeof(dir));
    mkdirs(dir);
    FILE* f = fopen(tmp, "wb");
    if (!f) return false;
    bool ok = fwrite(data, 1, size, f) == size;
    ok = (fclose(f) == 0) && ok;
    if (!ok) {
        remove(tmp);
        return false;
    }
    remove(path);
    return rename(tmp, path) == 0;
}

void path_parent(char* out, const char* path, size_t n) {
    str_copy(out, path, n);
    size_t l = strlen(out);
    if (l > 1 && out[l - 1] == '/') out[--l] = 0;
    char* s = strrchr(out, '/');
    if (s) {
        if (s == out || s[-1] == ':') s[1] = 0;
        else *s = 0;
    }
}

const char* path_filename(const char* path) {
    const char* s = strrchr(path, '/');
    return s ? s + 1 : path;
}

void path_join(char* out, size_t n, const char* a, const char* b) {
    size_t l = strlen(a);
    while (*b == '/') b++;
    snprintf(out, n, "%s%s%s", a, (l && a[l - 1] == '/') ? "" : "/", b);
}

void url_filename(char* out, size_t n, const char* url) {
    char tmp[512];
    str_copy(tmp, url, sizeof(tmp));
    char* q = strpbrk(tmp, "?#");
    if (q) *q = 0;
    const char* f = path_filename(tmp);
    str_copy(out, *f ? f : "download.bin", n);
}

bool delete_recursive(const char* path) {
    struct stat st;
    if (stat(path, &st) != 0) return true;
    if (!S_ISDIR(st.st_mode)) return remove(path) == 0;
    DIR* d = opendir(path);
    if (d) {
        struct dirent* e;
        char child[1024];
        while ((e = readdir(d))) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            path_join(child, sizeof(child), path, e->d_name);
            delete_recursive(child);
        }
        closedir(d);
    }
    return rmdir(path) == 0;
}

int version_compare(const char* a, const char* b) {
    while (*a && !isdigit((unsigned char)*a)) a++;
    while (*b && !isdigit((unsigned char)*b)) b++;
    while (*a || *b) {
        long x = strtol(a, (char**)&a, 10);
        long y = strtol(b, (char**)&b, 10);
        if (x != y) return x < y ? -1 : 1;
        while (*a && !isdigit((unsigned char)*a)) a++;
        while (*b && !isdigit((unsigned char)*b)) b++;
    }
    return 0;
}
