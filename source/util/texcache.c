#include "util/texcache.h"
#include "util/jobs.h"
#include "util/util.h"
#include "net/http.h"
#include "ui/gfx.h"
#include "stb_image.h"

#define SLOTS 40
#define MAX_TEX_W 512
#define MAX_TEX_H 256

enum { ST_EMPTY, ST_LOADING, ST_READY, ST_FAILED };

typedef struct {
    u32 hash;
    char key[256];
    int state;
    u64 last_used;
    C3D_Tex tex;
    Tex3DS_SubTexture sub;
    C2D_Image img;
    bool has_tex;
    int gen;
} Slot;

typedef struct {
    int slot, gen;
    char key[256];
    void* pixels;
    int w, h, tw, th;
    GPU_TEXCOLOR fmt;
} LoadJob;

static Slot s_slots[SLOTS];
static int s_loading;

void texcache_init(void) {
    memset(s_slots, 0, sizeof(s_slots));
}

static void free_slot(Slot* s) {
    if (s->has_tex) C3D_TexDelete(&s->tex);
    s->has_tex = false;
    s->state = ST_EMPTY;
    s->key[0] = 0;
    s->hash = 0;
    s->gen++;
}

void texcache_clear(void) {
    for (int i = 0; i < SLOTS; i++)
        if (s_slots[i].state != ST_LOADING) free_slot(&s_slots[i]);
}

void texcache_exit(void) {
    for (int i = 0; i < SLOTS; i++) free_slot(&s_slots[i]);
}

static Slot* find(const char* key, u32 h) {
    for (int i = 0; i < SLOTS; i++)
        if (s_slots[i].state != ST_EMPTY && s_slots[i].hash == h && !strcmp(s_slots[i].key, key)) return &s_slots[i];
    return NULL;
}

static Slot* alloc_slot(void) {
    Slot* best = NULL;
    for (int i = 0; i < SLOTS; i++) {
        Slot* s = &s_slots[i];
        if (s->state == ST_EMPTY) return s;
        if (s->state == ST_LOADING || s->last_used >= g_frame - 1) continue;
        if (!best || s->last_used < best->last_used) best = s;
    }
    if (best) free_slot(best);
    return best;
}

static u32 pow2(u32 v) {
    u32 p = 8;
    while (p < v) p <<= 1;
    return p;
}

static void load_work(void* arg) {
    LoadJob* j = arg;
    unsigned char* data = NULL;
    size_t size = 0;
    if (str_starts_with(j->key, "http")) {
        char* buf = NULL;
        if (R_SUCCEEDED(http_get_buffer(j->key, &buf, &size, 4 * 1024 * 1024, NULL))) data = (unsigned char*)buf;
    } else {
        data = file_read_all(j->key, &size);
    }
    if (!data) return;
    int w, h, comp;
    unsigned char* rgba = stbi_load_from_memory(data, (int)size, &w, &h, &comp, 4);
    free(data);
    if (!rgba) return;

    // downscale (nearest, integer step) to fit the texture limits
    int step = 1;
    while (w / step > MAX_TEX_W || h / step > MAX_TEX_H * 2) step++;
    int dw = w / step, dh = h / step;
    if (dh > 512) dh = 512;
    u32 tw = pow2(dw), th = pow2(dh);
    bool alpha = comp == 4 || comp == 2;
    j->fmt = alpha ? GPU_RGBA8 : GPU_RGB565;
    size_t bpp = alpha ? 4 : 2;
    void* px = calloc(tw * th, bpp);
    if (!px) {
        stbi_image_free(rgba);
        return;
    }
    for (int y = 0; y < dh; y++) {
        const unsigned char* row = rgba + (size_t)(y * step) * w * 4;
        for (int x = 0; x < dw; x++) {
            const unsigned char* p = row + (size_t)x * step * 4;
            u32 o = tex_offset(x, y, tw);
            if (alpha) {
                u8* d = (u8*)px + o * 4;
                d[0] = p[3];
                d[1] = p[2];
                d[2] = p[1];
                d[3] = p[0];
            } else {
                ((u16*)px)[o] = ((p[0] >> 3) << 11) | ((p[1] >> 2) << 5) | (p[2] >> 3);
            }
        }
    }
    stbi_image_free(rgba);
    j->pixels = px;
    j->w = dw;
    j->h = dh;
    j->tw = tw;
    j->th = th;
}

static void load_done(void* arg) {
    LoadJob* j = arg;
    s_loading--;
    Slot* s = &s_slots[j->slot];
    if (s->gen != j->gen || s->state != ST_LOADING) {
        free(j->pixels);
        free(j);
        return;
    }
    if (!j->pixels || !C3D_TexInit(&s->tex, j->tw, j->th, j->fmt)) {
        s->state = ST_FAILED;
        free(j->pixels);
        free(j);
        return;
    }
    memcpy(s->tex.data, j->pixels, s->tex.size);
    C3D_TexFlush(&s->tex);
    C3D_TexSetFilter(&s->tex, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&s->tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    s->sub = (Tex3DS_SubTexture){(u16)j->w, (u16)j->h, 0.0f, 1.0f, (float)j->w / j->tw, 1.0f - (float)j->h / j->th};
    s->img.tex = &s->tex;
    s->img.subtex = &s->sub;
    s->has_tex = true;
    s->state = ST_READY;
    free(j->pixels);
    free(j);
}

const C2D_Image* texcache_image(const char* key) {
    if (!key || !*key) return NULL;
    u32 h = str_hash(key);
    Slot* s = find(key, h);
    if (s) {
        s->last_used = g_frame;
        return s->state == ST_READY ? &s->img : NULL;
    }
    if (s_loading >= 4) return NULL;  // throttle concurrent loads
    s = alloc_slot();
    if (!s) return NULL;
    str_copy(s->key, key, sizeof(s->key));
    s->hash = h;
    s->state = ST_LOADING;
    s->last_used = g_frame;
    LoadJob* j = calloc(1, sizeof(LoadJob));
    if (!j) {
        s->state = ST_FAILED;
        return NULL;
    }
    j->slot = s - s_slots;
    j->gen = s->gen;
    str_copy(j->key, key, sizeof(j->key));
    s_loading++;
    jobs_submit(load_work, load_done, j);
    return NULL;
}

bool texcache_failed(const char* key) {
    Slot* s = find(key, str_hash(key));
    return s && s->state == ST_FAILED;
}

const C2D_Image* texcache_smdh(const char* key, const u16* icon48) {
    u32 h = str_hash(key);
    Slot* s = find(key, h);
    if (s) {
        s->last_used = g_frame;
        return s->state == ST_READY ? &s->img : NULL;
    }
    if (!icon48) return NULL;
    s = alloc_slot();
    if (!s) return NULL;
    if (!C3D_TexInit(&s->tex, 64, 64, GPU_RGB565)) return NULL;
    str_copy(s->key, key, sizeof(s->key));
    s->hash = h;
    s->last_used = g_frame;
    u16* dst = s->tex.data;
    memset(dst, 0, s->tex.size);
    // SMDH icons are already 8x8-tiled; copy each row of 6 tiles into the 8-tile-wide texture.
    for (int ty = 0; ty < 6; ty++) memcpy(dst + ty * 8 * 64, icon48 + ty * 6 * 64, 6 * 64 * sizeof(u16));
    C3D_TexFlush(&s->tex);
    C3D_TexSetFilter(&s->tex, GPU_LINEAR, GPU_LINEAR);
    s->sub = (Tex3DS_SubTexture){48, 48, 0.0f, 1.0f, 0.75f, 0.25f};
    s->img.tex = &s->tex;
    s->img.subtex = &s->sub;
    s->has_tex = true;
    s->state = ST_READY;
    return &s->img;
}

void texcache_frame_end(void) {
}
