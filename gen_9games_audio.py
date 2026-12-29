"""Synthesize 9 unmistakable 44.1kHz audio packs for popular game/anime themes."""
import math
import os
import struct
import wave

SR = 44100
OUT_ROOT = r"C:\Users\Administrator\.gemini\antigravity\scratch\zerotheme-store\themes"


def clamp16(v):
    return max(-32767, min(32767, int(v * 32767)))


def soft_clip(x, drive=1.3):
    return math.tanh(x * drive) / math.tanh(drive)


def render(notes, fn, tail=0.28, reverb=True, norm=0.95):
    total_s = max(s + d for s, d, _ in notes) + tail
    buf = [0.0] * int(total_s * SR)
    for s, d, f in notes:
        i0, n = int(s * SR), int(d * SR)
        for i in range(n):
            idx = i0 + i
            if idx >= len(buf):
                break
            buf[idx] += fn(i / SR, d, f)
    if reverb:
        wet = list(buf)
        for d_ms, g in ((68, 0.25), (145, 0.14)):
            sh = int(SR * d_ms / 1000.0)
            for i in range(sh, len(wet)):
                wet[i] += buf[i - sh] * g
        buf = wet
    peak = max(1e-6, max(abs(x) for x in buf))
    sc = norm / peak
    return [soft_clip(x * sc, 1.25) for x in buf]


def save_wav(path, samples):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with wave.open(path, "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(SR)
        wf.writeframes(struct.pack("<" + "h" * len(samples), *[clamp16(s) for s in samples]))


# --- Timbre engines ---
def brass(t, d, f):
    att = min(1.0, t / 0.020)
    env = att * math.exp(-t * 1.8 / max(0.08, d))
    return env * (0.45 * (2 * ((f * t) % 1) - 1) + 0.30 * (2 * ((f * 1.005 * t) % 1) - 1) + 0.25 * math.sin(2 * math.pi * f * t))


def tactical(t, d, f):
    # Crisp military radio / HUD beep
    env = min(1.0, t / 0.002) * math.exp(-t * 6.5 / max(0.04, d))
    return env * (0.72 * math.sin(2 * math.pi * f * t) + 0.28 * (1 if math.sin(2 * math.pi * f * t) >= 0 else -1))


def harp(t, d, f):
    env = min(1.0, t / 0.006) * math.exp(-t * 2.6 / max(0.08, d))
    return env * (0.58 * math.sin(2 * math.pi * f * t) + 0.27 * math.sin(2 * math.pi * f * 2 * t) * math.exp(-t * 3.5) + 0.15 * math.sin(2 * math.pi * f * 3 * t) * math.exp(-t * 6.0))


def coin_pulse(t, d, f):
    env = min(1.0, t / 0.002) * math.exp(-t * 4.0 / max(0.05, d))
    return env * (0.78 * (1.0 if ((f * t) % 1.0) < 0.35 else -1.0))


def flute(t, d, f):
    att = min(1.0, t / 0.018)
    vib = 1.0 + 0.006 * math.sin(2 * math.pi * 5.8 * t)
    env = att * math.exp(-t * 2.2 / max(0.08, d))
    return env * (0.75 * math.sin(2 * math.pi * f * vib * t) + 0.25 * math.sin(2 * math.pi * f * 2 * t))


def drum_horn(t, d, f):
    env = min(1.0, t / 0.010) * math.exp(-t * 2.5 / max(0.08, d))
    return env * (0.55 * math.sin(2 * math.pi * f * t) + 0.45 * (2 * ((f * 0.5 * t) % 1) - 1))


PACKS = {
    "hok-glory": (brass, True, {
        "startup": [(0.0, 0.35, 293.66), (0.18, 0.35, 440.0), (0.36, 0.40, 587.33), (0.58, 0.85, 440.0), (0.58, 0.85, 659.25)],
        "shutdown": [(0.0, 0.28, 587.33), (0.18, 0.32, 440.0), (0.36, 0.50, 293.66)],
        "select": [(0.0, 0.07, 783.99), (0.03, 0.09, 1046.5)],
        "click": [(0.0, 0.05, 1174.66)],
        "enter": [(0.0, 0.14, 587.33), (0.08, 0.28, 880.0)],
        "lock": [(0.0, 0.12, 587.33), (0.08, 0.20, 392.0)],
        "unlock": [(0.0, 0.12, 392.0), (0.08, 0.24, 783.99)],
    }),
    "pubg-elite": (tactical, False, {
        "startup": [(0.0, 0.12, 880.0), (0.14, 0.12, 1174.66), (0.28, 0.20, 1567.98), (0.48, 0.35, 880.0)],
        "shutdown": [(0.0, 0.14, 1174.66), (0.16, 0.14, 880.0), (0.32, 0.28, 587.33)],
        "select": [(0.0, 0.045, 1400.0)],
        "click": [(0.0, 0.035, 1800.0)],
        "enter": [(0.0, 0.06, 1046.5), (0.07, 0.14, 1567.98)],
        "lock": [(0.0, 0.08, 700.0), (0.09, 0.12, 480.0)],
        "unlock": [(0.0, 0.07, 600.0), (0.08, 0.12, 1200.0)],
    }),
    "delta-force": (tactical, False, {
        "startup": [(0.0, 0.09, 660.0), (0.10, 0.09, 660.0), (0.22, 0.14, 990.0), (0.38, 0.32, 1320.0)],
        "shutdown": [(0.0, 0.12, 990.0), (0.14, 0.16, 660.0), (0.32, 0.28, 330.0)],
        "select": [(0.0, 0.04, 1250.0)],
        "click": [(0.0, 0.03, 1950.0)],
        "enter": [(0.0, 0.05, 990.0), (0.06, 0.13, 1480.0)],
        "lock": [(0.0, 0.07, 520.0), (0.08, 0.12, 390.0)],
        "unlock": [(0.0, 0.07, 520.0), (0.08, 0.12, 1040.0)],
    }),
    "genshin-teyvat": (harp, True, {
        "startup": [(0.0, 0.45, 523.25), (0.14, 0.45, 659.25), (0.28, 0.45, 783.99), (0.42, 0.55, 987.77), (0.58, 0.90, 1046.5), (0.58, 0.90, 523.25)],
        "shutdown": [(0.0, 0.30, 987.77), (0.18, 0.30, 783.99), (0.36, 0.50, 523.25)],
        "select": [(0.0, 0.10, 1046.5), (0.04, 0.12, 1318.5)],
        "click": [(0.0, 0.06, 1567.98)],
        "enter": [(0.0, 0.16, 783.99), (0.08, 0.30, 1174.66), (0.16, 0.36, 1567.98)],
        "lock": [(0.0, 0.14, 783.99), (0.09, 0.22, 523.25)],
        "unlock": [(0.0, 0.14, 523.25), (0.09, 0.24, 1046.5)],
    }),
    "cs2-tactical": (tactical, False, {
        "startup": [(0.0, 0.08, 1200.0), (0.10, 0.08, 1600.0), (0.22, 0.26, 2000.0)],
        "shutdown": [(0.0, 0.10, 1600.0), (0.12, 0.22, 800.0)],
        "select": [(0.0, 0.032, 1680.0)],
        "click": [(0.0, 0.025, 2200.0)],
        "enter": [(0.0, 0.045, 1320.0), (0.055, 0.12, 1760.0)],
        "lock": [(0.0, 0.06, 880.0), (0.07, 0.10, 440.0)],
        "unlock": [(0.0, 0.06, 660.0), (0.07, 0.12, 1320.0)],
    }),
    "coc-village": (drum_horn, True, {
        "startup": [(0.0, 0.22, 261.63), (0.16, 0.22, 329.63), (0.32, 0.24, 392.0), (0.50, 0.55, 523.25)],
        "shutdown": [(0.0, 0.20, 392.0), (0.16, 0.22, 329.63), (0.32, 0.42, 261.63)],
        "select": [(0.0, 0.07, 659.25)],
        "click": [(0.0, 0.05, 880.0)],
        "enter": [(0.0, 0.12, 392.0), (0.08, 0.24, 523.25)],
        "lock": [(0.0, 0.10, 392.0), (0.08, 0.18, 261.63)],
        "unlock": [(0.0, 0.10, 261.63), (0.08, 0.20, 392.0)],
    }),
    "mario-kingdom": (coin_pulse, False, {
        "startup": [(0.0, 0.09, 659.25), (0.10, 0.09, 659.25), (0.24, 0.09, 659.25), (0.38, 0.09, 523.25), (0.48, 0.11, 659.25), (0.62, 0.22, 783.99)],
        "shutdown": [(0.0, 0.11, 523.25), (0.12, 0.11, 392.0), (0.24, 0.24, 261.63)],
        "select": [(0.0, 0.05, 987.77), (0.045, 0.12, 1318.51)],  # iconic coin ding!
        "click": [(0.0, 0.04, 1318.51)],
        "enter": [(0.0, 0.06, 987.77), (0.055, 0.20, 1318.51)],
        "lock": [(0.0, 0.07, 659.25), (0.07, 0.14, 392.0)],
        "unlock": [(0.0, 0.06, 523.25), (0.06, 0.16, 1046.5)],
    }),
    "onepiece-sea": (brass, True, {
        "startup": [(0.0, 0.18, 392.0), (0.16, 0.18, 493.88), (0.32, 0.22, 587.33), (0.50, 0.58, 783.99)],
        "shutdown": [(0.0, 0.20, 587.33), (0.16, 0.22, 493.88), (0.32, 0.42, 392.0)],
        "select": [(0.0, 0.07, 880.0)],
        "click": [(0.0, 0.05, 1174.66)],
        "enter": [(0.0, 0.12, 587.33), (0.08, 0.24, 783.99)],
        "lock": [(0.0, 0.10, 587.33), (0.08, 0.18, 392.0)],
        "unlock": [(0.0, 0.10, 392.0), (0.08, 0.20, 783.99)],
    }),
    "naruto-konoha": (flute, True, {
        "startup": [(0.0, 0.22, 440.0), (0.18, 0.22, 523.25), (0.36, 0.24, 659.25), (0.54, 0.62, 880.0)],
        "shutdown": [(0.0, 0.22, 659.25), (0.18, 0.24, 523.25), (0.36, 0.44, 440.0)],
        "select": [(0.0, 0.08, 880.0), (0.04, 0.10, 1046.5)],
        "click": [(0.0, 0.05, 1318.5)],
        "enter": [(0.0, 0.12, 659.25), (0.08, 0.24, 880.0)],
        "lock": [(0.0, 0.11, 587.33), (0.09, 0.18, 440.0)],
        "unlock": [(0.0, 0.11, 440.0), (0.09, 0.22, 880.0)],
    }),
}

for tid, (fn, rev, seqs) in PACKS.items():
    adir = os.path.join(OUT_ROOT, tid, "audio")
    os.makedirs(adir, exist_ok=True)
    for name, notes in seqs.items():
        tail = 0.35 if name in ("startup", "shutdown") else 0.08
        save_wav(os.path.join(adir, f"{name}.wav"), render(notes, fn, tail=tail, reverb=rev, norm=0.95))
    print("Generated 44.1kHz SFX pack:", tid)
