#pragma once
#include "common.h"

typedef struct {
    u32 down, held, up, repeat;
    bool touching, touch_down, touch_up;
    bool tap;          // released without moving much
    bool dragging;     // moved beyond the tap threshold
    float x, y;        // current touch position
    float sx, sy;      // where the touch started
    float dx, dy;      // movement since last frame
    float vx, vy;      // smoothed velocity (px/s)
    float hold_time;
    bool consumed;
} Input;

extern Input g_in;

void input_update(void);
bool touch_inside(float x, float y, float w, float h);
bool touch_started_inside(float x, float y, float w, float h);
// true once when a tap is released inside the rect; consumes the tap
bool tap_inside(float x, float y, float w, float h);
// held but not dragging: for pressed-state visuals
bool press_inside(float x, float y, float w, float h);
void input_consume(void);
