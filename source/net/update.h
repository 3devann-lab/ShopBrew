#pragma once
#include "common.h"

// Checks this repo's GitHub releases; manual=true reports "up to date" too.
void update_check(bool manual);
bool update_checking(void);
