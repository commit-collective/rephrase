# Rephrase

A live-remixing instrument for DJs, on the Pioneer DJ DJS-1000. Catch a phrase from the set, work it out in the
headphones, then bring it back or play a variation on the pads. It runs from a USB stick, started by the
[SP-16 bootloader](https://github.com/PimpMySP16/sp16-bootloader), and writes nothing to the unit.

Read the **[Rephrase manual](docs/manual.md)** for a first session, the controls, three performance ideas,
settings, MIDI and troubleshooting.

Rephrase follows player tempo, beats, loops and master changes over Pro DJ Link. Choose the input deck with
knob 1 in SAMPLING, or tap a deck tile. MASTER follows the tempo master.
Rephrase announces itself as device 7 or above. Its only Pro DJ Link broadcasts are keep-alives.

Rephrase sets up the LINK port itself, whether the unit's own software ran before it or not. With the cable in, it
keeps a 169.254 address the unit already has. Otherwise it asks DHCP for one and, if no server answers within a few
seconds, takes a link-local address made from the unit's MAC. It sets up again when the cable is pulled and put back.
The top right of the screen says **NO CABLE**, **ADDRESS...** while it sets up, then the address. `link_setup=0` in
`rephrase.conf` leaves the network as it finds it.

Connect the LINK port to your Pro DJ Link network. Takes are read from the track on the player's stick, so the decks need no
other cable. LINE IN records anything else, such as a synth, a turntable or a streaming track. It is not played
through, or it would be heard twice. Each of the 16 pads holds a take, cut on the bars of the input. The takes play on the master deck's
bars, as a CDJ would. Rephrase takes the decks to be synced.

## Run it

You need a FAT32 USB stick.

The [latest release](https://github.com/commit-collective/rephrase/releases/latest) has two ZIPs. One comes with the
SP-16 bootloader, the start menu that DriftOS and DriftMix use too. It runs on both the DJS-1000 and the SP-16.

| The stick | What to do |
|---|---|
| A new one | Unpack `rephrase-<version>-with-bootloader.zip` and copy everything in it to the root of the stick |
| One with the SP-16 bootloader | Put `rephrase-<version>-without-bootloader.zip` in the stick's `updates` folder as it is. The menu installs it at the next start |
| One with the older community boot menu | As for a new stick. Its `autoexec.bin` is replaced, and your apps, sessions and settings stay |
| One whose start menu you want to keep | Unpack the ZIP without the bootloader and copy `rephrase` from its `apps` folder into `apps` on the stick |

Plug the stick into the unit while it is on. The menu lists **Rephrase**. Turn SELECT to choose it and push SELECT to
start it. If an older `rephrase` file is at the root of the stick, delete it.

To update, do the same with the new version. Your sessions and settings are kept elsewhere on the stick.

**HOME** held for half a second opens the settings page. The browse knob does it all:
turn it to pick a setting, push it to change that setting, turn it to set the value and push again to keep it.
Touching a choice on the screen sets it at once.
**BACK** while changing keeps the old value. **HOME** or **BACK** leaves. The page writes its changes to
`rephrase.conf` on the stick, so the file and the page are the same settings. A setting marked so is taken at the next
start.

**SHIFT + BACK** quits back to the menu. **POWER** asks the menu to put the unit in standby.
Pulling the stick brings the official software back.

| On the stick | |
|---|---|
| `apps/rephrase/` | the program and its licences. The menu reads its name, version and icon from the file itself |
| `rephrase.conf` | the settings, one `key=value` per line. The settings page writes it. `rephrase --help` lists them all |
| `data/rephrase/` | your sessions and the rest of what the app keeps. A stick from before keeps using `rephrase-data/rephrase/`. `log_file=1` writes a log to `logs/` there |
| `data/bootmenu/log.txt` | the menu's log, with everything the app prints |

## Playing it

With a synced player on LINK, light **SAMPLING** and choose that player with knob 1. Press an empty pad to take the
bars in the red window. The take waits on its pad.
Turn off **SAMPLING** and press the pad to launch it on MAIN on the master's next bar. **SCENE** turns CUE on, to
prepare the next part in the headphones while MAIN goes on.

On LINE IN a pad records the next bars, and **SHIFT + REC** catches what just played. Takes are held in memory
and disappear when you quit. See [Your first take](docs/manual.md#your-first-take) and
[Headphones](docs/manual.md#headphones) for the full workflow.

## Limitations

Recording LINE IN needs a tempo master sending beats over LINK, or a tempo you tap. Takes from a deck need a track
analyzed by rekordbox.
Read the [preview limits](docs/manual.md#preview-limits) before playing a set.

## Build

Building needs Docker. Everything else is in the toolchain image (CMake, Ninja, Python 3, GCC 13 for armel with a
glibc 2.13 sysroot).

```bash
scripts/build-unit.sh
```

The first run builds the image from [`toolchain/Dockerfile`](toolchain/Dockerfile), which takes about 30 minutes. The
script writes `out/rephrase`, ready for `apps/rephrase/` on the stick. It then checks that the program needs nothing
newer than the unit's glibc 2.13, links no EGL or GLES library and carries the boot menu's app-info note.

`python3 tools/release_zip.py` packs `out/rephrase` as the two ZIPs of a release. It downloads the
bootloader's release and checks it against the checksum in the script.

To build without Docker, with a cross toolchain already on the machine, point `REPHRASE_TOOLCHAIN` at its CMake
toolchain file. CMake and Ninja must be on the `PATH`. `REPHRASE_PKG_CONFIG` can name the sysroot's pkg-config. The
build goes to `build/unit-armel-local` and gets the same checks.

```bash
REPHRASE_TOOLCHAIN=~/armel/cross.cmake scripts/build-unit.sh
```

### Checks

`tools/quality.py` runs the same checks on Windows and Linux. It needs Python 3 and clang-format 19.1.0. Without
`QUALITY_CLANG_FORMAT`, it tries every `clang-format-19` and `clang-format` on the `PATH` until one is 19.1.0.
Set the variable to the executable to choose it. A missing tool, or another version, fails the check.

`lint` runs clang-tidy 19.1.0, set by `QUALITY_CLANG_TIDY` the same way, with the checks of `.clang-tidy`. It reads
the compile database of a unit build, so build with `scripts/build-unit.sh` first. On Windows it runs in WSL, where
clang-tidy must be installed.

```bash
python tools/quality.py format        # rewrite the C++ sources in the style of .clang-format
python tools/quality.py format-check  # list what differs, write nothing
python tools/quality.py deps          # keep the includes inside the module boundaries
python tools/quality.py lint          # clang-tidy on the sources of the unit build
python tools/quality.py test          # the host tests, through WSL on Windows
python tools/quality.py check         # all of them but format
```

`.clang-format`, `.clang-tidy` and `.editorconfig` are the C++ templates of the organisation's `.github`
repository at revision `43d1658`, unchanged.

The tests need a C++20 compiler with the address and undefined behaviour sanitizers. The tree was formatted in one
commit, listed in `.git-blame-ignore-revs`. Run `git config blame.ignoreRevsFile .git-blame-ignore-revs` once so
`git blame` skips it.

## How it is made

The code is in layers, each a static library under `src/`: `base` (types, threads, queues, the log), `hal` (the
hardware interfaces), `platform/imx6` (the unit: codecs, panel, touch strip, screen, MIDI), `midi`, `surface` (the
lamps), `engine` (the audio), `link` (Pro DJ Link, on a thread of its own), `media` (the audio of track files), `gui` (the
GLES2 renderer, the software fallback, the theme and the screens) and `app`.

`scripts/host-tests.sh` builds and runs the tests of the plain code, such as the Pro DJ Link packets, with the
computer's own C++ compiler.

`tests/emu/checks.py` plays Rephrase in the DJS-1000 emulator, with Deckbench's simulated decks playing a track of
clicks whose pitch tells each beat. It boots once, restarts Rephrase from the boot menu before each check, and checks
takes, launches, stops, replacements, tempo changes, a stopped master and settings from what comes out of MAIN and
PHONES and from the lamps. It needs the emulator and Deckbench beside this repository, the user's own firmware, the
SP-16 bootloader, and a build in `out/rephrase`. The report goes to `build/emu-checks/report.json`. `--list` names the
checks and `--only` picks some. Some checks slow Rephrase down on purpose with a `faults.conf` in its data folder
([`src/app/Faults.h`](src/app/Faults.h)). A stick without that file runs normally.

The look is the Commit Collective's: white on black, Space Grotesk for text, JetBrains Mono for labels and values, and
violet for Rephrase. The colours and type styles are in [`resources/design/tokens.json`](resources/design/tokens.json),
which the build turns into a C++ header. Text is drawn from a glyph atlas made offline by
[`tools/gen/gen_atlas.py`](tools/gen/gen_atlas.py) ([`resources/atlas`](resources/atlas)).

## Licence and credit

Rephrase started as a copy of [app-template](https://github.com/freesp16/app-template), the freesp16 project's
starting point for apps on the SP-16 and DJS-1000, with its history. Its platform layer, renderer and build come from
there and from [freesp16](https://github.com/freesp16). Thanks to their authors.

What Rephrase knows of Pro DJ Link comes from Deep Symmetry's public analysis of the protocol, as
[Deckbench](https://github.com/commit-collective/deckbench) uses it.

Rephrase is free software under the **GNU Affero General Public License v3.0 only** (AGPL-3.0-only,
[LICENSE](LICENSE)), the licence of the code it is built from.

Space Grotesk and JetBrains Mono are under the SIL Open Font License 1.1
([Space Grotesk](resources/fonts/SPACEGROTESK-LICENSE.txt), [JetBrains Mono](resources/fonts/JETBRAINSMONO-LICENSE.txt)).
The glyph atlas is a rendering of both fonts, under the same licence.

FLAC and MP3 files are decoded by [dr_libs](https://github.com/mackron/dr_libs), David Reid's public domain decoders
([licence](third_party/dr_libs/LICENSE)).

This is an independent project. It is not affiliated with or endorsed by Pioneer DJ or AlphaTheta. DJS-1000 and
TORAIZ SP-16 are trademarks of their owners and appear here only to name the hardware. No firmware is included.
