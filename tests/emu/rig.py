"""Rephrase in the DJS-1000 emulator, with simulated decks, for the checks in checks.py.

The emulator boots once. Between checks, reset() asks the boot menu to stop Rephrase, empties its data folder and
starts it again: a fresh process in its default boot state, in about two seconds instead of a ten-second boot.

The emulator's repository is $REPHRASE_EMU, else ../djs1000-emulator. Deckbench's is $DECKBENCH, else ../deckbench.
On Windows the emulator and the decks run in WSL and this script on Windows, as the emulator's own tools do.
"""

import hashlib
import os
import shlex
import subprocess
import sys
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

APP_ID = "rephrase@stick"
READY = "INFO app: FRAME 1 ok"
PHONES_LEVEL_WORD, PHONES_LEVEL_FULL = 0x5C, 1023  # the front panel's PHONES LEVEL knob, turned all the way up
TRACK_DECK = 2  # the deck that plays the test track and is heard on LINE IN
INPUT_DELAY = 1024  # frames: the emulator keeps LINE IN this far behind the deck, give or take 256


def sh(script, check=True, timeout=120):
    """Runs a POSIX shell script where the emulator lives (WSL on Windows). Returns its output."""
    command = (["wsl.exe", "-e", "sh", "-c", script] if WINDOWS else ["sh", "-c", script])
    done = subprocess.run(command, capture_output=True, text=True, timeout=timeout)
    if check and done.returncode:
        raise RuntimeError("shell step failed (%d): %s\n%s" % (done.returncode, script, done.stdout + done.stderr))
    return done.stdout


def linux_path(path):
    """A host path as the emulator's side sees it."""
    if not WINDOWS:
        return os.path.abspath(path)
    return sh("wslpath -a %s" % shlex.quote(os.path.abspath(path).replace("\\", "/"))).strip()


def sha256(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


class Rig:
    """The emulator in `slot`, booting a stick of its own that holds the boot menu (`bootmenu`, its autoexec.bin) and
    `binary`, the Rephrase build under test."""

    def __init__(self, slot, binary, bootmenu):
        self.slot = str(slot)
        self.port = 7310 + int(slot)
        self.audio_port = 20000 + 2 * int(slot)
        self.binary = binary
        self.bootmenu = bootmenu
        self.home = "$HOME/.cache/rephrase-checks/s%s" % self.slot
        self.usb = sh("echo %s/usb" % self.home).strip()
        self.stage = sh("echo $HOME/djs-s%s/root/tmp/bootmenu" % self.slot).strip()
        self.log = self.usb + "/bootmenu.log"
        self.bench = None
        self.session = None
        self.feed = None
        self.started = None

    # ---- the facts a report needs ----------------------------------------

    def facts(self):
        return {
            "slot": self.slot,
            "binary": self.binary,
            "binary_sha256": sha256(self.binary),
            "bootmenu_sha256": sh("sha256sum %s | cut -d' ' -f1" % shlex.quote(self.bootmenu)).strip(),
            "emulator_commit": git_head(EMU),
            "deckbench_commit": git_head(BENCH),
            "rephrase_commit": git_head(REPO),
        }

    # ---- life --------------------------------------------------------------

    def busy(self):
        """What else uses the shared network or this slot: a reason not to start, or ''."""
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
            "set -e; U=%(usb)s; rm -rf %(home)s; mkdir -p $U/apps/rephrase $U/rephrase-data\n"
            "cp %(menu)s $U/autoexec.bin\n"
            "printf 'default=rephrase\\ntimeout=1\\nssh=0\\n' > $U/bootmenu.conf\n"
            "cp %(bin)s $U/apps/rephrase/rephrase\n"
            % {"usb": self.usb, "home": self.home, "menu": shlex.quote(self.bootmenu),
               "bin": shlex.quote(linux_path(self.binary))}
        )
        track = os.path.join(REPO, "build", "emu-checks", "track-%d-%d.wav" % (clicks.BEATS, clicks.STEPS))
        os.makedirs(os.path.dirname(track), exist_ok=True)
        if not os.path.exists(track):
            clicks.make_track(track)
        self.track = linux_path(track)

    def start(self):
        self.bench = Bench(
            numbers=[1, TRACK_DECK, 3], on=True, shift=0, wsl=True if WINDOWS else None,
            args=["--audio-port", str(self.audio_port), "--audio-decks", str(TRACK_DECK),
                  "--track", "%d=%s@%g" % (TRACK_DECK, self.track, clicks.BPM)],
        )
        self.bench.start()
        self._start_py("--no-deck", "--no-bench")
        self.session = Session(port=self.port, connect=60)
        self.feed = StreamRecorder(self.session.link.send_input, "127.0.0.1", self.audio_port)
        self.wait_app(0, timeout=90)
        self.decks_home()

    def stop(self):
        if self.feed:
            self.feed.closed = True
        if self.session:
            self.session.close()
        self._start_py("stop", check=False)
        if self.bench:
            self.bench.stop()

    def _start_py(self, *args, check=True):
        env = dict(os.environ, DJS_SLOT=self.slot, DJS_PORT=str(self.port), DJS_USB=self.usb,
                   DJS_INPUT_DELAY=str(INPUT_DELAY))
        if WINDOWS:
            names = ("DJS_USB", "DJS_SLOT", "DJS_INPUT_DELAY")
            env["WSLENV"] = ":".join(x for x in (env.get("WSLENV", ""),) + names if x)
        done = subprocess.run([sys.executable, os.path.join(EMU, "start.py")] + list(args), cwd=EMU, env=env,
                              capture_output=True, text=True, timeout=300)
        if check and done.returncode:
            raise RuntimeError("start.py %s failed:\n%s" % (" ".join(args), done.stdout + done.stderr))
        return done.stdout + done.stderr

    # ---- the app -----------------------------------------------------------

    def log_text(self):
        return sh("cat %s 2>/dev/null || true" % self.log, check=False)

    def starts(self):
        return self.log_text().count(READY)

    def wait_app(self, before, timeout=30):
        """Waits for Rephrase's start number `before` + 1 to draw its first frame."""
        end = time.time() + timeout
        while time.time() < end:
            # The session takes commands once its link is back on the new app, which has drawn for it. The old
            # app's end (down) came before the new one's start, so drawn is the new app's.
            link = self.session.link
            if self.starts() > before and link.connected and self.session.drawn:
                self.started = time.time()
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
            "S=%(stage)s; echo %(what)s > $S/request\n"
            "p=$(cat $S/child.pid 2>/dev/null); [ -n \"$p\" ] || exit 0\n"
            "for h in $(pgrep -f rephrase.bin); do\n"
            "  tr '\\0' '\\n' < /proc/$h/environ 2>/dev/null | grep -qx DJSDEV_TAG=s%(slot)s && kill -TERM $h\n"
            "done; true"
            % {"stage": self.stage, "what": shlex.quote(what), "slot": self.slot}
        )

    def _state(self):
        return sh("cat %s/state 2>/dev/null; test -e %s/request && echo pending || true" % (self.stage, self.stage),
                  check=False).split()

    def reset(self, keep_data=False):
        """Rephrase in its default boot state: stopped, its data folder emptied, started again. With keep_data, a
        restart that keeps its settings, as a power cycle does."""
        before = self.starts()
        self._request("stop")
        end = time.time() + 15
        while time.time() < end and self._state() != ["idle"]:
            time.sleep(0.1)
        if self._state() != ["idle"]:
            raise RuntimeError("the boot menu did not stop Rephrase: %s" % self._state())
        if not keep_data:
            sh("rm -rf %s/rephrase-data/*" % self.usb)
        self._request("run " + APP_ID)
        self.wait_app(before)
        self.decks_home()

    def decks_home(self):
        """The decks as every check starts: the track deck master and playing from its first beat at the track's
        tempo, the others stopped."""
        for n in (1, 3):
            self.bench.post("api/deck/%d/play/0" % n)
        for path in ("tempo/%g" % clicks.BPM, "master/1", "seek/0", "play/1"):
            self.bench.post("api/deck/%d/%s" % (TRACK_DECK, path))


def git_head(path):
    try:
        out = subprocess.run(["git", "-C", path, "rev-parse", "--short", "HEAD"], capture_output=True, text=True)
        dirty = subprocess.run(["git", "-C", path, "status", "--porcelain", "--untracked-files=no"],
                               capture_output=True, text=True).stdout.strip()
        return out.stdout.strip() + ("+changes" if dirty else "")
    except OSError:
        return "unknown"
