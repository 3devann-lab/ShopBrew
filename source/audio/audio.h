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
    SFX_BLOCK,
    SFX_LOADING,
    SFX_TICK,
    SFX_COUNT
} Sfx;

void audio_init(void);
void audio_exit(void);
void audio_play(Sfx s);
// pitch: playback rate multiplier (1.0 = normal)
void audio_play_pitch(Sfx s, float pitch);
// Loops a sound on its own channel (ducking the music) until turned off.
void audio_loop(Sfx s, bool on);
void audio_set_volumes(int music, int sfx);
void audio_pause(bool paused);
void audio_reload(void);
bool audio_available(void);
