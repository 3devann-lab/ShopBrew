#pragma once
#include "common.h"

// LRU cache of lazily loaded textures (remote images, files, SMDH icons).
void texcache_init(void);
void texcache_exit(void);
// Remote or file image ("http..." or "sdmc:/..."). NULL while loading -> draw a shimmer.
const C2D_Image* texcache_image(const char* key);
// 48x48 tiled RGB565 SMDH icon, uploaded synchronously on first use.
const C2D_Image* texcache_smdh(const char* key, const u16* icon48);
bool texcache_failed(const char* key);
void texcache_frame_end(void);
void texcache_clear(void);

// Swizzle helpers shared with the QR camera preview.
static inline u32 tex_morton(u32 x, u32 y) {
    return (x & 1) | ((y & 1) << 1) | ((x & 2) << 1) | ((y & 2) << 2) | ((x & 4) << 2) | ((y & 4) << 3);
}
static inline u32 tex_offset(u32 x, u32 y, u32 w) {
    return (((y >> 3) * (w >> 3) + (x >> 3)) << 6) + tex_morton(x & 7, y & 7);
}
