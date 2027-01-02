# Rephrase manual

Rephrase turns the DJS-1000 into a live looper for a Pro DJ Link setup. Each of the 16 pads holds one
recording, called a **take**. Catch a phrase, audition it in headphones, then bring it back on a downbeat.

This manual covers the current DJS-1000 preview. **Takes live in memory. Quitting or powering down clears
all 16 pads** unless you save them as a session first. Settings, screen layouts and sessions stay on the USB stick.

[Setup](#setup) · [Start page](#the-start-page) · [First take](#your-first-take) · [Sampling](#sampling) · [Headphones](#headphones) ·
[Performing](#performing) · [Stems](#stems) · [Sessions](#sessions) · [Screen](#screen) · [Things to try](#things-to-try) ·
[Settings](#settings) · [MIDI](#midi) · [Troubleshooting](#troubleshooting)

## Setup

Follow the [USB stick instructions](../README.md#run-it) to start Rephrase.

| Connection | What it carries |
|---|---|
| LINK | The players' timing, and their tracks, which takes are read from |
| LINE IN | Any other sound you want to record: a synth, a phone, a turntable or a mixer send |
| MAIN | The takes you launch, to a separate channel on your mixer |
| PHONES | The same as MAIN, or what you prepare while CUE is on |

If you use a mixer send, leave Rephrase's return channel out of that send to avoid a feedback loop.
Keep the original deck audible through the mixer. Rephrase doesn't add LINE IN to MAIN.

Two decks can have different jobs. The **input deck** tells Rephrase where to cut. The **tempo master**
tells it when to launch and how fast to play. Keep the two synced. For example, you can sample a vocal
from deck 2 while deck 1 keeps the room in time. With no tempo master, or with SYNC off, the takes play on
[Rephrase's own clock](#sync-and-the-own-clock).

**INPUT selects the source.** A deck's takes are read [from its track](#take-it-straight-from-the-track), so the decks
need no cable but LINK. Pick LINE IN for anything else.

## The start page

A short animation plays while Rephrase starts.

Rephrase opens on the start page, which leads to the pages a set begins on. **SHIFT + HOME** brings it back at any time.

- **Sampling** opens the [sampling page](#sampling), where you record takes. It shows two bars of the input
  on each side of now with its loop in orange, or what to connect when there is nothing to record yet.
  After Rephrase starts it says **Connecting to the players** for up to about 15 seconds. The box at the right of the
  decks shows LINK WAITS in amber until Rephrase has its number.
  Without a LINK cable it shows NO CABLE in grey, and in amber when the cable came out after the start.
- **RECENT SESSIONS** lists the four sessions you last saved or loaded. Tap one to load it, or turn SELECT to it and push.
  Loading replaces the pads and stops them, and **NUDGE −** brings back what you had.
- **All sessions** opens [PROJECT](#sessions).
- At the bottom are the view you used last, the [settings](#settings), and the list of the controls.

The knobs do nothing on the start page. It makes way for the view when you load a session or record your first take.

## Your first take

Start with a playing deck, a rekordbox track and no active CDJ loop. Without players, see
[Use it without CDJs](#use-it-without-cdjs).

1. Press **SAMPLING** so it lights up.
2. Leave knob 1 on MASTER, or turn it to the deck you want. Set **LENGTH** and **GRID** to 4 beats.
3. The red window shows the bar that plays now. Press an empty pad to take it.
4. When the pad dims, the take is ready. Press **SAMPLING** to turn it off.
5. The take waits in silence, and the six knobs now control it. To hear it before the audience does, press
   **SCENE** to turn CUE on. See [Headphones](#headphones).
6. Press the pad. It flashes, then turns green as the take starts from the top on the master's next bar.
   Bring up the Rephrase channel on the mixer.
7. Press the pad again to stop it on the next bar. Press it once more before the bar to cancel the stop.

Missed the phrase? Hold **SHIFT** and press **REC**. Rephrase can take the last complete phrase
from audio it already heard, even if you were performing.

## Sampling

**SAMPLING** opens the sampling page and turns the input monitor on. Press it again, or press **BACK**, to return
to the page you came from. A **BAR** key goes straight to a view. Opening another page, such as FX or PROJECT, leaves
the sampling page too, and **BACK** returns to it. Leaving turns the monitor off, and a take that is armed or recording goes on. The bottom row of the screen shows what the knobs control.

With INPUT on a deck or LIBRARY, the page has [one window on the track](#take-it-straight-from-the-track) instead of NEXT
and LAST. The rest of this part is about LINE IN.

The page shows the input's waveform over 12 bars, with now in the middle. The red part is what a pad will record, and an
orange part is the loop the input is in. A deck shows what comes next too, once its track is read. LINE IN and MAIN show
only what has played. While a deck whose track is read goes round a loop, the red part is inside the loop, since those
are the beats a pad takes, and only the name for what a pad records now shows. A player that doesn't say where its loop
is shows it once it has gone round once.

Two names on the waveform show the bars you can take. **NEXT** is over the ones that come and **LAST** over the ones that
just played. The filled name is what a pad records now, and the page opens on NEXT. LENGTH sets how many bars they are.
While a take records, the name counts its beats and fills along them. For LAST, see
[Catch something that just played](#catch-something-that-just-played).

The 16 pads under it lie as they do on the unit. A red dot means that pressing the pad records there. The free pads have
one. A pad that holds a take plays or stops it, as everywhere else. Hold **REC** and those pads get a dot too: the pad you
press then records, over its take. The dot with a ring is on the pad **REC** uses when you press it alone. With no free
pad left, the ring is on the take REC records over. Tap a pad on the screen to select its take. The waveform says NO BEATS or NO SOUND
when the input gives none.

Hold **SHIFT** and the page turns to **LAST**: the red part moves to the bars that just played, and a free pad keeps those.
The pads that hold a take show a bin: keep one pressed to delete its take.

| Press | What it does |
|---|---|
| A free pad | Records the next bars there. |
| SHIFT + a free pad | Keeps the last bars there. |
| A pad with a take | Plays or stops it. |
| REC, or SHIFT + REC | Records the next bars, or keeps the last ones, on the next free pad. |
| REC held + any pad | Records the next bars on that pad, over its take too. Add SHIFT for the last bars. |
| SHIFT + a pad with a take, held a second | Deletes the take. |

### Set up the next recording

| Knob | What to set |
|---|---|
| 1 INPUT | Choose player 1–4. Turn below 1 for MASTER to follow the tempo master. Turn past 4 for LINE IN, then LIBRARY, [a track from a stick](#sample-a-track-no-deck-is-playing), then MAIN and TAKE 1–16, [Rephrase's own sound](#record-rephrases-own-sound). |
| 2 LENGTH | Choose 1, 2, 4, 8, 16 or 32 beats. Turn below 1 to return to LOOP. |
| 3 GRID | Choose a recording boundary every 1, 2, 4, 8 or 16 beats. |
| 4 OFFSET | Move the cut up to 500 ms either way. Positive cuts later. Each click is 5 ms, or 1 ms with SHIFT. |

**LENGTH** is how much you catch. **GRID** is where the recording can begin. For a two-bar phrase
starting on any downbeat, set LENGTH to 8 and GRID to 4. Below 70 BPM, a 32-beat take may be shortened
to fit.

Rephrase starts in **LOOP** for length. When the player reports a 2, 4, 8, 16 or 32 beat loop, Rephrase
uses its length and, when known, its start. Otherwise it uses the fallback length, initially 4 beats.
Choose a fixed length to ignore the player's loop and use your own grid. With INPUT on MAIN, a
[loop on MAIN](#loop-main) sets the length and the start in the same way.

Tap a knob's name or value to reset it. INPUT returns to MASTER, LENGTH to LOOP, and GRID and OFFSET
to their startup values. A value shows gray where a tap would put it, and white once you move it. Knobs 5 and 6
do nothing here, except with a window on [a track](#take-it-straight-from-the-track) or on
[Rephrase's own sound](#record-rephrases-own-sound).

### Record, replace or cancel

With **SAMPLING** lit, press an empty pad to arm a recording. Aim just before
the boundary. A press up to about 60 ms late can still catch it. Press the pad again while it's waiting
or recording to cancel.

**REC** arms the first empty pad when you let go of it, in either mode. A quick press counts from when you pressed. Press REC again while that take is waiting or
recording to cancel it.

To choose the pad, hold **REC** and press it, in either mode. The recording goes there and nowhere else, whether the pad is
free or holds a take. Press more pads before you let go of REC and they record too. On the Regroove page and view D the pads
do something else, so REC takes the first empty pad there.

With no empty pad left, REC records over a take you can spare, and the screen names it. It never picks a take that
plays on MAIN or is about to. Takes that no snapshot uses go first, then the ones
MAIN played the longest. The new take waits for its pad. If you launch the old take while the new one still records,
the old one stays and the new one is dropped. **NUDGE −** brings the old take back. If every pad is
busy, the screen says NO PAD CAN GIVE WAY.

To replace a take, hold **REC** and press its pad. On the sampling page, press the pad again to cancel. The old take keeps playing until the
new recording is complete. **If the old take plays, the replacement plays
too.** If it is stopped, the new one waits for its pad. Use an empty pad to try an alternative.

Pressed the wrong pad? Press it again before the recording is complete, or press **NUDGE −** after it to bring the old
take back.

### Catch something that just played

**SHIFT + REC** takes the phrase that just ended, in either mode, without looking for a pad. It goes to the first
empty pad, or over a take you can spare when every pad is full, as REC does. The old take goes only once the new one
is there.

To choose which bars, press **SAMPLING**, then touch **LAST** on the waveform for the last whole ones. To start from
an earlier bar, touch the waveform there. The name says **PAST** when the bars are further back. A stretch as long as LENGTH turns red, from the bar you touched when it fits
before now, else the last ones that do. Then press a free pad to put it there. **REC** puts it on the first empty pad, or over a take you can spare. **REC** held and a pad that
holds a take puts it in that take's place. When that pad is on MAIN, MAIN changes over as soon as the new take is there, in time with the old one.

The choice goes with those bars as they move left. It is let go once their start is more than six bars
back, or further for a long take. It is also let go when you touch the red part again, touch **NEXT**, change the input
or leave the page. GRID does not matter here: the stretch starts or ends on a bar line.

To choose the pad yourself, hold **SHIFT** and **REC** and press any pad, in either mode. The bars go there, over its
take too. On the sampling page, SHIFT and a free pad are enough.

A caught take ends at the last available grid boundary. With LENGTH 8 and GRID 4, you get the two bars
ending on the last downbeat, even if you're halfway through the next bar.

A change of input deck starts the range afresh, and so does a new track on the same deck. Let the new source play for
the whole phrase before catching it. A take is also refused when a negative OFFSET would move its cut back
before the change, into the previous source. A stop or load between two tracks does not hide the change.

### Take it straight from the track

With INPUT on MASTER or a deck, Rephrase reads the phrase from the track on the player's USB stick or SD card, over LINK.
Nothing needs to be connected to LINE IN, and nothing has to be switched: turn INPUT to any of the four decks and take
from it.

The tracks of all the decks are opened ahead, so you can go from one to another at once. A track that was just loaded
takes a few seconds to open. The page says READING THE TRACK until then, and a pad takes nothing.

The sampling page then has one red **window** on the track instead of NEXT and LAST. What is in it is what a pad takes, all
at once, with the bars the deck has not played yet too. The strip under the waveform is the whole track, with the window and
the deck on it.

| Do this | What happens |
|---|---|
| Nothing | The window is on the bars playing now, and goes on with the deck. LENGTH sets how long it is. |
| Turn SELECT | Moves the window by its own length. With SHIFT, by one step of GRID. It then stays where you put it. |
| Turn 5 WINDOW | The same as SELECT, and shows the bar of the track the window starts on. It is gray while the window goes with the deck. Tap it to bring the window back. |
| Turn 6 JUMP | Moves the window by 32 beats, as long as it stays in the track. |
| Touch the waveform or the strip | Puts the window there. |
| Push SELECT | Brings the window back to the bars playing now. |
| Press a free pad, or REC for the next one | Takes the window. |
| Hold REC and press a pad | Takes the window over that pad's take. |

With LENGTH on LOOP, the window is on the loop the deck is in. SHIFT + a free pad and SHIFT + REC take the window too.

PHONES play the deck's track while the input monitor is on, with the deck's fader down as well, so you need nothing on
LINE IN to hear it. Move the window and PHONES go round it, in time with the deck, or on their own when it is paused. A cyan
line shows where PHONES are in it, on the waveform and on the strip. The white one is the deck. When the deck loops, PHONES loop
with it, for loops of whole beats. They play on past the end of a half-beat loop or any shorter one. A new place in the
track can take a moment to read, and is silent until then.

On the other pages, REC takes the next bars and SHIFT + REC the last ones, as with LINE IN.

INPUT on MASTER is the tempo master's deck. It changes only when another deck becomes the master.

What to expect:

- The take is the track as it was mastered. The mixer's EQ and effects, scratches and key shifts are not on it, and PHONES
  don't have them either.
- PHONES follow the deck's tempo in pitch too, even with MASTER TEMPO on.
- It has the track's own tempo and follows the master like any other take.
- It can be ready before the deck has played it. A pad waiting for its track says READING THE TRACK. Over a take on
  MAIN, it comes in at the end of the bars you asked for.
- From another page, REC reads the beats that come next in the track. SHIFT + REC reads the beats before the playhead, even when you just
  jumped there with a hot cue.
- OFFSET isn't on the knobs, as the cut is on the track's own beat grid.

It works with MP3, WAV, AIFF and FLAC files analyzed by rekordbox. M4A files, streaming, vinyl and a track with no beat
grid can't be read, and neither can players 5 and 6. The page says why, and a pad takes nothing. Connect the deck to
LINE IN and turn INPUT there to record it.

### Sample a track no deck is playing

Turn INPUT past LINE IN to **LIBRARY** to take parts of any track on a rekordbox stick, whether a deck plays it or
not. Push SELECT on the sampling page to open the library.

The left side lists every drive: the USB sticks and SD cards in the players, as DECK 1 USB or DECK 2 SD, then STICK, the one
in this unit. Under the drive that is open are SEARCH, ALL TRACKS, its playlists and its folders. The right side lists
the tracks of the playlist you are on, with their BPM and length. SELECT works on one side at a time, the one with the
violet outline.

What is in an open drive or folder hangs from a line under its mark. The path beside the LIBRARY title says which drive
and folders lead to the row you are on. A name too long for its row scrolls while SELECT is on it.

| Do this | What happens |
|---|---|
| Turn SELECT | Goes through the list, or through the tracks. With SHIFT, six rows at a time. |
| Push SELECT on a drive or a folder | Opens or closes it. **+** marks a closed one and **−** an open one. Opening a drive reads it again and closes the one that was open. |
| Push SELECT on a playlist | Goes to its tracks. |
| Push SELECT on SEARCH | Opens the keyboard. |
| Push SELECT on a track | Loads it and returns to the sampling page. |
| BACK | Goes from the tracks to the playlist, then to its folder, then to the drive. From a drive it closes the library. |
| Touch a row | The same as going there and pushing SELECT. |
| Touch the bar on the right | Jumps through a long list. |

**SEARCH** looks in the whole drive, in titles and artists. Type a part of them, or of several words in any order. Capitals
and accents don't matter, and the top says how many tracks it found as you type. DONE goes to them. CANCEL or BACK leaves the
search as it was. The search stays until you change it or open another drive.

With a single drive, the library opens on its tracks at once. Later it opens where you left it.

The track then has the same red window as [a deck's track](#take-it-straight-from-the-track). It starts on the first bar. Turn
SELECT or 5 WINDOW to move it by its own length, or with SHIFT by one step of GRID, turn 6 JUMP to move it by 32 beats, and touch the waveform or the strip to put it
somewhere else. A free pad or REC takes what is in it, at once.

PHONES go round the window while the input monitor is on, and a cyan line shows where they are. They follow the tempo master's beats, or play at the track's own
tempo when there is no master. MAIN hears nothing of it until you play the take.

Push SELECT again to pick another track. With INPUT on LIBRARY, REC works only on the sampling page.
The drive needs a rekordbox export, and the track an analyzed beat grid and an MP3, WAV, AIFF or FLAC file. A player's drive is read over LINK.

### Record Rephrase's own sound

Turn INPUT past LIBRARY to record what Rephrase plays. **MAIN** records Rephrase's MAIN
output: the takes on air, mixed as the audience hears them from Rephrase. While CUE is on it records what you hear instead.
**TAKE 1–16** records one take as its knobs make it sound, with its LEVEL, PITCH and FILTER, whether it plays
or not. Use it to bounce a few takes into one, or to keep a take's pitch and filter as a new
take.

These choices show in violet, on the knob, in the header and above the waveform. The takes are cut on the
tempo master's beats, or on Rephrase's own clock when it leads, with the same LENGTH, GRID and OFFSET. While the input
monitor is on, PHONES play MAIN or that take instead of LINE IN.

The sampling page has one red window here, as it has on a deck's track. It is on what you just heard, and a pad takes it at
once.

| Do this | What happens |
|---|---|
| Nothing | The window is on the last beats that played, up to the last step of GRID, four beats at most. |
| Turn SELECT or 5 WINDOW | Moves the window back by its own length. With SHIFT, by one step of GRID. It then stays on what it is on. |
| Turn 6 JUMP | Moves it by 32 beats, or as far as there is sound. |
| Touch the waveform | Puts the window on the bar you touch. |
| Push SELECT, or tap WINDOW | Brings the window back to what just played. |
| Press a free pad, or REC for the next one | Takes the window. SHIFT makes no difference. |
| Hold REC and press a pad | Takes the window over that pad's take. |

WINDOW shows how many bars back the window is, or NOW while it follows. It reaches back as far as the waveform shows, 15
bars, and no more than about 30 seconds. It starts from the moment you turned INPUT to MAIN or the take. When the sound
in a window you moved is too old, the window goes back to what just played. Until there is enough to take, the page shows
no window and a pad says NOT ENOUGH AUDIO YET.

Move the window and PHONES go round it, in time with the beat. The cyan line shows where they are. On the other pages, REC
takes the next bars and SHIFT + REC the last ones.

While a take waits or records, INPUT can't move to or from LINE IN, MAIN or a take. It goes darker until the
take is complete. The take INPUT records from can't be deleted or recorded again while another pad records
from it. Recording a take over itself still works, since the old take plays on until the new one is complete.

**To delete a take**, hold SHIFT and its occupied pad for one second, then let go. Release early to cancel.
Check the pad first. SHIFT + holding an occupied pad means delete. A short SHIFT + tap only
selects the take, as a pad does in [TRACK](#select-a-take-without-launching-it). The
[sampling page](#sampling) also shows the pad fill up while you hold it, and says when you can let go.

**To copy a take**, hold SHIFT and its pad, then press an empty pad before you let go. The copy has the same sound, knobs,
effects and name, and is selected so you can change it right away. It waits stopped until you launch it. The first take
is not deleted, and you can press more empty pads while you still hold it. A copy takes almost no memory.

## Headphones

PHONES plays what MAIN plays, until you turn on **CUE**. Then what you do is heard in PHONES only, and the audience
keeps hearing what MAIN played before.

- **SCENE** turns CUE on. MAIN goes on with a loop of what it just played, long enough to hold every take on it once, up
  to 32 beats. Everything else works as before: pads, snapshots, PLAY, STOP, knobs, effects and loops. You just hear
  it in PHONES alone.
- **Nothing waits for the bar.** Takes, snapshots, PLAY, STOP and a loop's exit take effect as you press. A take starts
  part of the way in, so it is just where it would be if it had waited for the bar. Turn **CUE QUANTIZE** on in the settings
  if you want everything to wait as it does on MAIN. Recordings still start on GRID.
- **SCENE again** brings what you hear in PHONES to MAIN on the next launch boundary, as a snapshot would. This always
  waits.
- **STOP** silences PHONES, and MAIN's loop goes on for the audience. Press STOP again once PHONES is silent to turn CUE
  off and stop MAIN on the next launch boundary. If a launch, a HOLD or an arrangement is on, STOP ends that first and
  CUE stays on.
- **SHIFT + SCENE** drops your changes. The pads go back to what they were when CUE came on, and CUE stays on. MAIN's effect
  keeps its settings.
- **SHIFT + SAMPLING** turns on the input monitor on any page, without opening the sampling page. It adds the input to PHONES:
  LINE IN, or the [deck's track](#take-it-straight-from-the-track). Tapping the IN meter does the same on
  the views that show it. The meter lights up when monitoring is on.

CUE comes on at once when MAIN has already played its takes through since the last change. If not, SCENE blinks and the
header counts the beats until it has. What you launch before that still goes to MAIN. Press SCENE again to call it off.
With nothing on MAIN, MAIN stays silent while you work.

SCENE stays lit while CUE is on. The header shows PHONES in a cyan box that flashes softly on the beat. MAIN's loop has its effect in it, so the strip and
the FX knobs change only what you hear. The OUT meter shows what the audience gets.

While **SAMPLING** is lit you hear the input in PHONES and none of the takes. They come back when you turn it off.

## Performing

Turn off **SAMPLING**. Press a recorded pad to launch it from the top
or stop it on the master's next bar. Press again while it flashes to cancel the request.

Launches, stops, STOP and snapshots all wait for the master's next bar by default. **LAUNCH QUANTIZE** in the
settings changes that to the next beat, or to the next 2 or 4 bars, counted from the first beat of the master's
track. When the master loops fewer beats than that, they fall on the loop's first beat. When Rephrase's own clock
leads, they wait for its bars in the same way.
It is not GRID: GRID says where a recording can begin, and LAUNCH QUANTIZE says when a pad you press takes effect.

### Select a take without launching it

The knobs work on the selected take. Pressing a pad selects its take, but it also launches or stops it. **TRACK** makes
the pads select only:

- **Tap MUTE** to turn TRACK on, and again to turn it off.
- **Hold MUTE** and press a pad for a quick pick. The pads launch again when you let go.

On the SP-16 its TRACK key does the same. While TRACK is on, the key is lit and the box at the top right says TRACK. The
pads light up in white for the selected take, dim green for the ones that play and dim blue for the others. Press the
selected pad again to select nothing. An empty pad does nothing.

The FX and SLICE pages turn TRACK on by themselves, since their knobs belong to one take. Your pads launch
again when you leave the page, or when you tap MUTE on it. The stem page does the same until you choose a stem. The
Regroove page, the stem page with a stem chosen and view D turn it off, because their pads do something else. Hold MUTE there to pick another take. The SAMPLING key turns it off too.

You can also tap a clip or a pad on the screen, or tap a pad with **SHIFT** held. Let go of that one within a second,
since holding it deletes the take. Look for the outline around the selected take. A second tap on the same take on the
screen lets it go. The FX, SLICE and Regroove pages always keep their take.

Views A and C keep a row for the selected take even when you do not hear it. Turn that off with **SELECTED TAKE** in
the settings.

### Shape the selected take

| Knob | What it changes | With SHIFT |
|---|---|---|
| 1 LEVEL | Off to +6 dB, in 1 dB steps | 0.1 dB steps |
| 2 PITCH | Transpose in semitones while keeping loop length and phase | Cents |
| 3 FILTER | Turn left for low-pass, right for high-pass, centre for flat | Same |
| 4 START | Choose a slice in steps of the current loop length, keeping the beat | Same |
| 5 LENGTH | Halve or double the loop from ¼ beat to the full recording | Same |
| 6 POSITION | Slide the audio inside the loop by up to half a second either way. Turn faster for larger moves. | One sample per click |

Tap a knob's name or value to reset that parameter. **START** picks a part of the recording.
**POSITION** nudges the sound within it. Neither moves the master's grid.

### Control all takes on MAIN

| Button | Result |
|---|---|
| PLAY while playing | Silence MAIN immediately. The loops keep moving. |
| PLAY while paused | Hear the loops again where they would have been. |
| STOP | Cancel queued launches and stop live takes on the next bar. STOP flashes until then. |
| PLAY before that stop | Cancel the pending group stop. |
| STOP again, or STOP while paused | Stop immediately. |
| PLAY after a stop | Restart the takes that STOP stopped, from the top on the next bar. |

While CUE is on, these buttons act on what you hear in PHONES, and MAIN's loop goes on for the audience.
Once PHONES is silent, another STOP turns CUE off and stops MAIN. Rephrase follows the tempo master and never takes over as master.

### Build and drop

**STRIP HOLD** makes everything you press wait, then lands it all together. Press it, set up the drop, and press it
again. What waited comes in on the launch quantize. The header shows HOLD, then flashes DROP until it lands.

While HOLD is on:

- **Press a pad** to bring it in at the drop, or to take it out if it plays on MAIN. It blinks slowly, and view B
  says DROPS IN or DROPS OUT. Press it again to leave it as it is.
- **Press a stored step key** to switch to that snapshot at the drop. Its key blinks. A drop takes pads or a
  snapshot, whichever you pressed last.
- **Press FX ON** to turn MAIN's effect off at the drop, if it is on. FX ON flashes fast until then. Press it again to
  keep the effect on. Turning an effect on doesn't wait.
- **Slide a finger up the touch strip** to play MAIN's effect. It stays at that height when you let go, and ends at
  the drop.

An effect that ends at the drop stops there. No echo or reverb rings over the first beat.

For a full build, pick WASH with SHIFT + FX, press STRIP HOLD, press the pads for the drop, and slide up the strip.
Press STRIP HOLD again just before the downbeat. Only Rephrase's own takes build. The decks play on as they are.

A pad that gets another take while HOLD is on leaves the drop, and so does a snapshot you store over or delete. The
screen says so. Press it again to put the new one in. If a snapshot can't switch in when you press STRIP HOLD, because
a take is recording, HOLD stays on and the screen says why. Press it again once the take is done.

STOP turns HOLD off and drops nothing. An effect you had set to go off stays on.

### Snapshots

A snapshot holds the 16 pads as they are: each pad's take, its knobs, and which pads play on MAIN. It keeps the length and
place of [MAIN's loop](#loop-main) too. Keep up to 64 of
them on the step keys, in four pages of 16, and switch between them to build a progression, like scenes.

- **An empty step key** stores the pads in that snapshot. A pad waiting to start or stop on the next bar is stored
  as it will be then.
- **A stored step key** arms that snapshot. The pads switch to it on the next bar. Press it again before the bar to
  cancel, or press another stored step key to switch to that one instead.
- **SHIFT + a stored step key** stores the pads over that snapshot when you let go of the key.
- **SHIFT + holding a stored step key** for a second deletes that snapshot. The delete can be undone.
- **SHIFT + BAR 1 to 4** picks the page of snapshots on the step keys: 1 to 16, 17 to 32, 33 to 48 or 49 to 64. The
  small lamp above a BAR key shows the page. If the last snapshot you played or stored is on another page, that page's
  lamp flashes slowly. The screen names the snapshots too when it is not the first page. What plays does not change.

When a snapshot switches in, each pad takes the snapshot's take and knobs. Every take the snapshot plays starts from its
top on that bar, even one that was playing already, so its takes always line up the same way. Arm the snapshot that is
playing to start it over. The pads the snapshot does not play stop, and an empty pad in the snapshot is emptied. The
selected pad and the view stay as they are. While the switch waits for its bar, the pads it
changes refuse presses, knob turns and recording, and saving waits too, with WAIT FOR THE SNAPSHOT. STOP still
switches the snapshot in on its bar, with its pads off MAIN.

Cancelling puts the pads, their knobs and MAIN's loop back as they were, with no edit to undo. A pad that was waiting to
start or stop when you armed the snapshot no longer waits, so press it again. A snapshot brought in by a drop cannot be
cancelled.

The step keys light dim blue for a stored snapshot and green for the one armed or stored last. That one blinks fast
while it waits for its bar, and slowly between green and blue once the pads no longer match it, after a knob turn, a new take or a pad
started or stopped. [VARY](#takes-that-vary-by-themselves) does it too: the key blinks while a variation plays that the
snapshot does not have, and stops when the take is back. A snapshot whose take was lost is refused whole.

Tap **SNAPSHOTS** on view B to open them as large cards, 16 at a time, laid out as the step keys are. Each card has the
map of its pads, as on view B, and how many of them play on MAIN. The green card is the snapshot armed or stored last. The
amber one waits, and counts the beats until it switches in.

Tap a card to choose it, or turn SELECT. The chosen card has a white frame. Then use the buttons under the cards:

- **RECALL** does what the step key does. It says CANCEL on the snapshot that waits, and STORE on an empty card.
- **STORE OVER** stores the pads over the snapshot.
- **DELETE** deletes it. NUDGE − brings it back.

Tap 1-16 to 49-64 to go to another page, and the step keys follow. SELECT's push works like the step key too: SHIFT + push
stores over the snapshot, and SHIFT + holding the push deletes it. BACK closes the page. The pads and the knobs still
work with it open.

Storing a snapshot is one edit, and so is arming one when it changes a take or a knob. What plays on MAIN is never
undone. A take that only a snapshot holds keeps its memory. When memory runs out, the oldest edits are forgotten
first, and then a new recording is refused with NO MEMORY: TAKES IN SNAPSHOT and the snapshots that hold them.

### Record an arrangement

An arrangement is a recording of what you do with the pads. It keeps the launches and stops, the snapshots you arm and
the knobs you turn, not the sound. Playing it back does the same things again on the beat, with the takes still open to
change.

1. Press **PATTERN** to open the arranger page, then press **REC** or tap **RECORD**. PATTERN blinks and REC lights. The
   first bar is the one where a take first plays on MAIN.
2. Play the pads and the snapshots as usual. You can close the page with PATTERN or BACK, the recording goes on.
3. Press **REC** on the page again to stop, or **SHIFT + PATTERN** from anywhere. The recording ends on a whole bar.
4. Press **SHIFT + PATTERN** again, or tap **PLAY**, to play it from the next bar, or the one after when the bar is less
   than half a beat away. PATTERN stays lit. The same again stops it. A launch less than half a beat away still comes.

On the arranger page REC records the arrangement, not a take. SHIFT + REC still catches a take of what just played, and
anywhere else REC works as usual, also while an arrangement records.

On the page each pad has a lane, with a block where its take plays on MAIN and a small mark where a knob is turned. The
numbers above are the bars. PLAY, RECORD, LOOP, SAVE WAV and CLEAR are at the bottom. Tap a lane to select its pad.

- **RECORD while it plays** records over it. What you do is added, and the rest stays. With LOOP on, each round
  adds to the last one.
- **LOOP** starts it over at the end. Without it, the pads are left as they are after the last bar.
- **You can play along.** A pad keeps a knob you turned until the arrangement launches it again. A pad you give a new
  take is yours until you play the arrangement again.
- **STOP** stops the arrangement, a recording of it and the takes.
- Pads that are not in the arrangement are left alone.
- **A loop shorter than a bar on the master deck** holds the arrangement where it is. It goes on when the deck leaves
  the loop.

NUDGE − brings back an arrangement you cleared or recorded over, and once it played, the pads as they were before it.
Sessions keep the arrangement. A session with one does not open in an older Rephrase. No session is saved or
loaded while an arrangement records. A recording is refused without beats, and stops by itself after 4000 changes.

### Save an arrangement as a WAV

Tap **SAVE WAV** on the arranger page. The arrangement plays once from the next bar, and what the takes play is written to the stick
as `arrangements/0001.wav`, then `0002.wav` and so on. The button shows how far it is, and a message gives the name when
the file is complete.

- **It takes as long as the arrangement.** What you play and turn along the way is in the file, and so is MAIN's effect.
- **Turn CUE on first** to make the file in the headphones while MAIN goes on.
- The file is stereo, 24-bit, 44.1 kHz. It starts on the first beat and ends with the last one, so it loops cleanly in
  other software. An echo or reverb is cut at the end.
- The levels are the takes' own. Peaks above full scale are cut off, so lower the takes when MAIN's meter is in the red.
- With LOOP on, only the first round is written.
- Tap the button again to give it up. Stopping, clearing or changing the arrangement, or losing the beats, does the same.
  Nothing is left on the stick then.
- Do not loop the master deck below a bar while the file is made. The arrangement waits for the deck, the file does not.

### Undo an edit

**NUDGE −** undoes the last edit, and **NUDGE +** redoes it. An edit is a take recorded, replaced or deleted, or
a turn of one of its knobs. A turn counts once the knob rests for a moment, or
as soon as another knob or pad is turned. Rephrase keeps the last 100 edits.

The pad changes back at once. A take that comes back on a playing pad plays in its place, in phase with the loop.
On an empty pad it comes back stopped. Launching, stopping, turning CUE on or off, PLAY and STOP are never undone. Undo is refused
while a take records. When memory runs short, the oldest edits are forgotten first.

### When the tempo changes

Each take follows the master's tempo in one of two ways, set by **WARP** on the [SLICE page](#the-slice-page).

- **REPITCH** speeds the take up or slows it down like a record. Its pitch follows the speed change. **TEMPO** warns
  when playback speed differs by more than 8% from the recorded speed.
- **SLICE** cuts the take into short slices and starts each one on the master's beat. The pitch stays as recorded.
  It suits drums and other short sounds. Held notes and vocals can sound chopped.

The PITCH knob transposes the take either way.

With **TEMPO MATCH** set to HALF/DOUBLE, launching from the top chooses the closest of half, original
or double tempo. The pad shows /2 or x2 when applicable. That choice holds until the next launch.
If the master pauses, Rephrase's own clock takes over. When the master's beats return, loops realign on a bar.

### SYNC and the own clock

**SYNC** is lit when Rephrase starts. While it is lit, the takes play on the tempo master's beats. When the master
stops or leaves, Rephrase's own clock goes on from its last beat at its last tempo, and the takes keep playing.
They follow the master again as soon as its beats return.

Press **SYNC** to turn it off and play on the own clock, whatever the decks do. It goes on from the master's
beat, so nothing jumps. Press SYNC again to return to the master. With no master since Rephrase started, the own
clock runs at 120 BPM, or at the tempo of the first take in the session you load.

The own clock stands still while nothing plays, records or waits for its bar. **BAR** in the header reads `-.-` and
MASTER stays dark. The next thing you play or record starts it on beat 1, and BAR counts from 1 again. PAUSE
keeps the count.

These controls work the own clock. They leave the takes alone while a master leads.

| Control | What it does |
|---|---|
| TEMPO | Changes the tempo, up to 10% each way at first. It takes hold once it passes the current tempo, so nothing jumps. |
| RANGE | Sets how far TEMPO reaches: 6%, 10%, 16% or 50% each way. Starts at 10%. It skips a range the current tempo is outside of. |
| RESET | Goes back to the tempo the clock took over at. Lit while it is there. |
| MASTER | Tap it on the beat to set the tempo. A tapped clock counts its bars until you press STOP. Lit on each beat while the own clock or a MIDI clock runs. |
| SHIFT + NUDGE − or + | Hold to let the beat fall back or run ahead by 3%, as you would nudge a platter. The tempo stays the same. |

The header reads **OWN CLOCK** above the tempo while it runs. The takes, their launches and recordings from
MAIN or a take use it. The own clock isn't sent to the decks.

### Use it without CDJs

INPUT starts on LINE IN, and Rephrase records whatever plays there on its own clock: a turntable, a groovebox, a
phone. When the first player comes on LINK, INPUT goes to MASTER, unless you turned it before. A device that sends a MIDI clock can set the tempo and the beat for you.
See [Follow a MIDI clock](#follow-a-midi-clock).

1. Tap **MASTER** in time with the music, starting on the first beat of a bar. The fourth tap sets the tempo and the
   bar. Keep tapping to make it more precise.
2. Trim it with TEMPO, and use SHIFT + NUDGE when the beats drift apart.
3. Record as with a deck, on the pads, with LENGTH, GRID and SHIFT.

A tap sets a whole BPM, from 40 to 300. The takes on MAIN follow the new tempo at once. When you stop tapping for
1.5 seconds, or change speed, the next tap is beat 1 again.

Once tapped, the clock keeps its beats after STOP, so the takes you start later still fall on the music around you.

With a tempo master on LINK, LINE IN is recorded on its bars, so a synth or a drum machine can join the set. Turn SYNC off to
record on the own clock instead. When the players leave, the own clock goes on at their tempo.

### Follow a MIDI clock

A groovebox, a drum machine or a computer can lead instead of a tapped tempo.

1. Connect its MIDI output to the DIN input, or to a USB port, and turn on its clock output.
2. Set **SYNC SOURCE** to MIDI CLOCK in the settings. It starts at PRO DJ LINK.
3. Press Start on the device. Its first beat is beat 1 of the bar.

The header reads **MIDI CLOCK** above the tempo, and MASTER lights on each beat. The takes on MAIN follow the device's
tempo, from 40 to 300 BPM, and LINE IN is recorded on its beats. After Stop, the takes play on for as long as the clock
runs. Start makes the next beat 1 again.

If the clock was already running when you turned this on, its beats are counted from where Rephrase first heard it.
Press Start on the device again to line up the beat and the bar.

When the clock ends, Rephrase's own clock goes on at the same tempo. Turn SYNC off to leave the device's clock
yourself. If two devices send a clock, the first one leads until it ends.

With SYNC SOURCE on MIDI CLOCK, the players' tempo master no longer leads the takes. LINE IN is
recorded on the device's beats. INPUT on MASTER or a deck still takes from that deck's track.

### Keep takes fresh

On view B, a take on MAIN shows how many bars the audience has heard it the same way. It turns amber at 32 bars.
A new variation or a stem you drop or bring back starts the count again.

**SHIFT + HOT SLICE** changes the take MAIN has played the longest to another [variation](#regroove), without opening
a page. The screen names the take and the change. Press it again for the next one, and NUDGE − to go back.

A take can also do this by itself, with [VARY](#takes-that-vary-by-themselves). Each of its changes starts the count
again.

### The SLICE page

Press **SLICE** to edit the selected take. The strip at the top shows the whole recording, with the part that loops
lit in it. The waveform under it shows that loop, cut into its slices. The pads [select a take](#select-a-take-without-launching-it)
without launching it while the page is open, and the line at the top names the one selected. Tap MUTE to
launch takes from here. SLICE or BACK closes the page.

| Knob | What it changes |
|---|---|
| 1 WARP | REPITCH or SLICE |
| 2 MARKER | How long a slice is: ¼, ½ or 1 beat |
| 3 SLICE GAP | What fills the time left in a slice when the master is slower than the take |
| 4 START, 5 LENGTH, 6 POSITION | The same as when [performing](#shape-the-selected-take) |

SLICE GAP can be SILENCE, LOOP to play the slice again from its start, or PING-PONG to play it backward and forward.
When the master is faster, each slice stops where the next one starts.

On SLICE the waveform shows what you hear at the current tempo. A gap that LOOP or PING-PONG fills is amber, like the
square beside SLICE GAP, and what fills it is drawn fainter. SILENCE leaves it empty. At the take's own tempo or faster there are no gaps.

When some of the take's [stems](#stems) are off or lower, the waveform shows the ones you hear, with the whole take dim
behind it. The names of the stems you hear are in its corner, in their colours. It follows the stems as they change, from a knob, a snapshot or NUDGE −. The slices stay where they are.
Regroove shows the same, and so does DRY on the FX page, without the dim one.

The knobs belong to the take, so each pad can have its own. Tap the name or value of WARP, MARKER or SLICE GAP to go
back to the [settings](#settings), which hold the values new takes start with. MARKER and
SLICE GAP do nothing on REPITCH.

### Regroove

Press **HOT SLICE** to open the Regroove page and play variations of the selected take. The waveform is the one of SLICE, but the pads now
rearrange the take's steps while it plays. The grid at the right shows them as they lie on the pads. Each row changes them in its own way, gently on the
left and wildly on the right. Hold **MUTE** and press a pad to select another take.

Press SLICE to go to the SLICE page, where the pads select takes. The variation plays on there.
HOT SLICE or BACK closes both.

Knob 1 is **VARY** on this page, knob 2 is **STEP** and knob 3 is **DISTURB**. The other knobs are the same as on SLICE.

Each pad is a fixed pattern over a bar, so it always does the same thing:

| Row | Subtle | | | Wild |
|---|---|---|---|---|
| SHUFFLE (top) | Two offbeats trade places | Beat 4 plays beat 2 | The second half is turned around | The whole bar is reordered |
| STUTTER | A roll on the last half beat | A roll on the last beat | A roll that speeds up over two beats | Rolls all through the bar |
| REVERSE | The last half beat plays backward | The last beat | Every offbeat | The second half |
| MUTE (bottom) | The last half beat drops out | Beat 4 drops out | Only the offbeats play | A few hits are left |

**STEP** sets how fine the patterns are: ¼, ½ or 1 beat. It follows the take's MARKER until you turn it to another size.
Tap its name or value to follow MARKER again. What a variation leaves alone keeps the slices of MARKER. With a step a
beat, or a loop shorter than a bar, the patterns play in a simpler form.

- **Tap** a pad to turn its variation on. It replaces the one that was on in its row. Tap it again to turn the row off.
  The pad that is on lights white.
- **Hold** a pad for a fill. When you let go, its row goes back to what it was.
- Each row can be on or off by itself, and they add up from the top row down. STUTTER repeats what SHUFFLE put there,
  REVERSE turns that around, and MUTE takes steps out last. The order you press them in makes no difference.
- Turn **DISTURB** to move away from the patterns. At 0 they play as they are. Each click changes one more step of
  every bar, and turning back undoes the same changes. The rows that are on take turns, from the top, so with SHUFFLE
  and MUTE the first click shuffles a slice and the second drops one. The slices between the beats change first.
  It goes up to 15, which changes every slice but the first of a bar with 16. A bar with fewer slices stops changing
  sooner. DISTURB stays where it is when you press another pad.
- **MODE** picks a variation at random for the selected take. Press it again for another one. **SHIFT + MODE** goes back to
  the one you had before the first press. The line over the pads shows what MODE does.
- To save a variation you like, store a [snapshot](#snapshots). The take starts from its top when you
  arm it.

A change starts with the next slice, and the take stays in phase. The variations work on both REPITCH and SLICE. The
first slice always plays at its place, unless it is the only one. The waveform shows the result, with each changed
slice on its row's colour and dropped ones empty.

The selected take must be playing. With none selected the pads stay dim until you hold MUTE and press a take. The grid on the screen fades while MUTE
makes the pads select takes. A
variation belongs to its take and keeps playing after you close the page. Snapshots and sessions keep it, and NUDGE −
undoes a change to it. You can also tap the variations on the screen.

### Takes that vary by themselves

Turn **VARY**, knob 1 on the Regroove page, to have the selected take change by itself every 8, 16 or 32 bars. It is
OFF on a new take, and the first click sets 16 bars. Tap its name or value to turn it off.

The take moves to a variation, back to what you set, then to another variation, each time on its bar. It only uses the
two gentler pads of each row. If you already have variations on, it changes one row and keeps at most one of the others.

- On the page, the pad you set stays white. The one VARY plays lights in full in its row's colour, and the waveform
  shows it.
- Each pad has its own order of variations, the same one each time it starts.
- Launch the take, or change its variation, DISTURB or VARY, and the count starts again from your own version.
- NUDGE − undoes what you changed, not what VARY played.
- Sessions and snapshots keep VARY with the take. A snapshot stores the variation you hear on MAIN as the take's own, so
  you can keep one you like. A recorded arrangement plays it too, counted from each launch.

## Stems

Stems are the parts of a take: **DRUMS**, **BASS**, **VOCALS** and **OTHER**. Once a take is split, you can drop each
part or bring it back while the take plays.

### Connect a computer

A computer on the same network splits the takes. Install [djs1000-stems](https://github.com/commit-collective/djs1000-stems)
on it and start it as its README says, with a token of your choice. Then add two lines to `rephrase.conf` on the USB
stick, with the computer's address and the same token, and start Rephrase again:

```
stems_host=192.168.1.20
stems_token=YOURWORD
```

Add the port, as in `192.168.1.20:4790`, only if you changed it on the computer. You need the computer only to split.
Split takes play without it.

### The stem page

Press **SCALE** to open the page, and SCALE or BACK to close it. It has a row for each stem: orange for DRUMS, red for
BASS, green for VOCALS and blue for OTHER. A row shows the waveform of the take that plays the stem on MAIN, as its loop
goes round, and the button at its left says which pad it comes from. Takes that play the same stem share the row, up to
three of them. A take that isn't split is in every row, in grey, since it plays all of its stems.

At the right are the 16 pads. A split take has a bar for each stem, in the same order as the rows, filled while the take
plays it. The bars are dimmer when the take isn't on MAIN. The line at the top names the selected take.

With no stem chosen, the page turns [TRACK](#select-a-take-without-launching-it) on and a pad selects its take. Tap MUTE
to start and stop takes from here. Knobs 1 to 4 are then the **levels** of the selected take's stems: DRUMS, BASS, VOCALS
and OTHER. Knobs 5 and 6 are its LEVEL and PITCH.

- **Turn** a knob down to lower its stem. All the way down is OFF. With SHIFT it moves in finer steps.
- **Tap** the knob's name or value on the screen to mute its stem. Tap again to bring it back at the level it had.
- The stem's waveform and its bar on the pad get smaller with its level.
- On a take that isn't split, the four knobs say WHOLE. Split it first.

The knobs stay the same with a stem chosen.

To split a take or choose a stem:

- **SHIFT + a pad** splits its take. The take keeps playing, and its pad on the screen shows how far the split is. You
  can ask for several takes. They are split one after the other.
- **Tap a stem** at the left of the screen to choose it. The 16 pads then stand for that stem alone. Tap it again to
  let it go, or tap another one. The pads grow over the page and show the waveform of that stem for each take.

With a stem chosen:

- **A pad** has its take play the stem on MAIN, and the take that played it drops it. Press the pad again to drop the
  stem.
- **SHIFT + a pad** adds the take to the ones that play the stem.
- A pad is bright in the stem's colour when you hear that stem from it on MAIN.
- A pad whose take is on MAIN without that stem has a pale frame on the screen. The pad itself lights in the colour of
  a stem you do hear from it.
- Every take on MAIN has a moving line, and four marks for the stems it plays. A stem you press there comes in at once.
- The other pads are dim in the stem's colour. A stem you press there launches its take.
- A pad whose take isn't split is dim white, and says PRESS TO SPLIT on the screen. Press it to split the take. It
  blinks until the stems are there.

You can also tap the pads on the screen.

**MODE** gives you a random mix of the split takes on MAIN. Each stem plays from one of them, and every take keeps at least
one. With more than four takes, some stems play from two or more. With a single take on MAIN, some of its stems drop out.
Press MODE again for another mix. **SHIFT + MODE** goes back to the stems you had before the first press, unless you
changed something since. NUDGE − undoes it too.

### Split takes ahead of time

A split takes a while. Turn on **STEMS AHEAD** in the [settings](#settings) and each new take goes to the computer as
soon as it is recorded. The computer splits it and keeps the stems. Nothing changes on the unit until you ask for them
with SHIFT + a pad, and then they come right away. If the computer isn't done yet, you only wait for the rest.

- A take you ask for goes before the ones split ahead.
- The computer frees the stems once it has sent them, and when the take is gone from the pads, the undo steps and the
  snapshots. It also frees the ones nobody asked for after a while. Asking for them later splits the take again.
- Takes recorded before you turned it on, and takes from a session, are split when you ask.
- It needs a version of djs1000-stems that can split ahead. A message tells you if yours can't.

### Swap stems between takes

One stem of each type plays on MAIN at a time. Bring in the drums of one take, and the take that played its drums drops
them.

- **From a take already on MAIN**, the stem comes in at once.
- **From a take that isn't on MAIN**, the pad launches the take with that stem alone. It starts on the LAUNCH QUANTIZE,
  and the other take drops its stem on the same beat. The pad blinks until then. Other stems you press meanwhile join
  it, and pressing the pad again calls the launch off. The stem the other take gave up stays off.
- **With SHIFT**, the other takes keep the stem, so two takes can play the same one. To choose a take's
  stems before the audience hears it, turn CUE on first.

A take on MAIN that isn't split can't drop a stem, so it plays on whole. A message tells you which one. Launching
a whole take doesn't take stems from the others.

NUDGE − undoes a swap, with everything that came in on the same beat. If the swap launched a take, NUDGE − also takes it
off MAIN, on the LAUNCH QUANTIZE. You can't launch a take from this page while another one records. STOP calls off the
launches that wait. The stems still change.

A take can be split once it is recorded, up to 64 seconds of it. With all four stems on and at
full level you hear the recording itself. The other knobs, the variations and the effects work on the stems that are on.
Snapshots and sessions keep the stems and their levels, and NUDGE − takes back a change to them.

The stems of a take need four times its memory. If there isn't enough, Rephrase forgets the oldest undo steps first.
A split take is five times as large on the stick.

## Effects

A take can have up to three effects in a row, and MAIN has one more for everything Rephrase plays there. Times follow
the tempo.

### The FX page

Press **FX** to open the page for the selected take. It shows the take's three effects in the order they play, and
MAIN's effect apart from them at the right. Press **BAR 1**, **2** or **3**, or tap an effect, to put it on the knobs.
**BAR 4** is MAIN's. A place without an effect says EMPTY: choose it and turn knob 1 to add one. The pads [select a take](#select-a-take-without-launching-it)
without launching it while the page is open. Tap MUTE to launch takes from here. FX or BACK closes it.

The waveform over the take's effects is the part that goes round. The gray one, DRY, is the take as it was recorded, and
the violet one behind it, WET, is what its effects make of it. So plain violet is what they add, and plain gray is what
they take away. WET fills in as the take plays, so a change shows once the
line has passed. It follows FILTER too, but not LEVEL.

MAIN has a waveform of its own over its effect: its last 16 beats, gray before the effect and green after it.
The line writes over the 16 beats before, which are dim ahead of it.

Each effect has a picture of what its knobs do to the sound, with a bar under it for the amount. The gray part is the
sound that comes in, and the colored part is what the effect makes of it:

- ECHO, REVERB, WASH and REPEAT show a hit and what follows it. An echo's left side is above the middle and its right side
  below.
- DUCKER shows the volume over one round, with a line that moves with the beat.
- CHORUS, FLANGER and PHASER show their sweep. The line moves at its speed, not at its exact place.
- DRIVE and LO-FI show a wave and how they bend it.
- EQ shows the level from low to high notes. COMP shows the level that comes out for each level that goes in.

Knob 1 picks the effect, and knob 6 sets how much of it you hear, except for MAIN's, which follows FX LEVEL. The knobs between them depend on the effect:

| Effect | 2 | 3 | 4 | 5 |
|---|---|---|---|---|
| ECHO | TIME, ⅛ to 1 beat | FEEDBACK | TONE | PING-PONG |
| REVERB | DECAY | TONE | PRE-DELAY | WIDTH |
| DUCKER | RATE, ¼ to 4 beats | ATTACK, before the beat | RELEASE | CURVE |
| CHORUS | SPEED | DEPTH | WIDTH | |
| FLANGER | RATE, ½ to 32 beats | DEPTH | FEEDBACK | DELAY |
| PHASER | RATE, ½ to 32 beats | DEPTH | FEEDBACK | CENTER |
| DRIVE | DRIVE | TONE | LEVEL | |
| LO-FI | BITS | REDUCE, for fewer samples | TONE | |
| EQ | LOW | MID | HIGH | MID FREQ |
| COMP | THRESHOLD | RATIO | ATTACK | RELEASE |
| WASH | CUT, 200 Hz to 2 kHz | RESONANCE | DECAY, 2 to 60 s | |
| REPEAT, on MAIN only | SIZE, ⅛ to 1 beat | | | |

REVERB takes no lows in, so kicks and basses stay dry. A longer DECAY does not make it louder.

Hold SHIFT while turning for the smallest step. Tap a knob's name or value to put it back to its start. On EFFECT, that
takes the effect off. A take needs to be recorded before its effects can be set.

Echoes and reverb ring on when the take leaves MAIN or another
take replaces it, on up to four takes at once. A take's effects are saved with it in sessions and snapshots, and NUDGE − undoes a change to them.
A take recorded on an empty pad starts without effects.

### MAIN's effect

The header always shows which effect it is and how much of it you hear. The name lights up while it is on.

- **SHIFT + FX** goes to the next of ECHO, REVERB, REPEAT, DUCKER and WASH. Knob 1 on the FX page picks one too.
- **The touch strip** plays it. Touch the strip to turn it on, and slide for more or less. It starts at the height you
  touch, wherever FX LEVEL is. When you let go, the effect goes back to how FX ON and FX LEVEL have it.
  Until you touch it, the strip's lights show FX LEVEL: dim while the effect is off, bright while it is on.
- **FX ON** turns it on, and flashes while it is on. Press it again to turn it off. Echoes, reverb and WASH ring out.
- **FX LEVEL** sets how much of it you hear. All five share it. Knob 6 shows the level but does not change it.

REPEAT plays the last part of a beat over and over while it is on. When you turn it off, the takes are where they
would have been without it. Turn FX LEVEL all the way up to hear the repeat alone. DUCKER dips the sound in time with the
beat, at the RATE you set.

WASH builds tension as you turn it up. A high-pass takes the low end out, and what is left goes into a large reverb that
rings longer and longer. When you turn WASH off, the tail fades within two seconds. It works on a take too.

The amount does the whole move, and the knobs set where it ends up at 100%. CUT is how high the high-pass goes, 700 Hz
unless you change it. RESONANCE is how much the sound stands out there, from none at 0% to a clear sweep. DECAY is how
long the reverb rings, a minute unless you change it.

The effect works on what Rephrase plays on MAIN, not on the decks. You hear it in PHONES too, and a recording from
MAIN includes it. Its knobs are on the FX page. Rephrase remembers them for next time, whichever session you load, but it
always starts with the effect off.

### Loop MAIN

Hold a part of what Rephrase plays on MAIN and let it go round, to build tension or to stretch a moment. Press
**BAR 4** to open view D.

The view shows MAIN's waveform over 16 beats, four bars, with a line where MAIN is. The 16 pads are those beats, a
bar on each row from the top row down, and the white pad moves along with the music. What is ahead of the line is dimmer: it is from the
four bars before. The top left pad is the first beat of the bar MAIN starts playing in. The count starts there again with
each snapshot or drop.

- **Tap a pad for IN, then one for OUT.** The loop goes from the first beat to the last, both included. Tap the same pad
  twice to loop one beat.
- **It starts at once** when those beats have just gone by. If the OUT is still to come, MAIN plays on up to it and the
  loop starts there. Its pads blink until then.
- **Tap another pad** while it loops to move the end that is nearest, IN or OUT. It moves as you let go of the pad.
- **Hold a pad and press another** to loop from one to the other, whatever looped before. Keep the first one held to try
  other ends.
- **The loop keeps playing while you change it.** It goes on from the beat you hear, so a longer loop runs straight on
  into its new beats. A loop under a beat comes back on the beat when you make it longer. If the new loop starts on a
  beat still to come, the one you hear goes on until that has played, and the view says so.
- **EXIT LOOP** on the screen lets go of the loop on the next bar, or where LAUNCH QUANTIZE is set. It flashes until
  then, and the view counts down to it. Press again before then to keep the loop. Moving or resizing it keeps it too.
  Your pads carry on as they were, in time, so there is no need for a snapshot.

BAR 4 only opens the view. The loop goes on when you leave it.

Every other view and page shows that MAIN loops. Under the mode at the top right, an orange bar has the loop's length
and fills as the loop goes round. The lines that move in the takes turn orange too: the takes go on in time, but you
hear the loop. BAR 4 flashes slowly until you open view D or the loop is over, except on the FX page.

You can touch the beats on the screen too. Two knobs shape the loop:

| Knob | What it does |
|---|---|
| 1, LENGTH | Halves or doubles the loop, from 1/8 beat to 16 beats. |
| 2, MOVE | Moves the loop a beat a click. It always starts on a beat |

Both work while a loop is on. Touch LENGTH's value to put it back to one bar.

While it loops, the waveform stays still and the pads show both places at once:

| Pad | What it is |
|---|---|
| Dim blue | A beat you can press |
| Dim orange | In the loop |
| Bright orange | The beat of the loop you hear |
| White | Where MAIN would be without the loop |

When both are on the same beat, its pad is white, then orange. The two lines on the waveform have the same colours. The takes run on underneath without being heard, so when you let go they are where they would
have been. A take you launch meanwhile is not heard until you let go either, which is a way to set up what comes next.

A drop, a snapshot and STOP all end the loop. A snapshot remembers which beats were looped, never the sound. When you play
that snapshot, its loop starts once those beats of its own takes have played. A snapshot stored without a loop plays without
one. An arrangement does not record loops, and undo does not change the loop that plays.

The loop holds what Rephrase plays, not the decks. MAIN's effect plays over it, and a recording from MAIN catches both.
To keep a loop as a take, turn INPUT to MAIN and leave LENGTH on LOOP. A loop of 2, 4, 8 or 16 beats is taken whole,
from its IN.
With any other length the take has LENGTH's fallback, 4 beats to begin with, and starts on your GRID.
While a loop is on, the box at the top right shows its length on every page. The word REPEAT next to MODE blinks
slowly, or fast while the loop waits to start or to let go.

## Sessions

A session is the 16 pads saved to the USB stick: each take's audio and its knobs, and the snapshots and the arrangement with
their takes. Rephrase starts with empty pads, and you load a session when you want one back.

Press **PROJECT** to open the PROJECT page. At the left are three buttons: **NEW**, **SAVE NEW** and **SAVE OVER**. At the
right are the saved sessions, the last one you saved or loaded first, each with how many takes are on its pads and its tracks, or the name you gave it.
The one you last saved or loaded is green. An asterisk after PROJECT means that something has changed since then.

Tap a button to use it. Tap a session to choose it, then **LOAD**, **RENAME** or **DELETE** under the list. SELECT goes
through the three buttons and then the sessions, and its push presses the button or loads the session.

- **NEW** starts a new session: the pads, the snapshots and the arrangement are emptied, and MAIN goes silent. When something
  has changed since you last saved or loaded, Rephrase asks first. **NUDGE −** brings everything back, and nothing
  changes on the stick. The page closes and the view is back.
- **SAVE NEW**, which SELECT is on when the page opens, saves the pads as a new session. The button shows the number it
  gets. The pads keep playing while it saves, and the top right shows how far it got. Only the takes that are not on the
  stick yet are written, so saving often stays quick.
- **SAVE OVER** replaces the session you last saved or loaded with the pads. The button shows its number, and is grey when
  there is none. Rephrase asks first.
  Tap SAVE OVER on the screen, or turn SELECT to it and push, to go ahead. CANCEL or BACK changes nothing. This cannot
  be undone. The old session stays on the stick until the new one is complete, so the stick needs room for the new takes
  as well.
- **LOAD** opens a session: its takes replace the pads, stopped, and its snapshots and arrangement replace yours. The page closes once it is loaded. Loading counts as one edit, so
  **NUDGE −** brings back the pads you had. If Rephrase says SOME TAKES ARE DAMAGED, it loaded the rest. SAVE OVER is
  then not offered for that session, so nothing in it is lost. Use SAVE NEW.
- **RENAME**, or SHIFT + a push, gives a session a name. It works on SAVE OVER's session too. SHIFT + holding the push for a second deletes it from the
  stick, and **DELETE** does the same after asking. This cannot be undone.

RENAME opens a keyboard on the screen. Tap the keys, or turn SELECT and push. The first letter is a capital. CAPS turns
capitals on and off, and the keys are capitals while you hold SHIFT. DONE keeps the name, CANCEL or BACK leaves it as it was. A
name has up to 40 characters. Clear it to see the tracks again. SAVE OVER keeps the name, and SAVE NEW never asks for
one.

Saving waits while a take records, and Rephrase does not quit or go to standby until a save, a rename or a delete is
done. The pads, the
knobs and NUDGE still work with the page open. BACK or PROJECT closes it.

Up to 9999 sessions fit, in the `sessions` folder of Rephrase's data folder on the stick. Each has a folder of its own,
and their takes are together in `takes`. Sessions share the takes they have in common, and a take is deleted with the last
session that has it. To back your sessions up, copy the whole `sessions` folder. If a session on the stick cannot be read,
Rephrase deletes no shared takes until that session is repaired or deleted.

You can replace a take or a stem on the stick with your own WAV file of the same name. It must be stereo, at the
sample rate of the file it replaces, and 16, 24 or 32-bit, or 32-bit float. A stem must also be exactly as long as its
take. Otherwise the take loads without its stems. SAVE writes the file again as 32-bit float.

A session from before v0.18.0 keeps its takes in its own folder and loads as before. The first SAVE NEW after loading one
writes all its takes, and the next saves share them.

## Screen

Without SHIFT, press **BAR 1** to **BAR 4**, or tap **A** to **D** in Rephrase's own tile, top right. Only A and the
sampling page have the tile, so leave the others with a BAR key. On the [FX page](#the-fx-page) the BAR keys pick an effect
instead. The lit BAR key shows the view, and the small lamps above
the keys show the [snapshot page](#snapshots). Rephrase starts on view B the first time, then on the view you left, behind the [start page](#the-start-page).

**BACK** returns to the page you were on before: the previous view, the sampling page, or the view under PROJECT, the snapshots, the settings,
the SLICE and Regroove pages, the stem page, the FX page or the arranger page. Pressing the open
page's own key shows the view again. Only that key is lit. **HOME** closes every page, the sampling page too, and shows
the view you used last. **SHIFT + HOME** opens the [start page](#the-start-page), and holding HOME opens the [settings](#settings).

The header is the same in every view. From the left, it shows whether Rephrase is playing, stopped,
paused or about to start, the bar and the beat (dim while it is stopped, as they follow the master), the master's tempo or the own clock's, the deck the input follows and
whether CUE is on. The box on the right reads PERFORM or SAMPLING, or TRACK in violet while the pads only select. SAMPLING is
filled red. In C, an orange box on the lane of each deck in a loop reads **LOOP** and how many beats it is. It reads LOOP
alone until Rephrase knows the length. The loop itself is orange on the lane once Rephrase knows where it starts. MAIN's
lane shows MAIN's loop the same way.
The bar is Rephrase's own count of the master's bars
since it started following them, not the bar of the master's track. The beat is the master's beat in the
bar.

In A and on the sampling page, four deck tiles sit under it: the deck's number, its tempo, **M** for the tempo master or SYNC, and
four thin segments for the beat in the bar. They light while the deck plays, red on the first beat
and white on the others, or green while the deck is on air.
A deck in a loop shows **LOOP** and its beats in orange, in place of M or SYNC. The deck the input follows is framed in red. The fifth tile is Rephrase's own number on Pro DJ Link, or
why it has none.

| View | What to look for |
|---|---|
| A · Sequence | Everything you hear, from where it starts together to where it does again. Tap a take row to select it. |
| B · Pads | Large pads with take names, lengths, waveforms and progress, and the snapshots on the step keys. Tap a pad to select it, or a snapshot to do what its step key does. |
| C · Grid | The decks that play, the takes you hear and MAIN under each other on the master's bars. Tap a deck to pick it as the input, or a take's line to select it. |
| D · Loop | The 16 beats MAIN goes round in, on the pads, to [loop a part of them](#loop-main). |

B shows the pads as they are on the panel. A pad on MAIN is green, with a line where its take plays. A recording fills
up in red, and a pad in white outlines is not on MAIN. Under them are the 16 snapshots of the page on the step keys. Each has
a small map of the pads: green stays on MAIN, white would come in, and dark red would go out. The one you are on has a
white frame, and the one armed blinks in amber, with the beats left until it switches in at the right. The marks beside
SNAPSHOTS are the four pages: the white one is on the step keys, and a brighter outline means the page holds some. Tap one
to change the page.

Each pad shows the whole take. When it plays only a part of it, that part is lit between two lines and the rest is dim,
as over the waveform on SLICE.

C has a tall lane for each deck that is live: the ones the mixer has on air, or every deck that plays when the mixer does
not say. A deck that plays but is not on air yet is a thin dim lane. Below them, each take on MAIN or about to be, and the selected one, is a line with
its number and title, cut where its loop starts again. The round that plays is bright, a round that is still to come in is amber and a recording is red.
MAIN is at the bottom. LINE IN has a lane at the top while it is the input.

A and C show up to eight take rows, in pad order. With more takes, the rows go first to the selected one,
then to those recording or armed, then to those you hear. "N HIDDEN" at the top right counts
the rest. The SLICE, Regroove, FX and stem pages show the selected take's number, BPM and name at the top.
The BPM is the one the take was recorded at, and stays the same when the master's tempo
changes.

On a pad the number and the length stay in the top corners. On a big pad the name sits between them, and what the
take waits for is over its waveform. A long name is cut with "...", but its BPM and number stay at the end. On the selected
pad it scrolls instead. The selected take has a thick white frame, and on the other views its number is on white.

The waveforms are coloured by what you hear, as in rekordbox: red for the lows, green for the middle and blue for the highs. A kick is
red, a hat is blue, and a kick with a clap turns nearly white. LINE IN, MAIN, the players' tracks and the take on the
SLICE and Regroove pages use these colours, and so do the takes and the sampling page. On the stem page each waveform
has its stem's colour instead.

**WAVEFORM** in the Settings changes how they are coloured, as on the players:

- **RGB** is the one above.
- **3-BAND** draws the lows in blue, the mids in amber over them and the highs in white in front. Where the lows and
  the mids overlap, they are brown.
- **SOLID** draws each waveform in one colour: LINE IN in white, MAIN in green, the players' tracks in blue. A take is
  green on MAIN and white off it.

When the player's rekordbox export is readable, Rephrase can show title and artist. With track analysis
available, the track's waveform extends ahead of the playhead. It is plain blue when rekordbox saved no colours for it.

In C each waveform has its name on it.

A stands still while the white line crosses it, then starts over. Its length, at the top right, is how long the takes on
MAIN need to all start together again: 4 bars at least and 16 at most, or the longest take when they never line up in
that time. Each take has a row with its loops one after the other, and the loop you hear is lit. An amber block shows
where a waiting take will start. A red one shows where a recording starts and ends, and fills as it goes. At the right
is how long you have heard the take the same way on MAIN. While paused, the line stays where it was.

**PAD BRIGHTNESS** in the Settings dims all the lamps for a dark booth: NORMAL, or DIM 1 to 3, each darker
than the one before. It starts at NORMAL and changes at once.

IN measures LINE IN, and turns cyan while you monitor it. OUT measures Rephrase's MAIN mix.

The network address and the version are at the top of the Settings page. The processor, memory and temperature
readings are in its [SYSTEM group](#system).

The **SELECT** knob follows the view:

- On view B it goes through the four pages of snapshots, as SHIFT + BAR 1 to 4 do.
- On view C it zooms the timeline, in to the right and out to the left. The span goes from a quarter to four times the
  one set in Settings, between 1 and 16 bars. Push the knob to go back to the span in Settings.
- In SAMPLING it moves the window on [the track](#take-it-straight-from-the-track). With LINE IN it does nothing.
- On views A and D it does nothing.

On the start page, in the settings, the projects and the snapshots page it moves through the choices, and a push takes one.

### Pad colours

| Appearance | Meaning |
|---|---|
| Dark | Empty |
| Blinking red | Armed |
| Solid red | Recording |
| Dim blue | Recorded and stopped |
| Green | Playing, in PHONES alone while CUE is on |
| Fast flash | Waiting to start or stop |

On the screen, a white line with a small handle on top shows where a sound plays. Only a take you hear has one, a stopped or paused take has none.

## Things to try

### Tease the incoming track, then drop it

Catch the incoming track's drums and vocal with SHIFT + REC. As the outgoing track winds
down, press STRIP HOLD. Press the two new pads, and press the old one to take it out. Slide up the strip to wash the
old take away, and press STRIP HOLD again just before the downbeat.

### Keep the outgoing track's percussion

Catch eight beats of percussion from the outgoing deck. Mix in the
next track. Switch to performing, turn FILTER right to thin out the kick, then launch the pad on a
downbeat. The new master sets the pace.

### Turn a vocal into a fill

Record four beats. In performing mode, shorten LENGTH to one beat and turn START to find a syllable.
Try ½ or ¼ beat for the last part of the bar. Tap LENGTH and START to return to the full phrase.

### Build the next part while MAIN goes on

Press SCENE. MAIN loops what it was playing. Launch the new takes, swap a stem and shape the filters until it sounds
right in the headphones. Store it on a step key if you want to keep it. Press SCENE again just before the bar, and
the audience hears it all at once.

### Compare two takes without sending either to MAIN

Record the same passage on two empty pads with different OFFSET values. Press SCENE to
turn CUE on, and switch between the takes. Listen against LINE IN with the input monitor on. Use POSITION
for small corrections to one take and OFFSET to change where future recordings are cut.

## Settings

Hold **HOME** for half a second. Turn SELECT to browse, push to edit, turn to change the value and push
again to keep it. BACK cancels an edit. HOME or BACK leaves the page. Everything else on the panel keeps working
while it is open. A key that opens a page or a view leaves the settings for it.

You can also touch the screen. The groups are at the left. Touch one to see its settings, then touch a choice, or
**-** and **+** next to a value, to set it at once. SELECT goes through the settings of all the groups in turn.

The last group, **CONTROLS**, is a reminder of the panel:

- **PAGES** has every view and page with the key that opens it. Touch one to go there, or turn SELECT to it and push.
  BACK returns to the list.
- **SHORTCUTS** lists the keys you press together and the keys you hold. Scroll it with a finger or SELECT.

At the bottom, a line says what the chosen setting does. It also says when a change waits for the next start.
Settings are written to `rephrase.conf` on the USB stick.

### Playing

| Setting | Choices or starting value |
|---|---|
| LAUNCH QUANTIZE | 1 BEAT, 1 BAR, 2 BARS or 4 BARS. Starts at 1 BAR. |
| CUE QUANTIZE | OFF lets takes start and stop as you press while CUE is on, in time. ON makes them wait for LAUNCH QUANTIZE. Starts at OFF. |
| TEMPO MATCH | NORMAL or HALF/DOUBLE. Starts at NORMAL. |
| PITCH RANGE | 1–24 semitones in either direction. Starts at 12. |

### Takes

| Setting | Choices or starting value |
|---|---|
| TAKE NAME | Starts with `{title} {bpm} {n}`. Choose a preset or edit the template on USB. |
| WARP | REPITCH or SLICE, for new takes. Starts at REPITCH. |
| MARKER | 1/4, 1/2 or 1 BEAT, for new takes. Starts at 1/2 BEAT. |
| SLICE GAP | SILENCE, LOOP or PING-PONG, for new takes. Starts at SILENCE. |
| STEMS AHEAD | OFF or ON. ON [splits each new take ahead of time](#split-takes-ahead-of-time). Starts at OFF. |

### Sound

These take effect the next time you start Rephrase.

| Setting | Choices or starting value |
|---|---|
| OUTPUT 2 | MASTER mirrors MAIN, THRU passes LINE IN through, KEEP leaves the switch as it was. Starts at MASTER. |
| AUDIO PERIOD | 64, 128, 256 or 512 frames. Starts at 64 on the DJS-1000. |
| AUDIO PERIODS | 2–8 periods. Starts at 2. Larger buffers add latency. |

### Screen

| Setting | Choices or starting value |
|---|---|
| WAVEFORM | SOLID, RGB or 3-BAND. Starts at RGB. |
| SELECTED TAKE | ON keeps a row for the selected take on views A and C, OFF shows only what you hear or are about to. Starts at ON. |
| PAD BRIGHTNESS | NORMAL, or DIM 1 to DIM 3 for a dark booth. Starts at NORMAL. |
| TIMELINE BACK / TIMELINE AHEAD | 1–16 bars each. Starts at 4 bars back and 8 ahead. |

### MIDI settings

| Setting | Choices or starting value |
|---|---|
| MIDI SYNC | What DIN sends in time with MAIN: OFF, CLOCK or + BEATS. See [MIDI](#midi). Starts at OFF. |
| SYNC SOURCE | What sets the tempo while SYNC is lit: PRO DJ LINK, the players' tempo master, or MIDI CLOCK. See [Follow a MIDI clock](#follow-a-midi-clock). Starts at PRO DJ LINK. |
| MIDI MAPPING | `midi-map.txt` or OFF. Takes effect at the next start. |

### System

| Setting | Choices or starting value |
|---|---|
| LOG FILE | OFF by default. Turn on to write diagnostics under `data/rephrase/logs/`. Takes effect at the next start. |

Under it are the readings of the unit: processor, audio, memory, screen, audio dropouts and temperature. The line on
a bar marks the highest value. A reading turns amber when it gets high.

### Other settings

The stick also remembers the last view and the monitor switch.
To change **INPUT MONITOR**, tap the IN meter on view C or use SHIFT + SAMPLING.
To set recording defaults, edit `take_length`, `take_grid` and `take_offset_ms` in `rephrase.conf`.
They start at 4 beats, 4 beats and 0 ms. Use one lowercase `key=value` per line.

For custom names, set `take_name` using `{title}`, `{bpm}`, `{len}`, `{n}`, `{deck}`, `{id}` and `{drive}`.
The counter starts over each session. The title falls back to `take`. The last two fields identify
the rekordbox track and the player holding the media.

## MIDI

Rephrase can send MIDI when you select an input or change transport state. Copy the
[example map](../resources/midi/midi-map.example.txt) to `data/rephrase/midi-map.txt`
and adapt it to your receiving device. Restart Rephrase to load it.

```text
input.select  cc  channel=16 controller=102 value=arg-1 out=din
```

Choosing deck 2 sends CC 102 with value 1 on MIDI channel 16 over DIN. In MASTER mode the mapping
also follows changes of tempo master among players 1–4. Your external device has to interpret that
message and switch the audio route. Rephrase itself doesn't need it, as a deck's takes come from its track. Other actions are `play` and `stop`. The example file lists
control change, note and program change syntax and the available outputs.

### Clock from another device

With **SYNC SOURCE** on MIDI CLOCK, Rephrase follows the clock of a device on DIN or USB. See
[Follow a MIDI clock](#follow-a-midi-clock). You can use it together with MIDI SYNC, for example to lead a BufferBox
from a groovebox. A device that sends the received clock back to Rephrase shouldn't be connected to both.

### In time with MAIN

**MIDI SYNC** in the settings keeps a device on the DIN output in time with MAIN.

| Choice | What it sends |
|---|---|
| CLOCK | The MIDI clock at the current tempo. Start on the first beat MAIN plays, stop when it stops or pauses. |
| + BEATS | The same, and the beats of MAIN's round of 16 as notes 0–15 on channel 16. CC 103 gives the round's length before each note 0. |

Choose + BEATS for a BufferBox. Its pads then stand for the same beats as the pads of view D.
When a snapshot or a drop starts MAIN's round again, the BufferBox starts again with it.
The two loops stay apart: a loop on the BufferBox changes nothing on MAIN, and the other way around.

## Preview limits

- Rephrase doesn't detect beats from LINE IN. It needs a tempo master sending beats over LINK, or
  [a tapped tempo](#use-it-without-cdjs) or [a MIDI clock](#follow-a-midi-clock) when there is no player.
- You can pick players 1–4 directly. MASTER follows the network tempo master. Players 5 and 6 need
  LINE IN.
- There is no key lock for held sounds. A take either changes pitch with the tempo or plays in slices.
- Sessions are saved on the stick but there is no export of a single take yet.

## Troubleshooting

| What you see or hear | What to check |
|---|---|
| NO CABLE, LINK WAITS or ADDRESS... | Check LINK and the switch. Connecting can take about 15 seconds. |
| NO BEATS | Check INPUT and start the selected deck. |
| TOO SHORT | There isn't enough audio in memory yet. Wait or choose a shorter length. |
| TOO SOON | The deck hasn't played for the requested duration. Let it play through another boundary. |
| THE CHOSEN BARS ARE GONE | The bars you picked by touching the waveform are too old now. Touch it again to pick others. |
| WAIT, TAKE 3 STOPS | A split take is about to start or stop. Press MODE again once it has. |
| IN moves but you hear nothing | Turn on the input monitor with SHIFT + SAMPLING. |
| An empty pad starts a recording | Press it again to cancel, and turn SAMPLING off. |
| You hear a take but OUT doesn't show it | Turn CUE off with SCENE. |
| The wrong track was recorded | Check the deck in INPUT. On LINE IN, check the mixer send. |
| No waveform ahead of the playhead | Check whether the player's media has a readable rekordbox export with analysis. |
| NO REKORDBOX TRACK ON THE DECK | The track isn't from a rekordbox stick or card. Connect the deck to LINE IN and turn INPUT to LINE IN to record it. |
| REKORDBOX HAS NO BEATS FOR IT | Analyze the track in rekordbox and export it again. |
| THE TRACK CANNOT BE READ | Check that the drive is still in, and that the file is an MP3, WAV, AIFF or FLAC. |
| STEMS NEED A COMPUTER | Set `stems_host` as in [Connect a computer](#connect-a-computer) and start Rephrase again. |
| NO STEMS COMPUTER AT... | Check that the computer is on, that its service runs, and that its firewall lets the unit in. |
| UPDATE STEMD TO SPLIT TAKES AHEAD | Update djs1000-stems on the computer, or turn STEMS AHEAD off. SHIFT + a pad still works. |
| STEMD IS SET NOT TO SPLIT AHEAD | Start it without `--ahead-mb 0`, or turn STEMS AHEAD off. Then start Rephrase again. |
| THE STEMS COMPUTER SAYS WRONG TOKEN | Use the same token in `stems_token` and on the computer. |
| A loop drifts against the mix | Check that SYNC is lit, and that the input deck and tempo master are synced. POSITION adjusts a fixed offset. |

When you're finished, **SHIFT + BACK** returns to the start menu. **POWER** requests standby.
Both end the session and clear the takes.

The USB light is on while Rephrase uses the stick, and flashes while it writes to it. Don't pull the stick out then.
Press **USB STOP** first, or **POWER** and wait for the unit to go off. Both write what is left.

After **USB STOP**, wait for `YOU CAN TAKE THE STICK OUT` and for the light to go off. If the session isn't saved, the
first press says so and a second one within five seconds goes on. While a take or the arrangement records, USB STOP
asks you to wait. The takes keep playing, but nothing can be saved until you press **USB STOP** again to use the stick.
Once the stick is out, Rephrase closes and the official software starts. With an older start menu, only **POWER**
releases the stick, and USB STOP says so.
