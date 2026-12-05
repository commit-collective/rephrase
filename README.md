# Rephrase

A live-remixing instrument for DJs, on the Pioneer DJ DJS-1000. Catch a phrase from the set, work it out in the
headphones, then bring it back or play a variation on the pads. It runs from a USB stick, started by the community
[boot menu](https://github.com/freesp16/bootmenu), and writes nothing to the unit.

It is early. It follows the decks on Pro DJ Link: which players are there, and for the one it follows its tempo,
its beat in the bar and in the track, whether it plays, is on air or is the tempo master, and its loop. Turn
**SELECT** to pick the deck: MASTER follows the tempo master, or pick a player by its number. Rephrase announces
itself as a device numbered 7 or above, so it takes no player number and no mixer channel. Its only Pro DJ Link broadcasts are keep-alives.

Rephrase sets up the LINK port itself, whether the unit's own software ran before it or not. With the cable in, it
keeps a 169.254 address the unit already has. Otherwise it asks DHCP for one and, if no server answers within a few
seconds, takes a link-local address made from the unit's MAC. It sets up again when the cable is pulled and put back.
The top right of the screen says **NO CABLE**, **ADDRESS...** while it sets up, then the address. `link_setup=0` in
`rephrase.conf` leaves the network as it finds it.

Connect the LINK port to your Pro DJ Link network and feed the deck you want to sample into LINE IN. LINE IN gives
the sound and LINK gives the timing, so both are needed. The input is not played through, or it would be heard
twice. Each of the 16 pads holds a take of it, cut on the input deck's beats. The takes play on the master deck's
bars, as a CDJ would. Rephrase takes the decks to be synced.

## Run it

You need a FAT32 USB stick.

1. Use the community boot menu [1.3.0](https://github.com/freesp16/bootmenu/releases/tag/v1.3.0) or later. Download
   its `autoexec.bin` and copy it to the root of the stick.
2. Follow the [Build](#build) steps, then copy `out/rephrase` to the stick: to its root next to `autoexec.bin`, or
   into a folder `apps/rephrase/`. Leave your other boot menu apps in place.
3. Plug the stick into the unit while it is on. The boot menu lists **Rephrase**. Turn SELECT to choose it and push
   SELECT to start it.

**HOME** held for half a second opens the settings page. The browse knob does it all:
turn it to pick a setting, push it to change that setting, turn it to set the value and push again to keep it.
**BACK** while changing keeps the old value. **HOME** or **BACK** leaves. The page writes its changes to
`rephrase.conf` on the stick, so the file and the page are the same settings. A setting marked so is taken at the next
start.

**SHIFT + BACK** quits back to the menu. **POWER** asks the boot menu to put the unit in standby.
Pulling the stick brings the official software back.

| On the stick | |
|---|---|
| `rephrase` | the program, at the root or in `apps/rephrase/`. The menu reads its name, version and icon from the file itself |
| `rephrase.conf` | the settings, one `key=value` per line. The settings page writes it. `rephrase --help` lists them all |
| `rephrase-data/rephrase/` | the app's data folder. `log_file=1` writes a log to `logs/` there |
| `bootmenu.log` | the menu's log, with everything the app prints |

## Playing it

| Control | |
|---|---|
| an empty pad | in SAMPLING, arms a take. It starts on the input deck's next boundary and blinks red until then |
| a pad with a take | in SAMPLING, records it again. The old take plays on until the new one is whole, then the new one takes its place, on MAIN if the old one was |
| the pad again | cancels the take while it waits or records |
| **SHIFT** + an empty pad | in both modes, a retro take: the beats that ended on the deck's last boundary, at once |
| a stopped pad | performing, starts the take from its top on the master's next bar, on MAIN. It flashes until then |
| a playing pad | performing, stops the take on the master's next bar. It flashes until then |
| the pad again while it flashes | undoes the start or the stop |
| **MUTE** | the PHONES page, lit while on. There a pad puts its take in the headphones or takes it out, at once and in its phase, whether it plays on MAIN or not. **MUTE** again goes back |
| the touch strip | on the PHONES page, or with **SHIFT** anywhere, what the headphones hear: up the cue alone, the takes in PHONES and the input monitor, down what Rephrase plays on MAIN alone, both in the middle. It stays where it is left, across runs. The header shows it between CUE and MAIN, and the strip's lamps, while the strip sets it, as a bar from the middle, up toward the cue or down toward MAIN. Elsewhere the strip does nothing |
| **SHIFT** + a pad with a take, held for a second | deletes the take |
| the browse knob | moves a cursor of white corners across the deck tiles 1 to 4, then the pads with a take. It hides after 5 seconds and comes back where it was |
| a push of the browse knob | acts on the cursor: a deck becomes the input, as knob 1 makes it, and a take is selected for the knobs |
| **SHIFT** + the browse knob | zooms the timeline in or out, from a quarter to four times the span the settings give, which it starts at |
| a touch on a take | selects it without starting or stopping it: its row on the timeline in A, its pad in C, or a miniature pad. Pressing a pad selects its take too. The selected take is outlined and the strip shows it |
| **PLAY** | while takes play, pauses: MAIN goes silent at once and the takes run on, on the master's bars. Paused, it brings them back at once, where they would be had it never paused. After **STOP**, it starts the takes STOP stopped from their top on the master's next bar. Rephrase is always synced and never takes MASTER |
| **STOP** | stops the takes on MAIN on the master's next bar. A second **STOP** stops them at once. The headphones keep what is in them |
| **LIVE SAMPLING** | the mode, SAMPLING or performing. Lit, SAMPLING records: the input monitor comes on, the knobs set the takes to come and an empty pad arms a take. Off, Rephrase performs: the monitor goes off, the knobs show the selected take and an empty pad does nothing. Rephrase starts performing and then as last left |
| **SHIFT** + **LIVE SAMPLING** | the input monitor alone: LINE IN in the headphones with the takes in them, never on MAIN. Touching the IN meter does the same. The PHONES level sets it with the rest |
| knob 1 | INPUT: the deck that LINE IN follows, 1 to 4, or MASTER below deck 1. It also fires `input.select` for the MIDI mapping, in MASTER with each new master. Touching a deck's tile, or its lane in layout B, picks it the same way |
| knob 2 | LENGTH. It starts as **LOOP**: a deck's loop of 2 to 32 beats sets it, else the length shown. Turning it sets 1, 2, 4, 8, 16 or 32 beats by hand, over the loop. Below 70 BPM, a 32-beat take is shortened to fit. Turned down past 1 beat, it is **LOOP** again |
| knob 3 | GRID, the boundaries: every 1, 2, 4, 8 or 16 beats |
| knob 4 | OFFSET, where takes are cut, 5 ms a click, later when positive. It makes up for the delay between the link and the audio |

**SHIFT** and a turn steps finer where a knob has a finer step: OFFSET 1 ms, LEVEL a tenth of a dB, PITCH a cent and
POSITION a sample at any speed. The other knobs keep their step. A tap on a knob's name or value on the screen, just
above it, puts it back: INPUT to MASTER, LENGTH to **LOOP**, GRID and OFFSET to where the settings start them, and a
take's knob to where a take starts.

Performing, knobs 1 to 6 shape the selected take, and each take keeps its own settings until it is cut again.

| Knob, performing | |
|---|---|
| 1 LEVEL | its level, from off to +6 dB, in dB or tenths with SHIFT |
| 2 PITCH | its pitch in semitones, or cents with SHIFT, its length and phase kept, as far as `pitch_range` allows (12 by default) |
| 3 FILTER | a DJ filter: low-pass to the left, high-pass to the right, flat in the middle |
| 4 START | the slice of the take its loop plays, in steps of its LENGTH, shown as the beat it starts on. It moves at once and keeps its place in the loop, so it stays on time |
| 5 LENGTH | halves or doubles its loop, from 1/4 beat up to what it recorded. START moves back to a slice of the new length |
| 6 POSITION | moves its audio inside its loop without moving the loop, in ms either way: a sample a click turned slowly, more turned fast. Its waveforms show the audio moved |

Knobs 1 to 4 work in SAMPLING. Rephrase starts stopped. The bottom row of the screen shows what each knob does, and the
header shows REC while SAMPLING. Lengths are in beats, as a CDJ shows a loop. Each mode keeps its own layout: SAMPLING
starts on A and performing on C.

In SAMPLING, layout A shades on the input's lane the beats that SHIFT + an empty pad would take right now. A thin line
with a deck number marks where the input went to another deck.

When a take cannot be made, its pad says why for two seconds: NO BEATS when the input deck sends none, TOO SHORT when
not that much of it is held yet, TOO SOON when the deck has not played that long since it started.

When Rephrase can read the rekordbox export on the deck's USB or SD media, the screen shows the input deck's title and
artist, as a player reads them. It also shows
two meters at the left, IN for LINE IN and OUT for what Rephrase plays on MAIN. IN lights up while LINE IN is in
the headphones. Its middle has three layouts, picked with **BAR 1** to **BAR 3** or by
touching **A B C** at the right edge of the screen. Each mode starts on the last one picked in it.

- **A**, one big timeline: the master's bars across, now fixed, the input deck's track and LINE IN's waveform, and
  the takes as clips where they were cut and where they play next.
- **B**, deck lanes: a lane for each connected player numbered 1 to 4 with its track, its bars at its own tempo on the master's time,
  MASTER marked, the input deck outlined in red, and what Rephrase plays on MAIN in a lane of its own at the bottom.
- **C**, big pads: each pad with its take's waveform, length and state, under a strip of the master's bars with the
  input deck's track.

When the track's analysis can be read from the same media, its waveform is drawn in blue, behind and ahead of now, so
the phrase to come is in sight. It is read once, as a player reads it. Where the input deck's track and LINE IN share
a strip, the track is above the centre line and LINE IN below it.

`timeline_back` and `timeline_ahead` in `rephrase.conf` set the span in bars, 4 each by default.

Each take is named when it is whole, from the template `take_name` in `rephrase.conf`, `{title} {bpm} {n}` by
default. The fields are `{title}` (the input deck's track, `take` without one), `{bpm}`, `{len}` (such as `4beat`),
`{n}` (the takes cut since Rephrase started), `{deck}`, `{id}` (the track's rekordbox id) and `{drive}` (the player
whose drive has it). Characters a file name cannot have become `-`. The timeline's clips carry their pad and name,
the big pads their name, and the strip the name of the last pad pressed.

Actions such as `input.select` can send MIDI. The mapping is a text file, `rephrase-data/rephrase/midi-map.txt` on
the stick. `resources/midi/midi-map.example.txt` shows the format with an input selector that picks a mixer channel.

A new take is stopped and in the headphones: it plays on there, straight from its end, a loop that starts where it
ended.
It follows the master's bars from then on: if the master pauses it loops on, and when the master plays again it moves back in line
at the next bar. It plays at the master's tempo, sped up or slowed down like a record, so its pitch moves with the
tempo. The screen says **TEMPO** when the master is more than 8 % away from the tempo the take was cut at. With
**TEMPO MATCH** set to HALF/DOUBLE on the settings page, a take launched from its top is counted at half, its own or
double its tempo, whichever is nearest the master's, and keeps that until it is launched again. Its pad shows x2 or /2.

Each pad has one look, the same on the screen's pads and the panel's: dark when empty, red blinking while armed, red
recording, dim when stopped, green playing on MAIN, and a fast flash while it waits for the bar to start or stop. A
take in the headphones has a cyan corner on the screen. On the panel a stopped take in them is dim cyan, and the PHONES
page shows cyan for in and dim for out. The bar at the bottom of a pad shows how far the take is through its loop.

## Limitations

It is an early preview. Know these before you play out with it:

- Keep the input deck synced to the tempo master. Rephrase cuts takes on the input deck's beats and plays them on the
  master's bars, so a deck that is not synced gives takes that do not fit.
- Recording needs a playing input deck that sends beats over Pro DJ Link. For a retro take, let it play for at least
  the length you want to catch.
- Takes are not saved. They are gone when Rephrase quits or the unit is switched off.
- **SELECT** follows players 1 to 6. The INPUT knob, the deck tiles, the lanes of layout B and the MIDI input
  selection cover players 1 to 4.
- A take follows the master's tempo like a record, so its pitch moves with the tempo. It is not stretched.

## Build

Building needs Docker. Everything else is in the toolchain image (CMake, Ninja, Python 3, GCC 13 for armel with a
glibc 2.13 sysroot).

```bash
scripts/build-unit.sh
```

The first run builds the image from [`toolchain/Dockerfile`](toolchain/Dockerfile), which takes about 30 minutes. The
script writes `out/rephrase`, ready for the stick. It then checks that the program needs nothing newer than the unit's
glibc 2.13, links no EGL or GLES library and carries the boot menu's app-info note.

To build without Docker, with a cross toolchain already on the machine, point `REPHRASE_TOOLCHAIN` at its CMake
toolchain file. CMake and Ninja must be on the `PATH`. `REPHRASE_PKG_CONFIG` can name the sysroot's pkg-config. The
build goes to `build/unit-armel-local` and gets the same checks.

```bash
REPHRASE_TOOLCHAIN=~/armel/cross.cmake scripts/build-unit.sh
```

## How it is made

The code is in layers, each a static library under `src/`: `base` (types, threads, queues, the log), `hal` (the
hardware interfaces), `platform/imx6` (the unit: codecs, panel, touch strip, screen, MIDI), `midi`, `surface` (the
lamps), `engine` (the audio), `link` (Pro DJ Link, on a thread of its own), `gui` (the GLES2 renderer, the software
fallback, the theme and the screens) and `app`.

`scripts/host-tests.sh` builds and runs the tests of the plain code, such as the Pro DJ Link packets, with the
computer's own C++ compiler.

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

This is an independent project. It is not affiliated with or endorsed by Pioneer DJ or AlphaTheta. DJS-1000 and
TORAIZ SP-16 are trademarks of their owners and appear here only to name the hardware. No firmware is included.
