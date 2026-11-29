"""Checks a boot jingle: 48 kHz 16-bit stereo PCM, its length, a peak at or under -3 dBFS, no
clipped samples, both ends at zero, a mono sum that doesn't lose much, and an integrated loudness
within 1 LU of the target. For e it also checks the chip layers are there: the energy above 2 kHz
has to be well over what the same notes on a plain sine have.

    python3 boot-jingle-test.py [<wav>] [--variant asset|e|a] [--print]

With no file it checks ../boot.wav as the shipped asset (the converted track, -13.5 LUFS). e is
the synthesized alternate, boot-alt.wav: -17 LUFS and the last note started by 1.8 s
with nothing louder after that (a long echo tail, like the track). a (also b and c) is a quick synthesized
one: -11 LUFS and all the notes done within 2 s. --print only measures and prints. Plain python,
no numpy, and it doesn't need the source mp3.
"""
import math
import os
import struct
import sys
import wave

LENGTH = 4.55
PEAK_DB = -3.0
# Per kind: the BS.1770 integrated loudness the jingle is at in LUFS, the second by which the sound
# is gone (under -60 dBFS, None for the asset, which has a long decay), and the second by which the
# last note has started (None for the asset and the quick ones).
LIMITS = {"asset": (-13.5, None, None), "e": (-17.0, None, 1.8), "a": (-11.0, 2.0, None)}
LIMITS.update({"b": LIMITS["a"], "c": LIMITS["a"]})

# e's share of energy above 2 kHz, in dB under the whole. The plain sine render sits near -41 under this
# filter's skirt and the chip mix near -22.
HIGH_SHARE_DB = -30.0

# K-weighting at 48 kHz: the head shelf, then the high pass.
SHELF = ((1.53512485958697, -2.69169618940638, 1.19839281085285), (-1.69065929318241, 0.73248077421585))
HIGH_PASS = ((1.0, -2.0, 1.0), (-1.99004745483398, 0.99007225036621))


def biquad(x, coeffs):
    (b0, b1, b2), (a1, a2) = coeffs
    y = [0.0] * len(x)
    x1 = x2 = y1 = y2 = 0.0
    for i, v in enumerate(x):
        out = b0 * v + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2
        x2, x1, y2, y1 = x1, v, y1, out
        y[i] = out
    return y


def high_share(samples, rate):
    # Fourth-order (two cascaded) Butterworth high pass at 2 kHz, then its energy against the whole, in dB.
    w0 = 2 * math.pi * 2000 / rate
    alpha = math.sin(w0) / (2 * 0.7071)
    c = math.cos(w0)
    a0 = 1 + alpha
    coeffs = (((1 + c) / 2 / a0, -(1 + c) / a0, (1 + c) / 2 / a0), (-2 * c / a0, (1 - alpha) / a0))
    high = biquad(biquad(samples, coeffs), coeffs)
    whole = sum(v * v for v in samples)
    return 10 * math.log10(sum(v * v for v in high) / whole) if whole else -math.inf


def loudness(channels, rate):
    weighted = [biquad(biquad(c, SHELF), HIGH_PASS) for c in channels]
    # 400 ms blocks every 100 ms, gated at -70 LUFS and then 10 LU under the ungated mean.
    block, step = int(0.4 * rate), int(0.1 * rate)
    squares = [[v * v for v in c] for c in weighted]
    sums = []
    for sq in squares:
        prefix = [0.0]
        for v in sq:
            prefix.append(prefix[-1] + v)
        sums.append(prefix)
    powers = []
    for start in range(0, len(weighted[0]) - block + 1, step):
        powers.append(sum((p[start + block] - p[start]) / block for p in sums))

    def lufs(power):
        return -0.691 + 10 * math.log10(power) if power > 0 else -math.inf

    kept = [p for p in powers if lufs(p) > -70]
    if not kept:
        return -math.inf
    gate = lufs(sum(kept) / len(kept)) - 10
    kept = [p for p in kept if lufs(p) > gate]
    return lufs(sum(kept) / len(kept))


def measure(path, late_from):
    with wave.open(path, "rb") as w:
        shape = (w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getcomptype())
        frames = w.getnframes()
        raw = w.readframes(frames)
    result = {"shape": shape, "seconds": frames / shape[2]}
    if shape != (2, 2, 48000, "NONE"):
        return result
    samples = struct.unpack("<%dh" % (frames * 2), raw)
    left, right = samples[0::2], samples[1::2]
    peak = max(max(samples), -min(samples))
    result["peak_db"] = 20 * math.log10(peak / 32768) if peak else -math.inf
    result["clipped"] = sum(1 for s in samples if s >= 32767 or s <= -32767)
    loud = [i for i, v in enumerate(samples) if abs(v) > 33]
    result["sound_end"] = (loud[-1] // 2 + 1) / shape[2] if loud else 0.0
    # RMS of 20 ms windows from the last-note second on, to see that nothing new starts after it.
    win = int(0.02 * shape[2])
    tail = [math.sqrt(sum(v * v for v in left[i:i + win]) / win) for i in range(int(late_from * shape[2]), frames - win, win)]
    result["late_rise_db"] = 20 * math.log10(max(tail) / tail[0]) if tail and tail[0] > 0 else 0.0
    quiet = 0
    while quiet < frames and left[frames - 1 - quiet] == 0 and right[frames - 1 - quiet] == 0:
        quiet += 1
    result["silent_tail"] = quiet / shape[2]
    result["ends"] = (left[0], right[0], left[-1], right[-1])
    result["loudness"] = loudness([[s / 32768 for s in left], [s / 32768 for s in right]], shape[2])
    # The console folds stereo with the center at 0.707 a side, so the mono sum shouldn't lose much.
    mono = [(a + b) / 2 / 32768 for a, b in zip(left, right)]
    result["high_share"] = high_share(mono, shape[2])
    result["mono_loudness"] = loudness([mono, mono], shape[2])
    return result


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    kind = "asset"
    if "--variant" in sys.argv:
        kind = sys.argv[sys.argv.index("--variant") + 1]
        args = [a for a in args if a != kind]
    loudness_target, sound_end, last_start = LIMITS[kind]
    path = args[0] if args else os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "boot.wav")
    m = measure(path, last_start or 0.0)
    if "--print" in sys.argv:
        print("%s: %s, %.3f s, peak %.2f dBFS, %d clipped, ends %s, %.2f LUFS, mono %.2f LUFS" % (
            path, m["shape"], m["seconds"], m.get("peak_db", 0), m.get("clipped", 0), m.get("ends"),
            m.get("loudness", 0), m.get("mono_loudness", 0)))
        return 0
    checks = [
        (m["shape"] == (2, 2, 48000, "NONE"), "48 kHz, 16-bit, stereo PCM: %s" % (m["shape"],)),
        (abs(m["seconds"] - LENGTH) < 0.005, "%.3f s long, %.2f wanted" % (m["seconds"], LENGTH)),
    ]
    if "peak_db" in m:
        checks += [
            (m["peak_db"] <= PEAK_DB, "peak %.2f dBFS, at most %.1f" % (m["peak_db"], PEAK_DB)),
            (m["clipped"] == 0, "%d clipped samples" % m["clipped"]),
            (m["ends"] == (0, 0, 0, 0), "first and last samples %s, all zero" % (m["ends"],)),
            (abs(m["loudness"] - loudness_target) <= 1.0, "%.2f LUFS, %.1f +-1 wanted" % (m["loudness"], loudness_target)),
            (m["mono_loudness"] > m["loudness"] - 3.5, "mono sum %.2f LUFS, within 3.5 of %.2f" % (m["mono_loudness"], m["loudness"])),
            (m["silent_tail"] >= 0.02, "%.3f s of digital silence at the end, at least 0.02" % m["silent_tail"]),
        ]
    if sound_end is not None and "peak_db" in m:
        checks.append((m["sound_end"] <= sound_end, "sound ends at %.2f s, at most %.1f" % (m["sound_end"], sound_end)))
    if last_start is not None and "peak_db" in m:
        checks.append((m["late_rise_db"] <= 2.0, "after %.1f s the level rises %.1f dB at most 2" % (last_start, m["late_rise_db"])))
    if kind == "e" and "peak_db" in m:
        checks.append((m["high_share"] >= HIGH_SHARE_DB, "%.1f dB of the energy above 2 kHz, at least %.0f (a plain sine is near -41)" % (m["high_share"], HIGH_SHARE_DB)))
    failures = 0
    for ok, what in checks:
        print("%s %s" % ("  ok  " if ok else "  FAIL", what))
        failures += not ok
    print("boot-jingle-test: %s" % ("FAILED" if failures else "passed"))
    return 1 if failures else 0


sys.exit(main())
