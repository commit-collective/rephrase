"""Rephrase in the DJS-1000 emulator, with simulated decks, for the checks in checks.py.

The emulator boots once. Between checks, reset() asks the boot menu to stop Rephrase, empties its data folder and
starts it again: a fresh process in its default boot state, in about five seconds instead of a boot.

The emulator's repository is $REPHRASE_EMU, else ../djs1000-emulator. Deckbench's is $DECKBENCH, else ../deckbench.
On Windows the emulator and the decks run in WSL and this script on Windows, as the emulator's own tools do.
"""

import contextlib
import hashlib
import os
import shlex
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
WORKSPACE = os.path.dirname(REPO)
EMU = os.environ.get("REPHRASE_EMU") or os.path.join(WORKSPACE, "djs1000-emulator")
BENCH = os.environ.get("DECKBENCH") or os.path.join(WORKSPACE, "deckbench")
WINDOWS = sys.platform == "win32"

sys.path[:0] = [os.path.join(EMU, "tools"), os.path.join(EMU, "app"), BENCH]
from session import Session  # noqa: E402
from audio import StreamRecorder  # noqa: E402
from deckbench.testing import Bench  # noqa: E402

import clicks  # noqa: E402

UNIT = "djs1000"
APP_ID = "rephrase@stick"
READY = "INFO app: FRAME 1 ok"
PHONES_LEVEL_WORD, PHONES_LEVEL_FULL = 0x5C, 1023  # the front panel's PHONES LEVEL knob, turned all the way up
TRACK_DECK = 2  # the deck that plays the test track and is heard on LINE IN
INPUT_DELAY = 1024  # frames: the emulator keeps LINE IN this far behind the deck, give or take 128
SLOW_ANSWER = 0.15  # seconds: half a bench round trip past this cannot place a press in the bar
RECORD_LEAD = 0.05  # seconds: the session's record() runs its action this long after it is called
REUSED = "Using the emulator that is already running."
# The WSL distribution the emulator runs in, as start.py chooses it: the rig, the bench and the launcher all use it.
DISTRO = os.environ.get("DJS_WSL_DISTRO") or None
WSL = ["wsl.exe"] + (["-d", DISTRO] if DISTRO else [])


def sh(script, check=True, timeout=120):
    """Runs a POSIX shell script where the emulator lives (WSL on Windows). Returns its output."""
    command = (WSL + ["-e", "bash", "-c", script] if WINDOWS else ["bash", "-c", script])
    done = subprocess.run(command, capture_output=True, text=True, timeout=timeout)
    if check and done.returncode:
        raise RuntimeError("shell step failed (%d): %s\n%s" % (done.returncode, script, done.stdout + done.stderr))
    return done.stdout


def q(path):
    return shlex.quote(path)


def linux_path(path):
    """A host path as the emulator's side sees it."""
    if not WINDOWS:
        return os.path.abspath(path)
    return sh("wslpath -a %s" % q(os.path.abspath(path).replace("\\", "/"))).strip()


def unit_home(tag=""):
    """The emulator's folder for the DJS-1000, or for its slot `tag` (sN), chosen as the emulator chooses it."""
    suffix = "-" + tag if tag else ""
    return sh("export DJSDEV_UNIT=%s; . %s\npreferred_home \"$DEFAULT_HOME%s\" \"$LEGACY_HOME%s\""
              % (UNIT, q(linux_path(os.path.join(EMU, "scripts", "unit.sh"))), suffix, suffix)).strip()


def default_bootmenu():
    """The boot menu on the emulator's own stick."""
    return unit_home() + "/usb/autoexec.bin"


def sha256(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


class Rig:
    """The emulator in `slot`, booting a stick of its own that holds the boot menu (`bootmenu`, its autoexec.bin, a
    path on the emulator's side) and `binary`, the Rephrase build under test."""

    def __init__(self, slot, binary, bootmenu):
        self.slot = str(slot)
        self.port = 7310 + int(slot)
        self.audio_port = 20000 + 2 * int(slot)
        self.binary = binary
        self.bootmenu = bootmenu
        self.cache = sh("echo $HOME/.cache/rephrase-checks").strip()
        self.home = "%s/s%s" % (self.cache, self.slot)
        self.usb = self.home + "/usb"
        self.data = self.usb + "/data"
        self.lock = self.cache + "/lock"
        self.stage = unit_home("s" + self.slot) + "/root/tmp/bootmenu"
        self.log = self.data + "/bootmenu/log.txt"
        self.track = None
        self.bench = None
        self.session = None
        self.forward = None
        self.feed = None
        self.started = None
        self.locked = self.own_bench = self.own_emulator = False

    # ---- the facts a report needs ----------------------------------------

    def facts(self):
        return {
            "slot": self.slot,
            "unit": UNIT,
            "input_delay_frames": INPUT_DELAY,
            "binary": self.binary,
            "binary_sha256": sha256(self.binary),
            "bootmenu_sha256": sh("sha256sum %s | cut -d' ' -f1" % q(self.bootmenu)).strip(),
            "track_sha256": sha256(self.track_file) if self.track else None,
            "emulator_commit": git_head(EMU),
            "deckbench_commit": git_head(BENCH),
            "rephrase_commit": git_head(REPO),
        }

    # ---- life --------------------------------------------------------------

    def take_lock(self):
        """One check run at a time: the decks use the network's ports, which every slot shares."""
        out = sh("mkdir -p %s; mkdir %s 2>/dev/null && echo taken || cat %s/owner 2>/dev/null"
                 % (q(self.cache), q(self.lock), q(self.lock)), check=False).strip()
        if out != "taken":
            return "another check run holds %s (%s). Remove it if none runs." % (self.lock, out or "no owner")
        sh("echo slot %s, %s > %s/owner" % (self.slot, time.strftime("%Y-%m-%d %H:%M:%S"), q(self.lock)))
        self.locked = True
        return ""

    def busy(self):
        """What else uses the shared network or this slot: a reason not to start, or ''."""
        why = self.take_lock()
        if why:
            return why
        out = sh("pgrep -af '[p]ython3 -m deckbench' || true", check=False)
        if out.strip():
            return "a deck bench is already running (the network is shared):\n" + out.strip()
        status = self._start_py("status", check=False)
        if "not running" not in status:
            return "slot %s is in use: %s" % (self.slot, status.strip())
        return ""

    def prepare(self):
        """A fresh stick: the boot menu, Rephrase, a 1 s countdown and no data. The test track beside it."""
        sh(
            "set -e; U=%(usb)s; rm -rf %(home)s; mkdir -p \"$U/apps/rephrase\" %(data)s\n"
            "cp %(menu)s \"$U/autoexec.bin\"\n"
            "printf 'default=rephrase\\ntimeout=1\\n' > \"$U/bootmenu.conf\"\n"
            "cp %(bin)s \"$U/apps/rephrase/rephrase\"\n"
            % {"usb": q(self.usb), "home": q(self.home), "data": q(self.data), "menu": q(self.bootmenu),
               "bin": q(linux_path(self.binary))}
        )
        # The file is named after the generator: a change to it makes a new track.
        with open(clicks.__file__, "rb") as f:
            name = "track-%s.wav" % hashlib.sha256(f.read()).hexdigest()[:12]
        self.track_file = os.path.join(REPO, "build", "emu-checks", name)
        os.makedirs(os.path.dirname(self.track_file), exist_ok=True)
        if not os.path.exists(self.track_file):
            clicks.make_track(self.track_file + ".part")
            os.replace(self.track_file + ".part", self.track_file)
        self.track = linux_path(self.track_file)

    def start(self):
        self.bench = Bench(
            numbers=[1, TRACK_DECK, 3], on=True, shift=0, wsl=(DISTRO or True) if WINDOWS else None,
            args=["--audio-port", str(self.audio_port), "--audio-decks", str(TRACK_DECK),
                  "--track", "%d=%s@%g" % (TRACK_DECK, self.track, clicks.BPM)],
        )
        self.bench.start()
        self.own_bench = True
        out = self._start_py("--no-deck", "--no-bench")
        if REUSED in out:
            raise RuntimeError("slot %s was taken by another session while this one started" % self.slot)
        self.own_emulator = True
        host, port = self._panel_address()
        self.session = Session(host=host, port=port, connect=60)
        self.feed = StreamRecorder(self.session.link.send_input, "127.0.0.1", self.audio_port)
        self.wait_app(0, timeout=90)
        self.decks_home()

    def _panel_address(self):
        """Where the session reaches the emulator's panel: on Windows through forward.py, not through its relay."""
        if not WINDOWS:
            return "127.0.0.1", self.port
        run = ["-e", "python3", linux_path(os.path.join(HERE, "forward.py")), str(self.port)]
        self.forward = subprocess.Popen(WSL + run, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        host, port = self.forward.stdout.readline().split()
        return host, int(port)

    def _end_forward(self):
        self.forward.stdin.close()
        self.forward.wait(10)

    def stop(self, keep_lock=False):
        """Stops what this run started, and only that, each step whatever the others do. With `keep_lock` the lock
        stays held until unlock()."""
        steps = []
        if self.feed:
            steps.append(lambda: setattr(self.feed, "closed", True))
        if self.session:
            steps.append(self.session.close)
        if self.forward:
            steps.append(self._end_forward)
        if self.own_emulator:
            steps.append(lambda: self._start_py("stop"))
        if self.own_bench:
            steps.append(self.bench.stop)
        if self.locked and not keep_lock:
            steps.append(self.unlock)
        errors = []
        for step in steps:
            try:
                out = step()
                errors += out if isinstance(out, list) else []
            except Exception as e:  # noqa: BLE001  (the next step runs anyway)
                errors.append(repr(e))
        self.own_emulator = self.own_bench = False
        return errors

    def unlock(self):
        """Releases the run's lock, if it holds it. The errors, as a list."""
        if not self.locked:
            return []
        self.locked = False
        try:
            sh("rm -rf %s" % q(self.lock))
        except Exception as e:  # noqa: BLE001  (reported, not raised)
            return [repr(e)]
        return []

    def _start_py(self, *args, check=True):
        env = dict(os.environ, DJS_SLOT=self.slot, DJS_PORT=str(self.port), DJS_USB=self.usb,
                   DJS_INPUT_DELAY=str(INPUT_DELAY), DJSDEV_UNIT=UNIT)
        env.pop("DJS_HOME", None)
        if WINDOWS:
            names = ("DJS_USB", "DJS_SLOT", "DJS_INPUT_DELAY", "DJSDEV_UNIT")
            env["WSLENV"] = ":".join(x for x in (env.get("WSLENV", ""),) + names if x)
        distro = ["--distro", DISTRO] if DISTRO else []
        done = subprocess.run([sys.executable, os.path.join(EMU, "start.py"), "--unit", UNIT] + distro + list(args),
                              cwd=EMU, env=env, capture_output=True, text=True, timeout=300)
        if check and done.returncode:
            raise RuntimeError("start.py %s failed:\n%s" % (" ".join(args), done.stdout + done.stderr))
        return done.stdout + done.stderr

    # ---- the app -----------------------------------------------------------

    def log_text(self):
        """The boot menu's log: what it has copied to the stick, then the end that is still in RAM only. Read again
        when a copy came in between."""
        return sh(
            "L=%s; R=%s/run.log\n"
            "at() { cat \"$R.off\" 2>/dev/null; stat -c %%s \"$L\" 2>/dev/null; }\n"
            "for i in 1 2 3; do\n"
            "  was=$(at); o=$(cat \"$R.off\" 2>/dev/null)\n"
            "  text=$(cat \"$L\" 2>/dev/null; tail -c +$((${o:-0} + 1)) \"$R\" 2>/dev/null)\n"
            "  [ \"$was\" != \"$(at)\" ] || break\n"
            "done; printf '%%s\\n' \"$text\"" % (q(self.log), q(self.stage)), check=False)

    def sh_data(self, script):
        """Runs `script` in Rephrase's data folder on the stick. Its output."""
        return sh("cd %s && %s" % (q(self.data), script))

    @contextlib.contextmanager
    def stems_service(self):
        """The stand-in for the stems' computer, running where the emulator does. Gives the settings to reach it, and
        fills `stems_asked` with what it is asked for, a word each (see stems_stub.py)."""
        port, token = 24790 + int(self.slot), "check"
        run = ["python3", linux_path(os.path.join(HERE, "stems_stub.py")), str(port), token]
        stub = subprocess.Popen((WSL + ["-e"] if WINDOWS else []) + run, stdin=subprocess.PIPE,
                                stdout=subprocess.PIPE, text=True)
        try:
            if stub.stdout.readline().strip() != "ready":
                raise RuntimeError("the stand-in for the stems' computer did not start")
            self.stems_asked = []
            threading.Thread(target=lambda: self.stems_asked.extend(x.strip() for x in stub.stdout),
                             daemon=True).start()
            yield "stems_host=127.0.0.1:%d\\nstems_token=%s\\n" % (port, token)
        finally:
            stub.stdin.close()
            stub.wait(10)

    def starts(self):
        return self.log_text().count(READY)

    def wait_app(self, before, timeout=30):
        """Waits for Rephrase's start number `before` + 1 to draw its first frame."""
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            # The session takes commands once its link is back on the new app, which has drawn for it. The old
            # app's end (down) came before the new one's start, so drawn is the new app's.
            link = self.session.link
            if self.starts() > before and link.connected and self.session.drawn:
                self.started = time.monotonic()
                self._phones_up()
                return
            self.session.pump(0.1)
        raise RuntimeError("Rephrase did not start:\n" + self.log_text()[-3000:])

    def _phones_up(self):
        """Turns PHONES LEVEL all the way up. Without the virtual deck it reads 0, and the app takes the knob only
        when it moves, so it moves through another value first."""
        for value in (PHONES_LEVEL_FULL - 1, PHONES_LEVEL_FULL):
            self.session.send("word 0x%x %d" % (PHONES_LEVEL_WORD, value))
            self.session.pump(0.1)

    def _request(self, what):
        """Asks the boot menu's runner for `what` (stop, run ID) and stops the running app, as its ctl does."""
        sh(
            "S=%(stage)s; echo %(what)s > \"$S/request\"\n"
            "p=$(cat \"$S/child.pid\" 2>/dev/null); [ -n \"$p\" ] || exit 0\n"
            "for h in $(pgrep -f rephrase.bin); do\n"
            "  tr '\\0' '\\n' < /proc/$h/environ 2>/dev/null | grep -qx DJSDEV_TAG=s%(slot)s && kill -TERM $h\n"
            "done; true"
            % {"stage": q(self.stage), "what": q(what), "slot": self.slot}
        )

    def _state(self):
        return sh("S=%s; cat \"$S/state\" 2>/dev/null; test -e \"$S/request\" && echo pending || true"
                  % q(self.stage), check=False).split()

    def reset(self, keep_data=False):
        """Rephrase in its default boot state: stopped, its data folder emptied, started again. With keep_data, a
        restart that keeps its settings, as a power cycle does."""
        before = self.starts()
        self._request("stop")
        end = time.monotonic() + 15
        while time.monotonic() < end and self._state() != ["idle"]:
            time.sleep(0.1)
        if self._state() != ["idle"]:
            raise RuntimeError("the boot menu did not stop Rephrase: %s" % self._state())
        if not keep_data:
            mine = self.data + "/rephrase"  # the boot menu's own files are beside it
            if not mine.endswith("/rephrase-checks/s%s/usb/data/rephrase" % self.slot):
                raise RuntimeError("refusing to empty %s" % mine)
            sh("rm -rf %s && mkdir %s" % (q(mine), q(mine)))
        self._request("run " + APP_ID)
        self.wait_app(before)
        self.decks_home()

    def decks_home(self):
        """The decks as every check starts: the track deck master and playing from its first beat at the track's
        tempo, the others stopped. Every cable plugged in."""
        for n in (1, TRACK_DECK, 3):
            self.bench.post("api/deck/%d/plug" % n)
        for n in (1, 3):
            self.bench.post("api/deck/%d/play/0" % n)
        for path in ("tempo/%g" % clicks.BPM, "master/1", "seek/0", "play/1"):
            self.bench.post("api/deck/%d/%s" % (TRACK_DECK, path))

    # ---- the deck's clock --------------------------------------------------

    def deck_beats(self):
        """Where the track deck is: (host monotonic time, beats from the track's first beat then, BPM, the
        uncertainty in seconds). The bench runs on another clock, so its answer is placed halfway through the
        request."""
        for _ in range(5):
            t0 = time.monotonic()
            state = self.bench.state()
            t1 = time.monotonic()
            phase = state["decks"][str(TRACK_DECK)]["phase"]
            if not phase:
                raise RuntimeError("the track deck is not playing")
            at, pos, bpm = phase
            if (t1 - t0) / 2 < SLOW_ANSWER:
                return (t0 + t1) / 2, pos + (state["now"] - at) * bpm / 60.0, bpm, (t1 - t0) / 2
        raise RuntimeError("the bench answers too slowly to place a press in the bar: %.2f s" % ((t1 - t0) / 2))

    def at_beat(self, where, pump, margin=1.0, lead=0.0):
        """Waits until the track deck is `where` beats into a bar (0 to 4), at least `margin` beats from now, less
        `lead` seconds for a step that acts that much later. Returns the deck's position then, in beats from the
        track's first beat, and how sure that is, in beats."""
        now, beats, bpm, unsure = self.deck_beats()
        target = (beats + margin) // 4 * 4 + where
        while target < beats + margin:
            target += 4
        when = now + (target - beats) * 60.0 / bpm - lead
        while time.monotonic() < when - 0.02:
            pump(min(0.02, when - time.monotonic()))
        while time.monotonic() < when:
            pass
        return target, unsure * bpm / 60.0


def git_head(path):
    try:
        out = subprocess.run(["git", "-C", path, "rev-parse", "--short", "HEAD"], capture_output=True, text=True)
        dirty = subprocess.run(["git", "-C", path, "status", "--porcelain", "--untracked-files=no"],
                               capture_output=True, text=True).stdout.strip()
        return out.stdout.strip() + ("+changes" if dirty else "")
    except OSError:
        return "unknown"
