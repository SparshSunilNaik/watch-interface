"""Original ambient score for the product video, synthesised from scratch
(no samples, no third-party audio) - so it is royalty-free by construction.

60 BPM (scene cuts fall on whole seconds = beats), A-minor colour, slow pads,
a quiet low pulse, sparse plucks, and soft in-key chimes timed to real events
in the footage (PICK/SKIP appearing, confirmations, resync).

Usage: python music.py out.wav [film|walkthrough]   (default: film)
"""
from __future__ import annotations

import sys
import wave

import numpy as np

SR = 48000
DUR = 110.0
N = int(SR * DUR)
rng = np.random.default_rng(7)
t_all = np.arange(N) / SR


def hz(note: str) -> float:
    names = {"C": -9, "C#": -8, "D": -7, "D#": -6, "E": -5, "F": -4, "F#": -3, "G": -2, "G#": -1, "A": 0, "A#": 1, "B": 2}
    name, octave = note[:-1], int(note[-1])
    return 440.0 * 2 ** ((names[name] + 12 * (octave - 4)) / 12)


def env(n, a, r, sustain_len):
    e = np.ones(n)
    ai, ri = int(a * SR), int(r * SR)
    e[:ai] = np.linspace(0, 1, ai) ** 2
    s_end = min(n, ai + int(sustain_len * SR))
    tail = n - s_end
    if tail > 0:
        e[s_end:] = np.linspace(1, 0, tail) ** 2
    return e


def add(buf, start, sig, pan=0.0):
    i = int(start * SR)
    if i >= N:
        return
    sig = sig[: N - i]
    l, r = np.sqrt(0.5 * (1 - pan)), np.sqrt(0.5 * (1 + pan))
    buf[0, i:i + len(sig)] += sig * l
    buf[1, i:i + len(sig)] += sig * r


def pad_note(f, length, amp):
    n = int(length * SR)
    tt = np.arange(n) / SR
    sig = np.zeros(n)
    for det in (-0.0018, 0.0018):
        ph = rng.uniform(0, 2 * np.pi)
        for h in range(1, 7):
            sig += np.sin(2 * np.pi * f * (1 + det) * h * tt + ph * h) / h ** 1.7
    lfo = 1 + 0.08 * np.sin(2 * np.pi * 0.11 * tt + rng.uniform(0, 6))
    return sig * lfo * env(n, 2.6, 3.0, length - 5.6) * amp


def pluck(f, amp, decay=0.9):
    n = int(2.5 * SR)
    tt = np.arange(n) / SR
    s = np.sin(2 * np.pi * f * tt) + 0.25 * np.sin(4 * np.pi * f * tt)
    att = np.minimum(1, tt / 0.004)
    return s * np.exp(-tt / decay) * att * amp


def chime(f, amp, decay=1.6):
    n = int(4 * SR)
    tt = np.arange(n) / SR
    s = (np.sin(2 * np.pi * f * tt) + 0.35 * np.sin(2 * np.pi * f * 2.0 * tt) * np.exp(-tt / 0.6)
         + 0.12 * np.sin(2 * np.pi * f * 3.01 * tt) * np.exp(-tt / 0.3))
    att = np.minimum(1, tt / 0.006)
    return s * np.exp(-tt / decay) * att * amp


def pulse(amp):
    n = int(0.9 * SR)
    tt = np.arange(n) / SR
    f = 52 + 30 * np.exp(-tt / 0.05)
    ph = 2 * np.pi * np.cumsum(f) / SR
    return np.sin(ph) * np.exp(-tt / 0.28) * np.minimum(1, tt / 0.003) * amp


def lowpass(x, cutoff):
    X = np.fft.rfft(x)
    fr = np.fft.rfftfreq(len(x), 1 / SR)
    X *= 1 / np.sqrt(1 + (fr / cutoff) ** 4)
    return np.fft.irfft(X, len(x))


def reverb(x, seconds=3.2, mix=0.32):
    n = int(seconds * SR)
    tt = np.arange(n) / SR
    ir = rng.standard_normal(n) * np.exp(-tt / (seconds / 6.5))
    ir = lowpass(ir, 5000)
    ir /= np.sqrt(np.sum(ir ** 2))
    L = len(x) + n
    nfft = 1 << (L - 1).bit_length()
    wet = np.fft.irfft(np.fft.rfft(x, nfft) * np.fft.rfft(ir, nfft), nfft)[: len(x)]
    return x * (1 - mix) + wet * mix * 1.6


FILM = {
    "duration": 110.0, "chord_step_until": 96, "final_chord_at": 102, "pulse": (19.0, 96.0), "pulse_strong": (32, 81),
    "arp": (32.0, 81.0),
    # chimes at events in the edit: decisions, confirmations, resync
    "events": [(9.6, "E5", .05), (11.0, "A5", .07), (13.0, "E5", .05), (14.6, "C6", .05),
               (33.29, "A5", .09), (41.53, "E4", .08), (49.54, "A5", .08), (52.54, "E6", .07),
               (65.92, "D4", .06), (66.71, "A5", .06), (69.41, "E6", .05), (72.35, "E6", .05), (75.24, "E6", .05),
               (77.08, "A5", .09), (77.10, "E6", .06), (84.4, "A5", .05), (85.2, "C6", .05), (86.0, "E6", .05),
               (103.4, "A4", .08), (103.42, "E5", .06)],
}
# Software walkthrough (152 s): quieter accents on the recorded events.
WALKTHROUGH = {
    "duration": 152.0, "chord_step_until": 136, "final_chord_at": 144, "pulse": (20.0, 126.0), "pulse_strong": (36, 102),
    "arp": (36.0, 102.0),
    "events": [(6.1, "E5", .04), (20.8, "A5", .05), (26.1, "E4", .05), (31.4, "E4", .05), (36.9, "A5", .05),
               (42.1, "E6", .06), (48.9, "E6", .06), (67.5, "D4", .05), (75.4, "E6", .04), (81.0, "E6", .04),
               (83.7, "E6", .04), (89.1, "A5", .05), (100.3, "A5", .06), (100.32, "E6", .04), (104.7, "D4", .05),
               (113.6, "D4", .05), (118.9, "A5", .06), (126.0, "A4", .05), (144.6, "A4", .07), (144.62, "E5", .05)],
}


def main(out: str, cfg: dict = FILM) -> None:
    global DUR, N, t_all
    DUR = cfg["duration"]
    N = int(SR * DUR)
    t_all = np.arange(N) / SR
    pads = np.zeros((2, N))
    fx = np.zeros((2, N))
    # chord every 8 s (two bars); cycle of four chords
    chords = [["A2", "E3", "G3", "B3", "C4"], ["F2", "C3", "E3", "A3", "G4"],
              ["C3", "G3", "D4", "E4"], ["G2", "D3", "E3", "B3", "C4"]]
    start = 0.0
    k = 0
    while start < DUR - 2:
        length = min(10.5, DUR - start)
        if start >= cfg["final_chord_at"]:  # final resolving chord into the outro
            length = DUR - start
            notes = ["A2", "E3", "A3", "C4", "E4", "B4"]
        else:
            notes = chords[k % 4]
        for j, n_ in enumerate(notes):
            add(pads, start, pad_note(hz(n_), length, 0.055), pan=(j / max(1, len(notes) - 1) - 0.5) * 0.7)
        start += 8.0 if start < cfg["chord_step_until"] else 6.0
        k += 1
    # low pulse on beats 1 and 3 through the product scenes
    lo, hi = cfg["pulse_strong"]
    for b in np.arange(*cfg["pulse"], 2.0):
        add(fx, b, pulse(0.20 if lo <= b < hi else 0.12))
    # sparse plucked arpeggio in the footage scenes
    arp = ["A4", "E5", "C5", "G4", "B4", "E5", "D5", "A4"]
    for i, b in enumerate(np.arange(*cfg["arp"], 1.0)):
        add(fx, b + 0.5, pluck(hz(arp[i % len(arp)]), 0.05), pan=0.35 if i % 2 else -0.35)
    ev = cfg["events"]
    for when, note, a in ev:
        add(fx, when, chime(hz(note), a), pan=0.15)
    # intro swell
    swell = np.sin(2 * np.pi * hz("A1") * t_all[: int(6 * SR)]) * np.linspace(0, 1, int(6 * SR)) ** 2 * 0.05
    swell *= np.linspace(1, 0, len(swell)) ** 0.5
    add(pads, 0.0, swell)

    mix = np.stack([lowpass(pads[c], 2400) + fx[c] for c in range(2)])
    mix = np.stack([reverb(mix[c]) for c in range(2)])
    fade_in = np.minimum(1, t_all / 1.2)
    fade_out = np.clip((DUR - t_all) / 4.0, 0, 1) ** 1.5
    mix *= fade_in * fade_out
    mix /= np.max(np.abs(mix)) / 0.7
    pcm = (np.clip(mix.T, -1, 1) * 32767).astype("<i2")
    with wave.open(out, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(pcm.tobytes())
    print("wrote", out)


if __name__ == "__main__":
    main(sys.argv[1], WALKTHROUGH if len(sys.argv) > 2 and sys.argv[2] == "walkthrough" else FILM)
