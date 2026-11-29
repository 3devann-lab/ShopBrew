#pragma once
#include "common.h"

bool bag3d_init(void);
void bag3d_exit(void);
// Draws the bag on the current top-screen target. cx/cy: screen position in pixels,
// height: approximate on-screen height in pixels.
void bag3d_draw(float cx, float cy, float height, float yaw, float bob, float depth);
