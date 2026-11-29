#include "util/log.h"

#define LOG_PATH APP_DIR "/log.txt"
#define LOG_MAX (256 * 1024)

static LightLock s_lock;
static bool s_ready;

void log_init(void) {
    LightLock_Init(&s_lock);
    FILE* f = fopen(LOG_PATH, "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fclose(f);
        if (sz > LOG_MAX) remove(LOG_PATH);
    }
    s_ready = true;
    log_write("ShopBrew %s started (%s, %s)", APP_VERSION, g_is_cia ? "CIA" : "3DSX", g_is_new3ds ? "New 3DS" : "Old 3DS");
}

void log_write(const char* fmt, ...) {
    if (!s_ready) return;
    char line[512];
    time_t t = time(NULL);
    struct tm* tm = gmtime(&t);
    int n = tm ? (int)strftime(line, sizeof(line), "[%Y-%m-%d %H:%M:%S] ", tm) : 0;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line + n, sizeof(line) - n, fmt, ap);
    va_end(ap);
    LightLock_Lock(&s_lock);
    FILE* f = fopen(LOG_PATH, "a");
    if (f) {
        fprintf(f, "%s\n", line);
        fclose(f);
    }
    LightLock_Unlock(&s_lock);
}
