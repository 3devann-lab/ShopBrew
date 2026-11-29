#pragma once
#include "common.h"

// Appends a timestamped line to sdmc:/3ds/ShopBrew/log.txt (thread-safe).
void log_init(void);
void log_write(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
