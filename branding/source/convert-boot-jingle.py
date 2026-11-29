"""Makes ../boot.wav from the source track: 48 kHz, stereo, 16-bit PCM, 4.55 s.

    python3 convert-boot-jingle.py <source.mp3> [--out FILE]

The mp3 is not in the repository. The one the conversion was made from:

    size    264150 bytes
    sha256  692d3957cc7c5261b541deac40f9ab620f52c598c56a4f2d984929bf7b2f542e

afconvert (macOS) decodes and resamples it to 48 kHz. numpy does the rest: the first sample is
zero after a 2 ms fade in, the file is cut or padded to 4.55 s, and the end fades out over 150 ms
into 20 ms of digital silence. The level is the track's own, with no normalizing. It stops if the
peak would be over -3 dBFS.
"""
import argparse
import hashlib
import math
import os
import subprocess
import sys
import tempfile
import wave

import numpy as np

SR = 48000
LENGTH = 4.55
PEAK_DB = -3.0
KNOWN_SHA256 = "692d3957cc7c5261b541deac40f9ab620f52c598c56a4f2d984929bf7b2f542e"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("mp3")
    parser.add_argument("--out", default=os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "boot.wav"))
    args = parser.parse_args()
    with open(args.mp3, "rb") as f:
        digest = hashlib.sha256(f.read()).hexdigest()
    if digest != KNOWN_SHA256:
        print("warning: sha256 %s is not the file the header names" % digest, file=sys.stderr)
    with tempfile.TemporaryDirectory() as tmp:
        decoded = os.path.join(tmp, "decoded.wav")
        subprocess.run(["afconvert", "-f", "WAVE", "-d", "LEI16@%d" % SR, "-c", "2", args.mp3, decoded], check=True)
        with wave.open(decoded, "rb") as w:
            assert (w.getnchannels(), w.getsampwidth(), w.getframerate()) == (2, 2, SR)
            pcm = np.frombuffer(w.readframes(w.getnframes()), "<i2").reshape(-1, 2)
    total = int(round(SR * LENGTH))
    x = np.zeros((total, 2))
    n = min(total, len(pcm))
    x[:n] = pcm[:n] / 32768.0
    fade_in = int(0.002 * SR)
    x[:fade_in] *= (0.5 * (1 - np.cos(np.linspace(0, np.pi, fade_in))))[:, None]
    silent = int(0.02 * SR)
    fade_out = int(0.15 * SR)
    x[total - silent - fade_out:total - silent] *= (0.5 * (1 + np.cos(np.linspace(0, np.pi, fade_out))))[:, None]
    x[total - silent:] = 0.0
    data = np.round(x * 32767).astype("<i2")
    data[0] = data[-1] = 0
    peak = np.max(np.abs(data)) / 32768
    peak_db = 20 * math.log10(peak)
    if peak_db > PEAK_DB:
        sys.exit("peak %.2f dBFS is over %.1f" % (peak_db, PEAK_DB))
    with wave.open(args.out, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(data.tobytes())
    print("%s: %.2f s, peak %.2f dBFS" % (args.out, total / SR, peak_db))


main()
