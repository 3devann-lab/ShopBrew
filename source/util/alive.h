#pragma once
#include "common.h"

// Tokens that let async job completions check whether their screen still exists.
u32 alive_register(void);
void alive_unregister(u32 token);
bool alive_check(u32 token);
