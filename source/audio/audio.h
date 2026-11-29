#pragma once
#include "common.h"

typedef enum {
    SFX_MOVE,
    SFX_CLICK,
    SFX_SELECT,
    SFX_BACK,
    SFX_POP,
    SFX_CHIME,
    SFX_ERROR,
    SFX_TOAST,
    SFX_COUNT
} Sfx;

void audio_init(void);
void audio_exit(void);
void audio_play(Sfx s);
void audio_set_volumes(int music, int sfx);
void audio_pause(bool paused);
void audio_reload(void);
bool audio_available(void);
