#include "audio/audio.h"
#include "theme/theme.h"
#include "util/jobs.h"
#include "util/settings.h"

#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

#define BGM_CHANNEL 0
#define SFX_FIRST_CHANNEL 1
#define SFX_CHANNELS 6
#define LOOP_CHANNEL 7
#define WHEEL_CHANNEL 8
#define BGM_BUFS 4
#define BGM_FRAMES 4096

typedef struct {
    s16* data;
    u32 frames;
    u16 channels;
    u32 rate;
} Sound;

static bool s_ok;
static Sound s_sfx[SFX_COUNT];
static const char* s_sfx_names[SFX_COUNT] = {"move", "click", "select", "back", "pop", "chime", "error", "toast", "block", "loading", "tick", "loaded", "wheel", "wheel_done"};
static int s_next_sfx;
static float s_sfx_vol = 0.8f, s_music_vol = 0.6f;
static int s_loop_sfx = -1;
static ndspWaveBuf s_loop_buf;

static void set_music_mix(void);
static volatile int s_track_req, s_track_cur = -1;
static ndspWaveBuf s_wheel_buf;
static bool s_wheel_on;
static u64 s_wheel_ping;

static const char* track_path(int t) {
    if (t == TRACK_MENU && g_theme.bgm_menu_path[0]) return g_theme.bgm_menu_path;
    if (t == TRACK_LOADING && g_theme.loading_path[0]) return g_theme.loading_path;
    return g_theme.bgm_path;
}

static Thread s_bgm_thread;
static volatile bool s_bgm_quit;
static volatile bool s_bgm_paused;
static LightEvent s_bgm_event;
static ndspWaveBuf s_wbuf[BGM_BUFS];
static s16* s_bgm_mem;

static bool load_wav(const char* path, Sound* out) {
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    u8 hdr[12];
    bool ok = false;
    if (fread(hdr, 1, 12, f) != 12 || memcmp(hdr, "RIFF", 4) || memcmp(hdr + 8, "WAVE", 4)) goto done;
    u16 fmt = 0, ch = 0, bits = 0;
    u32 rate = 0;
    while (!ok) {
        u8 ck[8];
        if (fread(ck, 1, 8, f) != 8) break;
        u32 sz = ck[4] | ck[5] << 8 | ck[6] << 16 | ck[7] << 24;
        if (!memcmp(ck, "fmt ", 4)) {
            u8 b[16];
            if (sz < 16 || fread(b, 1, 16, f) != 16) break;
            fmt = b[0] | b[1] << 8;
            ch = b[2] | b[3] << 8;
            rate = b[4] | b[5] << 8 | b[6] << 16 | b[7] << 24;
            bits = b[14] | b[15] << 8;
            fseek(f, sz - 16, SEEK_CUR);
        } else if (!memcmp(ck, "data", 4)) {
            if (fmt != 1 || bits != 16 || (ch != 1 && ch != 2)) break;
            out->data = linearAlloc(sz);
            if (!out->data) break;
            out->frames = fread(out->data, 1, sz, f) / (2 * ch);
            out->channels = ch;
            out->rate = rate;
            DSP_FlushDataCache(out->data, sz);
            ok = true;
        } else {
            fseek(f, sz + (sz & 1), SEEK_CUR);
        }
    }
done:
    fclose(f);
    return ok;
}

static void load_sfx(void) {
    char path[300];
    for (int i = 0; i < SFX_COUNT; i++) {
        if (s_sfx[i].data) linearFree(s_sfx[i].data);
        memset(&s_sfx[i], 0, sizeof(Sound));
        snprintf(path, sizeof(path), "%s/%s.wav", g_theme.sfx_dir, s_sfx_names[i]);
        if (!load_wav(path, &s_sfx[i])) {
            snprintf(path, sizeof(path), "romfs:/audio/sfx/%s.wav", s_sfx_names[i]);
            load_wav(path, &s_sfx[i]);
        }
    }
}

static void ndsp_callback(void* unused) {
    LightEvent_Signal(&s_bgm_event);
}

static stb_vorbis* open_track(int t, int* ch) {
    int err = 0;
    stb_vorbis* v = stb_vorbis_open_filename(track_path(t), &err, NULL);
    if (!v) v = stb_vorbis_open_filename("romfs:/audio/bgm.ogg", &err, NULL);
    if (!v) return NULL;
    stb_vorbis_info info = stb_vorbis_get_info(v);
    *ch = MIN(info.channels, 2);
    ndspChnWaveBufClear(BGM_CHANNEL);
    ndspChnReset(BGM_CHANNEL);
    ndspChnSetInterp(BGM_CHANNEL, NDSP_INTERP_LINEAR);
    ndspChnSetRate(BGM_CHANNEL, info.sample_rate);
    ndspChnSetFormat(BGM_CHANNEL, *ch == 2 ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
    set_music_mix();
    for (int i = 0; i < BGM_BUFS; i++) s_wbuf[i].status = NDSP_WBUF_DONE;
    return v;
}

static void bgm_thread(void* arg) {
    memset(s_wbuf, 0, sizeof(s_wbuf));
    for (int i = 0; i < BGM_BUFS; i++) s_wbuf[i].data_pcm16 = s_bgm_mem + i * BGM_FRAMES * 2;
    int ch = 2;
    s_track_cur = s_track_req;
    stb_vorbis* v = open_track(s_track_cur, &ch);
    if (!v) return;
    while (!s_bgm_quit) {
        if (s_track_req != s_track_cur) {
            int want = s_track_req;
            bool same_file = !strcmp(track_path(want), track_path(s_track_cur));
            s_track_cur = want;
            if (!same_file) {
                stb_vorbis_close(v);
                v = open_track(want, &ch);
                if (!v) return;
            }
        }
        bool queued = false;
        for (int i = 0; i < BGM_BUFS; i++) {
            if (s_wbuf[i].status != NDSP_WBUF_DONE) continue;
            if (s_bgm_paused) break;
            int got = 0;
            while (got < BGM_FRAMES) {
                int n = stb_vorbis_get_samples_short_interleaved(v, ch, s_wbuf[i].data_pcm16 + got * ch, (BGM_FRAMES - got) * ch);
                if (n <= 0) {
                    stb_vorbis_seek_start(v);
                    if (got == 0 && n < 0) break;
                    continue;
                }
                got += n;
            }
            if (got == 0) break;
            s_wbuf[i].nsamples = got;
            DSP_FlushDataCache(s_wbuf[i].data_pcm16, got * ch * sizeof(s16));
            ndspChnWaveBufAdd(BGM_CHANNEL, &s_wbuf[i]);
            queued = true;
        }
        if (!queued) LightEvent_WaitTimeout(&s_bgm_event, 50000000LL);
    }
    ndspChnWaveBufClear(BGM_CHANNEL);
    stb_vorbis_close(v);
}

void audio_set_track(MusicTrack t) {
    if (s_track_req == (int)t) return;
    s_track_req = t;
    LightEvent_Signal(&s_bgm_event);
}

bool audio_has_track(MusicTrack t) {
    return t == TRACK_SHOP || (t == TRACK_MENU && g_theme.bgm_menu_path[0]) || (t == TRACK_LOADING && g_theme.loading_path[0]);
}

bool audio_has_sfx(Sfx s) {
    return s_ok && s >= 0 && s < SFX_COUNT && s_sfx[s].data;
}

void audio_wheel_ping(void) {
    s_wheel_ping = osGetTime();
}

void audio_update(void) {
    if (!s_ok || !s_sfx[SFX_WHEEL].data) return;
    bool want = osGetTime() - s_wheel_ping < 150;
    if (want && !s_wheel_on) {
        Sound* w = &s_sfx[SFX_WHEEL];
        ndspChnWaveBufClear(WHEEL_CHANNEL);
        ndspChnReset(WHEEL_CHANNEL);
        ndspChnSetInterp(WHEEL_CHANNEL, NDSP_INTERP_LINEAR);
        ndspChnSetRate(WHEEL_CHANNEL, w->rate);
        ndspChnSetFormat(WHEEL_CHANNEL, w->channels == 2 ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
        float mix[12] = {0};
        mix[0] = mix[1] = s_sfx_vol;
        ndspChnSetMix(WHEEL_CHANNEL, mix);
        memset(&s_wheel_buf, 0, sizeof(s_wheel_buf));
        s_wheel_buf.data_pcm16 = w->data;
        s_wheel_buf.nsamples = w->frames;
        s_wheel_buf.looping = true;
        ndspChnWaveBufAdd(WHEEL_CHANNEL, &s_wheel_buf);
        s_wheel_on = true;
    } else if (!want && s_wheel_on) {
        ndspChnWaveBufClear(WHEEL_CHANNEL);
        s_wheel_on = false;
        audio_play(SFX_WHEEL_DONE);
    }
}

static void start_bgm(void) {
    s_bgm_quit = false;
    s_bgm_thread = threadCreate(bgm_thread, NULL, 0x8000, 0x18, g_is_new3ds ? 2 : 1, false);
    if (!s_bgm_thread) s_bgm_thread = threadCreate(bgm_thread, NULL, 0x8000, 0x18, 0, false);
}

static void stop_bgm(void) {
    if (!s_bgm_thread) return;
    s_bgm_quit = true;
    LightEvent_Signal(&s_bgm_event);
    threadJoin(s_bgm_thread, U64_MAX);
    threadFree(s_bgm_thread);
    s_bgm_thread = NULL;
}

void audio_init(void) {
    s_ok = R_SUCCEEDED(ndspInit());
    if (!s_ok) return;
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    LightEvent_Init(&s_bgm_event, RESET_ONESHOT);
    ndspSetCallback(ndsp_callback, NULL);
    s_bgm_mem = linearAlloc(BGM_BUFS * BGM_FRAMES * 2 * sizeof(s16));
    s_music_vol = g_settings.music_volume / 100.0f;
    s_sfx_vol = g_settings.sfx_volume / 100.0f;
    load_sfx();
    if (s_bgm_mem) start_bgm();
}

void audio_exit(void) {
    if (!s_ok) return;
    stop_bgm();
    for (int i = 0; i < SFX_COUNT; i++)
        if (s_sfx[i].data) linearFree(s_sfx[i].data);
    if (s_bgm_mem) linearFree(s_bgm_mem);
    ndspExit();
    s_ok = false;
}

void audio_reload(void) {
    if (!s_ok) return;
    if (s_loop_sfx >= 0) audio_loop((Sfx)s_loop_sfx, false);
    if (s_wheel_on) {
        ndspChnWaveBufClear(WHEEL_CHANNEL);
        s_wheel_on = false;
    }
    stop_bgm();
    load_sfx();
    start_bgm();
}

bool audio_available(void) {
    return s_ok;
}

void audio_play(Sfx s) {
    audio_play_pitch(s, 1.0f);
}

void audio_play_pitch(Sfx s, float pitch) {
    if (!s_ok || s < 0 || s >= SFX_COUNT || !s_sfx[s].data || s_sfx_vol <= 0.001f) return;
    int chn = SFX_FIRST_CHANNEL + s_next_sfx;
    s_next_sfx = (s_next_sfx + 1) % SFX_CHANNELS;
    static ndspWaveBuf bufs[SFX_CHANNELS];
    ndspWaveBuf* wb = &bufs[chn - SFX_FIRST_CHANNEL];
    ndspChnWaveBufClear(chn);
    ndspChnReset(chn);
    ndspChnSetInterp(chn, NDSP_INTERP_LINEAR);
    ndspChnSetRate(chn, s_sfx[s].rate * pitch);
    ndspChnSetFormat(chn, s_sfx[s].channels == 2 ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
    float mix[12] = {0};
    mix[0] = mix[1] = s_sfx_vol;
    ndspChnSetMix(chn, mix);
    memset(wb, 0, sizeof(*wb));
    wb->data_pcm16 = s_sfx[s].data;
    wb->nsamples = s_sfx[s].frames;
    ndspChnWaveBufAdd(chn, wb);
}

static void set_music_mix(void) {
    float mix[12] = {0};
    mix[0] = mix[1] = s_music_vol * (s_loop_sfx >= 0 ? 0.2f : 1.0f);
    ndspChnSetMix(BGM_CHANNEL, mix);
}

void audio_set_volumes(int music, int sfx) {
    s_music_vol = music / 100.0f;
    s_sfx_vol = sfx / 100.0f;
    if (!s_ok) return;
    set_music_mix();
    if (s_loop_sfx >= 0) {
        float mix[12] = {0};
        mix[0] = mix[1] = s_sfx_vol * 0.7f;
        ndspChnSetMix(LOOP_CHANNEL, mix);
    }
}

void audio_loop(Sfx s, bool on) {
    if (!s_ok || s < 0 || s >= SFX_COUNT) return;
    if (on) {
        if (s_loop_sfx == (int)s || !s_sfx[s].data) return;
        ndspChnWaveBufClear(LOOP_CHANNEL);
        ndspChnReset(LOOP_CHANNEL);
        ndspChnSetInterp(LOOP_CHANNEL, NDSP_INTERP_LINEAR);
        ndspChnSetRate(LOOP_CHANNEL, s_sfx[s].rate);
        ndspChnSetFormat(LOOP_CHANNEL, s_sfx[s].channels == 2 ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
        float mix[12] = {0};
        mix[0] = mix[1] = s_sfx_vol * 0.7f;
        ndspChnSetMix(LOOP_CHANNEL, mix);
        memset(&s_loop_buf, 0, sizeof(s_loop_buf));
        s_loop_buf.data_pcm16 = s_sfx[s].data;
        s_loop_buf.nsamples = s_sfx[s].frames;
        s_loop_buf.looping = true;
        ndspChnWaveBufAdd(LOOP_CHANNEL, &s_loop_buf);
        s_loop_sfx = s;
    } else {
        if (s_loop_sfx != (int)s) return;
        ndspChnWaveBufClear(LOOP_CHANNEL);
        s_loop_sfx = -1;
    }
    set_music_mix();
}

void audio_pause(bool paused) {
    if (!s_ok) return;
    s_bgm_paused = paused;
    ndspChnSetPaused(BGM_CHANNEL, paused);
}
