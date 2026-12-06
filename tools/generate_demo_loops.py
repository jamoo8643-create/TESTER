#!/usr/bin/env python3
"""Generate two demo deck loops for Pocket DJ 808.

Outputs 16 kHz / 16-bit / mono WAV loops, 2 bars at 120 BPM (4.0 s), that beat-
match the default sequencer tempo so the two decks mix out of the box.

Run from the repo root:
    python3 tools/generate_demo_loops.py
"""
import math
import os
import struct
import wave

SR = 16000
BPM = 120
BEATS = 8                      # 2 bars of 4/4
SECONDS = BEATS * 60.0 / BPM   # 4.0 s
N = int(SR * SECONDS)
OUT_DIR = os.path.join(os.path.dirname(__file__), "..", "sdcard", "pocket-dj", "decks")

# A natural-minor scale, Hz (A2..A4 region)
NOTE = {
    "A2": 110.00, "C3": 130.81, "D3": 146.83, "E3": 164.81,
    "G3": 196.00, "A3": 220.00, "C4": 261.63, "E4": 329.63,
}


def env(t, dur, a=0.004, r=0.06):
    """Simple attack/decay envelope, 0..1, for a note of length dur sec."""
    if t < 0 or t > dur:
        return 0.0
    if t < a:
        return t / a
    if t > dur - r:
        return max(0.0, (dur - t) / r)
    return 1.0


def saw(phase):
    return 2.0 * (phase - math.floor(phase + 0.5))


def write_wav(path, samples):
    peak = max(1.0, max(abs(s) for s in samples))
    scale = 0.89 / peak
    frames = bytearray()
    for s in samples:
        v = int(max(-1.0, min(1.0, s * scale)) * 32767)
        frames += struct.pack("<h", v)
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(bytes(frames))
    print("wrote", os.path.normpath(path), len(samples), "frames")


def deck_a():
    """Kick + sub bass groove."""
    buf = [0.0] * N
    beat = 60.0 / BPM
    # four-on-the-floor kick
    for b in range(BEATS):
        start = int(b * beat * SR)
        dur = 0.18
        for i in range(int(dur * SR)):
            idx = start + i
            if idx >= N:
                break
            t = i / SR
            f = 120.0 * math.exp(-18.0 * t) + 45.0      # pitch drop
            e = math.exp(-26.0 * t)
            buf[idx] += 0.95 * math.sin(2 * math.pi * f * t) * e
    # rolling bassline (eighth notes), A minor
    riff = ["A2", "A2", "C3", "A2", "E3", "A2", "G3", "D3"]
    step = beat / 1.0  # one bass note per beat
    for b in range(BEATS):
        hz = NOTE[riff[b % len(riff)]]
        start = int(b * step * SR)
        dur = step * 0.92
        ph = 0.0
        for i in range(int(dur * SR)):
            idx = start + i
            if idx >= N:
                break
            t = i / SR
            ph += hz / SR
            e = env(t, dur, a=0.006, r=0.05)
            # saw + sub sine
            buf[idx] += 0.33 * saw(ph) * e + 0.28 * math.sin(2 * math.pi * hz * t) * e
    return buf


def deck_b():
    """Chord stabs + simple arp, A minor."""
    buf = [0.0] * N
    beat = 60.0 / BPM
    chords = [["A3", "C4", "E4"], ["A3", "C4", "E4"], ["G3", "C4", "E4"], ["A3", "C4", "E4"]]
    # stabs on beats 1 and 3 of each bar
    for bar in range(2):
        for pos in (0, 2):
            chord = chords[(bar * 2 + (pos // 2)) % len(chords)]
            start = int((bar * 4 + pos) * beat * SR)
            dur = beat * 0.9
            for i in range(int(dur * SR)):
                idx = start + i
                if idx >= N:
                    break
                t = i / SR
                e = env(t, dur, a=0.004, r=0.12)
                s = 0.0
                for note in chord:
                    hz = NOTE[note]
                    s += math.sin(2 * math.pi * hz * t)
                buf[idx] += 0.16 * (s / len(chord)) * e
    # light arp on offbeats
    arp = ["A3", "C4", "E4", "C4"]
    for b in range(BEATS):
        hz = NOTE[arp[b % len(arp)]]
        start = int((b + 0.5) * beat * SR)
        dur = beat * 0.4
        for i in range(int(dur * SR)):
            idx = start + i
            if idx >= N:
                break
            t = i / SR
            e = env(t, dur, a=0.003, r=0.05)
            buf[idx] += 0.14 * math.sin(2 * math.pi * hz * t) * e
    return buf


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    write_wav(os.path.join(OUT_DIR, "loopA.wav"), deck_a())
    write_wav(os.path.join(OUT_DIR, "loopB.wav"), deck_b())


if __name__ == "__main__":
    main()
