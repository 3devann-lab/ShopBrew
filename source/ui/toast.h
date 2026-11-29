#pragma once
#include "common.h"

void toast_init(void);
// Thread-safe.
void toast(int icon, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
void toast_draw(void);
