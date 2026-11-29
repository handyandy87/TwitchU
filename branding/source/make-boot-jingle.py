"""Makes the alternate boot jingle, boot-alt.wav, next to it: 48 kHz, stereo, 16-bit PCM, 4.55 s.

The shipped ../boot.wav is a converted track (convert-boot-jingle.py). This is a piece of my own
in the same spirit, written as the score below and synthesized here from nothing, with no samples
and no recordings. e is quick runs of four rising notes in a low key on a soft near-sine voice, then a
high G5 that rings into a long echo, with pulse, triangle, arpeggio and tick layers on the sine.

    python3 make-boot-jingle.py [--variant e|a|b|c] [--chip LEVEL] [--out FILE]

e is the alternate and writes boot-alt.wav unless --out says otherwise. a is a quick five-note
boot chime on a pulse wave with a noise tick. b is a glitch version: three notes with a pitch dive,
a bit crush and a stutter. c is a coin-style jump of an octave on one voice. Needs numpy. Prints
the length, the peak and the loudness. Nothing is random, so the same numpy makes the same bytes.
"""
import argparse
import math
import os
import wave

import numpy as np

SR = 48000
LENGTH = 4.55
# Integrated loudness (BS.1770) the mix is brought to, per piece, and the peak ceiling. The quick
# versions are loud; e sits 3.5 LU under the shipped track.
# How loud the chip layers of e are against the sine voice: the pulse doubling each note is this
# fraction of the sine's level, and the triangle, the arpeggio and the tick are scaled from it.
# --chip LEVEL overrides it, and 0 leaves the plain sine render.
CHIP = 0.25
LOUDNESS = {"a": -10.95, "b": -10.95, "c": -10.95, "e": -17.0}
CEILING = 10 ** (-3.2 / 20)

NAMES = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}


def freq(name):
    n = NAMES[name[0]]
    rest = name[1:]
    if rest[0] == "#":
        n, rest = n + 1, rest[1:]
    elif rest[0] == "b":
        n, rest = n - 1, rest[1:]
    midi = 12 * (int(rest) + 1) + n
    return 440.0 * 2 ** ((midi - 69) / 12)


# The scores. Each is a list of events and a filter cutoff. A pulse event is (start in seconds,
# note, seconds held, volume out of 15, options): duty, slide=(note, seconds) for a pitch glide,
# crush=(hold in samples, levels) for a sample-rate and bit-depth crush, stutter=(seconds, repeats)
# to loop the note's first slice. A sine event has wave="sine", tau (the seconds its level takes
# to fall by 1/e) and pan from -1 to 1. A noise event is (start, "tick", seconds, volume). A score
# can also have echo=(delay in seconds, feedback, level of the first repeat), a ping-pong between the channels, and fade, the
# seconds of fade-out before the last 20 ms of silence.

def score_a():
    events = [
        (0.00, "tick", 0.03, 6),
        (0.00, "D5", 0.10, 9, {}), (0.10, "A5", 0.10, 10, {}), (0.20, "G5", 0.10, 10, {}),
        (0.30, "B5", 0.10, 12, {}), (0.40, "A5", 0.60, 12, {"decay": 0.3}),
    ]
    return {"events": events, "cutoff": 8000.0}


def score_b():
    events = [
        (0.00, "G4", 0.10, 11, {"duty": 0.5, "crush": (3, 8)}),
        (0.14, "D6", 0.20, 12, {"slide": ("D3", 0.18), "crush": (5, 6)}),
        (0.44, "C5", 0.30, 13, {"stutter": (0.04, 6), "crush": (2, 16), "decay": 0.2}),
    ]
    return {"events": events, "cutoff": 8000.0}


def score_c():
    events = [(0.00, "A5", 0.07, 12, {}), (0.07, "A6", 0.60, 12, {"duty": 0.5, "decay": 0.25})]
    return {"events": events, "cutoff": 9000.0}


def score_e():
    # The alternate to the shipped track: the same shape in a lower key and my own notes. Three
    # quick rising four-note runs, a note every 110 ms (136 BPM sixteenths), each with its own
    # color: G minor, an E-flat seventh, F major. Then a climb G4 D5 to a G5 that rings into a
    # long ping-pong echo, 17 dB under the notes.
    g = 60 / 136 / 4
    runs = [
        (0, ["G3", "A#3", "D4", "G4"]),
        (4, ["D#3", "G3", "A#3", "C#4"]),
        (8, ["F3", "A3", "C4", "F4"]),
        (12, ["G4", "D5"]),
    ]
    events = []
    for slot, notes in runs:
        for i, note in enumerate(notes):
            events.append(((slot + i) * g, note, 0.11, 11 if i < 3 and slot < 12 else 12,
                           {"wave": "sine", "tau": 0.12, "pan": 0.35 if (slot + i) % 2 else -0.35}))
    events.append((14 * g, "G5", 0.4, 12, {"wave": "sine", "tau": 0.22, "pan": 0.0}))
    # The chip layers: the pulse duty per run (12.5%, 25%, 12.5%, 25%), a triangle root an octave
    # under each run's lowest note (G3 under the climb), a tick on each run's first note, and the
    # G5/D6 flip in the last 120 ms before the G5 and again as a trill while it rings.
    chip = {
        "duty": [0.125, 0.25, 0.125, 0.25],
        "bass": [(0, "G2"), (4, "D#2"), (8, "F2"), (12, "G3")],
        "ticks": [0, 4, 8],
        "flips": [(14 * g - 0.12, ["D6", "G5"]), (14 * g + 0.05, ["G5", "D6", "G5", "D6"])],
        "step": g,
    }
    return {"events": events, "cutoff": 6000.0, "echo": (0.32, 0.65, 0.13), "fade": 0.15, "chip": chip}


SCORES = {"a": score_a, "b": score_b, "c": score_c, "e": score_e}


# The voices. Each one renders a note as an array at SR, with its envelope already on.

def blep(t, dt):
    # PolyBLEP: rounds off each edge of the pulse over one sample, so it doesn't alias much.
    out = np.zeros_like(t)
    a = t < dt
    x = t[a] / dt[a]
    out[a] = 2 * x - x * x - 1
    b = t > 1 - dt
    x = (t[b] - 1) / dt[b]
    out[b] = x * x + 2 * x + 1
    return out


def pulse(f, n, duty):
    # f is a frequency in Hz, or an array of them one per sample.
    hz = np.broadcast_to(np.asarray(f, dtype=float), (n,)) / SR
    t = np.cumsum(hz) % 1.0
    out = np.where(t < duty, 1.0, -1.0)
    out += blep(t, hz) - blep((t - duty) % 1.0, hz)
    return out


def lfsr_noise(n, period, short=False):
    # The 15-bit noise shift register, clocked every `period` samples.
    reg = 1
    clocks = n // period + 1
    bits = np.empty(clocks)
    tap = 6 if short else 1
    for i in range(clocks):
        bits[i] = 1.0 - 2.0 * (reg & 1)
        fb = (reg ^ (reg >> tap)) & 1
        reg = (reg >> 1) | (fb << 14)
    return np.repeat(bits, period)[:n]


def envelope(n, gate, attack, decay, sustain, release):
    # Attack, decay to sustain while the note is held, release after. Then stepped to 16 levels
    # 60 times a second like the old volume registers, with a 2 ms ramp between steps.
    t = np.arange(n) / SR
    rise = np.minimum(t / attack, 1.0)
    held = rise * (sustain + (1 - sustain) * np.exp(-t / decay))
    at_gate = held[min(int(gate * SR), n - 1)]
    env = np.where(t < gate, held, at_gate * np.exp(-(t - gate) / release))
    frame = SR // 60
    steps = np.round(env[::frame] * 15) / 15
    env = np.repeat(steps, frame)[:n]
    ramp = np.ones(96) / 96
    return np.convolve(env, ramp)[:n]


def crush(sig, hold, levels):
    # Holds every `hold`th sample and rounds to `levels` steps a side.
    sig = np.repeat(sig[::hold], hold)[:len(sig)]
    return np.round(sig * levels) / levels


def triangle(f, n):
    # The NES triangle channel: 32 steps up and down, each one of 16 levels.
    t = np.cumsum(np.full(n, f / SR)) % 1.0
    tri = np.where(t < 0.5, 4 * t - 1, 3 - 4 * t)
    return np.floor((tri + 1) / 2 * 15.999) / 7.5 - 1


def quantize8(sig):
    # Rounds the layer to 8 bits of its own peak, with a little first-order shaped dither that
    # fades out as the signal does, so a quiet or empty stretch stays silent. The seed is fixed
    # so the bytes repeat.
    rng = np.random.RandomState(8)
    scale = 127 / np.max(np.abs(sig))
    noise = rng.uniform(-0.5, 0.5, sig.shape[1] + 1)
    shaped = (noise[1:] - noise[:-1]) * np.clip(np.abs(sig) * scale / 6, 0.0, 1.0)
    return np.round(sig * scale + shaped) / scale


def chip_layers(score, level):
    # The pulse, triangle, arpeggio and tick layers of e, with the sample-rate hold of 2 and the
    # 8-bit quantize on them. Returns a stereo array the length of the piece.
    chip = score["chip"]
    total = int(SR * LENGTH)
    out = np.zeros((2, total + SR))

    def place(sig, start, pan=0.0):
        i = int(round(start * SR))
        end = min(out.shape[1], i + len(sig))
        if i < end:
            out[0, i:end] += sig[:end - i] * math.sqrt((1 - pan) / 2)
            out[1, i:end] += sig[:end - i] * math.sqrt((1 + pan) / 2)

    step = chip["step"]
    for event in score["events"]:
        start, name, held, vol, opts = event
        run = min(int(round(start / step)) // 4, 3)
        n = int(SR * (held + 6 * opts["tau"]))
        t = np.arange(n) / SR
        sig = pulse(freq(name), n, chip["duty"][run])
        sig *= np.minimum(t / 0.003, 1.0) * np.exp(-t / opts["tau"])
        place(sig * vol / 15 * 0.30 * level, start, opts["pan"])
    for slot, name in chip["bass"]:
        n = int(SR * 0.5)
        t = np.arange(n) / SR
        sig = triangle(freq(name), n) * np.minimum(t / 0.004, 1.0) * np.exp(-t / 0.18)
        place(sig * 0.30 * level * 0.9, slot * step)
    for slot in chip["ticks"]:
        n = int(0.01 * SR)
        noise = lfsr_noise(n + 1, 3)
        sig = np.diff(noise) * envelope(n, 0.006, 0.001, 0.01, 0.0, 0.005)
        place(sig * 0.30 * level * 0.3, slot * step)
    for start, notes in chip["flips"]:
        seg = int(0.06 * SR)
        hz = np.concatenate([np.full(seg, freq(name)) for name in notes])
        n = len(hz)
        t = np.arange(n) / SR
        sig = pulse(hz, n, 0.25) * np.minimum(t / 0.003, 1.0) * np.exp(-t / (0.12 if len(notes) > 2 else 1.0))
        sig *= np.minimum(1.0, (n - np.arange(n)) / (0.005 * SR))
        place(sig * 0.30 * level * 0.5, start)
    held = np.array([np.repeat(c[::2], 2)[:total] for c in out])
    # Out by 2.4 s, so the quantize noise is gone before the echo tail is the only thing left.
    fade = np.clip((2.4 - np.arange(total) / SR) / 0.5, 0.0, 1.0)
    return quantize8(held * 0.5 * (1 - np.cos(np.pi * fade)))


def render(score, chip_level=0.0):
    total = int(SR * LENGTH)
    mix = np.zeros((2, total + SR))

    def place(sig, start, pan=0.0):
        i = int(round(start * SR))
        end = min(mix.shape[1], i + len(sig))
        if i < end:
            left, right = math.sqrt((1 - pan) / 2), math.sqrt((1 + pan) / 2)
            mix[0, i:end] += sig[:end - i] * left
            mix[1, i:end] += sig[:end - i] * right

    for event in score["events"]:
        start, name, held, vol = event[:4]
        if name == "tick":
            n = int(held * SR)
            sig = lfsr_noise(n, 6) * envelope(n, 0.01, 0.001, 0.01, 0.0, 0.01)
            place(sig * vol / 15 * 0.30, start)
            continue
        opts = event[4]
        if opts.get("wave") == "sine":
            n = int(SR * (held + 6 * opts["tau"]))
            t = np.arange(n) / SR
            hz = freq(name)
            # A touch of second harmonic, a 3 ms attack, and an exponential fall.
            sig = np.sin(2 * np.pi * hz * t) + 0.01 * np.sin(4 * np.pi * hz * t)
            sig *= np.minimum(t / 0.003, 1.0) * np.exp(-t / opts["tau"])
            place(sig * vol / 15 * 0.30, start, opts["pan"])
            continue
        n = int(SR * (held + 0.3))
        t = np.arange(n) / SR
        hz = freq(name)
        if "slide" in opts:
            target, secs = opts["slide"]
            hz = hz * (freq(target) / hz) ** np.clip(t / secs, 0, 1)
        # 12.5% for the first two frames, then the note's own duty.
        duty = np.where(t < 2 / 60, 0.125, opts.get("duty", 0.25))
        sig = pulse(hz, n, duty)
        if "stutter" in opts:
            secs, repeats = opts["stutter"]
            sig = np.concatenate([np.tile(sig[:int(secs * SR)], repeats), sig])
            n = len(sig)
        env = envelope(n, held * 0.92 + (len(sig) - int((held + 0.3) * SR)) / SR, 0.003,
                       opts.get("decay", 0.15), 0.6, 0.1)
        sig = sig * env
        if "crush" in opts:
            sig = crush(sig, *opts["crush"])
        place(sig * vol / 15 * 0.30, start)

    if "echo" in score:
        # Each repeat is the dry mix with the channels swapped, later and quieter.
        delay, feedback, level = score["echo"]
        dry = mix.copy()
        step = int(round(delay * SR))
        for k in range(1, 12):
            shifted = np.roll(dry[::-1] if k % 2 else dry, k * step, axis=1)
            shifted[:, :k * step] = 0.0
            mix += shifted * level * feedback ** (k - 1)
    if "chip" in score and chip_level > 0:
        mix[:, :total] += chip_layers(score, chip_level)
    if "fade" in score:
        fade = int(score["fade"] * SR)
        end = total - int(0.02 * SR)
        mix[:, end - fade:end] *= 0.5 * (1 + np.cos(np.linspace(0, np.pi, fade)))
    return mix[:, :total], score["cutoff"]


def one_pole(x, cutoff, high=False):
    a = math.exp(-2 * math.pi * cutoff / SR)
    y = np.empty_like(x)
    acc = 0.0
    prev = 0.0
    for i in range(len(x)):
        if high:
            acc = a * (acc + x[i] - prev)
            prev = x[i]
        else:
            acc = (1 - a) * x[i] + a * acc
        y[i] = acc
    return y


def biquad(x, b, a):
    y = np.empty_like(x)
    x1 = x2 = y1 = y2 = 0.0
    for i in range(len(x)):
        v = x[i]
        out = b[0] * v + b[1] * x1 + b[2] * x2 - a[0] * y1 - a[1] * y2
        x2, x1, y2, y1 = x1, v, y1, out
        y[i] = out
    return y


def loudness(mix):
    # BS.1770: K-weighting, 400 ms blocks every 100 ms, the absolute and relative gates.
    w = [biquad(biquad(c, (1.53512485958697, -2.69169618940638, 1.19839281085285),
                       (-1.69065929318241, 0.73248077421585)),
                (1.0, -2.0, 1.0), (-1.99004745483398, 0.99007225036621)) for c in mix]
    block, step = int(0.4 * SR), int(0.1 * SR)
    sq = sum(np.concatenate([[0.0], np.cumsum(c * c)]) for c in w)
    starts = np.arange(0, mix.shape[1] - block + 1, step)
    power = (sq[starts + block] - sq[starts]) / block
    lufs = -0.691 + 10 * np.log10(np.maximum(power, 1e-20))
    kept = power[lufs > -70]
    gate = -0.691 + 10 * math.log10(kept.mean()) - 10
    kept = kept[-0.691 + 10 * np.log10(kept) > gate]
    return -0.691 + 10 * math.log10(kept.mean())


def soft_limit(x, knee):
    # Untouched under the knee, then bent smoothly toward the ceiling.
    over = np.abs(x) > knee
    room = CEILING - knee
    y = x.copy()
    y[over] = np.sign(x[over]) * (knee + room * np.tanh((np.abs(x[over]) - knee) / room))
    return y


def finish(mix, cutoff, out, target):
    mix = np.array([one_pole(one_pole(one_pole(c, 20.0, high=True), cutoff), cutoff * 1.5) for c in mix])
    n = mix.shape[1]
    # In over the first 10 ms, and the last 20 ms silent.
    fade_in = int(0.01 * SR)
    mix[:, :fade_in] *= 0.5 * (1 - np.cos(np.linspace(0, np.pi, fade_in)))
    mix[:, n - int(0.02 * SR):] = 0.0
    # Up to the loudness, with the peaks bent under the ceiling as it gets there.
    gain = 10 ** ((target - loudness(mix)) / 20)
    for _ in range(8):
        shaped = soft_limit(mix * gain, 0.75 * CEILING)
        miss = target - loudness(shaped)
        if abs(miss) < 0.05:
            break
        gain *= 10 ** (miss / 20)
    data = np.round(shaped.T * 32767).astype("<i2")
    data[0] = data[-1] = 0
    with wave.open(out, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(data.tobytes())
    peak = np.max(np.abs(data)) / 32768
    print("%s: %.2f s, peak %.2f dBFS, %.2f LUFS" % (out, n / SR, 20 * math.log10(peak), loudness(shaped)))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--variant", choices=sorted(SCORES), default="e")
    parser.add_argument("--out", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "boot-alt.wav"))
    parser.add_argument("--chip", type=float, default=CHIP, help="chip layer level against the sine, e only")
    parser.add_argument("--lufs", type=float, default=None, help="integrated loudness to render at (default per variant)")
    args = parser.parse_args()
    mix, cutoff = render(SCORES[args.variant](), args.chip)
    finish(mix, cutoff, args.out, LOUDNESS[args.variant] if args.lufs is None else args.lufs)


main()
