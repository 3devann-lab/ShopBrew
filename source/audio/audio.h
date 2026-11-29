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
    SFX_LOADED,
    SFX_WHEEL,
    SFX_WHEEL_DONE,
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

typedef enum { TRACK_SHOP, TRACK_MENU, TRACK_LOADING } MusicTrack;
// Switches the streamed music (falls back to the shop track when the theme has none).
void audio_set_track(MusicTrack t);
bool audio_has_track(MusicTrack t);
bool audio_has_sfx(Sfx s);
// Call every frame a loading spinner is visible: loops the wheel sound, and plays
// wheel_done once spinners disappear (handled in audio_update).
void audio_wheel_ping(void);
void audio_update(void);
bool audio_available(void);
