#pragma once
#include "common.h"

float ease_out_cubic(float t);
float ease_in_out_sine(float t);
float ease_out_back(float t);
float ease_out_elastic(float t);
// frame-rate independent exponential approach
float approach(float cur, float target, float speed, float dt);

typedef struct {
    float v, vel;
} Spring;

void spring_step(Spring* s, float target, float stiffness, float damping, float dt);

// Bouncy "pop" scale: call pop_start() on tap, pop_scale() each frame.
typedef struct {
    float t;
    bool active;
} Pop;

void pop_start(Pop* p);
float pop_scale(Pop* p, float dt);
