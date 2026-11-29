#!/usr/bin/env python3
"""Synthesizes ShopBrew's original audio from code (deterministic, seeded).

  build/assets/jingle.wav   HOME Menu banner jingle (bannertool -> BCWAV)
  romfs/audio/bgm.ogg       looping shop background music
  romfs/audio/sfx/*.wav     UI sounds
"""
import os
import shutil
import subprocess
import sys
import wave

import numpy as np

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SR = 32000


def note_hz(n):
    return 440.0 * 2 ** ((n - 69) / 12.0)


def env_adsr(n, a, d, s, r, sr=SR):
    a, d, r = int(a * sr), int(d * sr), int(r * sr)
    e = np.full(n, s, dtype=np.float64)
    if a:
        e[:a] = np.linspace(0, 1, a, endpoint=False)[: min(a, n)] if a <= n else np.linspace(0, 1, a)[:n]
    if d and a < n:
        seg = e[a:a + d]
        e[a:a + d] = np.linspace(1, s, d)[: len(seg)]
    if r and n > r:
        e[-r:] *= np.linspace(1, 0, r)
    return e


def exp_decay(n, tau, sr=SR):
    return np.exp(-np.arange(n) / (tau * sr))


def tone_fm(freq, dur, index=1.6, ratio=1.0, tau=0.6, sr=SR):
    n = int(dur * sr)
    t = np.arange(n) / sr
    idx = index * exp_decay(n, tau * 0.5, sr)
    mod = np.sin(2 * np.pi * freq * ratio * t) * idx
    out = np.sin(2 * np.pi * freq * t + mod)
    return out * exp_decay(n, tau, sr) * env_adsr(n, 0.004, 0, 1, 0.03, sr)


def tone_marimba(freq, dur, sr=SR):
    n = int(dur * sr)
    t = np.arange(n) / sr
    out = np.sin(2 * np.pi * freq * t) * exp_decay(n, 0.22, sr)
    out += 0.35 * np.sin(2 * np.pi * freq * 3.93 * t) * exp_decay(n, 0.04, sr)
    out += 0.15 * np.sin(2 * np.pi * freq * 9.2 * t) * exp_decay(n, 0.015, sr)
    return out * env_adsr(n, 0.002, 0, 1, 0.02, sr)


def tone_bell(freq, dur, sr=SR):
    n = int(dur * sr)
    t = np.arange(n) / sr
    out = np.zeros(n)
    for ratio, amp, tau in ((1, 1, 0.9), (2.0, 0.5, 0.5), (3.01, 0.25, 0.25), (4.2, 0.12, 0.12), (5.4, 0.06, 0.08)):
        out += amp * np.sin(2 * np.pi * freq * ratio * t) * exp_decay(n, tau, sr)
    return out * env_adsr(n, 0.002, 0, 1, 0.05, sr) / 1.9


def tone_bass(freq, dur, sr=SR):
    n = int(dur * sr)
    t = np.arange(n) / sr
    out = np.sin(2 * np.pi * freq * t) + 0.25 * np.sin(4 * np.pi * freq * t) + 0.08 * np.sin(6 * np.pi * freq * t)
    return out * exp_decay(n, 0.5, sr) * env_adsr(n, 0.006, 0, 1, 0.04, sr)


def kick(sr=SR):
    n = int(0.25 * sr)
    t = np.arange(n) / sr
    f = 45 + 90 * np.exp(-t * 30)
    ph = 2 * np.pi * np.cumsum(f) / sr
    return np.sin(ph) * exp_decay(n, 0.08, sr)


def shaker(rng, sr=SR):
    n = int(0.06 * sr)
    x = rng.standard_normal(n)
    x = np.diff(x, prepend=0)  # crude high-pass
    return x * exp_decay(n, 0.012, sr) * 0.25


def rim(sr=SR):
    n = int(0.05 * sr)
    t = np.arange(n) / sr
    return (np.sin(2 * np.pi * 1700 * t) + 0.5 * np.sin(2 * np.pi * 820 * t)) * exp_decay(n, 0.008, sr)


def mix_in(buf, sig, start, gain=1.0, pan=0.0):
    start = int(start)
    end = start + len(sig)
    if end > buf.shape[0]:
        sig = sig[: buf.shape[0] - start]
        end = buf.shape[0]
    lg = gain * np.sqrt(0.5 * (1 - pan))
    rg = gain * np.sqrt(0.5 * (1 + pan))
    buf[start:end, 0] += sig * lg
    buf[start:end, 1] += sig * rg


# chord: (root midi, intervals)
MAJ7, MIN7, DOM7, SIX, MAJ9 = (0, 4, 7, 11), (0, 3, 7, 10), (0, 4, 7, 10), (0, 4, 7, 9), (0, 4, 7, 14)
PROGRESSION = [
    (53, MAJ7), (50, MIN7), (55, MIN7), (48, DOM7),
    (53, MAJ7), (58, MAJ7), (55, MIN7), (48, DOM7),
    (57, MIN7), (50, DOM7), (55, MIN7), (48, DOM7),
    (58, MAJ7), (60, DOM7), (53, SIX), (48, DOM7),
    (53, MAJ9), (50, MIN7), (55, MIN7), (48, DOM7),
    (46, MAJ7), (45, MIN7), (55, MIN7), (48, DOM7),
]


def make_bgm(path_wav):
    rng = np.random.default_rng(20261129)
    bpm = 116
    beat = 60.0 / bpm
    swing = 0.62
    bars = len(PROGRESSION)
    total = bars * 4 * beat
    n = int(total * SR)
    buf = np.zeros((n + SR * 3, 2))

    def eighth_time(bar, eighth):
        b = eighth // 2
        off = swing if eighth % 2 else 0.0
        return (bar * 4 + b + off) * beat

    melody_rhythms = [
        [0, 2, 3, 5, 6], [0, 1, 3, 4, 6, 7], [1, 2, 4, 6], [0, 3, 5, 6, 7],
    ]
    prev = 72
    for bar, (root, ivs) in enumerate(PROGRESSION):
        t0 = bar * 4 * beat
        # electric piano comping: on beat 1 and the "and" of 2
        voicing = [root + 12 + i for i in ivs]
        for hit, length in ((0, 1.4), (3, 1.2), (5, 0.8)):
            ht = eighth_time(bar, hit)
            for k, v in enumerate(voicing):
                mix_in(buf, tone_fm(note_hz(v), length * beat + 0.4, index=1.2, tau=0.7), ht * SR + k * 40, 0.10, -0.25 + 0.15 * k)
        # walking bass
        tones = [root - 12, root - 12 + ivs[1], root - 12 + ivs[2], None]
        nxt = PROGRESSION[(bar + 1) % bars][0] - 12
        tones[3] = nxt - 1 if rng.random() < 0.6 else nxt + 2
        for b, tn in enumerate(tones):
            mix_in(buf, tone_bass(note_hz(tn), beat * 1.05), (t0 + b * beat) * SR, 0.33)
        # drums
        for b in range(4):
            if b in (0, 2):
                mix_in(buf, kick(), (t0 + b * beat) * SR, 0.42)
            if b in (1, 3):
                mix_in(buf, rim(), (t0 + b * beat) * SR, 0.10, 0.3)
        for e in range(8):
            mix_in(buf, shaker(rng), eighth_time(bar, e) * SR, 0.55 if e % 2 else 0.35, 0.45)
        # bouncy marimba melody from chord tones, stepwise-biased
        pool = sorted({root + 12 + i + o for i in ivs + (14,) for o in (0, 12)})
        pool = [p for p in pool if 65 <= p <= 86]
        rhythm = melody_rhythms[bar % 4] if bar % 8 != 7 else [0, 2, 4]
        for e in rhythm:
            cand = sorted(pool, key=lambda p: abs(p - prev) + rng.random() * 4)
            note = cand[0] if rng.random() < 0.55 else cand[min(2, len(cand) - 1)]
            prev = note
            mix_in(buf, tone_marimba(note_hz(note), 0.5), eighth_time(bar, e) * SR, 0.20, 0.15)
            if bar >= 16:
                mix_in(buf, tone_bell(note_hz(note + 12), 0.4), eighth_time(bar, e) * SR, 0.05, -0.3)

    # wrap the tail so the loop is seamless
    tail = buf[n:]
    buf = buf[:n]
    buf[: len(tail)] += tail
    write_wav(path_wav, buf, SR)


def write_wav(path, data, sr):
    data = np.asarray(data, dtype=np.float64)
    if data.ndim == 1:
        data = data[:, None]
    peak = np.max(np.abs(data)) or 1.0
    data = data / peak * 0.89
    pcm = (data * 32767).astype("<i2")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with wave.open(path, "wb") as w:
        w.setnchannels(data.shape[1])
        w.setsampwidth(2)
        w.setframerate(sr)
        w.writeframes(pcm.tobytes())


def make_jingle(path):
    sr = SR
    buf = np.zeros((int(2.6 * sr), 2))
    notes = [65, 69, 72, 77, 81]
    for i, nn in enumerate(notes):
        mix_in(buf, tone_bell(note_hz(nn), 1.8), (0.12 + i * 0.11) * sr, 0.5, -0.5 + i * 0.25)
    for k, v in enumerate((53, 57, 60, 64)):
        mix_in(buf, tone_fm(note_hz(v), 2.0, index=1.0, tau=0.9), 0.67 * sr + k * 60, 0.22)
    mix_in(buf, tone_bass(note_hz(41), 1.6), 0.67 * sr, 0.45)
    rng = np.random.default_rng(7)
    for i in range(10):
        mix_in(buf, tone_bell(note_hz(93 + int(rng.integers(0, 8))), 0.4), (0.8 + i * 0.07) * sr, 0.08, float(rng.uniform(-1, 1)))
    n = buf.shape[0]
    buf *= np.minimum(1, np.linspace(6, 0, n))[:, None]
    write_wav(path, buf, sr)


def sweep(f0, f1, dur, tau, sr=22050, shape="sine"):
    n = int(dur * sr)
    t = np.arange(n) / sr
    f = f0 * (f1 / f0) ** (t / dur)
    ph = 2 * np.pi * np.cumsum(f) / sr
    w = np.sin(ph) if shape == "sine" else np.sign(np.sin(ph)) * 0.4 + np.sin(ph) * 0.6
    return w * exp_decay(n, tau, sr) * env_adsr(n, 0.002, 0, 1, 0.01, sr)


def make_sfx(out):
    sr = 22050
    os.makedirs(out, exist_ok=True)
    rng = np.random.default_rng(3)
    n = int(0.03 * sr)
    tick = np.sin(2 * np.pi * 2400 * np.arange(n) / sr) * exp_decay(n, 0.004, sr)
    write_wav(os.path.join(out, "move.wav"), tick * 0.35, sr)
    n = int(0.06 * sr)
    click = (np.sin(2 * np.pi * 1500 * np.arange(n) / sr) + 0.3 * rng.standard_normal(n)) * exp_decay(n, 0.008, sr)
    write_wav(os.path.join(out, "click.wav"), click * 0.6, sr)
    sel = np.concatenate([sweep(520, 1250, 0.07, 0.05, sr), sweep(900, 1700, 0.08, 0.04, sr)])
    write_wav(os.path.join(out, "select.wav"), sel * 0.7, sr)
    write_wav(os.path.join(out, "back.wav"), sweep(950, 480, 0.11, 0.06, sr) * 0.7, sr)
    write_wav(os.path.join(out, "pop.wav"), sweep(320, 980, 0.09, 0.035, sr) * 0.8, sr)
    chime = np.zeros(int(1.3 * sr))
    for i, nn in enumerate((72, 76, 79, 84)):
        s = tone_bell(note_hz(nn), 1.0, sr)
        st = int(i * 0.09 * sr)
        chime[st:st + len(s)] += s[: len(chime) - st]
    write_wav(os.path.join(out, "chime.wav"), chime, sr)
    err = np.concatenate([sweep(659, 640, 0.13, 0.1, sr, "sq"), sweep(523, 500, 0.2, 0.12, sr, "sq")])
    write_wav(os.path.join(out, "error.wav"), err * 0.6, sr)
    ding = tone_bell(note_hz(88), 0.5, sr)
    write_wav(os.path.join(out, "toast.wav"), ding * 0.6, sr)
    # block "pip" for the download fill animation (pitched up in-app as progress grows)
    write_wav(os.path.join(out, "block.wav"), sweep(1150, 1500, 0.05, 0.018, sr) * 0.55, sr)
    write_wav(os.path.join(out, "loading.wav"), make_loading_loop(sr), sr)
    # soft woody tick for the loading spinner (one per spinner step)
    n = int(0.025 * sr)
    t = np.arange(n) / sr
    tick = (np.sin(2 * np.pi * 2100 * t) * 0.6 + np.sin(2 * np.pi * 3300 * t) * 0.25) * exp_decay(n, 0.0035, sr)
    write_wav(os.path.join(out, "tick.wav"), tick * 0.32, sr)


def make_loading_loop(sr):
    """Gentle, seamlessly looping 'please wait' tune: bell arpeggio over a soft pulse."""
    bpm = 104
    beat = 60.0 / bpm
    bars = 2
    n = int(bars * 4 * beat * sr)
    buf = np.zeros(n + sr)
    pattern = [72, 76, 79, 84, 81, 79, 76, 79, 74, 77, 81, 86, 84, 81, 77, 81]
    for i, nn in enumerate(pattern):
        st = int(i * beat / 2 * sr)
        s = tone_bell(note_hz(nn), 0.7, sr) * (0.55 if i % 4 == 0 else 0.38)
        buf[st:st + len(s)] += s
    for b in range(bars * 4):
        st = int(b * beat * sr)
        root = 48 if b < 4 else 50
        s = tone_fm(note_hz(root + (7 if b % 2 else 0)), beat * 0.9, index=0.6, tau=0.25, sr=sr) * 0.25
        buf[st:st + len(s)] += s
    tail = buf[n:]
    buf = buf[:n]
    buf[: len(tail)] += tail
    return buf


def encode_ogg(src, dst):
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    if shutil.which("oggenc"):
        subprocess.check_call(["oggenc", "-Q", "-q", "2", "-o", dst, src])
    elif shutil.which("ffmpeg"):
        subprocess.check_call(["ffmpeg", "-y", "-loglevel", "error", "-i", src, "-c:a", "libvorbis", "-q:a", "2", dst])
    else:
        sys.exit("need oggenc (vorbis-tools) or ffmpeg to encode bgm.ogg")


# Custom recordings in assets/audio override the synthesized defaults.
# (source mp3, output, kind) - kind "loop" trims both ends for gapless looping.
CUSTOM = [
    # (source, output, kind, target peak or None to only prevent clipping)
    ("browsing-music.mp3", "romfs/audio/bgm.ogg", "loop", None),
    ("settings-music.mp3", "romfs/audio/bgm_menu.ogg", "loop", None),
    ("loading-tune.mp3", "romfs/audio/loading.ogg", "loop", None),
    ("loading-finished.mp3", "romfs/audio/sfx/loaded.wav", "oneshot", None),
    ("loading-circle.mp3", "romfs/audio/sfx/wheel.wav", "loop", 0.45),
    ("loading-ended.mp3", "romfs/audio/sfx/wheel_done.wav", "oneshot", 0.8),
    ("select-item.mp3", "romfs/audio/sfx/move.wav", "oneshot", 0.8),
    ("item-clicked-on.mp3", "romfs/audio/sfx/select.wav", "oneshot", 0.8),
    ("button-click.mp3", "romfs/audio/sfx/click.wav", "oneshot", 0.8),
    ("cancel-or-go-back.mp3", "romfs/audio/sfx/back.wav", "oneshot", 0.8),
    ("DownloadComplete.mp3", "romfs/audio/sfx/chime.wav", "oneshot", 0.8),
    ("when-square-gets-filled-during-download.mp3", "romfs/audio/sfx/block.wav", "oneshot", 0.8),
]


def decode(path, sr=32000):
    if not shutil.which("ffmpeg"):
        sys.exit("ffmpeg is needed to convert " + path)
    raw = subprocess.check_output(["ffmpeg", "-v", "error", "-i", path, "-f", "f32le", "-ac", "2", "-ar", str(sr), "-"])
    return np.frombuffer(raw, dtype="<f4").reshape(-1, 2).astype(np.float64)


def trim(data, kind, threshold=0.002, sr=32000):
    level = np.max(np.abs(data), axis=1)
    loud = np.nonzero(level > threshold)[0]
    if len(loud) == 0:
        return data
    start = loud[0]
    end = loud[-1] + 1 if kind == "loop" else min(len(data), loud[-1] + 1 + int(0.05 * sr))
    out = data[start:end].copy()
    if kind != "loop":
        f = min(len(out), int(0.01 * sr))
        out[-f:] *= np.linspace(1, 0, f)[:, None]
    return out


def write_pcm(path, data, sr, target=None):
    peak = np.max(np.abs(data)) or 1.0
    if target:
        data = data * (target / peak)
    elif peak > 0.97:
        data = data * (0.97 / peak)
    pcm = (np.clip(data, -1, 1) * 32767).astype("<i2")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with wave.open(path, "wb") as w:
        w.setnchannels(data.shape[1])
        w.setsampwidth(2)
        w.setframerate(sr)
        w.writeframes(pcm.tobytes())


def convert_custom(build):
    done = set()
    for src, out, kind, target in CUSTOM:
        sp = os.path.join(ROOT, "assets", "audio", src)
        if not os.path.exists(sp):
            continue
        data = trim(decode(sp), kind)
        dst = os.path.join(ROOT, out)
        if dst.endswith(".ogg"):
            tmp = os.path.join(build, os.path.basename(out) + ".wav")
            write_pcm(tmp, data, 32000, target)
            encode_ogg(tmp, dst)
        else:
            write_pcm(dst, data, 32000, target)
        done.add(out)
        print("custom audio: %s -> %s (%.2fs)" % (src, out, len(data) / 32000))
    return done


def main():
    build = os.path.join(ROOT, "build", "assets")
    os.makedirs(build, exist_ok=True)
    make_jingle(os.path.join(build, "jingle.wav"))
    make_sfx(os.path.join(ROOT, "romfs", "audio", "sfx"))
    custom = convert_custom(build)
    if "romfs/audio/bgm.ogg" not in custom:
        make_bgm(os.path.join(build, "bgm.wav"))
        encode_ogg(os.path.join(build, "bgm.wav"), os.path.join(ROOT, "romfs", "audio", "bgm.ogg"))
    print("audio done")


if __name__ == "__main__":
    main()
