#pragma once
#include "common.h"
#include "sprites.h"

enum { ALIGN_LEFT = 0, ALIGN_CENTER = 1, ALIGN_RIGHT = 2 };

extern C3D_RenderTarget* g_top_l;
extern C3D_RenderTarget* g_top_r;
extern C3D_RenderTarget* g_bot;
extern C2D_SpriteSheet g_sprites;
extern float g_time;   // seconds since start
extern float g_dt;     // frame delta in seconds (clamped)
extern float g_eye;    // -1 left eye, +1 right eye, 0 bottom screen
extern float g_slider; // 3D slider 0..1
extern u64 g_frame;

void gfx_init(void);
void gfx_exit(void);
void gfx_begin_frame(void);
void gfx_end_frame(void);
void gfx_begin_top(int eye);
void gfx_begin_bottom(void);

// x offset for an element at the given stereo depth (positive pops out)
static inline float stereo(float depth) {
    return -g_eye * depth * g_slider;
}

void draw_rect(float x, float y, float w, float h, u32 c);
void draw_grad_v(float x, float y, float w, float h, u32 top, u32 bottom);
void draw_grad_h(float x, float y, float w, float h, u32 left, u32 right);
void draw_rrect(float x, float y, float w, float h, float r, u32 c);
void draw_rrect_grad(float x, float y, float w, float h, float r, u32 top, u32 bottom);
void draw_rrect_outline(float x, float y, float w, float h, float r, float t, u32 c);
void draw_shadow(float x, float y, float w, float h, float r, float strength);
void draw_circle(float cx, float cy, float r, u32 c);
void draw_line(float x0, float y0, float x1, float y1, float t, u32 c);
void draw_sprite(int idx, float x, float y, float size, u32 tint);
void draw_sprite_c(int idx, float cx, float cy, float size, u32 tint);
void draw_sprite_rot(int idx, float cx, float cy, float size, float angle, u32 tint);
void draw_image(const C2D_Image* img, float x, float y, float w, float h, float alpha);
void draw_image_rounded_bg(const C2D_Image* img, float x, float y, float w, float h, float r, u32 bg, float alpha);
void draw_shimmer(float x, float y, float w, float h, float r);
void draw_progress(float x, float y, float w, float h, float p, u32 bg, u32 fg);
void draw_spinner(float cx, float cy, float r, u32 c);
// Same spinner, with a soft tick on every step (use for the main loading indicator on screen).
void draw_spinner_ticking(float cx, float cy, float r, u32 c);
void draw_check(float x, float y, float s, bool on);
void draw_pill(const char* text, float x, float y, float size, u32 bg, u32 fg);

float text_width(const char* s, float size);
float text_height(float size);
float draw_text(const char* s, float x, float y, float size, u32 color, int align);
float draw_text_clip(const char* s, float x, float y, float size, u32 color, float max_w, int align);
float draw_text_wrap(const char* s, float x, float y, float size, u32 color, float width, int max_lines);
float text_wrap_height(const char* s, float size, float width);

// Pre-wrapped text so long descriptions aren't re-measured every frame.
typedef struct {
    char** lines;
    int count;
    float size;
    float line_h;
} WrappedText;

void wrap_text(WrappedText* wt, const char* s, float size, float width);
void wrap_free(WrappedText* wt);
void draw_wrapped(const WrappedText* wt, float x, float y, u32 color, float clip_top, float clip_bottom);

// Scissor in screen coordinates (handles the rotated framebuffer).
void gfx_scissor(float x, float y, float w, float h, bool top);
void gfx_scissor_off(void);
