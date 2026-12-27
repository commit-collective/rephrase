"""The test signal of the emulator checks, and its decoder. Standard library only.

The decks play a synthetic track instead of music: a short click on every beat and nothing between. Each click is a
pure tone whose pitch tells which beat it is, counted modulo 32 (beat 0 of bar 0 is index 0, beat 3 of bar 2 is
index 11). The right channel carries another index of the same table, five steps on, so a swapped or mono output
shows. From any stretch of Rephrase's output, decode() finds each click, its frame and its index: where a take was
cut, when it starts, which channel is which.

The tones are spaced a twelfth of an octave apart. A deck plays the track as a record, faster and higher, and so
does a take, so the decoder is told the playback speed. A guess within about 2% still decodes.
"""

import math
import struct
import wave

RATE = 44100
BPM = 120.0
BEATS = 512  # 128 bars, over four minutes at 120 BPM: longer than any check
STEPS = 32
RIGHT_SHIFT = 5
CLICK_SECONDS = 0.04
LEVEL = 0.5


def tone(index, base):
    """The frequency of click `index` for a track whose lowest tone is `base` Hz."""
    return base * 2.0 ** ((index % STEPS) / 12.0)


def make_track(path, base=1000.0, bpm=BPM, beats=BEATS, first=0):
    """Writes the track as a 16-bit stereo WAV at 44.1 kHz. `first` is the index of its first click."""
    per_beat = RATE * 60.0 / bpm
    total = int(round(per_beat * beats))
    left = [0.0] * total
    right = [0.0] * total
    length = int(CLICK_SECONDS * RATE)
    for beat in range(beats):
        at = int(round(beat * per_beat))
        fl, fr = tone(first + beat, base), tone(first + beat + RIGHT_SHIFT, base)
        for n in range(min(length, total - at)):
            envelope = LEVEL * math.sin(math.pi * n / length) ** 2
            left[at + n] = envelope * math.sin(2.0 * math.pi * fl * n / RATE)
            right[at + n] = envelope * math.sin(2.0 * math.pi * fr * n / RATE)
    frames = bytearray()
    for l, r in zip(left, right):
        frames += struct.pack("<hh", int(l * 32767), int(r * 32767))
    with wave.open(path, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(bytes(frames))


def _goertzel(samples, start, count, freq):
    k = 2.0 * math.cos(2.0 * math.pi * freq / RATE)
    s1 = s2 = 0.0
    for n in range(start, start + count):
        s0 = samples[n] + k * s1 - s2
        s2, s1 = s1, s0
    return s1 * s1 + s2 * s2 - k * s1 * s2


def _index(samples, start, count, base, speed):
    powers = [_goertzel(samples, start, count, tone(i, base) * speed) for i in range(STEPS)]
    best = max(range(STEPS), key=lambda i: powers[i])
    rest = sorted(powers)[-2]
    return best, (powers[best] / rest if rest > 0 else float("inf"))


class Click:
    """A decoded click: its first frame, the index of each channel, and whether the two agree."""

    def __init__(self, frame, left, right, clear):
        self.frame = frame
        self.left = left
        self.right = right
        self.clear = clear

    @property
    def stereo_ok(self):
        return self.right == (self.left + RIGHT_SHIFT) % STEPS

    def __repr__(self):
        return "Click(%d, %d/%d%s)" % (self.frame, self.left, self.right, "" if self.clear else " unclear")


def decode(interleaved, base=1000.0, speed=1.0, threshold=0.02):
    """The clicks in interleaved stereo floats (left, right, left ...), in order. A click cut by either end of the
    recording is left out."""
    left = interleaved[0::2]
    right = interleaved[1::2]
    n = min(len(left), len(right))
    gap = int(0.03 * RATE)  # a click starts after this much quiet
    window = int(min(CLICK_SECONDS / max(speed, 1e-3), 0.06) * RATE * 0.8)
    clicks = []
    # A click already sounding when the recording starts is cut: it is not decoded. One that starts after the first
    # few periods of its tone is whole.
    lead = min(n, int(0.003 * RATE))
    sounding = any(abs(left[k]) > threshold or abs(right[k]) > threshold for k in range(lead))
    quiet = 0 if sounding else gap
    i = 0
    while i < n:
        loud = abs(left[i]) > threshold or abs(right[i]) > threshold
        if loud and quiet >= gap and i + window < n:
            il, cl = _index(left, i, window, base, speed)
            ir, cr = _index(right, i, window, base, speed)
            clicks.append(Click(i, il, ir, min(cl, cr) > 4.0))
            i += window
            quiet = 0
            continue
        quiet = 0 if loud else quiet + 1
        i += 1
    return clicks


def peak(interleaved):
    return max((abs(v) for v in interleaved), default=0.0)
