#include "ui/anim.h"

float ease_out_cubic(float t) {
    t = CLAMP(t, 0.0f, 1.0f) - 1.0f;
    return t * t * t + 1.0f;
}

float ease_in_out_sine(float t) {
    t = CLAMP(t, 0.0f, 1.0f);
    return -(cosf(M_PI * t) - 1.0f) * 0.5f;
}

float ease_out_back(float t) {
    t = CLAMP(t, 0.0f, 1.0f);
    const float c1 = 1.70158f, c3 = c1 + 1.0f;
    float u = t - 1.0f;
    return 1.0f + c3 * u * u * u + c1 * u * u;
}

float ease_out_elastic(float t) {
    t = CLAMP(t, 0.0f, 1.0f);
    if (t == 0.0f || t == 1.0f) return t;
    return powf(2.0f, -10.0f * t) * sinf((t * 10.0f - 0.75f) * (2.0f * M_PI / 3.0f)) + 1.0f;
}

float approach(float cur, float target, float speed, float dt) {
    float k = 1.0f - expf(-speed * dt);
    float v = cur + (target - cur) * k;
    if (fabsf(target - v) < 0.01f) v = target;
    return v;
}

void spring_step(Spring* s, float target, float stiffness, float damping, float dt) {
    // semi-implicit Euler, sub-stepped for stability at low frame rates
    int steps = 2;
    float h = dt / steps;
    for (int i = 0; i < steps; i++) {
        float f = -stiffness * (s->v - target) - damping * s->vel;
        s->vel += f * h;
        s->v += s->vel * h;
    }
}

void pop_start(Pop* p) {
    p->t = 0.0f;
    p->active = true;
}

float pop_scale(Pop* p, float dt) {
    if (!p->active) return 1.0f;
    p->t += dt;
    const float dur = 0.32f;
    if (p->t >= dur) {
        p->active = false;
        return 1.0f;
    }
    float t = p->t / dur;
    // squash down quickly then overshoot back up
    if (t < 0.25f) return 1.0f - 0.12f * (t / 0.25f);
    return 0.88f + 0.12f * ease_out_elastic((t - 0.25f) / 0.75f);
}
