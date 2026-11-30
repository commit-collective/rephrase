# App template for the SP-16 and DJS-1000

A small starting point for your own software on the Pioneer DJ TORAIZ SP-16 and DJS-1000. It uses the
[freesp16](https://github.com/freesp16) v2 architecture and the community [boot menu](https://github.com/freesp16/bootmenu)
to run from a USB stick. The template gives apps access to these controls and devices.

- the 16 pads (velocity and pressure), every key, the encoders, the knobs and the touch strip
- the LCD touch screen and every LED
- all the audio outputs, DIN and USB MIDI
- the GPU (OpenGL ES 2 on the Vivante GC2000)

It comes with a demo in freesp16's design that you can replace.

![The demo screen](docs/screenshot.png)

The demo:

- **Screen:** freesp16's look, drawn by freesp16's GUI layer. Widgets add rectangles and text to a `DrawList`, and
  the GLES2 renderer draws the whole frame in one draw call. The live oscilloscope is part of the same frame.
- **Pads:** a 16-voice synth (pressure gives vibrato, the strip bends the pitch). Each hit flashes its tile and LED and
  is sent as a MIDI note.
- **Audio test:** a sine tone with left, right or stereo output and a meter for each jack. Both units have MAIN
  and PHONES. The SP-16 also has OUT 3-4, 5-6 and 7-8.
- **MIDI:** notes and pitch bend from DIN and USB play the synth. The status row shows each message that arrives.
- **Sequencer:** 16 steps on the step keys, PLAY to start it.

The same i.MX6 build runs on both units. The app picks the panel and audio routing for the detected model.
The SP-16 has assignable outputs and the analog filter loop. The DJS-1000 has MAIN, PHONES and LINE IN,
and its PHONES LEVEL knob controls the headphone gain.

## Run it on either unit

You need a FAT32 USB stick.

1. Download `autoexec.bin` from the [boot menu's latest release](https://github.com/freesp16/bootmenu/releases/latest)
   and copy it to the root of the stick.
2. Download `app-template` from this project's [latest release](../../releases/latest) (or build it, below) and copy it
   to the root of the stick, next to `autoexec.bin`.
3. Plug the stick into the unit while it is on. The boot menu appears and lists **App Template** with its icon. Turn
   SELECT to choose it and push SELECT to start it.

**SHIFT + BACK**, or ↩ at the top left of the screen, quits back to the menu. **POWER** saves and hands the unit to the
boot menu, which switches it off safely. Pulling the stick brings the official software back. Nothing is installed on
the unit and nothing is written to its internal memory.

What the boot menu does with the app:

| | |
|---|---|
| `<stick>/app-template` | the program. The menu reads its name, version and icon from the file itself (an ELF note). You can also put it in `<stick>/apps/` |
| `<stick>/app-template.conf` | optional settings, one `key=value` per line (below). The menu passes them as `APP_TEMPLATE_<KEY>` variables |
| `<stick>/app-template-data/app-template/` | the app's data folder (`/root/data/app-template` while it runs): `app-template.conf` there is read too, the touch calibration is kept in `config/`, and `log_file=1` logs to `logs/` |
| `<stick>/bootmenu.log` | the menu's log, which includes everything the app prints (start-up, audio, inputs, `STAT` lines, crash reports) |

Settings (all optional; the command line wins, then the environment, then the data folder's file):

| Key | |
|---|---|
| `tone=1`, `tone_port=out34` | start with the test tone on that jack (`main`, `out34`, `out56`, `out78`, `phones`): a jack check without touching anything |
| `unit=djs1000` | override model detection via `--unit=djs1000` or `APP_TEMPLATE_UNIT=djs1000`. The boot menu normally identifies the unit |
| `seq=1` | start with the sequencer running |
| `audio_period=128` | the audio period in frames (default 256 at 44.1 kHz) |
| `audio_outputs=10` | output channels to open. Defaults to all 12 on the SP-16 and all 4 on the DJS-1000. On the SP-16, 10 leaves the filter send closed |
| `audio_inputs=0` | input channels to open. Defaults to all 4 on the SP-16 and LINE IN on the DJS-1000. Use 0 to open none |
| `midi=0`, `audio=0` | no MIDI ports / no audio |
| `stat=10` | seconds between the `STAT` log lines (frame rate, DSP load, xruns); 0 = none |
| `render=soft` | the software renderer instead of GLES2 (it is also the fallback when the GPU driver cannot start) |
| `log_level=debug`, `log_file=1` | more log lines (every control event); a log file in the data folder |
| `panel=0`, `strip=0`, `brightness=0.5` | the platform's own: no panel link / no touch strip, the backlight level |

## Controls

| On the unit | In the demo |
|---|---|
| Pads 1–16 | play (pad 1 bottom left) |
| Knobs 1–6 | volume, waveform, attack, release, cutoff, tone pitch (SHIFT: the pitch in fine steps) |
| SELECT turn / push | test-tone jack / tone on-off |
| SHIFT + SELECT | tone on left + right, left only, right only |
| PLAY / STOP | sequencer / everything off |
| Step keys | the sequencer's 16 steps |
| BAR 1–4 | tempo 90, 120, 140, 174 |
| Pad-mode keys | pad scale: TRACK (SP-16) or HOT SLICE (DJS-1000) for pentatonic, MUTE for major, SLICE for minor, SCALE for chromatic |
| SCENE / PATTERN | octave down / up |
| Touch strip | pitch bend |
| Touch screen | the tiles play; tap the top bar's items |
| SHIFT + BACK | quit |
| POWER | standby through the boot menu |

## Build

Building needs Docker; everything else is in the toolchain image (CMake, Ninja, Python 3, GCC 13 for armel with a
glibc 2.13 sysroot). Clone this repository, then:

```bash
scripts/build-unit.sh
```

The first run builds the toolchain image from [`toolchain/Dockerfile`](toolchain/Dockerfile), which takes about 30
minutes. It is the same image freesp16 v2 uses (`sp16-toolchain:v2-gcc13`), so if you already have it the build
starts at once. The script produces `out/app-template` (stripped), ready to copy to the stick. It then checks three
things: the program needs nothing newer than the unit's glibc 2.13, it does not link EGL or GLES (the driver is loaded
at run time), and it carries the boot menu's app-info note.

Inside the container the build is plain CMake (`cmake --preset unit-armel && cmake --build --preset unit-armel`).
`build/unit-armel/` keeps the unstripped program with its debug info.

## Make it your app

1. Set your app's name, display name, id and version at the top of [`CMakeLists.txt`](CMakeLists.txt), and replace
   [`resources/icons/app-icon.png`](resources/icons/app-icon.png) with a square PNG whose side is a multiple of 128.
   The executable takes the new name, the boot menu shows the new name and icon, and the settings prefix follows the
   name (`my-app` reads `MY_APP_<KEY>` and `my-app.conf`).
2. Edit the demo. The files to start from:

| File | What it is |
|---|---|
| [`src/app/Main.cpp`](src/app/Main.cpp) | starts everything, then one loop per frame: input → demo → screen → lamps |
| [`src/app/Demo.*`](src/app/Demo.cpp) | the behaviour: what each control, touch and MIDI message does, the screen's model, the LEDs |
| [`src/gui/screens/demo/`](src/gui/screens/demo) | the screen: `DemoView.h` is its model, `DemoScreen.cpp` its widgets and hit test |
| [`src/engine/Synth.*`](src/engine/Synth.cpp) | the audio: `process()` runs once per audio period on the real-time thread |
| [`src/midi/Ports.*`](src/midi/Ports.cpp) | MIDI ports: hot-plug, reader threads in, `send()` out |
| [`resources/design/tokens.json`](resources/design/tokens.json) | freesp16's colours, type styles, sizes and durations (the theme is generated from it) |

## Architecture

The source tree follows freesp16 v2: every directory of `src/` is a layer and a static library (`app_module()` in
[`cmake/Flags.cmake`](cmake/Flags.cmake)), and a layer includes only the layers below it. `src/` is the include root
(`#include "hal/Input.h"`).

| Layer | |
|---|---|
| [`base/`](src/base) | types, results, the log, lock-free queues, threads and their roles, SIMD. `base/os/` is the only code that calls the operating system |
| [`hal/`](src/hal) | the hardware interfaces: `Platform`, `AudioSystem` / `AudioDevice` / `AudioCallback`, `MidiSystem` / `MidiPort`, `Panel`, `TouchInput`, `Strip`, `TriggerSink`, `Display` / `RenderSurface` / `Gles2Api`, `Storage`, `Power`, `SystemTuning`, and the control vocabulary (`hal/Controls.h`) |
| [`platform/imx6/`](src/platform/imx6) | the i.MX6 platform shared by both units: the codecs (ALSA), the panel and strip links (SPI), the LCD touch, the frame buffer and the Vivante EGL driver, the unit's MIDI, the data folder, the CPU and IRQ tuning. `hal::createPlatform()` creates it |
| [`midi/`](src/midi) | the MIDI byte-stream parser and the app's port set |
| [`surface/`](src/surface) | the LEDs: lamp states (on, dim, blink, flash …), the LED colours, staged on the panel once per frame |
| [`engine/`](src/engine) | the demo synth |
| [`gui/`](src/gui) | the GUI: `render/` (the `DrawList`, damage tracking, the glyph atlas, the GLES2 renderer and the software rasteriser), `theme/` (generated tokens, glyphs, drawing helpers), `core/` (the widget contract), `screens/` |
| [`app/`](src/app) | the program: settings, start-up, the frame loop, the demo's behaviour, the boot menu's standby handoff |

Every input arrives as a `hal::ControlEvent` (`Control::Pad3`, `Control::Knob1`, `Control::Strip` …), and every LED
is a `surface::LampState` in a `surface::LampFrame`. The screen is a model plus widgets: the app fills a
`DemoView` once per frame, and the widgets read only that.

## How it works

- **Threads:** each thread has a role, and the role sets its priority and core (`base/threads/ThreadMap.cpp`). The
  UI thread runs the frame loop on core 0. The audio thread (FIFO 80, alone on core 1) only calls
  `Synth::process()`. The panel, strip and each MIDI input have a reader thread on core 2. The panel's reader sends pad
  hits straight to the synth (`hal::TriggerSink`), so a pad sounds one panel frame after it is hit, without waiting for
  the screen. MIDI notes reach the synth from their reader threads the same way.
- **Screen:** the UI is laid out on freesp16's 1280 × 768 lpx canvas and drawn at 0.625 on the 800 × 480 LCD. Every
  frame the widgets rebuild a `DrawList`. The renderer compares it with the previous frame and skips the frame when
  nothing changed. Text comes from a glyph atlas that is rasterised offline and embedded in the program
  ([`resources/atlas`](resources/atlas)).
- **GPU driver:** the unit ships its driver in variants for the frame buffer and for X11, which share library names
  and must not be mixed in one process. The app therefore links no GL library. The platform loads the frame-buffer
  variant at start-up and fills a table of GLES2 entry points (`hal/Gles2.h`), and the renderer calls only those. If
  the driver cannot start, the app falls back to the software rasteriser on the RGB565 frame buffer.
- **Standby:** POWER does not cut the power. The app writes what it has, leaves a receipt for the boot menu and exits
  with status 76. The menu then unmounts the stick and switches the unit off (`src/app/StandbyHandoff.h`).
- **Performance:** the unit has four Cortex-A9 cores at 1 GHz. Keep `process()` free of allocation, locks and I/O.
  The `STAT` lines in the log show the frame rate, DSP load and xruns.

## Licence

The template is free software under the **GNU Affero General Public License v3.0 only** (AGPL-3.0-only,
[LICENSE](LICENSE)), the same licence as freesp16, whose code it is built from. If you distribute an app built from
this template, you must publish its complete source code under the AGPL-3.0.

The Inter font is under the [SIL Open Font License 1.1](resources/fonts/INTER-LICENSE.txt). The DejaVu Sans symbol
subset is under the [Bitstream Vera licence](resources/fonts/DEJAVU-LICENSE.txt). The glyph atlas is a rendering of
both fonts, under the same licences.

This is an independent community project. It is not affiliated with or endorsed by Pioneer DJ or AlphaTheta. TORAIZ,
SP-16 and DJS-1000 are trademarks of their owners and appear here only to name the hardware this runs on. No firmware is
included.
