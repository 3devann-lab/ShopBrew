#pragma once
#include "common.h"

// Inertial touch scroller with rubber-band edges.
typedef struct {
    float pos, vel;
    float max;        // content size minus viewport (>= 0)
    float target;
    bool has_target;
    bool grabbed;
} Scroller;

// region: the touch area that drives this scroller; horizontal selects the axis.
void scroller_update(Scroller* s, float rx, float ry, float rw, float rh, bool horizontal);
void scroller_set_max(Scroller* s, float content, float view);
void scroller_ensure_visible(Scroller* s, float start, float end, float view);
bool scroller_is_moving(const Scroller* s);
