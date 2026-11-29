#include "ui/blockfill.h"
#include "audio/audio.h"
#include "theme/theme.h"
#include "ui/anim.h"
#include "ui/gfx.h"

#define GRID 6
#define N (GRID * GRID)
#define POOL 16
#define POP_TIME 0.22f
#define SHINE_TIME 0.8f

struct BlockFill {
    u32 key;
    u64 used;
    float t[N];       // seconds since the block appeared, < 0 = hidden
    float done_t;     // seconds since complete, < 0 = not complete
    float last_progress;
    u64 frame;
};

static BlockFill s_pool[POOL];
static float s_thr[N];
static bool s_init;
static u64 s_last_pip;

static void init_order(void) {
    // fill bottom-up, shuffled within a row, deterministic
    float key[N];
    u32 seed = 0x5B5B37u;
    for (int i = 0; i < N; i++) {
        seed = seed * 1664525u + 1013904223u;
        int row = i / GRID;
        key[i] = (GRID - 1 - row) + (seed >> 8) / (float)(1 << 24) * 0.95f;
    }
    for (int i = 0; i < N; i++) {
        int rank = 0;
        for (int j = 0; j < N; j++)
            if (key[j] < key[i] || (key[j] == key[i] && j < i)) rank++;
        s_thr[i] = (rank + 1) / (float)N;
    }
    s_init = true;
}

static void reset(BlockFill* bf, u32 key) {
    bf->key = key;
    for (int i = 0; i < N; i++) bf->t[i] = -1.0f;
    bf->done_t = -1.0f;
    bf->last_progress = 0;
}

BlockFill* blockfill_get(u32 key) {
    if (!s_init) init_order();
    BlockFill* lru = &s_pool[0];
    for (int i = 0; i < POOL; i++) {
        if (s_pool[i].key == key && s_pool[i].used) {
            s_pool[i].used = g_frame + 1;
            return &s_pool[i];
        }
        if (s_pool[i].used < lru->used) lru = &s_pool[i];
    }
    reset(lru, key);
    lru->used = g_frame + 1;
    return lru;
}

bool blockfill_celebrating(BlockFill* bf) {
    return bf && bf->done_t >= 0 && bf->done_t < SHINE_TIME + 0.4f;
}

void blockfill_draw(BlockFill* bf, const C2D_Image* img, float x, float y, float size, float progress, u32 fallback, bool sound) {
    if (!bf) return;
    progress = CLAMP(progress, 0.0f, 1.0f);
    if (progress + 0.05f < bf->last_progress) reset(bf, bf->key);  // restarted download
    bf->last_progress = progress;
    // the top screen draws once per eye: only advance the animation once per frame
    bool step = bf->frame != g_frame;
    bf->frame = g_frame;
    float dt = step ? g_dt : 0.0f;
    float cs = size / GRID;

    // empty slots
    u32 slot = color_alpha(g_theme.card_border, 0.7f);
    for (int i = 0; i < N; i++) {
        if (bf->t[i] >= POP_TIME) continue;
        int bx = i % GRID, by = i / GRID;
        draw_rect(x + bx * cs + 1, y + by * cs + 1, cs - 2, cs - 2, slot);
    }

    bool popped = false;
    for (int i = 0; i < N; i++) {
        if (step && bf->t[i] < 0 && progress >= s_thr[i]) {
            bf->t[i] = 0;
            popped = true;
        }
        if (bf->t[i] < 0) continue;
        bf->t[i] += dt;
        float k = bf->t[i] >= POP_TIME ? 1.0f : ease_out_back(bf->t[i] / POP_TIME);
        int bx = i % GRID, by = i / GRID;
        float s = cs * k;
        float drop = bf->t[i] >= POP_TIME ? 0.0f : (1.0f - ease_out_cubic(bf->t[i] / POP_TIME)) * cs * 0.8f;
        float cx = x + bx * cs + cs / 2, cy = y + by * cs + cs / 2 - drop;
        float fx = cx - s / 2, fy = cy - s / 2;
        if (img && img->subtex) {
            const Tex3DS_SubTexture* st = img->subtex;
            Tex3DS_SubTexture sub;
            sub.width = (u16)(st->width / GRID);
            sub.height = (u16)(st->height / GRID);
            sub.left = st->left + (st->right - st->left) * bx / GRID;
            sub.right = st->left + (st->right - st->left) * (bx + 1) / GRID;
            sub.top = st->top + (st->bottom - st->top) * by / GRID;
            sub.bottom = st->top + (st->bottom - st->top) * (by + 1) / GRID;
            C2D_Image piece = {img->tex, &sub};
            float scale = s / (st->width / (float)GRID);
            C2D_DrawImageAt(piece, fx, fy, 0.5f, NULL, scale, scale);
        } else {
            draw_rect(fx, fy, s, s, color_lerp(fallback, C2D_Color32(255, 255, 255, 255), (by % 2) * 0.12f));
        }
    }
    if (popped && sound && osGetTime() - s_last_pip > 45) {
        s_last_pip = osGetTime();
        audio_play_pitch(SFX_BLOCK, 0.85f + 0.65f * progress);
    }

    if (progress >= 1.0f && bf->done_t < 0) bf->done_t = 0;
    if (bf->done_t >= 0) {
        bf->done_t += dt;
        float t = bf->done_t / SHINE_TIME;
        if (t < 1.0f) {
            // diagonal-ish shine sweeping across the finished icon
            float bw = size * 0.35f;
            float sx = x - bw + (size + bw) * ease_in_out_sine(t);
            float l = MAX(sx, x), r = MIN(sx + bw, x + size);
            if (r > l) {
                u32 hi = C2D_Color32(255, 255, 255, 150), lo = C2D_Color32(255, 255, 255, 0);
                float mid = (l + r) / 2;
                draw_grad_h(l, y, mid - l, size, lo, hi);
                draw_grad_h(mid, y, r - mid, size, hi, lo);
            }
        }
    }
}
