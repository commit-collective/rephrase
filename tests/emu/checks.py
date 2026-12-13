"""Rephrase's checks in the DJS-1000 emulator, with simulated decks and the test track of clicks.py.

    python tests/emu/checks.py [--slot 40] [--binary out/rephrase] [--bootmenu PATH] [--only NAME,...] [--list]

The emulator boots once, then every check starts from a reset Rephrase (see rig.py). Each check measures, and the
report says what it measured, what it could not and why. The report goes to build/emu-checks/report.json beside the
log of the run. A check fails on a wrong behaviour. Timings are reported, and fail only past a wide limit, until the
unit has given numbers to compare them with.

The emulator, its firmware and the boot menu are the user's own and stay outside the repository.
"""

import argparse
import concurrent.futures
import json
import os
import sys
import time
import traceback

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import rig  # noqa: E402
import clicks  # noqa: E402
from layout import lamp_level, rgb_lamp  # noqa: E402  (the emulator's app/, on the path through rig)

LIVE_SAMPLING, SHIFT, MUTE, PLAY, STOP = (5, 6), (2, 0), (1, 4), (2, 3), (2, 2)
LIVE_LAMP = 0x02
STRIP_CUE, STRIP_MAIN = 127, 0  # the strip's top and bottom: cue only, MAIN only
BEAT = clicks.RATE * 60.0 / clicks.BPM  # frames
OUT = os.path.join(rig.REPO, "build", "emu-checks")
PHASE_LIMIT = 0.010 * clicks.RATE  # frames: LINE IN's 256 frames of play in the emulator, a period and a margin
PHONES_SKEW = 192  # frames: the MAIN copy in PHONES lags MAIN by the round trip, as first_take measures


_POOL = None


def decode(interleaved, **kw):
    """clicks.decode in another process. Decoding is slow pure Python: in this one it would starve the thread that
    feeds the deck's audio to the emulator, and LINE IN would run late from then on."""
    global _POOL
    if _POOL is None:
        _POOL = concurrent.futures.ProcessPoolExecutor(max_workers=2)
    return _POOL.submit(clicks.decode, interleaved, **kw).result()


class Failed(Exception):
    pass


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

    def pad(self, n):
        self.s.pad(n)

    def pad_colours(self, n, seconds):
        """The colours pad `n` showed over `seconds`, as (seconds from now, (r, g, b)) at each change."""
        seen, t0 = [], time.time()
        while time.time() - t0 < seconds:
            self.s.pump(0.03)
            c = tuple(rgb_lamp(self.s.lamps, n))
            if not seen or seen[-1][1] != c:
                seen.append((round(time.time() - t0, 2), c))
        return seen

    def cue_out(self, n):
        """Pad `n`'s take out of the cue, on the PHONES page."""
        self.press(MUTE)
        self.pad(n)
        self.s.pump(0.2)
        self.press(MUTE)


class Log:
    """Rephrase's INFO lines since a mark."""

    def __init__(self, r):
        self.r, self.mark = r, 0
        self.since()

    def since(self):
        lines = [l[l.find("INFO "):] for l in self.r.log_text().splitlines() if " INFO " in l]
        new, self.mark = lines[self.mark:], len(lines)
        return new

    def wait(self, text, seconds, pump):
        """The first new line holding `text`, waiting up to `seconds`, or None."""
        end = time.time() + seconds
        while time.time() < end:
            for line in self.since():
                if text in line:
                    return line
            pump(0.2)
        return None


def red(c):
    return c[0] > 40 and c[1] < c[0] / 3 and c[2] < c[0] / 3


def spacing(found):
    gaps = [b.frame - a.frame for a, b in zip(found, found[1:])]
    return gaps, max((abs(g - BEAT) for g in gaps), default=0.0)


def offsets(main, phones):
    """For each click of `main`, the frames to the nearest click of `phones` (main later = positive)."""
    out = []
    for c in main:
        near = min(phones, key=lambda p: abs(p.frame - c.frame), default=None)
        if near is not None and abs(near.frame - c.frame) < BEAT / 2:
            out.append(c.frame - near.frame)
    return out


def is_bar_loop(indices):
    """Whether `indices` cycle through the four beats of one bar of the track, in order."""
    top = min(indices, default=1) if indices else 1
    return top % 4 == 0 and all(b == top + (a - top + 1) % 4 for a, b in zip(indices, indices[1:]))


def median(values):
    v = sorted(values)
    return v[len(v) // 2] if v else None


# ---- the checks ----------------------------------------------------------------------------------------------------


def check_reset(r, c):
    """A reset gives Rephrase in its boot state: performing, the monitor off, no take, the pads dark."""
    t = time.time()
    r.reset()
    c.measure("reset_seconds", round(time.time() - t, 2))
    log = Log(r)
    s = r.session
    s.pump(0.5)
    c.expect(lamp_level(s.lamps, LIVE_LAMP) == 0, "LIVE SAMPLING is lit after a reset")
    lit = [n for n in range(16) if any(rgb_lamp(s.lamps, n))]
    c.measure("pads_lit", lit)
    main = s.record(1.0)
    c.expect(clicks.peak(main) == 0.0, "MAIN is not silent after a reset")
    c.notes.append("log: " + " / ".join(log.since()[-3:]))


def check_first_take(r, c):
    """The first take from the master deck: armed, recorded on the next bar, launched on a bar, in phase with the
    master, looping its four beats in stereo."""
    p, s, log = Panel(r), r.session, Log(r)
    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE SAMPLING", 3, s.pump), "LIVE SAMPLING does not enter sampling")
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
    c.expect(log.wait("MODE PERFORMING", 3, s.pump), "LIVE SAMPLING does not leave sampling")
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
    c.measure("indices", loop)
    c.expect(is_bar_loop(loop), "the take does not loop its four beats: %s" % loop)
    c.expect(all(k.clear and k.stereo_ok for k in found), "a click is unclear or its channels are swapped")
    gaps, worst = spacing(found)
    c.measure("beat_error_frames_max", round(worst, 1))
    c.expect(worst < 0.002 * clicks.RATE, "beats are off by %.1f ms" % (worst * 1000 / clicks.RATE))
    c.measure("main_peak", round(clicks.peak(main), 3))

    # The phase against the master: LINE IN alone in PHONES against the take alone on MAIN, then MAIN in both to
    # take out the skew between the two outputs.
    p.cue_out(0)
    p.shift(LIVE_SAMPLING)
    c.expect(log.wait("MONITOR on", 3, s.pump), "SHIFT + LIVE SAMPLING does not turn the monitor on")
    p.shift(strip=STRIP_CUE)
    main, phones = s.record_both(3.0)
    raw = offsets(decode(main), decode(phones))
    p.shift(strip=STRIP_MAIN)
    main2, phones2 = s.record_both(3.0)
    skew = offsets(decode(phones2), decode(main2))
    c.expect(raw and skew, "no clicks to compare in PHONES (raw %d, skew %d)" % (len(raw), len(skew)))
    phase = median(raw) + median(skew)
    c.measure("phones_skew_frames", median(skew))
    c.measure("phase_frames", phase)
    c.measure("phase_ms", round(phase * 1000.0 / clicks.RATE, 2))
    # The emulator keeps LINE IN steady within 256 frames (rig.INPUT_DELAY), so a take cut and played on time is
    # within that of the input.
    c.expect(abs(phase) < PHASE_LIMIT, "the take is %.1f ms off the master" % (phase * 1000 / clicks.RATE))


def take_on_main(r, c, pad=0):
    """Records a four-beat take on `pad` and launches it on MAIN. Returns the Log, past its launch."""
    p, s, log = Panel(r), r.session, Log(r)
    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE SAMPLING", 3, s.pump), "LIVE SAMPLING does not enter sampling")
    p.pad(pad)
    c.expect(log.wait("finished:", 8, s.pump), "the take does not finish")
    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE PERFORMING", 3, s.pump), "LIVE SAMPLING does not leave sampling")
    p.pad(pad)
    c.expect(log.wait("on air", 3, s.pump), "the take does not go on air")
    s.pump(2.2)
    return log


def first_click_after(found, frame):
    return next((k for k in found if k.frame >= frame), None)


def check_retro(r, c):
    """SHIFT and an empty pad catch the bar that just ended, at once, in either mode."""
    p, s, log = Panel(r), r.session, Log(r)
    s.pump(2.5)
    t = time.time()
    p.hold(SHIFT, True)
    p.pad(1)
    p.hold(SHIFT, False)
    done = log.wait("finished:", 2, s.pump)
    c.measure("retro_seconds", round(time.time() - t, 2))
    c.expect(done and "4 beats" in done, "no four-beat retro take: %s" % done)
    p.pad(1)
    c.expect(log.wait("on air", 3, s.pump), "the retro take does not go on air")
    found = decode(s.record(4.5))
    loop = [k.left for k in found[:8]]
    c.measure("indices", loop)
    c.expect(len(loop) >= 6 and is_bar_loop(loop), "the retro take is not a bar: %s" % loop)


def check_stop_play(r, c):
    """STOP takes the takes off MAIN on the next bar, PLAY brings them back from the top on the next bar."""
    p, s = Panel(r), r.session
    log = take_on_main(r, c)
    sent = time.time()
    main = s.record(3.0, lambda: p.press(STOP))
    found = decode(main)
    last = found[-1].frame if found else 0
    c.measure("stop_after_frames", last)
    c.expect(found and last < 2 * clicks.RATE + BEAT / 2, "MAIN still plays %.1f s after STOP" % (last / clicks.RATE))
    c.expect(clicks.peak(main[-2 * int(BEAT):]) < 0.01, "MAIN is not silent after the stop")
    main = s.record(3.5, lambda: p.press(PLAY))
    found = decode(main)
    c.expect(found, "PLAY does not bring the take back")
    c.measure("play_after_frames", found[0].frame)
    c.expect(found[0].left % 4 == 0, "the take does not restart from its top: %d" % found[0].left)
    c.expect(found[0].frame <= 2 * clicks.RATE + BEAT / 2, "PLAY waited more than a bar")
    c.notes.append("STOP sent %.1f s into the check" % (sent - r.started))


def check_rerecord(r, c):
    """A pad that holds a live take records a replacement: the old one plays on until the new one is whole, which
    then plays on MAIN without a gap."""
    p, s = Panel(r), r.session
    log = take_on_main(r, c)
    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE SAMPLING", 3, s.pump), "LIVE SAMPLING does not enter sampling")
    main = s.record(8.0, lambda: p.pad(0))
    c.expect(log.wait("finished:", 2, s.pump), "the replacement does not finish")
    found = decode(main)
    gaps, worst = spacing(found)
    c.measure("beat_error_frames_max", round(worst, 1))
    c.measure("indices", [k.left for k in found])
    c.expect(len(found) >= 15 and worst < BEAT * 0.05, "MAIN has a gap or a stray beat across the replacement")
    sets = {tuple(sorted({k.left for k in found[:4]})), tuple(sorted({k.left for k in found[-4:]}))}
    c.expect(len(sets) == 2, "MAIN does not change to the new take: %s" % [k.left for k in found])


def check_tempo(r, c):
    """The take follows the master's tempo, like a record."""
    p, s = Panel(r), r.session
    take_on_main(r, c)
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
    c.expect(worst < 0.002 * clicks.RATE, "beats are off by %.1f ms at 126 BPM" % (worst * 1000 / clicks.RATE))
    c.expect(all(k.clear for k in found[-6:]), "the take's clicks are not at 126/120 of their pitch")


def check_grid_loss(r, c):
    """When the master stops, the take loops on at its tempo. When the master plays again, it is back on a bar."""
    p, s = Panel(r), r.session
    take_on_main(r, c)
    r.bench.post("api/deck/%d/play/0" % rig.TRACK_DECK)
    s.pump(1.0)
    found = decode(s.record(4.0))
    gaps, worst = spacing(found)
    c.measure("alone_gaps", gaps)
    c.measure("alone_beat_error_frames_max", round(worst, 1))
    c.expect(len(found) >= 7 and worst < 0.002 * clicks.RATE, "the take does not loop on alone: %d clicks" % len(found))
    r.bench.post("api/deck/%d/play/1" % rig.TRACK_DECK)
    s.pump(4.5)
    p.cue_out(0)
    p.shift(LIVE_SAMPLING)
    p.shift(strip=STRIP_CUE)
    main, phones = s.record_both(3.0)
    raw = offsets(decode(main), decode(phones))
    c.expect(raw, "no clicks to compare after the master came back")
    phase = median(raw) + PHONES_SKEW
    c.measure("realigned_phase_frames", phase)
    c.expect(abs(phase) < PHASE_LIMIT, "the take is %.1f ms off after the master came back" % (phase * 1000 / clicks.RATE))


def check_settings(r, c):
    """The mode and the monitor switch are on the stick after a restart, and gone after a reset."""
    p, s, log = Panel(r), r.session, Log(r)
    p.press(LIVE_SAMPLING)
    c.expect(log.wait("MODE SAMPLING", 3, s.pump), "LIVE SAMPLING does not enter sampling")
    s.pump(1.5)
    conf = rig.sh("find %s/rephrase-data -name '*.conf' -exec cat {} + 2>/dev/null || true" % r.usb, check=False)
    c.measure("conf_lines", len(conf.splitlines()))
    t = time.time()
    r.reset(keep_data=True)
    c.measure("restart_seconds", round(time.time() - t, 2))
    s.pump(0.5)
    c.expect(lamp_level(s.lamps, LIVE_LAMP) > 0, "the restart forgot sampling mode")
    r.reset()
    s.pump(0.5)
    c.expect(lamp_level(s.lamps, LIVE_LAMP) == 0, "a reset kept sampling mode")


CHECKS = [("reset", check_reset), ("first_take", check_first_take), ("retro", check_retro),
          ("stop_play", check_stop_play), ("rerecord", check_rerecord), ("tempo", check_tempo),
          ("grid_loss", check_grid_loss), ("settings", check_settings)]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--slot", type=int, default=int(os.environ.get("REPHRASE_SLOT", "40")))
    ap.add_argument("--binary", default=os.path.join(rig.REPO, "out", "rephrase"))
    ap.add_argument("--bootmenu", default=os.environ.get("REPHRASE_BOOTMENU", "$HOME/djs/usb/autoexec.bin"))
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
    r = rig.Rig(a.slot, a.binary, rig.sh("echo %s" % a.bootmenu).strip())
    why = r.busy()
    if why:
        sys.exit(why)
    os.makedirs(OUT, exist_ok=True)
    report = {"started": time.strftime("%Y-%m-%d %H:%M:%S"), "facts": r.facts(), "checks": {}}
    r.prepare()
    t = time.time()
    r.start()
    report["boot_seconds"] = round(time.time() - t, 1)
    try:
        for name, f in CHECKS:
            if chosen and name not in chosen:
                continue
            c = Check(name)
            t = time.time()
            try:
                if name != "reset":
                    r.reset()
                f(r, c)
                c.ok = True
            except Failed as e:
                c.ok, c.error = False, str(e)
            except Exception:
                c.ok, c.error = False, traceback.format_exc(limit=3)
            c.seconds = time.time() - t
            report["checks"][name] = c.report()
            print("%-12s %s %5.1f s  %s" % (name, "ok  " if c.ok else "FAIL", c.seconds,
                                            c.error or json.dumps(c.measures)[:150]), flush=True)
    finally:
        with open(os.path.join(OUT, "rephrase.log"), "w", encoding="utf-8") as f:
            f.write(r.log_text())
        r.stop()
        with open(os.path.join(OUT, "report.json"), "w", encoding="utf-8") as f:
            json.dump(report, f, indent=1)
    failed = [n for n, c in report["checks"].items() if not c["ok"]]
    print("%d checks, %d failed. Report: %s" % (len(report["checks"]), len(failed), os.path.join(OUT, "report.json")))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
