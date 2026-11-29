#include "ui/gfx.h"
#include "theme/theme.h"
#include "audio/audio.h"

C3D_RenderTarget* g_top_l;
C3D_RenderTarget* g_top_r;
C3D_RenderTarget* g_bot;
C2D_SpriteSheet g_sprites;
float g_time, g_dt = 1.0f / 60.0f, g_eye, g_slider;
u64 g_frame;

static C2D_TextBuf s_textbuf;
static C2D_TextBuf s_measurebuf;
static u64 s_last_tick;

void gfx_init(void) {
    gfxInitDefault();
    gfxSet3D(true);
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 2);
    C2D_Init(8192);
    C2D_Prepare();
    g_top_l = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    g_top_r = C2D_CreateScreenTarget(GFX_TOP, GFX_RIGHT);
    g_bot = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    s_textbuf = C2D_TextBufNew(12288);
    s_measurebuf = C2D_TextBufNew(1024);
    g_sprites = C2D_SpriteSheetLoad("romfs:/gfx/sprites.t3x");
    s_last_tick = svcGetSystemTick();
}

void gfx_exit(void) {
    if (g_sprites) C2D_SpriteSheetFree(g_sprites);
    C2D_TextBufDelete(s_textbuf);
    C2D_TextBufDelete(s_measurebuf);
    C2D_Fini();
    C3D_Fini();
    gfxExit();
}

void gfx_begin_frame(void) {
    u64 now = svcGetSystemTick();
    float dt = (float)(now - s_last_tick) / (float)SYSCLOCK_ARM11;
    s_last_tick = now;
    g_dt = CLAMP(dt, 1.0f / 240.0f, 1.0f / 20.0f);
    g_time += g_dt;
    g_frame++;
    g_slider = osGet3DSliderState();
    C2D_TextBufClear(s_textbuf);
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
}

void gfx_end_frame(void) {
    C3D_FrameEnd(0);
}

void gfx_begin_top(int eye) {
    g_eye = eye == 0 ? -1.0f : 1.0f;
    C3D_RenderTarget* t = eye == 0 ? g_top_l : g_top_r;
    C2D_TargetClear(t, g_theme.bg_top);
    C2D_SceneBegin(t);
    C2D_ViewReset();
}

void gfx_begin_bottom(void) {
    g_eye = 0.0f;
    C2D_TargetClear(g_bot, g_theme.bg_bottom);
    C2D_SceneBegin(g_bot);
    C2D_ViewReset();
}

void draw_rect(float x, float y, float w, float h, u32 c) {
    if (w <= 0 || h <= 0) return;
    C2D_DrawRectSolid(x, y, 0.5f, w, h, c);
}

void draw_grad_v(float x, float y, float w, float h, u32 top, u32 bottom) {
    C2D_DrawRectangle(x, y, 0.5f, w, h, top, top, bottom, bottom);
}

void draw_grad_h(float x, float y, float w, float h, u32 left, u32 right) {
    C2D_DrawRectangle(x, y, 0.5f, w, h, left, right, left, right);
}

void draw_circle(float cx, float cy, float r, u32 c) {
    if (r <= 0) return;
    C2D_DrawCircleSolid(cx, cy, 0.5f, r, c);
}

// Quarter-circle fan; corner = centre of the arc, a0 = start angle.
static void corner_fan(float cx, float cy, float r, float a0, u32 c_center, u32 c_edge) {
    const int seg = 5;
    float step = (float)M_PI_2 / seg;
    float px = cx + cosf(a0) * r, py = cy + sinf(a0) * r;
    for (int i = 1; i <= seg; i++) {
        float a = a0 + step * i;
        float nx = cx + cosf(a) * r, ny = cy + sinf(a) * r;
        C2D_DrawTriangle(cx, cy, c_center, px, py, c_edge, nx, ny, c_edge, 0.5f);
        px = nx;
        py = ny;
    }
}

void draw_rrect(float x, float y, float w, float h, float r, u32 c) {
    r = MIN(r, MIN(w, h) * 0.5f);
    if (r < 0.5f) {
        draw_rect(x, y, w, h, c);
        return;
    }
    if ((c >> 24) == 0xFF) {
        // opaque: overlapping circles are invisible and cheaper
        draw_rect(x + r, y, w - 2 * r, h, c);
        draw_rect(x, y + r, r, h - 2 * r, c);
        draw_rect(x + w - r, y + r, r, h - 2 * r, c);
        C2D_DrawEllipseSolid(x, y, 0.5f, 2 * r, 2 * r, c);
        C2D_DrawEllipseSolid(x + w - 2 * r, y, 0.5f, 2 * r, 2 * r, c);
        C2D_DrawEllipseSolid(x, y + h - 2 * r, 0.5f, 2 * r, 2 * r, c);
        C2D_DrawEllipseSolid(x + w - 2 * r, y + h - 2 * r, 0.5f, 2 * r, 2 * r, c);
        return;
    }
    if ((c >> 24) == 0) return;
    // translucent: non-overlapping pieces so alpha stays uniform
    draw_rect(x + r, y, w - 2 * r, h, c);
    draw_rect(x, y + r, r, h - 2 * r, c);
    draw_rect(x + w - r, y + r, r, h - 2 * r, c);
    corner_fan(x + r, y + r, r, (float)M_PI, c, c);
    corner_fan(x + w - r, y + r, r, (float)(M_PI * 1.5), c, c);
    corner_fan(x + w - r, y + h - r, r, 0.0f, c, c);
    corner_fan(x + r, y + h - r, r, (float)M_PI_2, c, c);
}

void draw_rrect_grad(float x, float y, float w, float h, float r, u32 top, u32 bottom) {
    r = MIN(r, MIN(w, h) * 0.5f);
    float t = r / h;
    u32 ct = color_lerp(top, bottom, t), cb = color_lerp(top, bottom, 1 - t);
    draw_grad_v(x, y + r, w, h - 2 * r, ct, cb);
    draw_grad_v(x + r, y, w - 2 * r, r, top, ct);
    draw_grad_v(x + r, y + h - r, w - 2 * r, r, cb, bottom);
    corner_fan(x + r, y + r, r, (float)M_PI, ct, color_lerp(top, ct, 0.3f));
    corner_fan(x + w - r, y + r, r, (float)(M_PI * 1.5), ct, color_lerp(top, ct, 0.3f));
    corner_fan(x + w - r, y + h - r, r, 0.0f, cb, color_lerp(bottom, cb, 0.3f));
    corner_fan(x + r, y + h - r, r, (float)M_PI_2, cb, color_lerp(bottom, cb, 0.3f));
}

void draw_rrect_outline(float x, float y, float w, float h, float r, float t, u32 c) {
    draw_rrect(x, y, w, h, r, c);
    // caller draws the fill on top; this keeps the outline exact with no extra geometry
    (void)t;
}

void draw_shadow(float x, float y, float w, float h, float r, float strength) {
    u32 base = g_theme.shadow;
    for (int i = 2; i >= 1; i--) {
        float g = i * 2.2f;
        draw_rrect(x - g * 0.5f, y - g * 0.3f + 2.0f, w + g, h + g, r + g, color_alpha(base, 0.09f * strength));
    }
}

void draw_line(float x0, float y0, float x1, float y1, float t, u32 c) {
    C2D_DrawLine(x0, y0, c, x1, y1, c, t, 0.5f);
}

static C2D_ImageTint make_tint(u32 tint) {
    C2D_ImageTint t;
    C2D_PlainImageTint(&t, tint, 1.0f);
    // keep the glyph's own alpha but scale by tint alpha
    float a = ((tint >> 24) & 0xFF) / 255.0f;
    for (int i = 0; i < 4; i++) {
        t.corners[i].color = (tint & 0x00FFFFFF) | ((u32)(255 * a) << 24);
        t.corners[i].blend = 1.0f;
    }
    return t;
}

void draw_sprite(int idx, float x, float y, float size, u32 tint) {
    if (!g_sprites) return;
    C2D_Image img = C2D_SpriteSheetGetImage(g_sprites, idx);
    C2D_ImageTint t = make_tint(tint);
    float s = size / img.subtex->width;
    C2D_DrawImageAt(img, x, y, 0.5f, &t, s, s);
}

void draw_sprite_c(int idx, float cx, float cy, float size, u32 tint) {
    draw_sprite(idx, cx - size * 0.5f, cy - size * 0.5f, size, tint);
}

void draw_sprite_rot(int idx, float cx, float cy, float size, float angle, u32 tint) {
    if (!g_sprites) return;
    C2D_Image img = C2D_SpriteSheetGetImage(g_sprites, idx);
    C2D_ImageTint t = make_tint(tint);
    float s = size / img.subtex->width;
    C2D_DrawImageAtRotated(img, cx, cy, 0.5f, angle, &t, s, s);
}

void draw_image(const C2D_Image* img, float x, float y, float w, float h, float alpha) {
    if (!img || !img->tex || !img->subtex) return;
    C2D_ImageTint t;
    C2D_AlphaImageTint(&t, alpha);
    C2D_DrawImageAt(*img, x, y, 0.5f, alpha < 1.0f ? &t : NULL, w / img->subtex->width, h / img->subtex->height);
}

void draw_image_rounded_bg(const C2D_Image* img, float x, float y, float w, float h, float r, u32 bg, float alpha) {
    draw_rrect(x, y, w, h, r, color_alpha(bg, alpha));
    float inset = r * 0.3f;
    draw_image(img, x + inset, y + inset, w - 2 * inset, h - 2 * inset, alpha);
}

void draw_shimmer(float x, float y, float w, float h, float r) {
    u32 base = color_lerp(g_theme.card_border, g_theme.card, 0.3f);
    draw_rrect(x, y, w, h, r, base);
    float phase = fmodf(g_time * 1.4f + x * 0.004f, 1.6f) - 0.3f;
    float bx = x + phase * w;
    float bw = w * 0.35f;
    float l = MAX(bx, x + r * 0.5f), rr = MIN(bx + bw, x + w - r * 0.5f);
    if (rr > l) {
        u32 hi = color_alpha(C2D_Color32(255, 255, 255, 255), 0.7f);
        u32 lo = color_alpha(hi, 0.0f);
        float mid = (l + rr) * 0.5f;
        draw_grad_h(l, y + 1, mid - l, h - 2, lo, hi);
        draw_grad_h(mid, y + 1, rr - mid, h - 2, hi, lo);
    }
}

void draw_progress(float x, float y, float w, float h, float p, u32 bg, u32 fg) {
    p = CLAMP(p, 0.0f, 1.0f);
    draw_rrect(x, y, w, h, h * 0.5f, bg);
    if (p > 0.0f) draw_rrect(x, y, MAX(h, w * p), h, h * 0.5f, fg);
}

// Stepping spinner: 12 rounded spokes, the bright head jumps one spoke per step.
static void spinner_impl(float cx, float cy, float r, u32 c, bool sound) {
    const int spokes = 12;
    const float step_time = 0.085f;
    int head = (int)(g_time / step_time) % spokes;
    static int last_head = -1;
    static u64 last_frame;
    static u64 last_tick;
    if (sound && audio_has_sfx(SFX_WHEEL)) {
        audio_wheel_ping();  // looping wheel sound instead of per-step ticks
    } else if (sound && head != last_head && last_frame != g_frame && osGetTime() - last_tick > 60) {
        audio_play(SFX_TICK);
        last_tick = osGetTime();
    }
    if (sound) {
        last_head = head;
        last_frame = g_frame;
    }
    for (int i = 0; i < spokes; i++) {
        int age = (head - i + spokes) % spokes;
        float alpha = age == 0 ? 1.0f : MAX(0.18f, 1.0f - age * 0.11f);
        float a = (float)i / spokes * 2.0f * (float)M_PI - (float)M_PI_2;
        float d = r * 0.62f;
        float px = cx + cosf(a) * d, py = cy + sinf(a) * d;
        float dot = r * (age == 0 ? 0.24f : 0.19f);
        draw_circle(px, py, dot, color_alpha(c, alpha));
    }
}

void draw_spinner(float cx, float cy, float r, u32 c) {
    spinner_impl(cx, cy, r, c, false);
}

void draw_spinner_ticking(float cx, float cy, float r, u32 c) {
    spinner_impl(cx, cy, r, c, true);
}

void draw_check(float x, float y, float s, bool on) {
    if (on) {
        draw_rrect(x, y, s, s, s * 0.3f, g_theme.accent);
        draw_sprite_c(sprites_check_idx, x + s * 0.5f, y + s * 0.5f, s * 0.75f, C2D_Color32(255, 255, 255, 255));
    } else {
        draw_rrect(x, y, s, s, s * 0.3f, g_theme.card_border);
        draw_rrect(x + 2, y + 2, s - 4, s - 4, s * 0.25f, g_theme.card);
    }
}

void draw_pill(const char* text, float x, float y, float size, u32 bg, u32 fg) {
    float w = text_width(text, size) + 12;
    float h = text_height(size) + 2;
    draw_rrect(x, y, w, h, h * 0.5f, bg);
    draw_text(text, x + 6, y + 1, size, fg, ALIGN_LEFT);
}

static void parse(C2D_Text* t, C2D_TextBuf buf, const char* s) {
    C2D_TextParse(t, buf, s);
}

float text_width(const char* s, float size) {
    if (!s || !*s) return 0;
    C2D_TextBufClear(s_measurebuf);
    C2D_Text t;
    parse(&t, s_measurebuf, s);
    float w, h;
    C2D_TextGetDimensions(&t, size, size, &w, &h);
    return w;
}

float text_height(float size) {
    return 30.0f * size;
}

float draw_text(const char* s, float x, float y, float size, u32 color, int align) {
    if (!s || !*s) return 0;
    C2D_Text t;
    parse(&t, s_textbuf, s);
    float w, h;
    C2D_TextGetDimensions(&t, size, size, &w, &h);
    if (align == ALIGN_CENTER) x -= w * 0.5f;
    else if (align == ALIGN_RIGHT) x -= w;
    C2D_DrawText(&t, C2D_WithColor, x, y, 0.5f, size, size, color);
    return w;
}

static size_t utf8_next(const char* s, size_t i) {
    if (!s[i]) return i;
    i++;
    while (s[i] && ((u8)s[i] & 0xC0) == 0x80) i++;
    return i;
}

static float prefix_width(const char* s, size_t n, float size, const char* suffix) {
    char buf[512];
    n = MIN(n, sizeof(buf) - 8);
    memcpy(buf, s, n);
    buf[n] = 0;
    if (suffix) strcat(buf, suffix);
    return text_width(buf, size);
}

float draw_text_clip(const char* s, float x, float y, float size, u32 color, float max_w, int align) {
    if (!s || !*s) return 0;
    if (text_width(s, size) <= max_w) return draw_text(s, x, y, size, color, align);
    // binary search over whole UTF-8 characters (byte offsets could land mid-character)
    size_t bounds[256];
    int nb = 0;
    size_t i = 0;
    while (s[i] && nb < 255 && i < 500) {
        bounds[nb++] = i;
        i = utf8_next(s, i);
    }
    bounds[nb] = i;
    int lo = 0, hi = nb;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (prefix_width(s, bounds[mid], size, "\xE2\x80\xA6") <= max_w) lo = mid;
        else hi = mid - 1;
    }
    char buf[512];
    size_t n = MIN(bounds[lo], sizeof(buf) - 8);
    memcpy(buf, s, n);
    strcpy(buf + n, "\xE2\x80\xA6");
    return draw_text(buf, x, y, size, color, align);
}

// How many bytes of p[0..seg) fit on one line: whole words where possible, otherwise as many
// whole characters as fit (so long words and scripts without spaces still wrap). Always > 0.
static size_t fit_line(const char* p, size_t seg, float size, float width) {
    size_t used = 0, best = 0;
    while (used < seg) {
        size_t next = used;
        while (next < seg && p[next] == ' ') next++;
        while (next < seg && p[next] != ' ') next++;
        if (prefix_width(p, next, size, NULL) > width) {
            if (best > 0) return best;
            // a single word wider than the line: break it by characters
            size_t c = 0, fit = 0;
            while (c < next) {
                size_t nc = utf8_next(p, c);
                if (nc > next) nc = next;
                if (prefix_width(p, nc, size, NULL) > width && fit > 0) break;
                fit = nc;
                c = nc;
            }
            return fit ? fit : utf8_next(p, 0);
        }
        best = next;
        used = next;
        if (next > 480) break;
    }
    return best ? best : MIN(seg, utf8_next(p, 0));
}

// Splits s into lines; calls emit(line, len, user) for each. Returns the number of lines.
static int layout_lines(const char* s, float size, float width, int max_lines, void (*emit)(const char*, size_t, bool, void*), void* user) {
    int lines = 0;
    const char* p = s;
    while (*p) {
        if (max_lines > 0 && lines >= max_lines) break;
        const char* nl = strchr(p, '\n');
        size_t seg = nl ? (size_t)(nl - p) : strlen(p);
        size_t take = seg ? fit_line(p, seg, size, width) : 0;
        bool more = take < seg || nl;
        if (emit) emit(p, take, more && max_lines > 0 && lines == max_lines - 1, user);
        lines++;
        p += take;
        while (*p == ' ') p++;
        if (take >= seg) {
            if (nl) p = nl + 1;
            else break;
        }
    }
    return lines;
}

typedef struct {
    float x, y, size, width, line_h;
    u32 color;
} DrawCtx;

static void emit_draw(const char* line, size_t len, bool last, void* user) {
    DrawCtx* c = user;
    char buf[512];
    len = MIN(len, sizeof(buf) - 1);
    memcpy(buf, line, len);
    buf[len] = 0;
    if (last) draw_text_clip(buf, c->x, c->y, c->size, c->color, c->width - 4, ALIGN_LEFT);
    else draw_text(buf, c->x, c->y, c->size, c->color, ALIGN_LEFT);
    c->y += c->line_h;
}

float draw_text_wrap(const char* s, float x, float y, float size, u32 color, float width, int max_lines) {
    if (!s || !*s) return 0;
    DrawCtx c = {x, y, size, width, text_height(size), color};
    int n = layout_lines(s, size, width, max_lines, emit_draw, &c);
    return n * c.line_h;
}

float text_wrap_height(const char* s, float size, float width) {
    if (!s || !*s) return 0;
    return layout_lines(s, size, width, 0, NULL, NULL) * text_height(size);
}

typedef struct {
    WrappedText* wt;
    int cap;
} WrapCtx;

static void emit_store(const char* line, size_t len, bool last, void* user) {
    WrapCtx* c = user;
    WrappedText* wt = c->wt;
    if (!wt->lines) return;
    if (wt->count == c->cap) {
        int ncap = c->cap * 2;
        char** n = realloc(wt->lines, ncap * sizeof(char*));
        if (!n) return;
        wt->lines = n;
        c->cap = ncap;
    }
    char* l = malloc(len + 1);
    if (!l) return;
    memcpy(l, line, len);
    l[len] = 0;
    if (len && l[len - 1] == '\r') l[len - 1] = 0;
    wt->lines[wt->count++] = l;
}

void wrap_text(WrappedText* wt, const char* s, float size, float width) {
    memset(wt, 0, sizeof(*wt));
    wt->size = size;
    wt->line_h = text_height(size);
    if (!s) return;
    WrapCtx c = {wt, 16};
    wt->lines = malloc(c.cap * sizeof(char*));
    layout_lines(s, size, width, 0, emit_store, &c);
}

void wrap_free(WrappedText* wt) {
    for (int i = 0; i < wt->count; i++) free(wt->lines[i]);
    free(wt->lines);
    memset(wt, 0, sizeof(*wt));
}

void draw_wrapped(const WrappedText* wt, float x, float y, u32 color, float clip_top, float clip_bottom) {
    for (int i = 0; i < wt->count; i++) {
        float ly = y + i * wt->line_h;
        if (ly + wt->line_h < clip_top) continue;
        if (ly > clip_bottom) break;
        draw_text(wt->lines[i], x, ly, wt->size, color, ALIGN_LEFT);
    }
}

void gfx_scissor(float x, float y, float w, float h, bool top) {
    C2D_Flush();
    u32 sw = top ? TOP_W : BOT_W;
    int l = SCR_H - (int)(y + h), t = (int)sw - (int)(x + w), r = SCR_H - (int)y, b = (int)sw - (int)x;
    C3D_SetScissor(GPU_SCISSOR_NORMAL, MAX(0, l), MAX(0, t), MAX(0, r), MAX(0, b));
}

void gfx_scissor_off(void) {
    C2D_Flush();
    C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
}
