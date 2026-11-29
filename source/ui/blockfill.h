#pragma once
#include "common.h"

// Download "build-up" animation: the app icon assembles itself from blocks as progress grows.
typedef struct BlockFill BlockFill;

// Per-icon animation state from a small LRU pool (key = any stable id, e.g. a hash of the app).
BlockFill* blockfill_get(u32 key);
void blockfill_draw(BlockFill* bf, const C2D_Image* img, float x, float y, float size, float progress, u32 fallback, bool sound);
// true for a short while after the fill completed (lets callers keep showing the shine)
bool blockfill_celebrating(BlockFill* bf);
