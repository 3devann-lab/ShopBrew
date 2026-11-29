#pragma once
#include "common.h"

// Opens the system keyboard (blocking system applet). Returns true on confirm.
bool kbd_input(const char* hint, const char* initial, char* out, size_t n, bool multiline);
