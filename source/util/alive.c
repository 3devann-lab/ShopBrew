#include "util/alive.h"

#define MAX_ALIVE 64

static u32 s_tokens[MAX_ALIVE];
static u32 s_next = 1;

u32 alive_register(void) {
    for (int i = 0; i < MAX_ALIVE; i++)
        if (!s_tokens[i]) {
            s_tokens[i] = s_next++;
            return s_tokens[i];
        }
    return 0;
}

void alive_unregister(u32 t) {
    for (int i = 0; i < MAX_ALIVE; i++)
        if (s_tokens[i] == t) s_tokens[i] = 0;
}

bool alive_check(u32 t) {
    if (!t) return false;
    for (int i = 0; i < MAX_ALIVE; i++)
        if (s_tokens[i] == t) return true;
    return false;
}
