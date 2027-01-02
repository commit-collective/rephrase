"""Rephrase's checks in the DJS-1000 emulator, with simulated decks and the test track of clicks.py.

    python tests/emu/checks.py [--slot 40] [--binary out/rephrase] [--bootmenu PATH] [--only NAME,...] [--list]

The emulator boots once, then every check starts from a reset Rephrase (see rig.py). Each check measures, and the
report says what it measured, what it could not and why. The report goes to build/emu-checks/report.json beside the
log of the run. A check fails on a wrong behaviour. Timings are reported, and fail only past a wide limit, until the
unit has given numbers to compare them with.

The clicks tell which beat of the track they are, so a check knows which bar a take holds, not only that it is one.
Presses that must land at a known place in the bar wait for it on the deck's clock (rig.at_beat), half a beat or more
from any beat.

The emulator, its firmware and the boot menu are the user's own and stay outside the repository.
"""

import argparse
import base64
import collections
import concurrent.futures
import json
import os
import struct
import sys
import threading
import time
import traceback
import wave
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import rig  # noqa: E402
import clicks  # noqa: E402
from deckbench.protocols.pdb import build_pdb, device_string, track_row  # noqa: E402  (on the path through rig)
from layout import lamp_level, rgb_lamp  # noqa: E402  (the emulator's app/, on the path through rig)

LIVE_SAMPLING, SHIFT, MUTE, PLAY, STOP, REC = (5, 6), (2, 0), (1, 4), (2, 3), (2, 2), (2, 1)
NUDGE_DOWN, NUDGE_UP = (6, 2), (6, 1)
SYNC, TEMPO_RESET, MASTER = (6, 5), (6, 3), (6, 6)
TEMPO_FADER_WORD, TEMPO_FADER_MIDDLE, TEMPO_FADER_END = 0x58, 512, 1023
STEP1, SCENE, SLICE, HOT_SLICE, SCALE = (3, 0), (2, 6), (1, 6), (1, 5), (1, 7)
MODE = (2, 5)
STEM_TYPES = ((62, 116), (62, 202), (62, 288), (62, 374))  # on SCALE: DRUMS, BASS, VOCALS and OTHER
FX_SELECT, FX_ON, FX_LEVEL_WORD = (5, 7), (6, 7), 0x5a  # FX_SELECT: the FX page
PROJECT, HOME, BACK, BROWSE_PUSH, BROWSE = (5, 5), (1, 3), (1, 2), (1, 1), 0  # BROWSE: the browse knob's encoder
POWER = (5, 4)
KNOB_INPUT, KNOB_TAKE_LENGTH = 1, 2  # the encoders of knobs 1 and 2, INPUT and LENGTH in sampling mode
KNOB_WINDOW, KNOB_JUMP = 5, 6  # there too, with a window on a track
KNOB_WARP, KNOB_MARKER = 1, 2  # on the SLICE page, MARKER on HOT SLICE too
KNOB_VARY, KNOB_DISTURB = 1, 3  # on the HOT SLICE page
KNOB_EFFECT, KNOB_SIZE, KNOB_FEEDBACK = 1, 2, 3  # on the FX page
KNOB_LENGTH = 1  # on view D
KNOB_DRUMS, DRUMS_READOUT = 1, (54, 450)  # on SCALE, with what it says at the foot of the screen
MAIN_FX_TILE = (695, 250)  # there too
SNAPSHOT_LINE = (60, 342)  # over the snapshots on view B
PATTERN = (2, 7)
BAR1, BAR2, BAR3, BAR4, STEP2 = (5, 0), (5, 1), (5, 2), (5, 3), (3, 1)
THREE_BARS_AGO = (205, 200)  # on the sampling page
STRIP_HOLD = (2, 4)
EXIT_LOOP = (715, 73)  # on view D
# The buttons of the arranger page, which PATTERN opens
ARRANGER_REC, ARRANGER_LOOP, ARRANGER_WAV, ARRANGER_CLEAR = (243, 390), (400, 390), (557, 390), (714, 390)
DIALOG_CANCEL, DIALOG_SAVE_OVER = (268, 287), (532, 287)  # the two choices of SAVE OVER's question
PROJECT_NEW, PROJECT_ROW_1, PROJECT_RENAME = (103, 146), (490, 120), (500, 386)
START_ROW_1 = (600, 160)
CARD_1, RANGE_1, RANGE_2 = (57, 160), (438, 74), (539, 74)  # on the SNAPSHOTS page
CARD_ARM, CARD_DELETE = (138, 386), (662, 386)  # its buttons
KEYBOARD_OK = ((652, 224), (580, 284))  # O and K
KEYBOARD_DONE = (700, 404)
CONTROLS, CONTROLS_SHORTCUTS = (90, 368), (640, 78)  # in the settings
CONTROLS_SNAPSHOTS, CONTROLS_PROJECT = (690, 311), (490, 369)  # its pages
LIVE_LAMP = 0x02
STOP_LAMP = 0x15
USB_LAMP = 0x00
USB_STOP = (1, 0)
BEAT = clicks.RATE * 60.0 / clicks.BPM  # frames
OUT = os.path.join(rig.REPO, "build", "emu-checks")
UNIT_DATA = "/media/usb1/sda1/data"  # the data folder, as the app sees it
SCREEN_W = 800
BEAT_LIMIT = 0.002 * clicks.RATE  # frames: how far a beat of a take may be from its place
PHASE_LIMIT = 0.010 * clicks.RATE  # frames: LINE IN's 128 frames of play in the emulator, a period and a margin
LINE_IN_LAG = 192  # frames: LINE IN alone in PHONES comes a round trip after the deck
SKEW_LIMIT = 64  # frames
MATCHED = 4  # clicks matched between the outputs, at least, for a phase
SEEK_LEAD = 0.04  # seconds: about the way of a request to the bench, through WSL
LIVE_WATCH = 1.5
STICK_ELSEWHERE = "The boot stick is still mounted elsewhere"
SLOW_WRITE_MS = 2500  # a stick that slow on each write
UI_STALL_MS = 400  # a frame loop that slow now and then  # seconds: a screen that does not change for this long, with a deck playing, has stopped


_POOL = None


def decode(interleaved, **kw):
    """clicks.decode in another process, so that the decoding does not hold up this one's work with the session."""
    global _POOL
    if _POOL is None:
        _POOL = concurrent.futures.ProcessPoolExecutor(max_workers=2)
    return _POOL.submit(clicks.decode, interleaved, **kw).result()


class Failed(Exception):
    pass


class InputSlipped(Failed):
    """LINE IN was uneven while a take was recorded. The emulator drops or repeats frames to catch up with the deck
    when the PC is slow, so the check runs once more. A second time in a row fails."""


class Check:
    """What one check found: measures, notes on what it could not measure, and its verdict."""

    def __init__(self, name):
        self.name, self.measures, self.unavailable, self.notes = name, {}, [], []
        self.ok, self.error, self.seconds = None, None, 0.0

    def measure(self, key, value):
        self.measures[key] = value
        return value

    def expect(self, condition, what):
        if not condition:
            raise Failed(what)

    def report(self):
        return {"ok": self.ok, "error": self.error, "seconds": round(self.seconds, 1), "measures": self.measures,
                "unavailable": self.unavailable, "notes": self.notes}


class Panel:
    """The DJS-1000's controls, as the checks play them."""

    def __init__(self, r):
        self.r, self.s = r, r.session

    def press(self, bit):
        # Not the session's press, which waits for the screen to hold still: Rephrase's never does.
        self.s.tap(bit)

    def hold(self, bit, down):
        self.s.send("bit %d %d %d" % (bit[0], bit[1], 1 if down else 0))
        self.s.pump(0.08)

    def shift(self, bit=None, strip=None):
        """SHIFT held while pressing `bit` or touching the strip at `strip`."""
        self.hold(SHIFT, True)
        if bit:
            self.s.tap(bit)
        if strip is not None:
            self.s.send("strip %d" % strip)
            self.s.pump(0.2)
            self.s.send("strip -1")
            self.s.pump(0.1)
        self.hold(SHIFT, False)

    def tap(self, at):
        """A touch on the screen at (x, y)."""
        for down in 1, 0:
            self.s.send("touch %d %d %d" % ((down,) + at))
            self.s.pump(0.15)

    def stem(self, kind, n):
        """On SCALE: pad `n` with the stem type `kind` chosen, and the type let go after it."""
        self.tap(STEM_TYPES[kind])
        self.pad(n)
        self.tap(STEM_TYPES[kind])

    def pad(self, n):
        self.s.pad(n)

    def rec_pad(self, n):
        """REC held and pad `n`: it records there, over its take too."""
        self.hold(REC, True)
        self.s.pad(n)
        self.hold(REC, False)

    def shift_pad(self, n):
        self.hold(SHIFT, True)
        self.s.pad(n)
        self.hold(SHIFT, False)

    def pad_colours(self, n, seconds):
        """The colours pad `n` showed over `seconds`, as (seconds from now, (r, g, b)) at each change."""
        seen, t0 = [], time.monotonic()
        while time.monotonic() - t0 < seconds:
            self.s.pump(0.03)
            c = tuple(rgb_lamp(self.s.lamps, n))
            if not seen or seen[-1][1] != c:
                seen.append((round(time.monotonic() - t0, 2), c))
        return seen


class Log:
    """Rephrase's INFO lines since a mark."""

    def __init__(self, r):
        self.r, self.mark, self.pending = r, 0, []
        self.history = collections.deque(maxlen=20)  # every line read since the mark, for a failure to show
        self._fetch()
        self.pending = []
        self.history.clear()

    def _fetch(self):
        lines = [l[l.find("INFO "):] for l in self.r.log_text().splitlines() if " INFO " in l]
        self.pending += lines[self.mark:]
        self.history.extend(lines[self.mark:])
        self.mark = len(lines)

    def recent(self):
        self._fetch()
        return " / ".join(self.history)

    def since(self):
        self._fetch()
        new, self.pending = self.pending, []
        return new

    def wait(self, text, seconds, pump):
        """The first new line holding `text`, waiting up to `seconds`, or None. The lines after it stay unread."""
        end = time.monotonic() + seconds
        while True:
            self._fetch()
            for i, line in enumerate(self.pending):
                if text in line:
                    self.pending = self.pending[i + 1:]
                    return line
            self.pending = []
            if time.monotonic() >= end:
                return None
            pump(0.2)


def red(c):
    return c[0] > 40 and c[1] < c[0] / 3 and c[2] < c[0] / 3


def spacing(found):
    gaps = [b.frame - a.frame for a, b in zip(found, found[1:])]
    return gaps, max((abs(g - BEAT) for g in gaps), default=0.0)


def pairs(main, phones):
    """Each click of `main` with the nearest click of `phones`, when one is within half a beat."""
    out = []
    for c in main:
        near = min(phones, key=lambda p: abs(p.frame - c.frame), default=None)
        if near is not None and abs(near.frame - c.frame) < BEAT / 2:
            out.append((c, near))
    return out


def offsets(main, phones):
    """For each click of `main`, the frames to the nearest click of `phones` (main later = positive)."""
    return [a.frame - b.frame for a, b in pairs(main, phones)]


def bar(n):
    """The indices of bar `n` of the track (bar 0 holds beats 0 to 3), as the clicks give them."""
    return [(4 * n + k) % clicks.STEPS for k in range(4)]


def bar_at(beats):
    """The bar the deck is in at `beats` from the track's first beat."""
    return int(beats // 4)


def is_bar_loop(indices):
    """Whether `indices` cycle through the four beats of one bar of the track, in order."""
    top = min(indices, default=1) if indices else 1
    return top % 4 == 0 and all(b == top + (a - top + 1) % 4 for a, b in zip(indices, indices[1:]))


def loops_bar(indices, n):
    """Whether `indices` cycle through bar `n` of the track, in order, all four beats heard."""
    return is_bar_loop(indices) and sorted(set(indices)) == sorted(bar(n))


def advances(indices):
    """Whether `indices` walk on through the track, beat after beat, as LINE IN does and a take cannot."""
    return len(indices) > 4 and all(b == (a + 1) % clicks.STEPS for a, b in zip(indices, indices[1:]))


def line_in_met(c, main, phones, take, what):
    """The pairs of a take on MAIN and LINE IN alone in PHONES, after making sure that is what each holds."""
    m, ph = decode(main), decode(phones)
    on_main, on_phones = [k.left for k in m], [k.left for k in ph]
    c.expect(is_bar_loop(on_main) and sorted(set(on_main)) == take,
             "%s: MAIN does not play the take %s: %s" % (what, take, on_main))
    c.expect(advances(on_phones), "%s: PHONES does not play LINE IN alone: %s" % (what, on_phones))
    met = pairs(m, ph)
    c.expect(len(met) >= MATCHED, "%s: %d clicks matched between the outputs" % (what, len(met)))
    c.expect(*whole([k for pair in met for k in pair], what))
    return met


def median(values):
    v = sorted(values)
    return v[len(v) // 2] if v else None


def ms(frames):
    return frames * 1000.0 / clicks.RATE


def whole(found, what):
    """Every click clear and in stereo."""
    bad = [k for k in found if not (k.clear and k.stereo_ok)]
    return not bad, "%s: a click is unclear or its channels are swapped: %s" % (what, bad[:3])


# ---- the checks ----------------------------------------------------------------------------------------------------


def check_reset(r, c):
    """A reset gives Rephrase in its boot state: performing, the monitor off, no take, the pads dark."""
    t = time.monotonic()
    r.reset()
    c.measure("reset_seconds", round(time.monotonic() - t, 2))
    log = Log(r)
    s = r.session
    s.pump(0.5)
    c.expect(lamp_level(s.lamps, LIVE_LAMP) == 0, "SAMPLING is lit after a reset")
    lit = [n for n in range(16) if any(rgb_lamp(s.lamps, n))]
    c.measure("pads_lit", lit)
    c.expect(not lit, "pads are lit after a reset: %s" % lit)
    main, phones = s.record_both(1.5)
    c.expect(min(len(main), len(phones)) >= 2 * clicks.RATE, "the outputs gave %d and %d samples in 1.5 s"
             % (len(main), len(phones)))
    c.expect(clicks.peak(main) == 0.0, "MAIN is not silent after a reset")
    c.expect(not decode(phones), "PHONES plays clicks after a reset: the monitor or a take is on")
    c.notes.append("log: " + " / ".join(log.since()[-3:]))


def check_first_take(r, c):
    """The first take from the master deck: armed, recorded on the next bar, launched on a bar, in phase with the
    master, looping its four beats in stereo."""
    p, s, log = Panel(r), r.session, Log(r)
    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE SAMPLING", 3, s.pump), "SAMPLING does not enter sampling")
    armed, unsure = r.at_beat(0.5, s.pump)
    c.measure("press_unsure_beats", round(unsure, 3))
    p.pad(0)
    colours = p.pad_colours(0, 6.0)
    c.measure("pad_colours", colours[:12])
    blinks = sum(1 for a, b in zip(colours, colours[1:]) if red(a[1]) and not any(b[1]))
    held = [b[0] - a[0] for a, b in zip(colours, colours[1:]) if red(a[1])]
    c.expect(blinks >= 1, "the armed pad does not blink red")
    c.expect(held and max(held) >= 1.5, "the recording pad does not stay red for a bar")
    c.expect(colours and any(colours[-1][1]) and not red(colours[-1][1]), "the pad is not dim after the take")
    done = log.wait("finished:", 4, s.pump)
    c.expect(done and "4 beats" in done, "no four-beat take: %s" % done)
    hits = log.wait("hits:", 2, s.pump)
    if hits:
        c.notes.append(hits)

    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE PERFORMING", 3, s.pump), "SAMPLING does not leave sampling")
    main, phones = s.record_both(6.0, lambda: p.pad(0))
    air = log.wait("on air", 1, s.pump)
    c.expect(air, "the take does not go on air")
    found = decode(main)
    c.expect(len(found) >= 6, "MAIN has %d clicks in 6 s" % len(found))
    first = found[0]
    c.measure("launch_frames", first.frame)
    c.expect(first.left % 4 == 0, "the take does not start on its first beat: index %d" % first.left)
    c.expect(first.frame <= 2 * clicks.RATE + BEAT / 2, "the take waited more than a bar")
    loop = [k.left for k in found[:8]]
    want = bar_at(armed) + 1
    c.measure("indices", loop)
    c.measure("expected_bar", bar(want))
    c.expect(loops_bar(loop, want), "the take is not the bar after the press %s: %s" % (bar(want), loop))
    c.expect(*whole(found, "MAIN"))
    gaps, worst = spacing(found)
    c.measure("beat_error_frames_max", round(worst, 1))
    c.expect(worst < BEAT_LIMIT, "beats are off by %.1f ms" % ms(worst))
    c.measure("main_peak", round(clicks.peak(main), 3))

    # The phase against the master: LINE IN alone in PHONES, as sampling mode has it, against the take alone on MAIN,
    # then MAIN in both, which must be the same. Each take beat must meet the same beat of the bar on LINE IN: a whole
    # beat off would still look in time.
    p.press(LIVE_SAMPLING)
    s.pump(0.3)
    main, phones = s.record_both(3.0)
    met = line_in_met(c, main, phones, sorted(bar(want)), "the phase")
    p.press(LIVE_SAMPLING)
    s.pump(0.3)
    main2, phones2 = s.record_both(3.0)
    skew = offsets(decode(phones2), decode(main2))
    c.expect(len(skew) >= MATCHED, "%d clicks matched between MAIN and its copy in PHONES" % len(skew))
    wrong = [(a.left, b.left) for a, b in met if a.left % 4 != b.left % 4]
    c.measure("beats_met", len(met))
    c.expect(not wrong, "the take's beats meet other beats of the bar on LINE IN: %s" % wrong[:4])
    c.measure("phones_skew_frames", median(skew))
    c.expect(abs(median(skew)) < SKEW_LIMIT, "PHONES lags MAIN by %d frames" % median(skew))
    phase = median([a.frame - b.frame for a, b in met]) + LINE_IN_LAG
    c.measure("phase_frames", phase)
    c.measure("phase_ms", round(ms(phase), 2))
    c.expect(abs(phase) < PHASE_LIMIT, "the take is %.1f ms off the master" % ms(phase))


def line_in(r, c):
    """INPUT on LINE IN, which hears the track deck, then out of sampling. A start of Rephrase puts INPUT on MASTER."""
    p, s, log = Panel(r), r.session, Log(r)
    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE SAMPLING", 3, s.pump), "SAMPLING does not enter sampling")
    for _ in range(7):  # one click at a time: past the deck MASTER follows, to LINE IN
        s.send("enc %d 1" % KNOB_INPUT)
        if log.wait("INPUT LINE IN", 0.6, s.pump):
            break
    else:
        c.expect(False, "knob 1 does not reach LINE IN: %s" % log.recent())
    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE PERFORMING", 3, s.pump), "SAMPLING does not leave sampling")


def restart(r, c):
    """Rephrase started again with what is on the stick, and INPUT on LINE IN."""
    r.reset(keep_data=True)
    line_in(r, c)


def take_on_main(r, c, pad=0):
    """Records a four-beat take on `pad` and launches it on MAIN. Returns the Log, past its launch, and the take's
    indices, as MAIN plays them."""
    log, armed = record_take(r, c, pad)
    launch(r, c, log, pad)
    s = r.session
    s.pump(2.2)
    found = decode(s.record(2.5))
    loop = [k.left for k in found]
    want = bar(bar_at(armed) + 1)
    c.expect(len(loop) >= 4 and loops_bar(loop, bar_at(armed) + 1),
             "the take on MAIN is not the bar after the press %s: %s" % (want, loop))
    _, worst = spacing(found)
    if worst >= BEAT_LIMIT:
        raise InputSlipped("the take was recorded with a beat %.1f ms off its place" % ms(worst))
    return log, sorted(want)


def record_take(r, c, pad=0, log=None):
    """Records a four-beat take on `pad`, armed half a beat into a bar of the track deck, and leaves sampling.
    Returns the Log, past the take, and where the deck was at the press, in beats."""
    p, s = Panel(r), r.session
    log = log or Log(r)
    if lamp_level(s.lamps, LIVE_LAMP) == 0:
        p.press(LIVE_SAMPLING)
        c.expect(log.wait("MODE SAMPLING", 3, s.pump), "SAMPLING does not enter sampling")
    before = deck_state(r)
    armed, _ = r.at_beat(0.5, s.pump)
    p.pad(pad)
    watch = 4.5  # seconds: armed for half a bar, then a bar of recording
    colours = p.pad_colours(pad, watch)
    if not log.wait("finished:", 3.5, s.pump):
        c.notes.append("deck before the press: %s" % before)
        c.notes.append("deck now: %s" % deck_state(r))
        c.notes.append("pad %d: %s" % (pad, colours))
        c.notes.append("log: %s" % log.recent())
        c.expect(False, "the take does not finish: %s" % stuck(colours, watch))
    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE PERFORMING", 3, s.pump), "SAMPLING does not leave sampling")
    return log, armed


def launch(r, c, log, pad=0, seconds=3):
    """Launches the take on `pad` on MAIN, from its top on a bar."""
    Panel(r).pad(pad)
    c.expect(log.wait("on air", seconds, r.session.pump), "the take does not go on air")


def deck_state(r):
    """The track deck as the bench has it, briefly."""
    try:
        d = r.bench.state()["decks"][str(rig.TRACK_DECK)]
        return {k: d.get(k) for k in ("play", "master", "bpm", "beat", "phase", "loop", "loop_from") if k in d} or d
    except Exception as e:  # noqa: BLE001  (a note only)
        return repr(e)


def stuck(colours, seconds):
    """What the pad's colours over `seconds` say about a take that did not come: not armed, armed and waiting, or
    recording."""
    if not colours or not any(any(c) for _, c in colours):
        return "the pad never lit: the press was not taken"
    reds = [t for t, c in colours if red(c)]
    if not reds:
        return "the pad lit but never red: %s" % colours[:6]
    ends = [t for t, _ in colours[1:]] + [seconds]  # the last colour lasts to the end of the watch
    held = max((end - t for (t, c), end in zip(colours, ends) if red(c)), default=0.0)
    if red(colours[-1][1]) and held >= 1.5:
        return "the pad stays red: recording, never finished"
    if held >= 1.5:
        return "the pad was red for a bar, then changed: recorded, but no finished line in the log"
    return "the pad blinks red: armed, waiting for a bar that never came"


def check_retro(r, c):
    """In sampling, SHIFT and an empty pad catch the bar that just ended, at once. Outside it they do nothing, and SHIFT +
    REC with a pad catches it over that pad's take. Another page leaves sampling, and BACK returns to it."""
    p, s, log = Panel(r), r.session, Log(r)
    s.pump(2.5)
    p.shift_pad(1)
    c.expect(not log.wait("finished:", 1, s.pump), "SHIFT + an empty pad keeps bars outside sampling")
    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE SAMPLING", 3, s.pump), "SAMPLING does not enter sampling")
    for page, name in ((FX_SELECT, "FX"), (PROJECT, "PROJECT")):
        p.press(page)
        c.expect(log.wait("MODE PERFORMING", 3, s.pump), "%s does not leave sampling" % name)
        s.pump(0.2)
        c.expect(lamp_level(s.lamps, LIVE_LAMP) == 0, "SAMPLING stays lit under %s" % name)
        p.press(BACK)
        c.expect(log.wait("MODE SAMPLING", 3, s.pump), "BACK does not return from %s to sampling" % name)
    pressed, _ = r.at_beat(1.5, s.pump)
    t = time.monotonic()
    p.hold(SHIFT, True)
    p.pad(1)
    p.hold(SHIFT, False)
    done = log.wait("finished:", 2, s.pump)
    c.measure("retro_seconds", round(time.monotonic() - t, 2))
    c.expect(done and "4 beats" in done, "no four-beat retro take: %s" % done)
    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE PERFORMING", 3, s.pump), "SAMPLING does not leave sampling")
    p.pad(1)
    c.expect(log.wait("on air", 3, s.pump), "the retro take does not go on air")
    found = decode(s.record(4.5))
    loop = [k.left for k in found[:8]]
    want = bar_at(pressed) - 1
    c.measure("indices", loop)
    c.measure("expected_bar", bar(want))
    c.expect(len(loop) >= 6 and loops_bar(loop, want), "the retro take is not the bar that ended %s: %s"
             % (bar(want), loop))
    c.expect(*whole(found, "MAIN"))
    p.press(LIVE_SAMPLING)
    others = r.log_text().count("TAKE 1 started")
    p.hold(REC, True)
    c.expect(not log.wait("started", 5, s.pump), "REC records before it is let go")
    p.pad(2)
    p.hold(REC, False)
    done = log.wait("finished:", 7, s.pump)
    c.expect(done and "TAKE 3 " in done, "REC held and a pad do not record on it: %s" % done)
    c.expect(r.log_text().count("TAKE 1 started") == others, "REC held and a pad record on the free pad too")
    p.press(LIVE_SAMPLING)
    p.hold(SHIFT, True)
    p.rec_pad(1)
    p.hold(SHIFT, False)
    done = log.wait("finished:", 2, s.pump)
    c.expect(done and "TAKE 2 " in done, "SHIFT + REC and a pad keep nothing on it: %s" % done)
    c.expect(not log.wait("TAKE 1 finished:", 1, s.pump), "SHIFT + REC and a pad keep the bar on the free pad too")


def check_bars(r, c):
    """While sampling, a touch on a bar chooses it and a pad keeps it, even once the next bar has begun."""
    p, s, log = Panel(r), r.session, Log(r)
    p.press(LIVE_SAMPLING)
    s.pump(9)
    touched, _ = r.at_beat(1.5, s.pump)
    p.tap(THREE_BARS_AGO)
    s.shot(os.path.join(OUT, "bars_chosen.png"))
    r.at_beat(1.5, s.pump)
    p.pad(1)
    done = log.wait("finished:", 2, s.pump)
    c.expect(done and "TAKE 2" in done and "4 beats" in done, "no take of the chosen bar: %s" % log.recent())
    p.press(BAR2)  # a view leaves sampling
    c.expect(log.wait("MODE PERFORMING", 3, s.pump), "BAR 2 does not leave sampling")
    p.pad(1)
    c.expect(log.wait("on air", 3, s.pump), "the kept bar does not go on air")
    found = decode(s.record(4.5))
    loop = [k.left for k in found[:8]]
    want = bar_at(touched) - 3
    c.measure("indices", loop)
    c.measure("expected_bar", bar(want))
    c.expect(len(loop) >= 6 and loops_bar(loop, want), "the take is not the bar touched %s: %s" % (bar(want), loop))
    c.expect(*whole(found, "MAIN"))


def check_sources(r, c):
    """With INPUT on MAIN or a take, PHONES play it, and a pad or REC takes the window on what it played at once, moved
    or not: a take of the take on air, on the same bar. PHONES go round a window that was moved. LINE IN is not heard."""
    p, s = Panel(r), r.session
    log, want = take_on_main(r, c, 0)

    def phones(what, found):
        loop = [k.left for k in found]
        c.measure(what, loop)
        c.expect(len(loop) >= 4 and set(loop) <= set(want), "%s: PHONES play %s, not %s" % (what, loop, want))
        c.expect(*whole(found, "PHONES"))

    input_main(r, c, log)
    s.pump(1)
    main, ph = (decode(x) for x in s.record_both(3.0))
    phones("phones_main", ph)
    met = pairs(main, ph)
    c.expect(len(met) >= MATCHED and all(a.left == b.left for a, b in met), "PHONES are not with MAIN: %s" % met)
    p.pad(2)
    done = log.wait("finished:", 1, s.pump)
    c.expect(done and "TAKE 3" in done and "4 beats" in done, "a pad does not take MAIN's window: %s" % log.recent())
    s.send("enc %d -2" % BROWSE)
    s.pump(1)
    s.shot(os.path.join(OUT, "sources_window.png"))
    main, ph = (decode(x) for x in s.record_both(3.0))
    phones("phones_window", ph)
    met = pairs(main, ph)
    c.expect(len(met) >= MATCHED and all(a.left == b.left for a, b in met), "the window is not with MAIN: %s" % met)
    p.press(REC)
    done = log.wait("finished:", 1, s.pump)
    c.expect(done and "TAKE 2" in done and "4 beats" in done, "REC does not take the moved window: %s" % log.recent())
    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE PERFORMING", 3, s.pump), "SAMPLING does not leave sampling")
    p.pad(0)  # take 1 off and take 2 on, on the same bar
    p.pad(1)
    c.expect(log.wait("TAKE 2 on air", 4, s.pump), "take 2 does not go on air")
    s.pump(2.2)
    found = decode(s.record(2.5))
    loop = [k.left for k in found]
    c.measure("indices", loop)
    c.expect(len(loop) >= 4 and set(loop) <= set(want), "take 2 is not take 1's bar %s: %s" % (want, loop))
    c.expect(*whole(found, "MAIN"))
    # Take 1, which MAIN does not play any more
    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE SAMPLING", 3, s.pump), "SAMPLING does not enter sampling again")
    s.send("enc %d 1" % KNOB_INPUT)
    c.expect(log.wait("INPUT TAKE 1", 3, s.pump), "knob 1 does not go to TAKE 1: %s" % log.recent())
    s.pump(5)
    s.shot(os.path.join(OUT, "sources_take.png"))
    phones("phones_take", decode(s.record(3.0, which=1)))
    p.shift_pad(3)
    done = log.wait("finished:", 3, s.pump)
    c.expect(done and "TAKE 4" in done and "4 beats" in done, "SHIFT + a pad does not catch take 1: %s" % log.recent())
    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE PERFORMING", 3, s.pump), "SAMPLING does not leave sampling")
    p.pad(1)
    for pad in (2, 3):  # what was caught, one after the other
        p.pad(pad)
        c.expect(log.wait("TAKE %d on air" % (pad + 1), 4, s.pump), "take %d does not go on air" % (pad + 1))
        s.pump(2.2)
        found = decode(s.record(2.5))
        loop = [k.left for k in found]
        c.measure("caught_%d" % (pad + 1), loop)
        c.expect(len(loop) >= 4 and set(loop) <= set(want), "take %d is not take 1's bar %s: %s" % (pad + 1, want, loop))
        c.expect(*whole(found, "MAIN"))
        p.pad(pad)


def check_stop_play(r, c):
    """STOP takes the takes off MAIN at the end of the bar, PLAY brings them back from the top on the next bar."""
    p, s = Panel(r), r.session
    log, take = take_on_main(r, c)
    r.at_beat(1.5, s.pump, lead=rig.RECORD_LEAD)
    main = s.record(3.0, lambda: p.press(STOP))
    found = decode(main)
    heard = [k.left for k in found]
    c.measure("after_stop", heard)
    # Pressed halfway through the second beat: the take's third and fourth still play, then nothing.
    c.expect(heard == take[2:], "STOP halfway through beat 2 should leave the take's %s: %s" % (take[2:], heard))
    c.expect(*whole(found, "MAIN before the stop"))
    c.expect(clicks.peak(main[-2 * int(BEAT):]) < 0.01, "MAIN is not silent after the stop")
    r.at_beat(1.5, s.pump, lead=rig.RECORD_LEAD)
    main = s.record(4.5, lambda: p.press(PLAY))
    found = decode(main)
    heard = [k.left for k in found]
    c.measure("after_play", heard)
    c.expect(found, "PLAY does not bring the take back")
    c.measure("play_after_frames", found[0].frame)
    c.measure("play_after_beats", round(found[0].frame / BEAT, 2))
    c.expect(abs(found[0].frame - 2.5 * BEAT) < 0.4 * BEAT,
             "PLAY halfway through beat 2 should wait 2.5 beats, not %.2f" % (found[0].frame / BEAT))
    c.expect(heard[:4] == take, "PLAY should play the take %s from its top: %s" % (take, heard))
    gaps, worst = spacing(found)
    c.measure("beat_error_frames_max", round(worst, 1))
    c.expect(worst < BEAT_LIMIT, "beats are off by %.1f ms after PLAY" % ms(worst))
    c.expect(*whole(found, "MAIN after PLAY"))
    c.expect(lamp_level(s.lamps, STOP_LAMP) == 0, "STOP is lit while the take plays")
    r.at_beat(0.5, s.pump)
    p.press(STOP)
    waiting = set()
    for _ in range(25):  # 0.75 s: the bar ends in 3.5 beats
        s.pump(0.03)
        waiting.add(lamp_level(s.lamps, STOP_LAMP) > 0)
    c.expect(waiting == {True, False}, "STOP does not flash while it waits for the bar")
    s.pump(2.5)
    c.expect(lamp_level(s.lamps, STOP_LAMP) == 0, "STOP stays lit once the take has stopped")


def check_rerecord(r, c):
    """With REC held, a pad that holds a live take records a replacement: the old one plays on until the new one is whole,
    which then plays on MAIN without a gap. The free pad REC armed meanwhile is left alone."""
    p, s = Panel(r), r.session
    log, old = take_on_main(r, c)
    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE SAMPLING", 3, s.pump), "SAMPLING does not enter sampling")
    armed, _ = r.at_beat(0.5, s.pump, lead=rig.RECORD_LEAD)
    main = s.record(9.0, lambda: p.rec_pad(0))
    done = log.wait("finished:", 2, s.pump)
    c.expect(done and "TAKE 1 " in done, "the replacement does not finish: %s" % done)
    c.expect(not log.wait("TAKE 2 finished:", 1, s.pump), "REC + a pad records on the free pad too")
    found = decode(main)
    heard = [k.left for k in found]
    new = bar(bar_at(armed) + 1)
    c.measure("indices", heard)
    c.measure("old", old)
    c.measure("new", new)
    c.expect(sorted(new) != old, "the replacement's bar is the old one's: the track is too short for this check")
    gaps, worst = spacing(found)
    c.measure("beat_error_frames_max", round(worst, 1))
    c.expect(len(found) >= 15 and worst < BEAT_LIMIT, "MAIN has a gap or a stray beat across the replacement")
    c.expect(*whole(found, "MAIN"))
    cut = next((i for i, k in enumerate(heard) if k not in old), len(heard))
    before, after = heard[:cut], heard[cut:]
    c.measure("old_beats_heard", len(before))
    # Armed half a beat into a bar: the old take plays the rest of that bar and the whole bar being recorded,
    # its beats 2 to 4 then 1 to 4. The new take follows from its top.
    want = old[1:] + old
    c.expect(before == want, "the old take should play %s while the new one records: %s" % (want, heard))
    c.expect(after[:1] == new[:1] and loops_bar(after, bar_at(armed) + 1),
             "after the old take's last beat MAIN should loop the recorded bar %s from its top: %s" % (new, heard))


def in_bar_order(indices):
    """Whether each beat is the one after the last in the bar, whichever bar of the track it is from."""
    return all((b - a) % 4 == 1 for a, b in zip(indices, indices[1:]))


def check_undo(r, c):
    """NUDGE - undoes a re-recording at once: the old take is back on MAIN in the bar's phase, without a gap. NUDGE +
    redoes it, and NUDGE - twice more empties the pad."""
    p, s = Panel(r), r.session
    log, old = take_on_main(r, c)
    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE SAMPLING", 3, s.pump), "SAMPLING does not enter sampling")
    armed, _ = r.at_beat(0.5, s.pump, lead=rig.RECORD_LEAD)
    p.rec_pad(0)
    c.expect(log.wait("finished:", 7, s.pump), "the replacement does not finish")
    new = bar(bar_at(armed) + 1)
    c.expect(log.wait("UNDO step 2 kept", 3, s.pump), "the replacement is not a step of the history")
    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE PERFORMING", 3, s.pump), "SAMPLING does not leave sampling")
    for what, press, want in (("undo", lambda: p.press(NUDGE_DOWN), old), ("redo", lambda: p.press(NUDGE_UP), new)):
        r.at_beat(1.5, s.pump, lead=rig.RECORD_LEAD)
        found = decode(s.record(4.0, press))
        heard = [k.left for k in found]
        c.measure(what, heard)
        c.expect(log.wait(what.upper(), 2, s.pump), "%s is not taken: %s" % (what, log.recent()))
        gaps, worst = spacing(found)
        c.measure(what + "_beat_error_frames_max", round(worst, 1))
        c.expect(len(found) >= 6 and worst < BEAT_LIMIT and in_bar_order(heard),
                 "MAIN has a gap or leaves the bar's phase across the %s: %s" % (what, heard))
        c.expect(set(heard[-4:]) <= set(want), "after the %s MAIN should play %s: %s" % (what, want, heard))
        c.expect(*whole(found, "MAIN across the " + what))
    p.press(NUDGE_DOWN)
    s.pump(0.15)  # the key seen up between the presses
    p.press(NUDGE_DOWN)
    c.expect(log.wait("UNDO, 0 steps back", 2, s.pump), "NUDGE - does not go back to the empty pad: %s" % log.recent())
    s.pump(1.0)
    c.expect(clicks.peak(s.record(1.5)) < 0.01, "MAIN is not silent with the pad empty again")


def check_gesture(r, c):
    """A knob's turn is a step of its own as soon as another knob turns: LEVEL then PITCH, at once, are two steps."""
    p, s = Panel(r), r.session
    log, _ = take_on_main(r, c)
    s.send("enc 1 1")  # LEVEL
    s.pump(0.2)
    s.send("enc 2 1")  # PITCH, before LEVEL rests
    c.expect(log.wait("UNDO step 2 kept", 3, s.pump), "LEVEL's turn is not a step: %s" % log.recent())
    c.expect(log.wait("UNDO step 3 kept", 3, s.pump), "PITCH's turn is not a step of its own: %s" % log.recent())


def check_snapshot(r, c):
    """Step 1, empty, stores the pads, the take on MAIN. With the take off MAIN, step 1 brings it back on the next
    bar, from its top. Pressed again before the bar it is cancelled, and another key takes its place. A tap on SNAPSHOTS shows them as cards: a push arms the one
    in focus, a touch goes to another page, stores, deletes and arms, and BACK leaves. With the pads changed, SHIFT + a tap on step 1 stores over it, and SHIFT + holding it deletes it."""
    p, s = Panel(r), r.session
    log, want = take_on_main(r, c)
    p.press(STEP1)
    c.expect(log.wait("SNAPSHOT 1 stored", 3, s.pump), "step 1 does not store: %s" % log.recent())
    p.pad(0)
    s.pump(2.5)  # off MAIN on the next bar
    c.expect(clicks.peak(s.record(1.0)) < 0.01, "MAIN is not silent with the take off")
    p.press(STEP1)
    c.expect(log.wait("SNAPSHOT 1 armed", 3, s.pump), "step 1 does not arm the snapshot: %s" % log.recent())
    c.expect(log.wait("on air", 3, s.pump), "the snapshot does not bring the take on MAIN: %s" % log.recent())
    s.pump(0.5)
    heard = [k.left for k in decode(s.record(2.5))]
    c.measure("snapshot", heard)
    c.expect(len(heard) >= 4 and set(heard) <= set(want), "MAIN should play the take again %s: %s" % (want, heard))
    p.pad(0)
    c.expect(log.wait("on air", 3, s.pump), "the pad does not leave MAIN: %s" % log.recent())  # the bar just came
    p.press(STEP2)
    c.expect(log.wait("SNAPSHOT 2 stored", 3, s.pump), "step 2 does not store: %s" % log.recent())
    p.press(STEP1)
    s.pump(0.15)  # the key seen up between the presses
    p.press(STEP1)  # before its bar: cancelled
    c.expect(log.wait("SNAPSHOT 1 cancelled", 3, s.pump), "the key again does not cancel: %s" % log.recent())
    s.pump(2.5)
    c.expect(clicks.peak(s.record(1.0)) < 0.01, "a cancelled snapshot plays")
    p.pad(0)
    c.expect(log.wait("on air", 3, s.pump), "the pad refuses its press after a cancel: %s" % log.recent())
    p.press(STEP2)
    p.press(STEP1)  # before its bar: in its place
    c.expect(log.wait("SNAPSHOT 2 cancelled", 3, s.pump), "another key does not cancel: %s" % log.recent())
    c.expect(log.wait("SNAPSHOT 1 armed", 3, s.pump), "another key does not take its place: %s" % log.recent())
    c.expect(log.wait("on air", 3, s.pump), "the snapshot in its place does not play: %s" % log.recent())
    s.pump(0.5)
    p.press(STEP1)  # the one that plays: it starts over
    c.expect(log.wait("SNAPSHOT 1 armed", 3, s.pump), "step 1 does not arm the snapshot that plays: %s" % log.recent())
    c.expect(log.wait("on air", 3, s.pump), "the snapshot does not start over: %s" % log.recent())
    p.tap(SNAPSHOT_LINE)
    c.expect(log.wait("SNAPSHOTS open", 2, s.pump), "a tap on SNAPSHOTS does not open their page")
    p.press(BROWSE_PUSH)  # snapshot 1, the one armed, in focus
    c.expect(log.wait("SNAPSHOT 1 armed", 3, s.pump), "a push on the snapshots page does not arm: %s" % log.recent())
    c.expect(log.wait("on air", 3, s.pump), "the snapshot armed on its page does not play: %s" % log.recent())
    s.pump(0.5)
    p.tap(RANGE_2)
    p.tap(CARD_1)
    p.tap(CARD_ARM)  # empty: it stores
    c.expect(log.wait("SNAPSHOT 17 stored", 3, s.pump), "a tap on STORE does not store: %s" % log.recent())
    p.tap(CARD_DELETE)
    c.expect(log.wait("SNAPSHOT 17 deleted", 3, s.pump), "a tap on DELETE does not delete: %s" % log.recent())
    p.tap(RANGE_1)
    p.tap(CARD_1)
    s.pump(0.3)
    s.shot(os.path.join(OUT, "snapshots.png"))
    p.tap(CARD_ARM)
    c.expect(log.wait("SNAPSHOT 1 armed", 3, s.pump), "a tap on RECALL does not arm: %s" % log.recent())
    p.press(BACK)
    c.expect(log.wait("SNAPSHOTS closed", 2, s.pump), "BACK does not leave the page")
    s.pump(2.5)  # until the bar the pads refuse presses
    p.pad(0)  # a change to store: the take off MAIN on the next bar
    s.pump(2.5)
    p.shift(STEP1)
    c.expect(log.wait("SNAPSHOT 1 stored", 3, s.pump), "SHIFT + step 1 does not store over it: %s" % log.recent())
    bars = lambda first: [lamp_level(s.lamps, first + i) > 0 for i in range(4)]
    p.shift(BAR2)  # the lamps over the BAR keys: page 2, and page 1 flashes for its snapshot
    s.pump(0.3)
    keys, seen = bars(0x43), set()
    for _ in range(12):
        s.pump(0.15)
        seen.add(tuple(bars(0x3F)))
    c.expect(seen == {(True, True, False, False), (False, True, False, False)}, "the page lamps show %s" % sorted(seen))
    p.shift(BAR1)
    s.pump(0.3)
    c.expect(bars(0x3F) == [True, False, False, False], "page 1's lamp is not the only one: %s" % bars(0x3F))
    c.expect(sum(keys) == 1 and bars(0x43) == keys, "the BAR keys do not keep the view: %s" % keys)
    p.hold(SHIFT, True)
    p.hold(STEP1, True)
    s.pump(1.3)
    p.hold(STEP1, False)
    p.hold(SHIFT, False)
    c.expect(log.wait("SNAPSHOT 1 deleted", 2, s.pump), "SHIFT + holding step 1 does not delete: %s" % log.recent())


def check_rearm(r, c):
    """A snapshot that would bring a take back is cancelled: the pad stays empty, and an undo goes to the step before
    it. One that would empty the pad is cancelled: the take plays on without a gap."""
    p, s = Panel(r), r.session
    log, want = take_on_main(r, c)

    def cancelled(key, number):
        r.at_beat(0.5, s.pump, lead=rig.RECORD_LEAD)
        p.press(key)
        s.pump(0.15)  # the key seen up between the presses
        p.press(key)
        c.expect(log.wait("SNAPSHOT %d cancelled" % number, 3, s.pump), "no cancel: %s" % log.recent())

    p.press(STEP1)
    c.expect(log.wait("SNAPSHOT 1 stored, undo step 2", 3, s.pump), "step 1 does not store: %s" % log.recent())
    p.hold(SHIFT, True)
    s.send("pad 0 800 800")
    s.pump(1.4)
    s.send("pad 0 0 0")
    p.hold(SHIFT, False)
    c.expect(log.wait("UNDO step 3 kept", 3, s.pump), "the take is not deleted: %s" % log.recent())
    p.press(STEP2)
    c.expect(log.wait("SNAPSHOT 2 stored, undo step 4", 3, s.pump), "step 2 does not store: %s" % log.recent())
    cancelled(STEP1, 1)
    s.pump(2.5)
    c.expect(clicks.peak(s.record(1.0)) < 0.01, "the cancelled snapshot plays")
    c.expect(not any(rgb_lamp(s.lamps, 0)), "the pad of the cancelled snapshot is lit")
    p.press(NUDGE_DOWN)
    c.expect(log.wait("UNDO, 3 steps back", 2, s.pump), "the cancelled snapshot left a step: %s" % log.recent())
    s.pump(0.5)
    cancelled(STEP1, 1)  # what could be redone is still there after it
    s.pump(0.5)
    p.press(NUDGE_UP)
    c.expect(log.wait("REDO, 4 steps back", 2, s.pump), "NUDGE + does not redo the store: %s" % log.recent())
    s.pump(0.5)
    p.press(STEP1)
    c.expect(log.wait("on air", 4, s.pump), "snapshot 1 does not bring the take back: %s" % log.recent())
    s.pump(1.0)
    cancelled(STEP2, 2)
    found = decode(s.record(3.0))
    heard = [k.left for k in found]
    c.measure("rearm", heard)
    c.expect(len(heard) >= 5 and set(heard) <= set(want) and in_bar_order(heard),
             "the take should play on after the cancel %s: %s" % (want, heard))
    c.expect(*whole(found, "MAIN after the cancel"))


def check_copy(r, c):
    """SHIFT held, pad 1 and an empty pad 2: its take is on both, and pad 1 keeps its own. The copy launches like any
    take, also from a pad held for long. With no pad to copy to, letting go deletes it. On page 2 of the
    snapshots, step 2 is number 18."""
    p, s = Panel(r), r.session
    log, want = take_on_main(r, c)

    def copy(source, then, held=0.1):
        p.hold(SHIFT, True)
        source(True)
        s.pump(held)
        then()
        s.pump(1.3)  # long enough that letting go would delete it
        source(False)
        p.hold(SHIFT, False)

    def pad1(down):
        s.send("pad 0 800 800" if down else "pad 0 0 0")

    copy(pad1, lambda: p.pad(1))
    c.expect(log.wait("TAKE 1 copied to 2", 2, s.pump), "the pad is not copied: %s" % log.recent())
    c.expect(log.wait("UNDO step 2 kept", 3, s.pump), "the copy is not a step: %s" % log.recent())
    c.expect(any(rgb_lamp(s.lamps, 0)) and any(rgb_lamp(s.lamps, 1)), "a pad of the two is dark")
    p.pad(0)  # off MAIN
    launch(r, c, log, 1)
    s.pump(2.2)
    heard = [k.left for k in decode(s.record(2.5))]
    c.measure("copy", heard)
    c.expect(len(heard) >= 4 and set(heard) <= set(want), "MAIN should play the copy %s: %s" % (want, heard))
    p.shift(BAR2)
    p.press(STEP2)
    c.expect(log.wait("SNAPSHOT 18 stored", 3, s.pump), "step 2 of page 2 does not store: %s" % log.recent())
    p.press(STEP2)
    c.expect(log.wait("SNAPSHOT 18 armed", 3, s.pump), "step 2 of page 2 does not arm it: %s" % log.recent())
    s.pump(2.5)
    copy(pad1, lambda: p.pad(2), held=1.4)
    c.expect(log.wait("TAKE 1 copied to 3", 2, s.pump), "a pad held for long is not copied: %s" % log.recent())
    s.pump(0.5)
    c.expect(any(rgb_lamp(s.lamps, 0)) and any(rgb_lamp(s.lamps, 2)), "copied late, pad 1 or 3 is dark")
    copy(pad1, lambda: c.expect(any(rgb_lamp(s.lamps, 0)), "the take is deleted before its pad is let go"), held=1.4)
    s.pump(0.5)
    c.expect(not any(rgb_lamp(s.lamps, 0)), "SHIFT + holding pad 1 does not delete its take")


def check_loop(r, c):
    """BAR 4, then a pad for IN and for OUT: MAIN goes round that beat, in time, and the header says so. Another pad moves
    the OUT, and LENGTH halves it again. A snapshot keeps the loop, letting go brings the take back on its beat, and the
    snapshot loops again. A take of MAIN is as long as its loop."""
    p, s = Panel(r), r.session
    log, want = take_on_main(r, c)

    def heard(what):
        s.pump(0.6)
        found = decode(s.record(4.2))
        c.measure(what, [k.left for k in found])
        at = found[0].frame if found else 0
        worst = max((abs((k.frame - at + BEAT / 2) % BEAT - BEAT / 2) for k in found), default=0)
        c.expect(worst < BEAT_LIMIT, "%s: beats are off by %.1f ms" % (what, ms(worst)))
        return [k.left for k in found]

    s.pump(2.2)
    p.press(BAR4)
    p.pad(12)  # the top left one, the first beat
    s.pump(0.3)
    s.shot(os.path.join(OUT, "loop_in.png"))
    p.pad(12)
    c.expect(log.wait("LOOP 1 BEAT from 1", 2, s.pump), "IN and OUT do not loop MAIN: %s" % log.recent())
    loop = heard("one beat")
    c.expect(len(loop) >= 6 and len(set(loop)) == 1 and loop[0] in want, "MAIN should repeat one beat of %s: %s" % (want, loop))
    s.shot(os.path.join(OUT, "loop_on.png"))
    p.pad(13)
    c.expect(log.wait("LOOP 2 BEATS from 1", 2, s.pump), "a pad does not move the OUT: %s" % log.recent())
    two = heard("two beats")
    orange = set()  # over two beats, since a pad is white while MAIN's own place is on it
    for _ in range(20):
        s.pump(0.05)
        orange |= {pad for pad in range(16) if rgb_lamp(s.lamps, pad)[0] > 2 * rgb_lamp(s.lamps, pad)[2]}
    c.expect(orange == {12, 13}, "the loop's two pads should be the orange ones: %s" % sorted(orange))
    c.expect(len(two) >= 6 and len(set(two)) == 2 and set(two[::2]) != set(two[1::2]) and loop[0] in two,
             "MAIN should go round two beats: %s" % two)
    s.shot(os.path.join(OUT, "loop_two.png"))
    s.send("pad 14 800 800")  # held, then a second one: from one to the other
    s.pump(0.3)
    c.expect("LOOP 3 BEATS" not in log.recent(), "a held pad should change nothing yet: %s" % log.recent())
    p.pad(15)
    c.expect(log.wait("LOOP 2 BEATS from 3", 2, s.pump), "two pads do not loop between them: %s" % log.recent())
    s.send("pad 14 0 0")
    s.pump(0.3)
    s.send("pad 12 800 800")
    s.pump(0.15)
    p.pad(13)
    c.expect(log.wait("LOOP 2 BEATS from 1", 2, s.pump), "two pads do not loop the first two: %s" % log.recent())
    s.send("pad 12 0 0")
    s.pump(0.3)
    s.send("enc %d -1" % KNOB_LENGTH)
    c.expect(log.wait("LOOP 1 BEAT from 1", 2, s.pump), "LENGTH does not halve it: %s" % log.recent())
    same = heard("halved")
    c.expect(len(same) >= 6 and set(same) == set(loop), "halved, it should repeat %s: %s" % (loop[:1], same))
    p.press(STEP1)
    c.expect(log.wait("SNAPSHOT 1 stored", 3, s.pump), "step 1 does not store: %s" % log.recent())
    r.at_beat(0.2, s.pump)  # early in the bar, as the loop goes on only until the next one
    p.tap(EXIT_LOOP)
    c.expect(log.wait("LOOP off", 2, s.pump), "EXIT LOOP does not let go: %s" % log.recent())
    s.shot(os.path.join(OUT, "loop_leaves.png"))
    p.tap(EXIT_LOOP)
    c.expect(log.wait("LOOP kept", 1, s.pump), "a second press does not keep the loop: %s" % log.recent())
    p.tap(EXIT_LOOP)
    c.expect(log.wait("LOOP off", 2, s.pump), "EXIT LOOP does not let go again: %s" % log.recent())
    s.pump(2.2)  # on the next bar
    free = heard("let go")
    c.expect(len(free) >= 6 and set(free) == set(want), "let go, MAIN should play the take %s: %s" % (want, free))
    p.press(BAR2)
    p.press(STEP1)
    c.expect(log.wait("SNAPSHOT 1 armed", 3, s.pump), "step 1 does not arm: %s" % log.recent())
    s.pump(4.5)  # its bar, then as much of it as the loop needs
    again = heard("the snapshot")
    c.expect(len(again) >= 6 and len(set(again)) == 1 and again[0] in want, "the snapshot should loop a beat: %s" % again)
    s.shot(os.path.join(OUT, "loop_layout.png"))
    p.press(BAR4)
    c.expect(log.wait("LAYOUT D", 2, s.pump), "BAR 4 does not open its view: %s" % log.recent())
    p.press(BAR4)
    c.expect(not log.wait("LOOP ", 1, s.pump), "BAR 4 on its view should leave the loop: %s" % log.recent())
    s.send("enc %d 1" % KNOB_LENGTH)
    c.expect(log.wait("LOOP 2 BEATS", 2, s.pump), "LENGTH does not double it: %s" % log.recent())
    p.press(BAR2)
    input_main(r, c, log)
    s.pump(2.5)  # both its beats have played
    s.shot(os.path.join(OUT, "loop_length.png"))
    p.press(REC)
    done = log.wait("finished:", 6, s.pump)
    c.expect(done and "TAKE 2" in done and "2 beats" in done, "a take of MAIN is not as long as its loop: %s" % done)


def check_session(r, c):
    """PROJECT saves the pads and a snapshot as a new session. Once both are undone, loading that session brings
    them back, and arming the snapshot plays the take's beats on MAIN again. NEW SESSION empties the pads, asking
    first only when they are not saved, and an undo brings them back. A load, a new session and BACK leave the page. The
    start page loads the session used last."""
    p, s = Panel(r), r.session
    log, take = take_on_main(r, c)
    p.shift(STEP1)
    c.expect(log.wait("SNAPSHOT 1 stored", 3, s.pump), "SHIFT + step 1 does not store: %s" % log.recent())
    p.pad(0)
    s.pump(2.5)  # off MAIN on the next bar

    def turn_from_save_new(clicks):
        """Opens PROJECT, which starts on SAVE NEW, and turns SELECT"""
        p.press(PROJECT)
        c.expect(log.wait("PROJECT open", 2, s.pump), "PROJECT does not open its page")
        s.pump(0.5)  # the list of sessions read
        if clicks:
            s.send("enc %d %d" % (BROWSE, clicks))
            s.pump(0.2)

    def closed(what):
        c.expect(log.wait("PROJECT closed", 2, s.pump), "%s does not close PROJECT" % what)

    turn_from_save_new(-1)  # NEW SESSION, with a take that is not saved
    s.pump(0.2)
    p.press(BROWSE_PUSH)
    s.pump(0.3)
    s.shot(os.path.join(OUT, "new_unsaved.png"))
    p.press(BROWSE_PUSH)  # CANCEL is in focus
    c.expect(not log.wait("NEW session", 0.7, s.pump), "NEW SESSION drops unsaved pads without asking")
    p.press(BROWSE_PUSH)
    s.pump(0.2)
    s.send("enc %d 1" % BROWSE)
    s.pump(0.2)
    p.press(BROWSE_PUSH)
    c.expect(log.wait("NEW session", 2, s.pump), "START does not start a new session: %s" % log.recent())
    closed("a new session")
    p.press(NUDGE_DOWN)
    c.expect(log.wait("UNDO,", 2, s.pump), "NUDGE - does not undo the new session: %s" % log.recent())
    turn_from_save_new(0)
    p.press(BROWSE_PUSH)
    c.expect(log.wait("SAVED SESSION", 10, s.pump), "the session is not saved: %s" % log.recent())
    p.press(NUDGE_DOWN)
    c.expect(log.wait("UNDO, 1 steps back", 2, s.pump), "NUDGE - does not undo the store: %s" % log.recent())
    p.press(NUDGE_DOWN)
    c.expect(log.wait("UNDO, 0 steps back", 2, s.pump), "NUDGE - does not empty the pad: %s" % log.recent())
    s.send("enc %d 2" % BROWSE)  # past SAVE OVER to the newest session, the one just saved
    s.pump(0.2)
    p.press(BROWSE_PUSH)
    c.expect(log.wait("LOADED session", 10, s.pump), "the session is not loaded: %s" % log.recent())
    closed("a load")
    turn_from_save_new(-1)  # NEW SESSION
    s.shot(os.path.join(OUT, "new_session.png"))
    p.press(BROWSE_PUSH)
    c.expect(log.wait("NEW session", 2, s.pump), "NEW SESSION does not start one: %s" % log.recent())
    closed("a new session")
    p.press(NUDGE_DOWN)
    c.expect(log.wait("UNDO,", 2, s.pump), "NUDGE - does not undo the new session: %s" % log.recent())
    turn_from_save_new(1)  # with no session current, SAVE OVER is gone: the saved one again
    p.press(BROWSE_PUSH)
    c.expect(log.wait("LOADED session", 10, s.pump), "the session is not loaded again: %s" % log.recent())
    closed("a load")
    turn_from_save_new(1)  # SAVE OVER
    p.press(BROWSE_PUSH)
    s.pump(0.3)
    s.shot(os.path.join(OUT, "save_over.png"))
    p.press(BROWSE_PUSH)  # CANCEL is in focus
    c.expect(not log.wait("SAVE over", 0.7, s.pump), "SAVE OVER does not start on CANCEL")
    p.press(BROWSE_PUSH)
    s.pump(0.3)
    p.tap(DIALOG_CANCEL)
    c.expect(not log.wait("SAVE over", 0.7, s.pump), "a tap on CANCEL saves over")
    p.press(BROWSE_PUSH)
    s.pump(0.2)
    s.send("enc %d 1" % BROWSE)
    s.pump(0.2)
    p.press(BROWSE_PUSH)
    c.expect(log.wait("SAVED SESSION", 10, s.pump), "the session is not saved over: %s" % log.recent())
    p.press(BROWSE_PUSH)
    s.pump(0.3)
    p.tap(DIALOG_SAVE_OVER)
    c.expect(log.wait("SAVED SESSION", 10, s.pump), "a tap on SAVE OVER does not save: %s" % log.recent())
    s.send("enc %d 1" % BROWSE)
    s.pump(0.2)
    p.press(BROWSE_PUSH)
    c.expect(log.wait("LOADED session", 10, s.pump), "the session saved over is not loaded: %s" % log.recent())
    closed("a load")
    turn_from_save_new(2)  # the session
    p.hold(SHIFT, True)  # SHIFT + holding the push deletes, but not once RENAME is touched
    p.hold(BROWSE_PUSH, True)
    p.tap(PROJECT_RENAME)
    c.expect(not log.wait("DELETE session", 1.5, s.pump), "the session is deleted under the keyboard")
    p.hold(BROWSE_PUSH, False)
    p.hold(SHIFT, False)
    for key in KEYBOARD_OK:
        p.tap(key)
    s.pump(0.2)
    s.shot(os.path.join(OUT, "keyboard.png"))
    p.tap(KEYBOARD_DONE)
    c.expect(log.wait("RENAMED SESSION", 5, s.pump), "the session is not renamed: %s" % log.recent())
    s.pump(0.3)
    s.shot(os.path.join(OUT, "sessions.png"))
    p.tap(PROJECT_NEW)
    c.expect(log.wait("NEW session", 2, s.pump), "a tap on NEW does not start a new session: %s" % log.recent())
    closed("a new session")
    turn_from_save_new(0)
    p.tap(PROJECT_ROW_1)
    c.expect(not log.wait("LOADED session", 1, s.pump), "a tap on a session loads it")
    p.press(BROWSE_PUSH)
    c.expect(log.wait("LOADED session", 10, s.pump), "a tap on a session does not pick it: %s" % log.recent())
    closed("a load")
    turn_from_save_new(0)
    p.press(BACK)
    closed("BACK")
    p.shift(HOME)
    s.pump(0.3)
    c.expect(lamp_level(s.lamps, USB_LAMP) > 0, "the USB light is dark with the stick in use")
    s.shot(os.path.join(OUT, "start_page.png"))
    p.tap(START_ROW_1)
    c.expect(log.wait("LOADED session", 10, s.pump), "the start page does not load a session: %s" % log.recent())
    s.pump(0.3)
    s.shot(os.path.join(OUT, "after_start.png"))
    p.press(STEP1)
    c.expect(log.wait("SNAPSHOT 1 armed", 3, s.pump), "the loaded snapshot is not armed: %s" % log.recent())
    c.expect(log.wait("on air", 3, s.pump), "the snapshot does not bring the take on MAIN: %s" % log.recent())
    s.pump(0.5)
    heard = [k.left for k in decode(s.record(2.5))]
    c.measure("indices", heard)
    c.expect(len(heard) >= 4 and sorted(set(heard)) == take,
             "the loaded take does not play its beats %s on MAIN: %s" % (take, heard))


def check_arranger(r, c):
    """REC on the arranger page keeps what the pads do. SHIFT + PATTERN ends it and plays it back: the take is on
    MAIN, then off, as recorded. CLEAR drops the arrangement and NUDGE - brings it back. A round recorded over with nothing done keeps
    every change, a knob's too."""
    p, s = Panel(r), r.session
    log, _ = take_on_main(r, c)
    p.press(PATTERN)
    p.press(REC)
    c.expect(log.wait("RECORD", 2, s.pump), "REC does not record the arrangement: %s" % log.recent())
    s.pump(1.0)
    s.send("enc 1 -5")  # LEVEL
    s.pump(1.0)
    p.pad(0)
    s.pump(4.5)  # off MAIN for a bar at least
    p.shift(PATTERN)
    first = log.wait("RECORDED", 2, s.pump)
    c.expect(first, "SHIFT + PATTERN does not end the recording: %s" % log.recent())
    p.shift(PATTERN)
    c.expect(log.wait("PLAY,", 2, s.pump), "SHIFT + PATTERN does not play: %s" % log.recent())
    c.expect(log.wait("on air", 4, s.pump), "the arrangement does not bring the take on MAIN: %s" % log.recent())
    s.pump(0.5)
    s.shot(os.path.join(OUT, "arranger.png"))
    heard = len(decode(s.record(1.2)))
    s.pump(3.5)
    after = len(decode(s.record(1.2)))
    c.measure("heard", [heard, after])
    c.expect(heard >= 1 and after == 0, "the take is not on then off as recorded: %d, %d beats" % (heard, after))
    p.tap(ARRANGER_CLEAR)
    c.expect(log.wait("CLEARED", 2, s.pump), "CLEAR does not clear: %s" % log.recent())
    p.press(NUDGE_DOWN)
    c.expect(log.wait("UNDO,", 2, s.pump), "NUDGE - does not bring it back: %s" % log.recent())
    p.tap(ARRANGER_LOOP)
    p.shift(PATTERN)
    c.expect(log.wait("PLAY,", 2, s.pump), "the arrangement is not back: %s" % log.recent())
    p.tap(ARRANGER_REC)
    c.expect(log.wait("RECORD over it", 2, s.pump), "RECORD does not record over it: %s" % log.recent())
    bars = int(first.split("RECORDED ")[1].split()[0]) if first else 1
    s.pump((2 * bars + 1.5) * 4 * 60.0 / clicks.BPM)  # two rounds, and some of the third
    p.shift(PATTERN)
    over = log.wait("RECORDED", 2, s.pump)
    kept = [line.split("RECORDED ")[1] for line in (first, over) if line]
    c.measure("recorded", kept)
    c.expect(len(kept) == 2 and kept[0] == kept[1], "recording over it changes it: %s" % kept)


def check_arranger_wav(r, c):
    """SAVE WAV on the arranger page plays the arrangement once into a file on the stick, cut on its first and last beat. A second
    press gives it up and leaves nothing."""
    p, s = Panel(r), r.session
    log, take = take_on_main(r, c)
    p.press(PATTERN)
    p.tap(ARRANGER_REC)
    c.expect(log.wait("RECORD", 2, s.pump), "RECORD does not record: %s" % log.recent())
    s.pump(3.0)
    p.shift(PATTERN)
    line = log.wait("RECORDED", 2, s.pump)
    c.expect(line, "SHIFT + PATTERN does not end the recording: %s" % log.recent())
    bars = int(line.split("RECORDED ")[1].split()[0])
    p.tap(ARRANGER_WAV)
    c.expect(log.wait("PLAY,", 2, s.pump), "WAV does not play it: %s" % log.recent())
    s.pump(3.0)
    s.shot(os.path.join(OUT, "arranger_wav_half.png"))
    p.tap(ARRANGER_WAV)
    c.expect(log.wait("WAV given up", 2, s.pump), "a second press does not give it up: %s" % log.recent())
    s.pump(1.0)
    left = r.sh_data("ls rephrase/arrangements").split()
    c.expect(not left, "the WAV given up leaves %s" % left)
    p.tap(ARRANGER_WAV)
    c.expect(log.wait("WAV 0001.wav", 4 + bars * 4 * 60.0 / clicks.BPM + 4, s.pump), "no WAV: %s" % log.recent())
    copy = os.path.join(OUT, "arrangement.wav")
    r.sh_data("cp rephrase/arrangements/0001.wav '%s'" % rig.linux_path(copy))
    with wave.open(copy, "rb") as f:
        c.expect((f.getnchannels(), f.getsampwidth(), f.getframerate()) == (2, 3, clicks.RATE),
                 "the WAV is not 24-bit stereo at 44.1 kHz")
        frames, raw = f.getnframes(), f.readframes(f.getnframes())
    beats = c.measure("wav_beats", round(frames / BEAT, 3))
    c.expect(abs(beats - 4 * bars) < 0.02, "the WAV is %.2f beats long, not %d" % (beats, 4 * bars))
    found = decode([int.from_bytes(raw[i:i + 3], "little", signed=True) / 8388608.0 for i in range(0, len(raw), 3)])
    c.measure("wav_indices", [k.left for k in found])
    c.expect(len(found) >= 4 * bars - 2 and {k.left for k in found} <= set(take),
             "the WAV does not hold the take: %s, not %s" % (c.measures["wav_indices"], take))
    _, worst = spacing(found)
    c.expect(worst < BEAT_LIMIT, "a beat of the WAV is off by %.1f ms" % ms(worst))


def check_drop(r, c):
    """The strip plays MAIN's effect while a finger is on it. With STRIP HOLD the effect stays and a pad waits, and
    both go at the drop: the take leaves MAIN on the bar. A second drop brings it in again, whole."""
    p, s = Panel(r), r.session
    log, take = take_on_main(r, c)
    level = clicks.peak(s.record(2.2))
    for _ in range(4):  # ECHO to WASH
        p.shift(FX_SELECT)
        s.pump(0.3)
    s.send("strip 60")
    s.pump(1.0)
    s.shot(os.path.join(OUT, "drop_strip.png"))
    s.send("strip -1")
    s.pump(1.0)
    p.press(STRIP_HOLD)
    c.expect(log.wait("HOLD on", 2, s.pump), "STRIP HOLD does nothing: %s" % log.recent())
    s.send("strip 60")
    s.pump(0.2)
    s.send("strip -1")
    p.pad(0)
    s.pump(0.5)
    s.shot(os.path.join(OUT, "drop_hold.png"))
    c.expect(clicks.peak(s.record(2.2)) > level / 20, "the take leaves before the drop")
    p.press(STRIP_HOLD)
    c.expect(log.wait("DROP with pads 0001", 2, s.pump), "STRIP HOLD does not drop: %s" % log.recent())
    s.shot(os.path.join(OUT, "drop_wait.png"))
    s.pump(3.0)
    left = c.measure("left_after_drop", clicks.peak(s.record(1.2)))
    c.expect(left < level / 100, "MAIN still plays after the drop")
    p.press(STRIP_HOLD)
    p.pad(0)
    s.pump(2.5)
    c.expect(not decode(s.record(1.2)), "the take comes in before the drop")
    p.press(STRIP_HOLD)
    c.expect(log.wait("on air (1)", 3.5, s.pump), "STRIP HOLD does not drop the take in: %s" % log.recent())
    found = decode(s.record(2.5))
    c.measure("indices", [k.left for k in found])
    c.expect(len(found) >= 4 and is_bar_loop([k.left for k in found]), "the take is not whole after the drop")
    c.expect(*whole(found, "MAIN"))
    p.press(STEP1)  # stored, and asked for at the drop while a take records
    s.pump(0.5)
    p.press(STRIP_HOLD)
    p.press(STEP1)
    p.press(REC)
    s.pump(0.3)
    p.press(STRIP_HOLD)
    c.expect(log.wait("HOLD stays on", 2, s.pump), "a drop that cannot land is lost: %s" % log.recent())
    c.expect(log.wait("finished:", 8, s.pump), "the take does not finish under HOLD: %s" % log.recent())
    s.pump(1.0)
    p.press(STRIP_HOLD)
    c.expect(log.wait("DROP with snapshot 1", 2, s.pump), "the snapshot is out of the drop: %s" % log.recent())
    s.pump(3.0)
    p.press(FX_ON)
    c.expect(log.wait("MAIN FX on", 2, s.pump), "FX ON does nothing: %s" % log.recent())
    p.press(STRIP_HOLD)
    s.pump(0.3)
    p.press(FX_ON)  # off with the drop, which STOP drops
    s.pump(0.3)
    p.press(STOP)
    c.expect(log.wait("HOLD off", 2, s.pump), "STOP leaves HOLD on: %s" % log.recent())
    p.press(FX_ON)
    c.expect(log.wait("MAIN FX off", 2, s.pump), "STOP turned the effect off: %s" % log.recent())


def check_catch(r, c):
    """SHIFT + REC takes the last bar into the next empty pad without a look. SHIFT + HOT SLICE varies the take on
    MAIN. With every pad full SHIFT + REC takes the place of one that MAIN does not play."""
    p, s = Panel(r), r.session
    log, _ = take_on_main(r, c)
    for n in range(1, 16):
        p.shift(REC)
        c.expect(log.wait("finished:", 4, s.pump), "SHIFT + REC takes nothing, take %d: %s" % (n + 1, log.recent()))
    p.shift(REC)
    c.expect(log.wait("TAKE 2 gives way", 2, s.pump), "no pad gives way, or not the oldest: %s" % log.recent())
    c.expect(log.wait("finished:", 4, s.pump), "nothing is taken over it: %s" % log.recent())
    s.shot(os.path.join(OUT, "catch.png"))
    s.pump(1.0)
    p.press(NUDGE_DOWN)  # one press brings the old take back
    c.expect(log.wait("UNDO", 2, s.pump), "NUDGE - undoes nothing after the catch: %s" % log.recent())
    s.pump(0.5)
    s.shot(os.path.join(OUT, "catch_undone.png"))
    p.press(REC)  # over a take, which is launched before the new one is whole
    s.pump(0.3)
    p.pad(1)
    c.expect(log.wait("TAKE 2 does not give way", 8, s.pump), "a launched take is replaced: %s" % log.recent())
    s.shot(os.path.join(OUT, "catch_stays.png"))
    p.pad(1)
    s.pump(2.5)
    p.shift(HOT_SLICE)
    c.expect(log.wait("TAKE 1 varied", 2, s.pump), "SHIFT + HOT SLICE varies nothing: %s" % log.recent())
    s.pump(2.5)
    s.shot(os.path.join(OUT, "vary.png"))
    c.expect(len(decode(s.record(2.5))) >= 2, "MAIN is silent after the variation")


def check_tempo(r, c):
    """The take follows the master's tempo like a record: the same beats, faster and higher."""
    p, s = Panel(r), r.session
    log, take = take_on_main(r, c)
    r.bench.post("api/deck/%d/tempo/126" % rig.TRACK_DECK)
    speed = 126.0 / clicks.BPM
    found = decode(s.record(7.0), speed=speed)
    gaps = [b.frame - a.frame for a, b in zip(found, found[1:])]
    c.measure("gaps", gaps)
    want = clicks.RATE * 60.0 / 126.0
    c.expect(len(gaps) >= 10, "too few clicks at 126 BPM: %d" % len(found))
    c.measure("settle_error_frames_max", round(max(abs(g - want) for g in gaps[:-6]), 1))
    worst = max(abs(g - want) for g in gaps[-6:])
    c.measure("beat_error_frames_max", round(worst, 1))
    c.expect(worst < BEAT_LIMIT, "beats are off by %.1f ms at 126 BPM" % ms(worst))
    last = [k.left for k in found[-6:]]
    c.measure("indices", last)
    c.expect(is_bar_loop(last) and sorted(set(last)) == take,
             "at 126 BPM MAIN does not play the take's beats %s at their new pitch: %s" % (take, last))
    c.expect(*whole(found[-6:], "MAIN at 126 BPM"))


def check_slice(r, c):
    """On SLICE, set on its page, the take follows a slower master with its clicks at their own pitch. SLICE GAP starts
    on SILENCE, so no click plays twice."""
    p, s = Panel(r), r.session
    log, take = take_on_main(r, c)
    p.press(SLICE)
    s.pump(0.3)
    s.send("enc %d 1" % KNOB_WARP)  # REPITCH to SLICE
    s.pump(0.5)
    r.bench.post("api/deck/%d/tempo/114" % rig.TRACK_DECK)
    s.pump(5.5)  # settled: the jump in tempo moves the take back in line once, on a bar
    found = decode(s.record(5.0))
    want = clicks.RATE * 60.0 / 114.0
    gaps = [b.frame - a.frame for a, b in zip(found, found[1:])]
    c.expect(len(gaps) >= 7, "too few clicks at 114 BPM at the take's pitch: %d" % len(found))
    c.measure("gaps", gaps)
    worst = max(abs(g - want) for g in gaps)
    c.measure("beat_error_frames_max", round(worst, 1))
    c.expect(worst < BEAT_LIMIT, "beats are off by %.1f ms at 114 BPM" % ms(worst))
    heard = [k.left for k in found]
    c.measure("indices", heard)
    c.expect(is_bar_loop(heard) and sorted(set(heard)) == take,
             "at 114 BPM MAIN does not play the take's beats %s: %s" % (take, heard))


def analysis_section(name, words, body):
    head = 12 + 4 * len(words)
    return struct.pack(">4sII%dI" % len(words), name, head, head + len(body), *words) + body


def analysis_file(*sections):
    body = b"".join(sections)
    return struct.pack(">4sII16x", b"PMAI", 28, 28 + len(body)) + body


def coloured_track(beats=2000, ms_per_beat=500):
    """The analysis of a made-up track: a red kick on each beat, a green clap on 2 and 4, blue hats between."""
    grid = b"".join(struct.pack(">HHI", i % 4 + 1, 6000000 // ms_per_beat, i * ms_per_beat) for i in range(beats))
    per_beat = ms_per_beat * 150 // 1000
    columns = []
    for i in range(beats * per_beat):
        beat, at = divmod(i, per_beat)
        at /= per_beat
        colour, height = (7 << 13, 31 * (1 - at / 0.4)) if at < 0.4 else (0, 0)
        if beat % 2 and at < 0.2:
            colour, height = 7 << 10, 26
        if 0.5 <= at < 0.7:
            colour, height = 7 << 7, 16
        columns.append(colour | int(height) << 2)
    return (analysis_file(analysis_section(b"PQTZ", [0, 0x80000, beats], grid)),
            analysis_file(analysis_section(b"PWV5", [2, len(columns), 0x960305],
                                           struct.pack(">%dH" % len(columns), *columns))))


def wave_colours(s):
    """How many pixels ahead of now have each of the colours the waveforms use."""
    seen = collections.Counter()
    px = s.pixels()
    for i in range(0, len(px), 3):
        x, (red_, green, blue) = i // 3 % SCREEN_W, px[i:i + 3]
        if x > SCREEN_W // 2 and max(red_, green, blue) > 120 and min(red_, green, blue) < 100:
            if red_ > 1.6 * max(green, blue):
                seen["red"] += 1
            elif green > 1.6 * max(red_, blue):
                seen["green"] += 1
            elif blue > 1.6 * max(red_, green):
                seen["blue"] += 1
    return seen


def put_data(r, path, data):
    """Writes `data` to a file of the data folder."""
    r.sh_data("mkdir -p '%s'" % os.path.dirname(path))
    r.sh_data("printf %s | base64 -d > '%s'" % (base64.b64encode(zlib.compress(data)).decode(), path))
    r.sh_data("python3 -c 'import sys,zlib; p=sys.argv[1]; d=zlib.decompress(open(p,\"rb\").read()); "
              "open(p,\"wb\").write(d)' '%s'" % path)


def bench_analysis(r, folder="rephrase/bench"):
    """Gives every deck's track the analysis of coloured_track(), or a track on a stick with `folder` the one of it."""
    for name, data in zip(("ANLZ0000.DAT", "ANLZ0000.EXT"), coloured_track()):
        put_data(r, "%s/%s" % (folder, name), data)


DIRECT_SHIFT = 12  # the clicks of the file on the drive are this many indices past the ones LINE IN hears


def stick_library():
    """export.pdb of a stick with one track, whose analysis the row names too."""
    path, analysis = "/Contents/track.wav", "/PIONEER/USBANLZ/P001/00000001/ANLZ0000.DAT"
    pdb = bytearray(build_pdb({7: ("CLICKS", path)}))
    row, size = 2 * 4096 + 0x28, len(track_row(7, "CLICKS", path))
    text = device_string(analysis)
    pdb[row + size:row + size + len(text)] = text
    struct.pack_into("<H", pdb, row + 0x5e + 2 * 14, size)
    struct.pack_into("<I", pdb, row + 0x38, int(clicks.BPM * 100))
    struct.pack_into("<H", pdb, row + 0x54, int(256 * 60 / clicks.BPM))
    return bytes(pdb)


KEY_Q, KEY_L, KEY_DONE = 10, 28, 45  # places on the keyboard (gui/screens/keyboard/KeyboardLayout.h)


def check_library(r, c):
    """A track picked from the stick's library is sampled with no deck playing it: PHONES go round the window on the
    decks' beats, a pad takes it, and MAIN plays that take. LINE IN is not heard and not recorded."""
    path = os.path.join(OUT, "track.wav")
    clicks.make_track(path, beats=256, first=DIRECT_SHIFT)
    stick = "rephrase/stick"
    bench_analysis(r, stick + "/PIONEER/USBANLZ/P001/00000001")
    put_data(r, stick + "/PIONEER/rekordbox/export.pdb", stick_library())
    r.sh_data("mkdir -p %s/Contents && cp '%s' %s/Contents/track.wav" % (stick, rig.linux_path(path), stick))
    r.sh_data("printf 'bench_stick=%s/%s\\n' > rephrase/rephrase.conf" % (UNIT_DATA, stick))
    r.reset(keep_data=True)
    p, s, log, before = Panel(r), r.session, Log(r), len(r.log_text())

    def said():  # since the restart: the log goes on from the check before
        return r.log_text()[before:]

    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE SAMPLING", 3, s.pump), "SAMPLING does not enter sampling")
    for _ in range(6):  # past the decks
        s.send("enc %d 1" % KNOB_INPUT)
        s.pump(0.2)
        if "INPUT LIBRARY" in said():
            break
    s.shot(os.path.join(OUT, "library_none.png"))
    p.pad(0)
    s.pump(0.5)
    p.press(BROWSE_PUSH)
    c.expect(log.wait("LIBRARY open", 3, s.pump), "SELECT does not open LIBRARY: %s" % log.recent())
    c.expect("TAKE 1" not in said(), "a pad records with no track picked: %s" % log.recent())
    s.pump(0.5)
    s.send("enc %d 6" % BROWSE)  # past the decks' drives, to the stick
    s.pump(0.3)
    s.shot(os.path.join(OUT, "library_drives.png"))
    if "LIST this unit's stick" not in said():
        p.press(BROWSE_PUSH)
    c.expect(log.wait("LIST this unit's stick: 1 tracks", 12, s.pump), "the stick is not listed: %s" % log.recent())
    s.pump(0.5)
    p.press(BROWSE_PUSH)  # from ALL TRACKS to the tracks, out with BACK and in again
    s.pump(0.3)
    s.shot(os.path.join(OUT, "library_page.png"))
    p.press(BACK)
    s.pump(0.3)
    c.expect("LIBRARY closed" not in said(), "BACK leaves the library from its tracks")
    p.press(BROWSE_PUSH)
    s.pump(0.3)
    c.expect("LIBRARY track" not in said(), "the push that goes to the tracks loads one")
    # The same one from SEARCH, over ALL TRACKS: an L, then DONE
    p.press(BACK)
    s.pump(0.3)
    for turn in (-1, KEY_L - KEY_Q, KEY_DONE - KEY_L):
        s.send("enc %d %d" % (BROWSE, turn))
        s.pump(0.3)
        p.press(BROWSE_PUSH)
        s.pump(0.3)
        s.shot(os.path.join(OUT, "library_search_%d.png" % abs(turn)))
    c.expect("LIBRARY closed" not in said() and "LIBRARY track" not in said(), "the search leaves the page")
    p.press(BROWSE_PUSH)
    c.expect(log.wait("LIBRARY track 7", 3, s.pump), "the track is not picked: %s" % log.recent())
    c.expect(log.wait("OPEN track 7", 5, s.pump), "the track is not opened: %s" % log.recent())
    s.pump(1)
    s.shot(os.path.join(OUT, "library_track.png"))

    def phones(what, n):
        found = decode(s.record(4.0, which=1))
        c.measure(what, [k.left for k in found])
        want = sorted((k + DIRECT_SHIFT) % clicks.STEPS for k in bar(n))
        c.expect(len(found) >= 6 and sorted({k.left for k in found}) == want,
                 "%s: PHONES play %s, not %s" % (what, c.measures[what], want))
        _, worst = spacing(found)
        c.expect(worst < BEAT_LIMIT, "%s: a beat is off by %.1f ms" % (what, ms(worst)))

    def take(what, pad, n):
        p.pad(pad)
        c.expect(log.wait("TAKE %d from the library" % (pad + 1), 3, s.pump), "a pad does not take it: %s" % log.recent())
        c.expect(log.wait("finished:", 5, s.pump), "the take does not finish: %s" % log.recent())
        p.press(LIVE_SAMPLING)
        c.expect(log.wait("MODE PERFORMING", 3, s.pump), "SAMPLING does not leave sampling")
        launch(r, c, log, pad)
        s.pump(2.2)
        main = s.record(3.0)
        found = decode(main)
        want = sorted((k + DIRECT_SHIFT) % clicks.STEPS for k in bar(n))
        c.measure(what, [k.left for k in found])
        c.expect(len(found) >= 5 and sorted({k.left for k in found}) == want,
                 "%s: MAIN plays %s, not %s" % (what, c.measures[what], want))
        _, worst = spacing(found)
        c.expect(worst < BEAT_LIMIT, "%s: a beat is off by %.1f ms" % (what, ms(worst)))

    phones("phones", 0)
    take("take", 0, 0)
    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE SAMPLING", 3, s.pump), "SAMPLING does not enter sampling again")
    # MAIN plays the take while PHONES have the window: the same beat of the bar at the same time
    main, ph = (decode(x) for x in s.record_both(3.0))
    met = pairs(main, ph)
    c.expect(len(met) >= MATCHED and all((a.left - b.left) % 4 == 0 for a, b in met), "PHONES are on other beats: %s" % met)
    if met:
        c.measure("phones_off_ms", ms(median([a.frame - b.frame for a, b in met])))
        c.expect(abs(c.measures["phones_off_ms"]) < 5, "PHONES are %.1f ms off MAIN" % c.measures["phones_off_ms"])
    for knob, turns in ((BROWSE, 1), (KNOB_JUMP, 1), (KNOB_WINDOW, 2), (KNOB_JUMP, -1)):
        for _ in range(abs(turns)):
            s.send("enc %d %d" % (knob, 1 if turns > 0 else -1))
            s.pump(0.3)
    s.pump(1)
    phones("phones_moved", 3)
    s.shot(os.path.join(OUT, "library_moved.png"))
    p.pad(0)  # stops the take, for the next to be alone
    s.pump(2.5)
    take("moved", 1, 3)


def bench_track(r):
    """Rephrase started again with a file and an analysis for every deck's track, so that takes are read from it."""
    path = os.path.join(OUT, "track.wav")
    clicks.make_track(path, beats=256, first=DIRECT_SHIFT)
    bench_analysis(r)
    r.sh_data("cp '%s' rephrase/bench/track.wav" % rig.linux_path(path))
    r.sh_data("printf 'bench_analysis=%s/rephrase/bench\\n' > rephrase/rephrase.conf" % UNIT_DATA)
    r.reset(keep_data=True)


def check_direct(r, c):
    """With INPUT on MASTER or a deck, a pad takes the bars in the window from its track and not from LINE IN: the ones
    playing, over a take on MAIN without a gap, and others that the browse knob moves it to. PHONES play the track there.
    With INPUT on LINE IN it records what comes in."""
    bench_track(r)

    def heard(what, n, shift=DIRECT_SHIFT):
        s.pump(2.2)
        found = decode(s.record(2.5))
        want = [(k + shift) % clicks.STEPS for k in bar(n)]
        c.measure(what, [k.left for k in found])
        c.expect(len(found) >= 4 and sorted({k.left for k in found}) == sorted(want),
                 "%s: MAIN plays %s, not bar %s of the file" % (what, c.measures[what], want))
        c.expect(all(k.stereo_ok for k in found), "%s: left and right are not the file's" % what)
        _, worst = spacing(found)
        c.expect(worst < BEAT_LIMIT, "%s: a beat is off by %.1f ms" % (what, ms(worst)))

    p, s = Panel(r), r.session
    log, armed = record_take(r, c)
    c.expect("from deck" in r.log_text(), "the take is not read from the track")
    launch(r, c, log)
    heard("now", bar_at(armed))
    # Over the take MAIN plays: it stays until the new bar is over
    p.press(LIVE_SAMPLING)
    s.pump(1.5)
    s.shot(os.path.join(OUT, "direct_sampling.png"))
    # The input monitor plays the track itself, on the deck's beats
    main, phones = s.record_both(3.0)
    m, ph = decode(main), decode(phones)
    c.measure("phones", [k.left for k in ph])
    c.expect(len(ph) >= 5 and advances([k.left for k in ph]), "PHONES do not play the track: %s" % ph)
    met = pairs(m, ph)
    c.expect(len(met) >= MATCHED and all((a.left - b.left) % 4 == 0 for a, b in met), "PHONES are on other beats: %s" % met)
    c.measure("phones_off_ms", ms(median([a.frame - b.frame for a, b in met])))
    c.expect(abs(c.measures["phones_off_ms"]) < 5, "PHONES are %.1f ms off MAIN" % c.measures["phones_off_ms"])
    beats = [k.left for k in ph][-1] - DIRECT_SHIFT, r.deck_beats()[1]
    c.measure("phones_beat", beats)
    c.expect(-1.5 <= (beats[1] - beats[0] + 4) % clicks.STEPS - 4 <= 2.5, "PHONES play another place of the track: %s" % (beats,))
    others = r.log_text().count("TAKE 2 finished:")
    again, _ = r.at_beat(0.5, s.pump)
    p.rec_pad(0)
    playing = decode(s.record(7.0))
    c.expect(log.wait("finished:", 3, s.pump), "the take over the one on MAIN does not come: %s" % log.recent())
    _, worst = spacing(playing)
    c.measure("over_gap_ms", ms(worst))
    c.expect(len(playing) >= 12 and worst < BEAT_LIMIT, "MAIN is not whole while its take is replaced: %s" % playing)
    c.expect(r.log_text().count("TAKE 2 finished:") == others, "REC + a pad reads a take on the free pad too")
    heard("over", bar_at(again))
    # Two bars back, which PHONES go round
    late, _ = r.at_beat(0.5, s.pump)
    s.send("enc %d -1" % BROWSE)
    s.pump(0.3)
    s.send("enc %d -1" % KNOB_WINDOW)
    s.pump(1.5)
    s.shot(os.path.join(OUT, "direct_moved.png"))
    round_ = [k.left for k in decode(s.record(4.0, which=1))]
    c.measure("phones_moved", round_)
    want = sorted((k + DIRECT_SHIFT) % clicks.STEPS for k in bar(bar_at(late) - 2))
    c.expect(len(round_) >= 6 and sorted(set(round_)) == want, "PHONES play %s, not the bars of the window %s" % (round_, want))
    p.pad(1)
    c.expect(log.wait("finished:", 5, s.pump), "a pad does not take the window: %s" % log.recent())
    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE PERFORMING", 3, s.pump), "SAMPLING does not leave sampling")
    p.pad(0)
    s.pump(2.5)
    launch(r, c, log, 1)
    heard("moved", bar_at(late) - 2)
    # On LOOP, LENGTH is the loop's. Picked by hand, it is the track as the window shows it.
    deck = int(r.log_text().rsplit("from deck ", 1)[1][0])
    p.press(LIVE_SAMPLING)
    r.bench.post("api/deck/%d/loop/2" % deck)
    try:
        c.expect(log.wait("looping 1, 2 beats from", 6, s.pump), "the loop is not found: %s" % log.recent())
        s.pump(0.5)
        s.shot(os.path.join(OUT, "direct_loop.png"))
        # PHONES go round it with the deck, and round a window that is moved off it
        for what in ("phones_loop", "phones_loop_moved"):
            found = decode(s.record(5.0, which=1))
            c.measure(what, [k.left for k in found])
            _, worst = spacing(found)
            c.measure(what + "_ms", ms(worst))
            c.expect(len(found) >= 8 and len({k.left for k in found}) == 2, "%s: PHONES play %s" % (what, c.measures[what]))
            c.expect(worst < BEAT_LIMIT, "%s: a beat is off by %.1f ms" % (what, ms(worst)))
            if what == "phones_loop":
                s.send("enc %d 1" % BROWSE)
                s.pump(1)
                s.shot(os.path.join(OUT, "direct_loop_moved.png"))
        c.expect(set(c.measures["phones_loop"]) != set(c.measures["phones_loop_moved"]), "the window does not move")
        Panel(r).press(BROWSE_PUSH)  # back to the deck
        s.pump(0.5)
        p.pad(4)
        c.expect(log.wait("TAKE 5 from deck %d: 2 beats, 1 parts" % deck, 3, s.pump), "LENGTH is not the loop's: %s" % log.recent())
        s.pump(0.5)
        s.send("enc %d 1" % KNOB_TAKE_LENGTH)
        s.pump(0.5)
        p.pad(5)
        line = log.wait("TAKE 6 from deck %d:" % deck, 3, s.pump)
        c.expect(line and " 1 parts" in line, "a longer take is not the track's own: %s" % (line or log.recent()))
        # View C has the loop on the deck's lane
        p.press(LIVE_SAMPLING)
        c.expect(log.wait("MODE PERFORMING", 3, s.pump), "SAMPLING does not leave sampling")
        p.press(BAR3)
        s.pump(1)
        s.shot(os.path.join(OUT, "direct_loop_grid.png"))
        p.shift(HOME)  # and the start page on the input
        s.pump(1)
        s.shot(os.path.join(OUT, "direct_loop_start.png"))
        p.press(LIVE_SAMPLING)
        s.pump(0.5)
    finally:
        r.bench.post("api/deck/%d/loop/0" % deck)

    # Another deck than the master, on knob 1: up from MASTER to its deck, then to the other
    other = 3 - rig.TRACK_DECK
    for what in ("tempo/%g" % clicks.BPM, "play/1"):
        r.bench.post("api/deck/%d/%s" % (other, what))
    try:
        for step in (1, other - rig.TRACK_DECK):
            s.send("enc %d %d" % (KNOB_INPUT, step))
            s.pump(0.3)
        c.expect("INPUT deck %d" % other in r.log_text(), "knob 1 does not pick the other deck: %s" % log.recent())
        s.pump(2)
        s.shot(os.path.join(OUT, "direct_other.png"))
        p.pad(6)
        c.expect(log.wait("TAKE 7 from deck %d:" % other, 3, s.pump), "no take from the other deck: %s" % log.recent())
    finally:
        r.bench.post("api/deck/%d/play/0" % other)

    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE PERFORMING", 3, s.pump), "SAMPLING does not leave sampling")
    line_in(r, c)
    p.pad(1)  # stops the take on MAIN
    s.pump(2.5)
    log, armed = record_take(r, c, 7, log)
    launch(r, c, log, 7)
    heard("line_in", bar_at(armed) + 1, 0)


def check_waves(r, c):
    """The grid shows the deck's track ahead of now in rekordbox's colours, and in WAVEFORM's others."""
    bench_analysis(r)
    seen = {}
    for style in ("rgb", "3band", "solid"):
        r.sh_data("printf 'bench_analysis=%s/rephrase/bench\\nwaveform=%s\\n' > rephrase/rephrase.conf" % (UNIT_DATA, style))
        restart(r, c)
        s = r.session
        take_on_main(r, c)
        s.pump(2)
        s.shot(os.path.join(OUT, "waves_%s_main.png" % style))
        Panel(r).press(BAR3)
        s.pump(1)
        s.shot(os.path.join(OUT, "waves_%s.png" % style))
        seen[style] = wave_colours(s)
        c.measure(style, dict(seen[style]))
    c.expect(seen["rgb"]["red"] > 200, "the track's kicks are not red ahead of now on RGB: %s" % seen)
    c.expect(seen["3band"]["blue"] > 200 and seen["3band"]["red"] < seen["rgb"]["red"] - 200,
             "the kicks are not blue on 3-BAND: %s" % seen)
    c.expect(seen["solid"]["red"] < seen["rgb"]["red"] - 200, "SOLID still shows the kicks in red: %s" % seen)


def check_stems(r, c):
    """SHIFT + a pad on SCALE has a computer split the take. With a type chosen its pad drops that stem from MAIN and brings it back,
    and the rest stays on the beat."""
    with r.stems_service() as setting:
        r.sh_data("mkdir -p rephrase && printf '%s' > rephrase/rephrase.conf" % setting)
        restart(r, c)
        p, s = Panel(r), r.session
        log, take = take_on_main(r, c)
        p.press(SCALE)
        s.pump(0.3)
        s.shot(os.path.join(OUT, "stems_whole.png"))
        p.hold(SHIFT, True)
        p.pad(0)
        p.hold(SHIFT, False)
        c.expect(log.wait("SPLIT take 1", 2, s.pump), "SHIFT + a pad does not split the take: %s" % log.recent())
        s.pump(1.0)
        s.shot(os.path.join(OUT, "stems_splitting.png"))
        c.expect(log.wait("SPLIT done", 15, s.pump), "the stems do not come: %s" % log.recent())

        def heard(what):
            s.pump(0.5)
            found = decode(s.record(4.5))
            c.measure(what, [k.left for k in found])
            at = found[0].frame if found else 0
            worst = max((abs((k.frame - at + BEAT / 2) % BEAT - BEAT / 2) for k in found), default=0)
            c.expect(worst < BEAT_LIMIT, "%s: beats are off by %.1f ms" % (what, ms(worst)))
            return sorted({k.left for k in found})

        c.expect(heard("all_on") == take, "split, MAIN plays %s, not %s" % (c.measures["all_on"], take))
        off = []
        for stem in (0, 2):
            p.stem(stem, 0)
            off.append(take_beat(take, stem))
            want = [k for k in take if k not in off]
            what = "off_%d" % len(off)
            c.expect(heard(what) == want, "with stems off MAIN plays %s, not %s" % (c.measures[what], want))
        s.shot(os.path.join(OUT, "stems_off.png"))
        for stem in (0, 2):
            p.stem(stem, 0)
        c.expect(heard("back") == take, "all back on, MAIN plays %s, not %s" % (c.measures["back"], take))
        # Without a type the pads only select, and the knobs are the stems' levels
        s.send("enc %d -30" % KNOB_DRUMS)
        want = [k for k in take if k != off[0]]
        c.expect(heard("drums_down") == want, "the knob down, MAIN plays %s, not %s" % (c.measures["drums_down"], want))
        p.press(SLICE)
        s.pump(1.0)
        s.shot(os.path.join(OUT, "stems_slice.png"))
        p.press(SCALE)
        s.pump(0.3)
        p.tap(DRUMS_READOUT)
        c.expect(heard("drums_tapped") == take, "the level tapped, MAIN plays %s, not %s" % (c.measures["drums_tapped"], take))
        s.shot(os.path.join(OUT, "stems_levels.png"))
        p.stem(0, 0)
        p.stem(0, 1)  # a pad with no take
        p.press(SCALE)
        p.pad(0)
        s.pump(2.5)
        c.expect(not decode(s.record(2.0)), "with SCALE closed the pad does not stop its take")


def check_stems_ahead(r, c):
    """With STEMS AHEAD on, a new take goes to the computer by itself. Its stems come only when they are asked for, and
    a take that undo cannot bring back any more is forgotten there."""
    with r.stems_service() as setting:
        r.sh_data("mkdir -p rephrase && printf '%sstems_ahead=1\\n' > rephrase/rephrase.conf" % setting)
        restart(r, c)
        p, s = Panel(r), r.session

        def asked(what, want):
            """The computer is asked for `want` and nothing else, a second later too."""
            for _ in range(20):
                if len(r.stems_asked) >= len(want):
                    break
                s.pump(0.25)
            s.pump(1.0)
            c.expect(sorted(r.stems_asked) == sorted(want), "%s: the computer is asked for %s, not %s"
                     % (what, r.stems_asked, want))

        log, _ = record_take(r, c, 0)
        asked("a new take", ["ahead"])
        p.press(SCALE)
        s.pump(0.3)
        p.hold(SHIFT, True)
        p.pad(0)
        p.hold(SHIFT, False)
        c.expect(log.wait("SPLIT done", 15, s.pump), "the stems do not come: %s" % log.recent())
        asked("its stems", ["ahead", "kept"])
        p.press(SCALE)
        record_take(r, c, 1, log)
        asked("a second take", ["ahead", "kept", "ahead"])
        p.press(NUDGE_DOWN)
        c.expect(log.wait("UNDO", 3, s.pump), "the take is not undone: %s" % log.recent())
        asked("undone, so NUDGE + can bring it back", ["ahead", "kept", "ahead"])
        record_take(r, c, 1, log)
        asked("another in its place", ["ahead", "kept", "ahead", "ahead", "forget"])


def check_stem_swap(r, c):
    """A stem of a take that is not on MAIN launches it with that stem alone, and the take on MAIN drops the same one on
    the same beat. A second stem swaps at once. Undo takes the launch back with the stems, and redo brings it again."""
    with r.stems_service() as setting:
        r.sh_data("mkdir -p rephrase && printf '%s' > rephrase/rephrase.conf" % setting)
        restart(r, c)
        p, s = Panel(r), r.session
        log, armed = record_take(r, c, 0)
        first = sorted(bar(bar_at(armed) + 1))
        _, armed = record_take(r, c, 1, log)
        second = sorted(bar(bar_at(armed) + 1))
        c.expect(not set(first) & set(second), "the two takes are the same bar: %s" % first)
        launch(r, c, log, 0)
        p.press(SCALE)
        p.hold(SHIFT, True)
        p.pad(0)
        p.pad(1)
        p.hold(SHIFT, False)
        for _ in range(2):
            c.expect(log.wait("SPLIT done", 15, s.pump), "the stems do not come: %s" % log.recent())
        s.pump(1.0)

        def heard(what, swapped):
            """MAIN plays the first take with the beats of the stems `swapped` from the second, each on its beat."""
            found = decode(s.record(4.5))
            _, worst = spacing(found)
            c.measure(what, [k.left for k in found])
            want = sorted(take_beat(second if n in swapped else first, n) for n in range(4))
            c.expect(sorted({k.left for k in found}) == want, "%s: MAIN plays %s, not %s" % (what, c.measures[what], want))
            c.expect(worst < BEAT_LIMIT, "%s: beats are off by %.1f ms" % (what, ms(worst)))

        p.stem(0, 1)
        c.expect(log.wait("STEMS wait for the launch of take 2", 2, s.pump), "the stem launches nothing: %s" % log.recent())
        s.shot(os.path.join(OUT, "stem_swap_waiting.png"))
        s.pump(2.5)
        heard("drums", (0,))
        p.stem(2, 1)
        s.pump(0.5)
        heard("drums_vocals", (0, 2))
        s.shot(os.path.join(OUT, "stem_swap.png"))
        p.tap(STEM_TYPES[0])
        s.shot(os.path.join(OUT, "stem_swap_drums.png"))
        p.tap(STEM_TYPES[0])
        for what, key, swapped in (("undo_vocals", NUDGE_DOWN, (0,)), ("undo_launch", NUDGE_DOWN, ()),
                                   ("redo_launch", NUDGE_UP, (0,)), ("undo_again", NUDGE_DOWN, ())):
            p.press(key)
            s.pump(2.8)
            heard(what, swapped)
        # Two stems for the same beat are one step. The beat can fall between the presses: then once more, elsewhere in the bar
        for _ in range(3):
            waits = "STEMS wait for the launch of take 2"
            p.stem(0, 1)
            c.expect(log.wait(waits, 2, s.pump), "the stem launches nothing: %s" % log.recent())
            p.stem(2, 1)
            joined = log.wait(waits, 1, s.pump)
            s.pump(2.8)
            if joined:
                break
            for _ in range(2):
                p.press(NUDGE_DOWN)
                s.pump(2.8)
            s.pump(1.0)  # half a bar later than the last time
        c.expect(joined, "the second stem never joins the first")
        heard("both", (0, 2))
        p.press(NUDGE_DOWN)
        s.pump(2.8)
        heard("undo_both", ())
        p.press(MODE)
        c.expect(log.wait("STEMS mixed", 2, s.pump), "MODE mixes no stems: %s" % log.recent())
        s.pump(0.5)
        left = {k.left for k in decode(s.record(2.5))}
        c.expect(left < set(first), "a random mix of one take plays all of it: %s" % left)
        p.shift(MODE)
        s.pump(0.5)
        heard("mix_back", ())


def take_beat(take, n):
    """Beat `n` of a take of a bar, from 0: its index in the track, which counts around STEPS."""
    return next(k for k in take if k % 4 == n)


def check_groove(r, c):
    """On HOT SLICE a tapped pad changes the order of the take's beats and a held one stops with the pad. The take
    stays on the beat and comes back in phase. DISTURB changes one beat more, and turned back it gives the variation
    back. On SLICE the variation plays on and the pads select takes, until TRACK is turned off. MODE picks a variation
    and SHIFT + MODE goes back."""
    p, s = Panel(r), r.session
    log, take = take_on_main(r, c)
    p.press(HOT_SLICE)
    s.pump(0.3)
    s.send("enc %d 1" % KNOB_MARKER)  # a slice a beat
    s.pump(0.3)
    wild = 15  # the last pad of the top row: SHUFFLE, wild

    def heard(what, seconds=5.0):
        found = decode(s.record(seconds))
        gaps, worst = spacing(found)
        c.measure(what, [k.left for k in found])
        c.expect(worst < BEAT_LIMIT, "%s: beats are off by %.1f ms" % (what, ms(worst)))
        return [k.left for k in found]

    def in_step(found, like):
        """The bar of `found` that is nearest to `like`'s first: a recording starts anywhere in the round."""
        return min((found[i:i + 4] for i in range(4)), key=lambda bar: sum(a != b for a, b in zip(bar, like)))

    p.press(MODE)
    c.expect(log.wait("TAKE 1 varied", 2, s.pump), "MODE picks no variation: %s" % log.recent())
    s.shot(os.path.join(OUT, "groove_random.png"))
    p.shift(MODE)
    s.pump(1.5)
    loop = heard("random_back")
    c.expect(is_bar_loop(loop) and sorted(set(loop)) == take, "SHIFT + MODE leaves %s, not %s" % (loop, take))

    p.pad(wild)
    s.pump(1.5)
    shuffled = heard("shuffled")
    s.shot(os.path.join(OUT, "groove_shuffle.png"))
    c.expect(len(shuffled) >= 8 and not is_bar_loop(shuffled), "SHUFFLE leaves the beats in order: %s" % shuffled)
    c.expect(shuffled[4:8] == shuffled[:4], "the groove is not the same each round: %s" % shuffled)
    c.expect(sorted(shuffled[:4]) == take, "SHUFFLE loses beats of the take: %s" % shuffled)
    s.send("enc %d 1" % KNOB_DISTURB)
    s.pump(1.5)
    disturbed = heard("disturbed")
    moved = [a != b for a, b in zip(shuffled[:4], in_step(disturbed, shuffled))]
    c.expect(sum(moved) == 1, "a click of DISTURB changes %d beats: %s" % (sum(moved), disturbed))
    s.send("enc %d -1" % KNOB_DISTURB)
    s.pump(1.5)
    back = heard("undisturbed")
    c.expect(in_step(back, shuffled) == shuffled[:4], "DISTURB back at 0 plays %s, not %s" % (back, shuffled))
    p.pad(wild)
    s.pump(1.5)
    loop = heard("off")
    c.expect(is_bar_loop(loop) and sorted(set(loop)) == take, "with no variation MAIN plays %s, not %s" % (loop, take))

    s.send("pad %d 800 800" % wild)
    s.pump(1.5)
    fill = heard("fill")
    s.send("pad %d 0 0" % wild)
    c.expect(not is_bar_loop(fill), "a held pad plays no fill: %s" % fill)
    s.pump(1.5)
    loop = heard("after_fill")
    c.expect(is_bar_loop(loop) and sorted(set(loop)) == take, "after the fill MAIN plays %s, not %s" % (loop, take))

    p.pad(wild)
    s.pump(0.3)
    p.press(SLICE)
    s.pump(1.5)
    s.shot(os.path.join(OUT, "groove_on_slice.png"))
    c.expect(not is_bar_loop(heard("on_slice")), "the variation does not play on while SLICE is open")
    p.pad(0)
    s.pump(2.5)
    c.expect(decode(s.record(2.0)), "on SLICE a pad stops its take instead of selecting it")
    p.press(MUTE)  # TRACK off: the pads launch again
    s.pump(0.3)
    p.pad(0)
    s.pump(2.5)
    left = decode(s.record(2.0))
    c.expect(not left, "with TRACK off the pad does not stop its take: %s" % [k.left for k in left])
    p.press(BACK)
    s.pump(0.3)
    p.press(MUTE)  # and on over a view
    s.pump(0.3)
    p.pad(0)
    s.pump(2.5)
    s.shot(os.path.join(OUT, "track_mode.png"))
    c.expect(not decode(s.record(2.0)), "with TRACK on the pad launches its take")


def check_vary(r, c):
    """VARY at 8 bars moves a plain take to a variation and back by itself, on the beat both times. The snapshot stored
    before blinks while the variation plays. One stored over it then keeps the variation."""
    p, s = Panel(r), r.session
    log, _ = take_on_main(r, c, 1)  # pad 1 starts with offbeats swapped, which clicks do not show
    p.press(HOT_SLICE)
    s.pump(0.3)
    s.send("enc %d 1" % KNOB_VARY)  # OFF to 16
    s.pump(0.3)
    s.send("enc %d -1" % KNOB_VARY)  # 8
    s.pump(1.0)
    p.press(STEP1)
    c.expect(log.wait("SNAPSHOT 1 stored", 3, s.pump), "step 1 does not store: %s" % log.recent())
    s.pump(0.5)
    step1 = 16  # its colour lamp, after the pads'
    c.expect(len(p.pad_colours(step1, 1.5)) == 1, "the step key blinks right after it stored")
    bar = 4 * BEAT / clicks.RATE
    turns = 0
    was = True
    shot = False
    found = []
    for _ in range(9):  # 27 bars, a bar more than three turns
        part = decode(s.record(3 * bar))
        found.append([k.left for k in part])
        plain = is_bar_loop(found[-1])
        _, worst = spacing(part)
        c.expect(plain is False or worst < BEAT_LIMIT, "beats are off by %.1f ms" % ms(worst))
        turns += plain != was
        was = plain
        if not plain and not shot:
            s.shot(os.path.join(OUT, "vary.png"))
            shot = True
            c.expect(len(p.pad_colours(step1, 1.5)) > 1, "the step key does not blink with a variation on MAIN")
            p.shift(STEP1)
            c.expect(log.wait("SNAPSHOT 1 stored", 3, s.pump), "the variation is not stored: %s" % log.recent())
            s.pump(0.5)
            c.expect(len(p.pad_colours(step1, 1.5)) == 1, "the step key blinks with its variation on MAIN")
    c.measure("heard", found)
    c.expect(shot, "the take never varies: %s" % found)
    c.expect(turns >= 2, "the take does not come back: %s" % found)
    p.press(STEP1)
    c.expect(log.wait("on air", 4, s.pump), "the snapshot does not switch in: %s" % log.recent())
    s.pump(0.5)
    kept = [k.left for k in decode(s.record(2 * bar))]
    c.expect(not is_bar_loop(kept), "the snapshot does not play the variation it stored: %s" % kept)


def check_effects(r, c):
    """An echo on the take puts a click three quarters of a beat after each of its own. Beat repeat on MAIN plays one
    beat over and over, and off again the take is where it would have been."""
    p, s = Panel(r), r.session
    log, take = take_on_main(r, c)
    p.press(FX_SELECT)
    s.pump(0.3)
    s.send("enc %d 1" % KNOB_EFFECT)  # NONE to ECHO
    s.pump(0.2)
    s.send("enc %d -12" % KNOB_FEEDBACK)  # one echo of each click
    s.pump(2.5)
    found = decode(s.record(4.0))
    s.shot(os.path.join(OUT, "effects_page.png"))
    gaps = c.measure("echo_gaps", [b.frame - a.frame for a, b in zip(found, found[1:])])
    late = [g for g in gaps if abs(g - 0.75 * BEAT) < BEAT_LIMIT]
    c.expect(len(late) >= 6, "the echo is not three quarters of a beat behind: %s" % gaps)
    s.send("enc %d -1" % KNOB_EFFECT)
    s.pump(4.5)  # the echoes ring out
    before = [k.left for k in decode(s.record(2.5))]
    c.expect(is_bar_loop(before) and sorted(set(before)) == take, "with no effect MAIN plays %s, not %s" % (before, take))

    s.send("word 0x%x 1023" % FX_LEVEL_WORD)
    p.shift(FX_SELECT)
    s.pump(0.3)
    p.shift(FX_SELECT)  # ECHO, REVERB, REPEAT
    p.press(BAR3)  # an empty place of the take's, then MAIN's
    s.pump(0.3)
    s.shot(os.path.join(OUT, "effects_empty.png"))
    p.tap(MAIN_FX_TILE)
    s.pump(0.3)
    s.shot(os.path.join(OUT, "effects_main.png"))
    s.send("enc %d 2" % KNOB_SIZE)  # a quarter of a beat to a whole one
    s.pump(0.3)
    p.press(FX_ON)
    c.expect(log.wait("MAIN FX on", 2, s.pump), "FX ON does not turn MAIN's effect on: %s" % log.recent())
    s.pump(1.5)
    held = c.measure("repeated", [k.left for k in decode(s.record(3.0))])
    c.expect(len(held) >= 5 and len(set(held)) == 1, "beat repeat does not hold one beat: %s" % held)
    # Off while it records: the beats after it go on as if it had never been on
    after = decode(s.record(5.0, lambda: p.press(FX_ON)))
    c.measure("after", [k.left for k in after])
    loop = [k.left for k in after][-5:]
    c.expect(is_bar_loop(loop) and set(loop) == set(take), "after beat repeat MAIN plays %s, not %s" % (loop, take))
    gaps, worst = spacing(after)
    c.measure("beat_error_frames_max", round(worst, 1))
    c.expect(worst < BEAT_LIMIT, "beat repeat moves a beat by %.1f ms" % ms(worst))


def check_grid_loss(r, c):
    """When the master stops, the take loops on at its tempo without a jump. When the master plays again, it is
    back on a bar."""
    p, s = Panel(r), r.session
    log, take = take_on_main(r, c)

    def stop_master():
        s.pump(1.5)
        r.bench.post("api/deck/%d/play/0" % rig.TRACK_DECK)

    found = decode(s.record(6.0, stop_master))
    gaps, worst = spacing(found)
    loop = [k.left for k in found]
    c.measure("gaps", gaps)
    c.measure("indices", loop)
    c.measure("beat_error_frames_max", round(worst, 1))
    c.expect(len(found) >= 10, "the take does not loop on alone: %d clicks in 6 s" % len(found))
    c.expect(is_bar_loop(loop) and sorted(set(loop)) == take, "the take changes when the master stops: %s" % loop)
    c.expect(worst < BEAT_LIMIT, "the take jumps by %.1f ms when the master stops" % ms(worst))
    r.bench.post("api/deck/%d/play/1" % rig.TRACK_DECK)
    s.pump(4.5)
    p.press(LIVE_SAMPLING)
    s.pump(0.3)
    main, phones = s.record_both(3.0)
    met = line_in_met(c, main, phones, take, "after the master came back")
    wrong = [(a.left, b.left) for a, b in met if a.left % 4 != b.left % 4]
    c.expect(not wrong, "after the master came back the take's beats meet other beats: %s" % wrong[:4])
    phase = median([a.frame - b.frame for a, b in met]) + LINE_IN_LAG
    c.measure("realigned_phase_frames", phase)
    c.expect(abs(phase) < PHASE_LIMIT, "the take is %.1f ms off after the master came back" % ms(phase))


def check_own_clock(r, c):
    """With SYNC off the take plays on Rephrase's own clock: the deck's tempo does not move it, the tempo fader does
    and RESET puts it back. With the deck stopped a take is recorded from MAIN on that clock."""
    p, s = Panel(r), r.session
    log, take = take_on_main(r, c)

    def heard(what, speed=1.0, seconds=3.5):
        found = decode(s.record(seconds), speed=speed)
        gaps = c.measure("gaps_" + what, [b.frame - a.frame for a, b in zip(found, found[1:])])
        c.expect(len(gaps) >= 4, "%s: too few clicks, %d" % (what, len(found)))
        worst = max(abs(g - BEAT / speed) for g in gaps)
        c.measure("beat_error_frames_" + what, round(worst, 1))
        c.expect(worst < BEAT_LIMIT, "%s: beats are off by %.1f ms" % (what, ms(worst)))
        loop = [k.left for k in found]
        c.expect(is_bar_loop(loop) and sorted(set(loop)) == take, "%s: MAIN plays %s, not %s" % (what, loop, take))

    def fader(value):
        s.send("word 0x%x %d" % (TEMPO_FADER_WORD, value))
        s.pump(0.3)

    p.press(SYNC)
    c.expect(log.wait("CLOCK its own", 2, s.pump), "SYNC does not leave the master: %s" % log.recent())
    r.bench.post("api/deck/%d/tempo/126" % rig.TRACK_DECK)
    s.pump(1)
    heard("sync_off")
    fader(0)  # past the clock's tempo, wherever the fader was
    fader(TEMPO_FADER_END)
    s.pump(1)
    heard("fader", round(clicks.BPM * 1.1, 1) / clicks.BPM)
    p.press(TEMPO_RESET)
    s.pump(1)
    heard("reset")
    r.bench.post("api/deck/%d/play/0" % rig.TRACK_DECK)
    p.press(SYNC)  # follows the master again once it plays
    c.expect(log.wait("SYNC on", 2, s.pump), "SYNC does not come back on: %s" % log.recent())
    s.pump(3)
    input_main(r, c, log)
    p.press(REC)
    done = log.wait("finished:", 6, s.pump)
    c.expect(done and "TAKE 2" in done and "4 beats" in done,
             "REC does not record take 2 from MAIN without a master: %s" % log.recent())
    screen(r, c, "own_clock")


def check_no_decks(r, c):
    """With no player on LINK, INPUT starts on LINE IN, which is recorded on Rephrase's own clock, and MASTER taps its
    tempo. INPUT goes to MASTER when the players come. All of the decks' packets are lost, while their sound stays on
    LINE IN."""
    p, s = Panel(r), r.session
    try:
        r.bench.post("api/loss/100")
        r.reset(keep_data=True)
        log = Log(r)
        p.press(LIVE_SAMPLING)
        c.expect(log.wait("MODE SAMPLING", 3, s.pump), "SAMPLING does not enter sampling")
        s.pump(2)
        p.pad(0)
        done = log.wait("finished:", 7, s.pump)
        c.expect(done and "4 beats" in done, "LINE IN is not recorded on the own clock: %s" % log.recent())
        s.shot(os.path.join(OUT, "no_decks_sampling.png"))
        p.press(LIVE_SAMPLING)
        p.pad(0)
        c.expect(log.wait("on air", 4, s.pump), "the take does not go on MAIN: %s" % log.recent())
        s.pump(0.5)
        found = decode(s.record(4.0))
        loop = [k.left for k in found]  # four beats in a row, from wherever the own clock has its bar
        c.expect(len(loop) >= 6 and len(set(loop)) == 4 and all((b - a) % clicks.STEPS in (1, clicks.STEPS - 3) for a, b in zip(loop, loop[1:])),
                 "MAIN does not loop four beats: %s" % loop)
        for _ in range(5):  # about 100 BPM: the panel's timing is loose
            p.press(MASTER)
            s.pump(0.45)
        said = log.wait("TAPPED", 2, s.pump)
        c.expect(said, "MASTER does not tap a tempo: %s" % log.recent())
        c.measure("tapped", said)
        r.bench.post("api/loss/0")
        c.expect(log.wait("INPUT MASTER", 10, s.pump), "INPUT stays on LINE IN with players: %s" % log.recent())
    finally:
        r.bench.post("api/loss/0")


class ClockDevice:
    """A groovebox on the DIN input: Start, then its clock's pulses at a tempo."""

    def __init__(self, link, bpm):
        self.link, self.bpm = link, bpm
        self.first = None  # when the first pulse went out
        self.running = True
        self.thread = threading.Thread(target=self.run, daemon=True)
        self.thread.start()

    def run(self):
        self.link.send_midi(b"\xfa")
        at = self.first = time.monotonic()
        while self.running:
            self.link.send_midi(b"\xf8")
            at += 60.0 / self.bpm / 24
            time.sleep(max(0.0, at - time.monotonic()))

    def end(self):
        self.running = False
        self.thread.join(1)


def check_clock_in(r, c):
    """With SYNC SOURCE on MIDI, a device's clock on DIN sets the tempo, with the players on LINK too, and LINE IN is
    recorded on it. Its tempo is followed, and the own clock goes on when it ends."""
    r.sh_data("mkdir -p rephrase && printf 'sync_source=midi\\n' > rephrase/rephrase.conf")
    restart(r, c)
    p, s, log = Panel(r), r.session, Log(r)
    device = ClockDevice(s.link, 100)
    try:
        said = log.wait("CLOCK the MIDI clock's", 8, s.pump)
        c.expect(said, "the MIDI clock is not followed with players on LINK: %s" % log.recent())
        p.press(LIVE_SAMPLING)
        c.expect(log.wait("MODE SAMPLING", 3, s.pump), "SAMPLING does not enter sampling")
        s.pump(6)
        p.pad(1)
        done = log.wait("finished:", 9, s.pump)
        c.expect(done and " at 100" in done, "with a deck on LINE IN a take is not on the MIDI clock: %s" % log.recent())
        r.bench.post("api/loss/100")
        s.pump(6)
        s.shot(os.path.join(OUT, "clock_in.png"))
        p.pad(0)
        done = log.wait("finished:", 9, s.pump)
        c.expect(done and "4 beats" in done, "LINE IN is not recorded on the MIDI clock: %s" % log.recent())
        c.measure("take", done)
        device.bpm = 130
        s.pump(5)
        device.end()
        ended = log.wait("CLOCK its own", 3, s.pump)
        c.expect(ended, "the own clock does not go on: %s" % log.recent())
        bpm = float(ended.split(" at ")[1].split()[0]) if ended else 0
        c.measure("bpm_at_the_end", bpm)
        c.expect(abs(bpm - 130) < 1.5, "the clock ran at 130 BPM, followed at %.2f" % bpm)
    finally:
        device.end()
        r.bench.post("api/loss/0")


def input_main(r, c, log):
    """SAMPLING, with INPUT turned to MAIN."""
    s = r.session
    Panel(r).press(LIVE_SAMPLING)
    c.expect(log.wait("MODE SAMPLING", 3, s.pump), "SAMPLING does not enter sampling")
    for _ in range(8):  # one click at a time: past the deck MASTER follows, to MAIN
        s.send("enc %d 1" % KNOB_INPUT)
        if log.wait("INPUT MAIN", 0.6, s.pump):
            return
    c.expect(False, "knob 1 does not reach MAIN: %s" % log.recent())


def monitor_heard(r, c):
    """Whether PHONES plays LINE IN, with no take: the monitor is on."""
    phones = r.session.record(2.0, which=1)
    c.expect(len(phones) >= 3 * clicks.RATE, "PHONES gave %d samples in 2 s" % len(phones))
    return len(decode(phones)) >= 2


def check_midi_sync(r, c):
    """With MIDI SYNC on, DIN carries the clock at the deck's tempo, a start with the first beat of MAIN and the beats
    of its round, in time with the deck. A snapshot starts the round again, and STOP stops it."""
    r.sh_data("mkdir -p rephrase && printf 'midi_sync=beats\\n' > rephrase/rephrase.conf")
    restart(r, c)
    p, s, got = Panel(r), r.session, []

    def listen(data):  # on the link's thread, None at a new connection
        got.extend((time.monotonic(), b) for b in data or b"")

    s.link.midi = listen
    try:
        log, _ = record_take(r, c)
        c.expect(got and all(b == 0xF8 for _, b in got), "before MAIN plays, only the clock: %s" % bytes(b for _, b in got[:40]).hex(" "))
        del got[:]
        launch(r, c, log)
        s.pump(9.0)
        now, beats, bpm, _ = r.deck_beats()
        seen = list(got)
        data = bytes(b for _, b in seen)
        start = data.find(0xFA)
        c.expect(data[start:start + 8] == bytes((0xFA, 0xF8, 0xBF, 103, 16, 0x9F, 0, 100)),
                 "the first beat of MAIN: %s" % data[max(start, 0):][:12].hex(" "))
        notes = [(t, data[i + 1]) for i, (t, b) in enumerate(seen[:-2]) if b == 0x9F]
        c.expect(len(notes) >= 12 and all(n == i % 16 for i, (_, n) in enumerate(notes)),
                 "the notes should count MAIN's beats: %s" % [n for _, n in notes])
        clocks = [t for t, b in seen if b == 0xF8]
        tempo = 60.0 * (len(clocks) - 1) / 24 / (clocks[-1] - clocks[0])
        c.measure("clock_bpm", round(tempo, 2))
        c.expect(abs(tempo - bpm) < 1, "the clock runs at %.2f BPM, the deck at %.2f" % (tempo, bpm))
        # Where each note falls on the deck's beats: the same place each time, and note 0 on a bar
        off = sorted(beats + (t - now) * bpm / 60.0 - n for t, n in notes[:16])
        middle = off[len(off) // 2]
        c.measure("note_off_ms", round((middle - round(middle)) * 60000 / bpm, 1))
        c.measure("note_spread_ms", round((off[-1] - off[0]) * 60000 / bpm, 1))
        c.expect(round(middle) % 4 == 0 and abs(middle - round(middle)) < 0.15, "the notes are off the deck's beats: %.2f" % middle)

        p.press(STEP1)
        c.expect(log.wait("SNAPSHOT 1 stored", 3, s.pump), "step 1 does not store: %s" % log.recent())
        r.at_beat(0.5, s.pump)
        del got[:]
        p.press(STEP1)
        s.pump(3.5)
        data = bytes(b for _, b in got)
        again = [data[i + 1] for i, b in enumerate(data[:-2]) if b == 0x9F]
        c.measure("snapshot_notes", again)
        top = again.index(0) if 0 in again else 0
        c.expect(top > 0 and again[top:] == list(range(len(again) - top)) and again[:top] == list(range(again[0], again[0] + top)),
                 "a snapshot should start the round again from note 0: %s" % again)
        c.expect(0xFA not in data and 0xFC not in data, "a snapshot should not stop the clock's device")
        p.press(STOP)
        s.pump(2.5)
        data = bytes(b for _, b in got)
        stop = data.find(0xFC)
        c.expect(stop > 0 and set(data[stop + 1:]) == {0xF8}, "STOP should send a stop, then the clock alone: %s" % data[-60:].hex(" "))
    finally:
        s.link.midi = None


def controls(r, c):
    """HOME held opens the settings, and CONTROLS there opens the pages. BACK returns to it, HOME to the view."""
    p, s, log = Panel(r), r.session, Log(r)
    p.hold(HOME, True)
    c.expect(log.wait("SETTINGS open", 3, s.pump), "HOME held does not open the settings")
    p.hold(HOME, False)
    p.tap(CONTROLS)
    p.tap(CONTROLS_SHORTCUTS)
    for y in range(340, 180, -10):  # a finger up the list
        s.send("touch 1 490 %d" % y)
        s.pump(0.05)
    s.send("touch 0 490 180")
    s.pump(0.3)
    s.shot(os.path.join(OUT, "controls_shortcuts.png"))
    p.tap(CONTROLS)
    s.shot(os.path.join(OUT, "controls_pages.png"))
    p.tap(CONTROLS_SNAPSHOTS)
    c.expect(log.wait("SNAPSHOTS open", 3, s.pump), "CONTROLS does not open the snapshots")
    p.press(BACK)
    c.expect(log.wait("SETTINGS open", 3, s.pump), "BACK does not return to the settings")
    p.tap(CONTROLS_PROJECT)  # still on its pages
    c.expect(log.wait("PROJECT open", 3, s.pump), "BACK does not return to CONTROLS")
    p.press(HOME)
    s.pump(0.3)


def check_settings(r, c):
    """The monitor switch is on the stick after a restart, and gone after a reset. A restart never samples."""
    bench_track(r)  # INPUT stays on MASTER: its track is what the monitor plays
    controls(r, c)
    p, s, log = Panel(r), r.session, Log(r)
    s.pump(3)
    c.expect(not monitor_heard(r, c), "PHONES plays the input before the monitor is on")
    # In performing mode the monitor is off unless switched on. Sampling turns it on by itself.
    p.shift(LIVE_SAMPLING)
    c.expect(log.wait("MONITOR on", 3, s.pump), "SHIFT + SAMPLING does not turn the monitor on")
    # The panel plays on under the settings
    p.hold(HOME, True)
    s.pump(1.0)
    p.hold(HOME, False)
    c.expect(log.wait("SETTINGS open", 2, s.pump), "holding HOME does not open the settings: %s" % log.recent())
    p.press(STRIP_HOLD)
    c.expect(log.wait("HOLD on", 2, s.pump), "a key does nothing while the settings are open: %s" % log.recent())
    p.press(STRIP_HOLD)
    p.press(BACK)
    c.expect(log.wait("SETTINGS closed", 2, s.pump), "BACK does not close the settings")
    s.pump(1.5)
    t = time.monotonic()
    r.reset(keep_data=True)
    c.measure("restart_seconds", round(time.monotonic() - t, 2))
    s.pump(0.5)
    c.expect(lamp_level(s.lamps, LIVE_LAMP) == 0, "the restart entered sampling mode")
    s.pump(3)
    c.expect(monitor_heard(r, c), "the restart forgot the monitor")
    log = Log(r)
    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE SAMPLING", 3, s.pump), "SAMPLING does not enter sampling")
    s.pump(1.5)
    conf = rig.sh("find %s -name '*.conf' -exec cat {} + 2>/dev/null || true" % rig.q(r.data), check=False)
    c.measure("conf_lines", len(conf.splitlines()))
    r.reset(keep_data=True)
    s.pump(0.5)
    c.expect(lamp_level(s.lamps, LIVE_LAMP) == 0, "the restart kept sampling mode")
    r.reset()
    bench_track(r)
    s.pump(3)
    c.expect(not monitor_heard(r, c), "a reset kept the monitor")


def deck_at(state, n):
    """Where deck `n` is in its track at the bench's `now`, in beats, from the bench's state."""
    at, pos, bpm = state["decks"][str(n)]["phase"]
    return pos + (state["now"] - at) * bpm / 60.0


def phase_on_input(r, c, take, beats_apart, what, lag=LINE_IN_LAG):
    """The take alone on MAIN against the input alone in PHONES: the beats of the track they meet, `beats_apart` from
    the take's own, and the median of MAIN's lead on the input, in frames, its `lag` taken out. That is LINE IN's, and
    none for a deck's track. Sampling mode is left again."""
    p, s = Panel(r), r.session
    p.press(LIVE_SAMPLING)
    s.pump(0.3)
    main, phones = s.record_both(3.0)
    p.press(LIVE_SAMPLING)
    s.pump(0.3)
    met = line_in_met(c, main, phones, take, what)
    wrong = [(a.left, b.left) for a, b in met if (b.left - a.left) % 4 != beats_apart % 4]
    c.expect(not wrong, "%s: the take's beats should meet LINE IN %d beats on: %s" % (what, beats_apart, wrong[:4]))
    return median([a.frame - b.frame for a, b in met]) + lag


def check_input_vs_master(r, c):
    """With INPUT on a deck that is not the master, the take is cut on that deck's bars and launched on the master's,
    in time with it."""
    bench_track(r)
    p, s, log = Panel(r), r.session, Log(r)
    # Deck 1 becomes the master, two beats ahead of the track deck in the bar and in phase with it. The deck's seek
    # lands on a whole beat: sent as the track deck reaches one, it is off by the request's way to the bench. That
    # offset is measured and expected in the phase.
    for path in ("tempo/%g" % clicks.BPM, "play/1", "master/1"):
        r.bench.post("api/deck/1/%s" % path)
    c.expect(log.wait("INPUT MASTER deck 1", 4, s.pump), "INPUT MASTER does not follow deck 1 as the new master")
    beat, _ = r.at_beat(1.0, s.pump, lead=SEEK_LEAD)
    r.bench.post("api/deck/1/seek/%d" % (int(beat) + 2))
    state = r.bench.state()
    apart = deck_at(state, rig.TRACK_DECK) - deck_at(state, 1)
    off = apart - round(apart)
    c.measure("decks_apart_beats", round(apart, 4))
    c.expect(round(apart) % 4 == 2 and abs(off) < 0.2, "the decks are not two beats apart: %.3f" % apart)
    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE SAMPLING", 3, s.pump), "SAMPLING does not enter sampling")
    for _ in range(4):
        s.send("enc %d 1" % KNOB_INPUT)  # not turn(): it waits for a still screen, which Rephrase never has
        if log.wait("INPUT deck 2", 1, s.pump):
            break
    else:
        c.expect(False, "knob 1 does not pick deck 2: %s" % log.recent())
    log, armed = record_take(r, c, log=log)
    realigned = r.log_text().count("moved back in line")
    launch(r, c, log)
    s.pump(2.2)
    take = sorted((k + DIRECT_SHIFT) % clicks.STEPS for k in bar(bar_at(armed)))
    found = decode(s.record(2.5))
    loop = [k.left for k in found]
    c.measure("indices", loop)
    c.expect(len(loop) >= 4 and is_bar_loop(loop) and sorted(set(loop)) == take,
             "the take is not the input deck's bar at the press %s: %s" % (take, loop))
    # On the master's bar line the track deck is two beats into its bar: the take's first beat meets its third.
    phase = phase_on_input(r, c, take, 2, "against the master's bars", lag=0)
    want = off * BEAT
    c.measure("phase_frames", phase)
    c.measure("expected_phase_frames", round(want, 1))
    c.expect(abs(phase - want) < PHASE_LIMIT, "the take is %.1f ms off the master's beat" % ms(phase - want))
    # Launched off the master's bar, the take would be put back in line later and pass the phase: it must not be.
    c.expect(r.log_text().count("moved back in line") == realigned, "the take was put back in line after its launch")


def plays_bar(c, found, take, what):
    """That these clicks are the take's bar, going round without a jump."""
    loop = [k.left for k in found]
    _, worst = spacing(found)
    c.expect(len(loop) >= 4 and is_bar_loop(loop) and set(loop) <= set(take), "%s does not play %s: %s"
             % (what, sorted(take), loop))
    c.expect(worst < BEAT_LIMIT, "%s jumps by %.1f ms" % (what, ms(worst)))


def check_cue(r, c):
    """In CUE MAIN goes on with what it played while the pads change what PHONES has. SHIFT + SCENE goes back to what
    MAIN plays, and SCENE brings what PHONES has to MAIN on a bar."""
    p, s = Panel(r), r.session
    log, first = take_on_main(r, c)
    _, armed = record_take(r, c, 1, log)
    second = sorted(bar(bar_at(armed) + 1))
    c.expect(first != second, "the two takes are the same bar")
    main, phones = s.record_both(3.0)
    plays_bar(c, decode(main), first, "MAIN with a new take on a pad")
    plays_bar(c, decode(phones), first, "PHONES with CUE off")

    def swap():
        p.pad(0)
        p.pad(1)
        s.pump(2.5)

    def cue(on):
        p.press(SCENE)
        c.expect(log.wait("CUE on" if on else "CUE off", 12, s.pump), "CUE does not turn %s" % ("on" if on else "off"))

    cue(True)
    main, phones = s.record_both(8.0, swap)
    plays_bar(c, decode(main), first, "MAIN in CUE")
    plays_bar(c, [k for k in decode(phones) if k.frame > 4 * clicks.RATE], second, "PHONES in CUE")
    met = pairs(decode(main), decode(phones))
    c.expect(not [1 for a, b in met if a.left % 4 != b.left % 4], "PHONES in CUE is on other beats of the bar than MAIN")
    lag = median([b.frame - a.frame for a, b in met])
    c.measure("cue_lag_frames", lag)
    c.expect(lag is not None and abs(lag) < SKEW_LIMIT, "PHONES in CUE is off MAIN by %s frames" % lag)
    s.shot(os.path.join(OUT, "cue_on.png"))

    p.shift(SCENE)
    c.expect(log.wait("CUE dropped", 3, s.pump), "SHIFT + SCENE does not drop the changes")
    s.pump(2.5)
    main, phones = s.record_both(3.0)
    plays_bar(c, decode(main), first, "MAIN after the changes are dropped")
    plays_bar(c, decode(phones), first, "PHONES after the changes are dropped")

    swap()
    main, phones = s.record_both(9.0, lambda: cue(False))
    found = decode(main)
    c.measure("main_indices", [k.left for k in found])
    plays_bar(c, [k for k in found if k.frame > 5 * clicks.RATE], second, "MAIN after CUE")
    took = next((k.left for k in found if k.left in second), None)
    c.expect(took is not None and took % 4 == 0, "MAIN does not take over on a bar: beat %s" % took)
    _, worst = spacing(found)
    c.expect(worst < BEAT_LIMIT, "MAIN jumps by %.1f ms when it takes over" % ms(worst))


def check_half_double(r, c):
    """With TEMPO MATCH on HALF/DOUBLE a take launched near half its tempo plays double-counted: its beats at
    twice the master's."""
    half_double(r, c, 64.0, 2.0)


def check_half_double_fast(r, c):
    """With TEMPO MATCH on HALF/DOUBLE a take launched near twice its tempo plays half-counted: its beats at half
    the master's."""
    half_double(r, c, 236.0, 0.5)


def half_double(r, c, master, counted):
    """A take of the track's tempo, launched with the master at `master`: its beats come `counted` times the
    master's, all through the recording."""
    s = r.session
    r.sh_data("mkdir -p rephrase && printf 'tempo_match=halfdouble\\n' > rephrase/rephrase.conf")
    restart(r, c)
    log, armed = record_take(r, c)
    take = sorted(bar(bar_at(armed) + 1))
    r.bench.post("api/deck/%d/tempo/%g" % (rig.TRACK_DECK, master))
    # The new tempo is on the bench, then two of its beats give Rephrase its beat packets
    end = time.monotonic() + 3
    while time.monotonic() < end and abs(r.bench.state()["decks"][str(rig.TRACK_DECK)]["phase"][2] - master) > 0.01:
        s.pump(0.1)
    s.pump(2 * 60.0 / master)
    launch(r, c, log, seconds=8)
    seconds = 8.0
    speed = counted * master / clicks.BPM
    found = decode(s.record(seconds), speed=speed)
    gaps = [b.frame - a.frame for a, b in zip(found, found[1:])]
    want = clicks.RATE * 60.0 / (counted * master)
    expected = int(seconds * clicks.RATE / want)
    c.measure("gaps", gaps)
    c.measure("clicks", [len(found), expected])
    c.expect(len(found) >= expected - 1, "too few clicks at %g BPM counted %g times: %d of %d"
             % (master, counted, len(found), expected))
    c.expect(found and found[0].frame < 1.5 * want and found[-1].frame > seconds * clicks.RATE - 1.5 * want,
             "the take does not play through the recording")
    worst = max((abs(g - want) for g in gaps), default=0)
    c.measure("beat_error_frames_max", round(worst, 1))
    c.expect(worst < BEAT_LIMIT, "the take's beats are %.1f ms off %g times the master's tempo"
             % (ms(worst), counted))
    loop = [k.left for k in found]
    c.measure("indices", loop)
    c.expect(is_bar_loop(loop) and sorted(set(loop)) == take, "the take changes counted %g times: %s"
             % (counted, loop))
    c.expect(*whole(found, "the take counted %g times" % counted))


def check_reconnect(r, c):
    """When the master's LINK cable is pulled the take loops on alone without a jump. Plugged in again, the deck is
    found and the take is back on a bar."""
    p, s = Panel(r), r.session
    log, take = take_on_main(r, c)

    def pull():
        s.pump(1.5)
        r.bench.post("api/deck/%d/unplug" % rig.TRACK_DECK)

    try:
        reconnect(r, c, log, take, pull)
    finally:
        r.bench.post("api/deck/%d/plug" % rig.TRACK_DECK)


def reconnect(r, c, log, take, pull):
    s = r.session
    found = decode(s.record(6.0, pull))
    gaps, worst = spacing(found)
    loop = [k.left for k in found]
    c.measure("indices", loop)
    c.measure("gaps", gaps)
    c.measure("beat_error_frames_max", round(worst, 1))
    c.expect(len(found) >= 10, "the take does not loop on alone: %d clicks in 6 s" % len(found))
    c.expect(is_bar_loop(loop) and sorted(set(loop)) == take, "the take changes when the deck leaves: %s" % loop)
    c.expect(worst < BEAT_LIMIT, "the take jumps by %.1f ms when the deck leaves" % ms(worst))
    c.expect(log.wait("CLOCK its own", 1, s.pump), "the deck's beats are not given up when it leaves: %s" % log.recent())
    r.bench.post("api/deck/%d/plug" % rig.TRACK_DECK)
    t = time.monotonic()
    found_again = log.wait("CLOCK the master's", 10, s.pump)
    c.measure("found_seconds", round(time.monotonic() - t, 2))
    c.expect(found_again, "the deck's beats are not found again after it is plugged in: %s" % log.recent())
    s.pump(4.5)
    phase = phase_on_input(r, c, take, 0, "after the deck came back")
    c.measure("realigned_phase_frames", phase)
    c.expect(abs(phase) < PHASE_LIMIT, "the take is %.1f ms off after the deck came back" % ms(phase))


def with_faults(r, c, text):
    """Rephrase started again with a faults file in its data folder (app/Faults.h). The next check's reset empties
    the folder, and the faults with it."""
    seen = r.log_text().count("FAULTS on purpose")
    r.sh_data("mkdir -p rephrase && printf '%s' > rephrase/faults.conf" % text)
    restart(r, c)
    c.expect(r.log_text().count("FAULTS on purpose") > seen, "Rephrase does not read the faults file")


def check_slow_write(r, c):
    """A stick that takes seconds to write holds up neither the take on MAIN nor the controls. The file is written
    once the stick is done."""
    p, s = Panel(r), r.session
    with_faults(r, c, "write_delay_ms=%d\\n" % SLOW_WRITE_MS)
    log, take = take_on_main(r, c)
    answer = {}

    def kept():
        return r.sh_data("cat rephrase/config/layout.conf 2>/dev/null || true").split()

    def toggle():
        s.pump(1.0)
        answer["toggled"] = time.monotonic()
        p.shift(LIVE_SAMPLING)  # the monitor is kept: a write starts
        c.expect(log.wait("MONITOR on", 1.0, s.pump), "SHIFT + SAMPLING does not turn the monitor on")
        s.pump(0.5)
        p.press(LIVE_SAMPLING)  # while that write waits, another control
        t = time.monotonic()
        answer["mode"] = log.wait("MODE SAMPLING", 1.0, s.pump)
        answer["mode_seconds"] = time.monotonic() - t
        answer["pending"] = "input_monitor=1" not in kept()
        # Watched while the take still plays, so the write's time is when it landed, not when the recording ended.
        end = answer["toggled"] + SLOW_WRITE_MS / 1000 + 3
        answer["kept"] = kept()
        while time.monotonic() < end and "input_monitor=1" not in answer["kept"]:
            s.pump(0.1)
            answer["kept"] = kept()
        answer["written"] = time.monotonic() - answer["toggled"]

    found = decode(s.record(6.0, toggle))
    gaps, worst = spacing(found)
    loop = [k.left for k in found]
    c.measure("indices", loop)
    c.measure("gaps", gaps)
    c.measure("beat_error_frames_max", round(worst, 1))
    c.measure("mode_answer_seconds", round(answer.get("mode_seconds", 0), 2))
    c.expect(answer.get("mode"), "SAMPLING does not answer while the stick writes: %s" % log.recent())
    c.expect(answer.get("pending"), "the monitor is written before the stick's delay is over")
    c.expect(len(found) >= 10 and is_bar_loop(loop) and sorted(set(loop)) == take,
             "the take on MAIN changes while the stick writes: %s" % loop)
    c.expect(worst < BEAT_LIMIT, "the take jumps by %.1f ms while the stick writes" % ms(worst))
    now, written = answer.get("kept", []), answer.get("written", 0.0)
    c.measure("kept", now)
    c.measure("written_after_seconds", round(written, 2))
    c.expect("input_monitor=1" in now, "the monitor is not written once the stick is done: %s" % now)
    c.expect(written >= 0.8 * SLOW_WRITE_MS / 1000, "the write took %.1f s: the stick's delay did not happen"
             % written)


def check_ui_stall(r, c):
    """A frame loop that stops for a while now and then never stops the take on MAIN."""
    s = r.session
    with_faults(r, c, "ui_stall_ms=%d\\nui_stall_every_ms=1500\\n" % UI_STALL_MS)
    log, take = take_on_main(r, c)
    log.since()
    sound = s.record(6.0)
    stalls = [l for l in log.since() if "FAULT ui stall" in l]
    found = decode(sound)
    c.measure("stalls", len(stalls))
    c.expect(len(stalls) >= 3, "the UI stalled %d times in 6 s, not every 1.5 s" % len(stalls))
    gaps, worst = spacing(found)
    loop = [k.left for k in found]
    c.measure("indices", loop)
    c.measure("gaps", gaps)
    c.measure("beat_error_frames_max", round(worst, 1))
    c.expect(len(found) >= 10 and is_bar_loop(loop) and sorted(set(loop)) == take,
             "the take on MAIN changes while the UI stalls: %s" % loop)
    c.expect(worst < BEAT_LIMIT, "the take jumps by %.1f ms while the UI stalls" % ms(worst))


def check_first_beat_loop(r, c):
    """A deck in a loop from its track's first beat plays, though its play flag is cleared, as a CDJ-2000NXS2's was seen to be."""
    s, log = r.session, Log(r)
    r.bench.post("api/settings/first_loop_unflagged/1")
    try:
        for path in ("play/1", "seek/0", "loop/4"):
            r.bench.post("api/deck/1/%s" % path)
        c.expect(log.wait("LINK player 1 play state 4, playing 1, looping 1", 4, s.pump),
                 "a loop from the first beat is not taken as playing: %s" % log.recent())
    finally:
        r.bench.post("api/deck/1/loop/0")
        r.bench.post("api/settings/first_loop_unflagged/0")


def check_standby(r, c):
    """POWER saves the settings and hands the unit to the boot menu for standby. Last: the app is gone after it."""
    p, s, log = Panel(r), r.session, Log(r)
    p.shift(LIVE_SAMPLING)
    c.expect(log.wait("MONITOR on", 3, s.pump), "SHIFT + SAMPLING does not turn the monitor on")
    p.press(USB_STOP)
    s.pump(0.5)
    p.press(USB_STOP)  # the second press that an unsaved session asks for
    s.pump(7)
    s.shot(os.path.join(OUT, "usb_stop.png"))
    said = [l for l in r.log_text().splitlines() if "USB STOP" in l]
    c.measure("usb_stop", said)
    c.expect(any("the log stays in RAM" in l for l in said), "the boot menu does not move its log for USB STOP")
    if any("the stick can come out" in l for l in said):
        c.expect(lamp_level(s.lamps, USB_LAMP) == 0, "the USB light stays on once the stick is released")
    else:  # the emulator may not let the program remount the stick's folder
        c.expect(any("Operation not permitted" in l for l in said), "USB STOP ends otherwise: %s" % said)
        c.expect(lamp_level(s.lamps, USB_LAMP) > 0, "the USB light is dark with the stick in use")
        c.unavailable.append("the stick's remount for USB STOP")
    p.hold(POWER, True)
    s.pump(0.2)
    p.hold(POWER, False)
    c.expect(log.wait("POWER key: standby", 3, s.pump), "POWER does not ask for standby")
    c.expect(log.wait("standby: everything written", 5, s.pump), "the app does not hand standby to the boot menu: %s"
             % log.recent())
    conf = r.sh_data("cat rephrase/config/layout.conf 2>/dev/null || true")
    c.measure("conf", conf.split())
    c.expect("input_monitor=1" in conf.split(), "the monitor is not saved before standby")
    end, runner = time.monotonic() + 10, []
    while time.monotonic() < end:
        runner = [l.strip() for l in r.log_text().splitlines() if "runner: standby" in l]
        if any("refused" in l or "unmounted" in l for l in runner):
            break
        s.pump(0.3)
    c.measure("runner", runner)
    c.measure("stage", r._state())
    # The emulator binds the stick's folder into the unit: once the app's storage is released, the boot menu sees
    # the disk mounted elsewhere too and keeps the power on. The power-off is the unit's to show, and the unmount too
    # when that refusal comes. Any other end fails.
    if any("the stick is unmounted" in l for l in runner):
        c.unavailable.append("the power-off")
    elif any(STICK_ELSEWHERE in l for l in runner):
        c.unavailable.append("the stick's unmount and the power-off: %s" % STICK_ELSEWHERE)
    else:
        c.expect(False, "the boot menu ends the standby otherwise: %s" % runner)


CHECKS = [("reset", check_reset), ("first_take", check_first_take), ("retro", check_retro), ("bars", check_bars),
          ("stop_play", check_stop_play), ("rerecord", check_rerecord), ("undo", check_undo), ("gesture", check_gesture), ("snapshot", check_snapshot), ("rearm", check_rearm), ("copy", check_copy), ("loop", check_loop), ("session", check_session), ("arranger", check_arranger), ("arranger_wav", check_arranger_wav), ("sources", check_sources), ("tempo", check_tempo), ("slice", check_slice), ("groove", check_groove), ("vary", check_vary), ("waves", check_waves), ("direct", check_direct), ("library", check_library), ("stems", check_stems), ("stems_ahead", check_stems_ahead), ("stem_swap", check_stem_swap), ("effects", check_effects),
          ("grid_loss", check_grid_loss), ("own_clock", check_own_clock), ("no_decks", check_no_decks), ("clock_in", check_clock_in), ("settings", check_settings), ("midi_sync", check_midi_sync), ("input_vs_master", check_input_vs_master),
          ("drop", check_drop), ("catch", check_catch), ("cue", check_cue), ("half_double", check_half_double),
          ("half_double_fast", check_half_double_fast), ("reconnect", check_reconnect),
          ("slow_write", check_slow_write), ("ui_stall", check_ui_stall),
          ("first_beat_loop", check_first_beat_loop), ("standby", check_standby)]  # standby last: the app does not come back after it


# These find INPUT as Rephrase starts. The others record LINE IN.
AS_STARTED = {"reset", "direct", "library", "input_vs_master", "no_decks", "settings"}


def fresh(r, c, name):
    """Rephrase as a check finds it."""
    r.reset()
    if name not in AS_STARTED:
        line_in(r, c)


def screen(r, c, name):
    """Keeps the screen as the check left it, and fails the check if it stopped drawing. The check after standby has
    no app to draw."""
    s = r.session
    try:
        s.shot(os.path.join(OUT, "%s.png" % name))
        c.measure("screen", "%s.png" % name)
    except Exception as e:  # noqa: BLE001
        if c.ok:
            c.ok, c.error = False, "the screen could not be kept: %r" % e
    if name == "standby":
        return
    s.pump(0)  # what came before the watch does not count
    t = time.time()
    s.pump(LIVE_WATCH)
    c.measure("screen_still_seconds", round(time.time() - max(s.changed, t - LIVE_WATCH), 2))
    if s.changed < t and c.ok:
        c.ok, c.error = False, "the screen did not change for %.1f s with a deck playing" % LIVE_WATCH


def run(r, chosen, report):
    r.prepare()
    report["facts"] = r.facts()
    t = time.monotonic()
    r.start()
    report["boot_seconds"] = round(time.monotonic() - t, 1)
    for name, f in CHECKS:
        if chosen and name not in chosen:
            continue
        c = Check(name)
        t = time.monotonic()
        try:
            if name != "reset":
                fresh(r, c, name)
            try:
                f(r, c)
            except InputSlipped as e:
                print("%-12s again: %s" % (name, e), flush=True)
                c = Check(name)
                c.notes.append("run twice: %s" % e)
                fresh(r, c, name)
                f(r, c)
            c.ok = True
        except Failed as e:
            c.ok, c.error = False, str(e)
        except Exception:
            c.ok, c.error = False, traceback.format_exc(limit=3)
        screen(r, c, name)
        c.seconds = time.monotonic() - t
        report["checks"][name] = c.report()
        print("%-12s %s %5.1f s  %s" % (name, "ok  " if c.ok else "FAIL", c.seconds,
                                        c.error or json.dumps(c.measures)[:150]), flush=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--slot", type=int, default=int(os.environ.get("REPHRASE_SLOT", "40")))
    ap.add_argument("--binary", default=os.path.join(rig.REPO, "out", "rephrase"))
    ap.add_argument("--bootmenu", default=os.environ.get("REPHRASE_BOOTMENU"),
                    help="the boot menu's autoexec.bin, a path on the emulator's side (default: the emulator's stick)")
    ap.add_argument("--only", default="")
    ap.add_argument("--list", action="store_true")
    a = ap.parse_args()
    if a.list:
        for name, f in CHECKS:
            print("%-12s %s" % (name, f.__doc__.split("\n")[0]))
        return 0
    chosen = [x for x in a.only.split(",") if x]
    unknown = set(chosen) - {n for n, _ in CHECKS}
    if unknown:
        sys.exit("no check named %s" % ", ".join(sorted(unknown)))
    r = rig.Rig(a.slot, a.binary, a.bootmenu or rig.default_bootmenu())
    report = {"started": time.strftime("%Y-%m-%d %H:%M:%S"), "checks": {}}
    try:
        os.makedirs(OUT, exist_ok=True)
        why = r.busy()
        if why:
            errors = r.stop()
            sys.exit(why + ("\n" + "\n".join(errors) if errors else ""))
        run(r, chosen, report)
    except Exception:
        report["error"] = traceback.format_exc(limit=5)
        print("the run stopped:\n" + report["error"], flush=True)
    finally:
        owner = r.locked  # a run refused before it held the lock leaves the last run's files alone
        if owner:
            try:
                with open(os.path.join(OUT, "rephrase.log"), "w", encoding="utf-8") as f:
                    f.write(r.log_text())
            except Exception as e:  # noqa: BLE001  (the cleanup runs anyway)
                report["log_error"] = repr(e)
        report["stop_errors"] = r.stop(keep_lock=True)
        try:
            if owner:
                with open(os.path.join(OUT, "report.json"), "w", encoding="utf-8") as f:
                    json.dump(report, f, indent=1)
        finally:
            report["stop_errors"] += r.unlock()
    failed = [n for n, c in report["checks"].items() if not c["ok"]]
    print("%d checks, %d failed. Report: %s" % (len(report["checks"]), len(failed), os.path.join(OUT, "report.json")))
    for key in ("log_error", "stop_errors"):
        if report.get(key):
            print("%s: %s" % (key, report[key]))
    return 1 if failed or report.get("error") or report.get("log_error") or report.get("stop_errors") else 0


if __name__ == "__main__":
    sys.exit(main())
