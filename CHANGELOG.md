# Changelog

Newest first. A release is a tagged commit.

## v0.21.0

Each take's stems now have levels of their own, and the waveform shows the stems you hear. Decks are always sampled from
their track, and LINE IN is a choice on INPUT for everything else.

### Compatibility changes

- On the stem page with no stem chosen, a pad selects its take instead of starting or stopping it. Tap MUTE to start and stop takes there.
- On the stem page, knobs 1 to 4 set the stems instead of the take's usual settings.
- INPUT on MASTER or a deck always takes from the deck's track, never from LINE IN. When the track can't be read, the page says why and a pad takes nothing.
- INPUT has LINE IN between deck 4 and LIBRARY. Turn to it for a deck that can't be read, such as one that streams.
- The CAPTURE setting is gone, and so is the DIRECT label in the header.
- LINE IN is cut on the tempo master's bars, or on Rephrase's own clock without one. It no longer waits for players that left.
- With SYNC SOURCE on MIDI CLOCK, INPUT on MASTER takes from the tempo master's track. Turn to LINE IN to record on the device's beats.
- With INPUT on MAIN or a take, a pad or REC on the sampling page takes what just played, in the window. It no longer records the next bars.
- The header no longer shows the input deck's loop. The decks show their own.

### Sampling

- INPUT picks any of the four decks, and their tracks are opened ahead.
- Without players, INPUT starts on LINE IN. It goes to MASTER when the first player comes, unless you turned it before.
- View C shows LINE IN at the top while it is the input.
- With INPUT on MAIN or a take, the sampling page has one window on what just played. SELECT, WINDOW, JUMP or a touch moves it back, and PHONES go round it.
- A cyan line shows where PHONES are in a window you moved.
- LIBRARY has a SEARCH for titles and artists, over ALL TRACKS.
- Lines in LIBRARY show what each open folder holds, and its title row shows the path to where you are.
- A long name in LIBRARY scrolls while SELECT is on it.

### Stems

- Knobs 1 to 4 on the stem page are the levels of the selected take's drums, bass, vocals and other. All the way down is off.
- A tap on a level on the screen mutes that stem, and a second tap brings it back where it was.
- SLICE and Regroove show and name the stems you hear, with the whole take dim behind them. DRY on the FX page does too.
- Snapshots, sessions and arrangements keep the levels.

### Screen

- A short animation plays while Rephrase starts.
- Rephrase has its own icon in the start menu.
- View C shows the loop of each deck, and MAIN's, in orange on its lane.
- The waveform of SLICE and Regroove is ready sooner when you go to another take.
- The waveform on the start page is closer, two bars on each side of now, scrolls evenly and shows the input's loop.
- While LINK is still connecting, the start page says so and LINK WAITS is amber. Rephrase's number shows once it is settled.
- NO CABLE is grey when nothing was ever plugged into LINK, and amber when the cable comes out.
- The USB light is on while Rephrase uses the stick, and flashes while it writes a session or a WAV.
- USB STOP releases the stick, so it can be taken out while the unit is on. Rephrase closes once it is out.
- BAR and the tempo are the size of the rest of the header. BAR is dim while Rephrase is stopped, and has room for more
  than 999 bars.

### Fixes

- With INPUT on MAIN or a take, PHONES play it on the sampling page, and not LINE IN.
- With INPUT on a take, its waveform shows.

## v0.20.0

You can now sample any track on a rekordbox stick, even when no deck is playing it.

### Compatibility changes

- INPUT has LIBRARY between the decks and MAIN, so MAIN and the takes are one step further on the knob.

### Sampling

- With INPUT on LIBRARY, SELECT opens the tracks and playlists of every drive in the players and of the unit's own stick.
- Push SELECT to go into a drive, a folder or a playlist, and press BACK to go out. SHIFT turns six rows at a time.
- The track you pick gets the same window as DIRECT, and PHONES go round it in time with the tempo master.

### Sessions

- A session also loads takes and stems you replaced on the stick with 16, 24 or 32-bit WAV files.

### Fixes

- With DIRECT, turning INPUT down from MAIN no longer lands on deck 4.

## v0.19.0

When takes are read from the deck's track, you now see, hear and pick exactly the bars you take, without LINE IN.

### Compatibility changes

- With DIRECT, a pad on the sampling page takes the bars in the window, the ones playing now, instead of the next ones. SHIFT and a pad take the same bars.
- With DIRECT, the input monitor plays the deck's track in PHONES instead of LINE IN.

### Sampling

- With DIRECT, the sampling page has one window on the track. It follows the deck, and SELECT or a touch moves it anywhere in the track.
- Knob 5, WINDOW, moves the window too and shows the bar it starts on. Knob 6, JUMP, moves it by 32 beats.
- With DIRECT, OFFSET is no longer on the knobs, as it does nothing there.
- The selected take's name is no longer above knob 5, where it looked like a setting.
- A strip under the waveform shows the whole track, with the window and the deck on it.
- PHONES go round the window once you move it, in time with the deck.
- The header says DIRECT in blue or LINE IN above the input deck, for where its takes come from.

## v0.18.0

Saving is quicker once your takes are on the stick, because sessions now share them.

### Compatibility changes

- An older Rephrase cannot open a session saved by this one. It says the session is from a newer Rephrase and leaves it as it is.

### Sessions

- SAVE NEW and SAVE OVER write only the takes that are not on the stick yet.
- Sessions that have a take in common share it, so they need less room. Deleting one leaves what the others use.

## v0.17.0

Rephrase now comes as a ZIP that is easier to put on a stick, with or without the start menu that DriftOS and DriftMix use.

### Installing

- The ZIP with the bootloader has all a new stick needs: copy what is in it to the root of the stick.
- On a stick that has the SP-16 bootloader, put the ZIP without it in the `updates` folder and the menu installs it.
- New sticks keep sessions in `data/rephrase`. A stick with a `rephrase-data` folder keeps using that one.

## v0.16.0

New views to work from, a page for sampling, and the arrangement has its own page on PATTERN. The settings list every page
with its key, and the screen takes about half the processor time it did.

### Compatibility changes

- PATTERN opens the arranger page. SHIFT + PATTERN plays and stops the arrangement, and REC on the page records it.
- BAR 4 shows the loop of MAIN as view D, in place of the arrangement. It no longer starts a loop or lets go of one: use the pads and EXIT LOOP.
- MODE and SHIFT + MODE no longer control the loop. MODE picks a random variation on HOT SLICE and a random mix on the stem page.
- SHIFT + a free pad keeps the bars that just played on the sampling page only. SHIFT + REC keeps them from anywhere.
- On the sampling page, a pad with a take plays or stops it. To record over it, hold REC and press the pad.
- A stopped take and a stored snapshot light dim blue instead of white.
- The browse knob no longer picks decks and takes, and does not need SHIFT to zoom. It zooms view C and turns the snapshot pages on view B.
- MUTE turns TRACK on and off, where the pads select a take without launching it.
- SCENE turns CUE on and off instead of MUTE. The snapshots' page opens with a tap on SNAPSHOTS on view B.
- On the FX and SLICE pages the pads select a take instead of launching it, until you tap MUTE.
- On HOT SLICE, hold MUTE instead of SHIFT to pick another take.
- The REGROOVE button on the SLICE page is gone. The HOT SLICE key opens the variations.
- On the FX page BAR 1 to 3 choose the take's effects and BAR 4 MAIN's, so leave the page with FX or BACK.
- SAMPLING opens a page of its own instead of a view. A BAR key or another page leaves it.
- The large pads are on view B and the decks on view C. The first view is B until you pick another.
- Rephrase always opens ready to perform. It no longer comes back in SAMPLING.
- The timeline starts at 8 bars ahead instead of 4, unless you set it yourself.
- SYNC SOURCE in the settings takes the place of MIDI CLOCK IN: the players' tempo master, or the MIDI clock.
- The own clock stands still while nothing plays, and starts on beat 1 with the next take.
- EXIT LOOP lets go of MAIN's loop on the next bar, and flashes until then.
- The CLOCK+BEATS choice of MIDI SYNC is called + BEATS.
- In CUE, takes, snapshots and STOP take effect as you press and stay in time. CUE QUANTIZE in the settings makes them wait.
- PROJECT lists the sessions you used last first, and closes once a session is loaded or started.
- In CUE, STOP again once PHONES is silent turns CUE off and stops MAIN.

### Views

- Rephrase opens on a start page that leads to sampling, the sessions you used last and the settings. SHIFT + HOME brings it back.
- View A shows the whole sequence of what you hear, standing still, with the loops of each take one after the other.
- View B has bigger pads that show the whole take, with the part that plays lit between two lines. The decks and MAIN's waveform are no longer on it.
- On view B only a take you hear has a line that moves, so nothing moves while Rephrase is stopped or paused.
- View C is one grid: the decks that are live, the takes you hear by title and cut at their loops, and MAIN, on the same bars. It counts the takes that do not fit.
- View D is MAIN's loop over the whole width, with large keys for its 16 beats.
- On view D, hold a pad and press another to loop from one to the other. A single pad moves the nearest end as you let go.
- MAIN's loop keeps playing while you move or resize it, and goes on from the beat you hear.
- The loop is dim orange on the pads, with a bright orange pad for the beat you hear and a white one for where MAIN would be.
- While MAIN loops, every other view shows it in orange, at the top right and on the takes' moving lines, and BAR 4 flashes.
- A deck in a loop shows LOOP and its beats in orange beside its number, and in the header when the input follows it.
- Pick the selected take again to select nothing. SELECTED TAKE in the settings says whether views A and C keep a row for it.
- The takes' waveforms follow WAVEFORM in the settings. Only the stem page keeps the stems' colours.
- The selected take is white on the pads and on the screen. Violet is for the app's own controls.
- PHONES flashes softly on the beat in the header while CUE is on.
- What you can press has round corners, and what only shows something is square.

### Sampling

- Hold REC and press any pad to record there, free or not. Add SHIFT to keep the bars that just played.
- The sampling page shows the input's waveform around now and all 16 pads, with a red dot on the ones a press records on and a ring on the one REC uses.
- What a pad will keep is red on the waveform, and a loop on the deck or on MAIN is orange.
- LAST and NEXT on the waveform show the bars that just played and the ones that come. Touch it to pick earlier bars.
- Holding SHIFT turns the page to LAST, and shows a bin on the takes you can hold to delete.
- BACK leaves the sampling page for the page you came from.

### Settings

- CONTROLS lists every page with the key that opens it, and the key combinations. Touch a page to go there.
- The settings are in groups, with their choices as buttons. Touch one to set it, or use the browse knob as before.
- PAD BRIGHTNESS dims the pads and buttons in three steps. It starts at NORMAL.
- The processor, memory and temperature readings are in the SYSTEM group instead of the header.

### Effects

- The FX page shows the take's three effects side by side with large pictures, and MAIN's apart from them.
- Waveforms on it show the take before and after its effects, and MAIN before and after its own.
- A place without an effect says EMPTY.

### Stems

- The stem page has a row for each stem, with the waveforms of the takes that MAIN plays it from.
- Each pad on it has a bar for every stem, in the order of the rows, filled while its take plays that stem.
- With a stem chosen, the pads show the waveform of that stem alone.
- They also show which takes are on MAIN without that stem, and the stems each of those plays.
- MODE plays a random mix of the split takes on MAIN, and SHIFT + MODE goes back.

### Slice and Hot Slice

- The waveforms are larger, and the take you work on is named at the top.
- The gaps that SLICE GAP fills are amber, with the same mark beside the knob's name.
- The grid of variations on HOT SLICE is larger, and fades while the pads select takes.
- Knob 2 on the HOT SLICE page is STEP, the size of what the variations rearrange. It follows the take's MARKER until you turn it.
- MODE picks a random variation for the selected take, and SHIFT + MODE goes back.

### Snapshots

- View B shows the page of snapshots on the step keys. Each has a map of the pads that stay, come in and go out. The count to a snapshot stays while a message shows.
- Tap a snapshot on view B to do what its step key does, or 1-16 to 49-64 to change the page.
- Tap SNAPSHOTS for a page of large cards, with buttons to recall, store over and delete the one you choose.
- The lamps above the BAR keys show the snapshot page, and flash for the page of the snapshot that plays.

### Sessions

- The PROJECT page has large buttons for NEW, SAVE NEW and SAVE OVER beside the sessions, and larger text.
- SAVE OVER writes only the takes that are new or changed since you saved or loaded that session, so it takes less time.
- The session you last saved or loaded is green in the list, and PROJECT shows an asterisk when you have changes to save.

### Screen

- Every view draws in half the time or less, so the screen keeps up better while a lot plays.

### Fixes

- The knobs, pads, keys and strip keep working while the settings are open.
- With CAPTURE on AUTO or DIRECT, a take from a deck in a loop no longer runs past the loop's end, and SAMPLING shows it inside the loop.
- Takes stay together when the tempo is far from the one they were cut at.
- STOP flashes until the takes stop, as PLAY does until they start.

## v0.15.0

Rephrase records any source: straight from a player's track, or from LINE IN without CDJs, at a tempo you tap or on
another device's MIDI clock. An arrangement can be saved as a WAV file.

### Compatibility changes

- Takes from a player's USB or SD come from the track itself when Rephrase can read it. Set CAPTURE to LINE IN to record the mixer as before.

### Arranger

- WAV on layout D plays the arrangement once and saves it on the stick, also in CUE while MAIN goes on.

### Clock

- With no player on LINK, takes from LINE IN are recorded on the own clock.
- MASTER taps the own clock's tempo and is lit on its beats.
- With MIDI CLOCK IN on, a groovebox or a computer sets the tempo and the beat over DIN or USB. It starts at OFF.

### Sampling

- DIRECT reads the phrase from the MP3, WAV, AIFF or FLAC file over LINK, with the same pads, LENGTH, GRID and REC.
- INPUT on MASTER follows the deck that LINE IN hears.
- CAPTURE in the settings chooses AUTO, LINE IN or DIRECT. AUTO records LINE IN when a MIDI mapping switches the input.

## v0.14.0

CUE lets you prepare the next part in the headphones while MAIN goes on, and stems can be ready before you ask for them.
Waveforms show what is in the sound, in the colours you know from the players.

### Compatibility changes

- SHIFT + holding a pad deletes its take when you let go, so you can take your time to press an empty pad and copy it.
- A new take waits for its pad. It no longer plays in the headphones by itself.
- MUTE turns CUE on and off. The PHONES page and the strip's headphone blend are gone.
- PHONES plays the same as MAIN while CUE is off, and the input alone in sampling mode.
- Pressing an open page's own key shows the view again. BACK goes to the page before.
- DUCKER is all the way down on the beat, and its ATTACK starts at 1 ms.
- On the stem page the pads are the 16 takes. Choose a stem on the screen first, where each row of pads was a stem.

### Headphones

- In CUE, MAIN goes on with a loop of what it played, and everything you do is heard in the headphones alone.
- Press MUTE again to bring it to MAIN on the next bar, or SHIFT + MUTE to go back to what MAIN plays.
- CUE waits until MAIN has played its takes through once, and the header counts the beats.

### Stems

- The stem page shows all 16 takes with their names and the stems each one plays.
- Choose DRUMS, BASS, VOCALS or OTHER on the screen and the 16 pads pick which take plays it. SHIFT adds more takes.
- STEMS AHEAD in the settings sends each new take to the stems computer by itself. It starts at OFF.
- The stems stay on the computer until you ask for them with SHIFT + a pad on the stem page.
- The computer frees the stems of takes that are gone. This needs the version of djs1000-stems that splits ahead.

### Snapshots

- Press an armed snapshot's step key again to cancel it, or press another to switch to that one instead.

### MIDI

- MIDI SYNC in the settings sends the MIDI clock, start and stop on DIN in time with MAIN. It starts at OFF.
- Its CLOCK+BEATS choice also sends MAIN's beats, so a BufferBox loops on the same 16 beats as MAIN.

### Panel

- The strip's lights show FX LEVEL while you don't touch it, dim while the effect is off and bright while it is on.
- The PROJECT and SCENE keys light up while their page is open, and only the open page's key is lit.
- Stopped takes and stored snapshots are lit softer.

### Waveforms

- A and C show MAIN large, with the input deck's track as a thin strip above it. In sampling mode you see the input alone.
- Each waveform has its name on it.
- LINE IN, MAIN, the players' tracks and the take on the SLICE and HOT SLICE pages are coloured as in rekordbox: red for lows, green for mids and blue for highs.
- WAVEFORM in the Settings picks how: SOLID for one colour, RGB, or 3-BAND for lows, mids and highs apart.
- Waveforms have smooth edges and keep their shape as they scroll, and the bars' lines move with them.
- HOT SLICE puts a row's colour behind the slices it changed.
- LINE IN, MAIN and the takes show finer detail.

### Sessions

- NEW SESSION, first on the PROJECT page, starts with empty pads. It asks first when something is not saved, and NUDGE - brings the last pads back.

### Settings

- The processor's temperature is with the system figures at the top of the Settings page.

### Fixes

- The screen and the pads no longer wait for the stick when you change views, record or launch.
- Saving a session is faster, as the stick is made to finish once and not after every take.
- A pad pressed lightly or unevenly counts as one press.
- A deleted session leaves the list at once.

## v0.13.0

Loops you leave playing keep moving: a take can change by itself every few bars, and MAIN can loop any part of its last
four bars. There are four times as many snapshots, and you can copy a take to build on it.

### Compatibility changes

- Knob 1 on the HOT SLICE page is VARY. WARP is on the SLICE page.
- An older version opens a session with VARY off on every take.
- An older version opens a session without the loops in its snapshots.
- SHIFT + BAR 1 to 4 picks a page of snapshots instead of a view. BAR without SHIFT still picks the view.
- An older version opens a session without its snapshots past 16.

### Variations

- Turn VARY on the HOT SLICE page to move a take to a gentle variation and back every 8, 16 or 32 bars.
- The snapshot's step key blinks while VARY plays something else. Store it to keep the variation you hear.

### Loop

- Press MODE to see MAIN's waveform over 16 beats, a pad each from the top left. Tap a pad for IN and one for OUT to loop between them.
- Tap another pad to move the nearest end, turn LENGTH, down to 1/8 beat, or MOVE, a beat a click.
- Tap EXIT LOOP to let go, or use SHIFT + MODE, which turns the loop on and off from any page.
- With INPUT on MAIN and LENGTH on LOOP, a recording takes the length and the start of MAIN's loop.

### Snapshots

- A snapshot remembers which beats MAIN loops, and plays that loop on its own takes.
- Keep 64 snapshots, in four pages of 16 on the step keys.

### Takes

- Hold SHIFT and a pad, then press an empty pad to copy the take with its knobs and effects.

### Fixes

- The bars a pad has been heard for go up on the bar line, also after a change within a bar.

## v0.12.0

Play MAIN's effect on the touch strip, and gather pads and snapshots to drop them together on the beat.

### Compatibility changes

- A snapshot starts all its takes from the top, even those already playing. Arm it again to start it over.
- A take added to PHONES starts from its top on the next bar. One that plays on MAIN still joins at once.
- REVERB is quieter and leaves the lows of the sound dry. Its level stays about the same at any DECAY.

### Takes

- REC on a full set records over a take you can spare. NUDGE − brings the old one back.
- SHIFT + REC takes the phrase that just ended, without looking for a pad.
- SHIFT + HOT SLICE gives another variation to the take MAIN has played the longest.

### Build and drop

- With STRIP HOLD on, pads and snapshots wait. Press it again and they land together on the launch quantize.
- MAIN's effect can go off at the drop too, and leaves no tail over it.
- The touch strip plays MAIN's effect. Touch it to turn the effect on, and slide for more.
- WASH is a new effect for MAIN and for takes. It takes the lows out and builds up a long reverb. CUT, RESONANCE and DECAY set how far it goes.
- The header always shows MAIN's effect and its level.

### Screen

- Only takes you can hear move on the screen. The others stand still at their top.
- Pads show how many bars MAIN has played a take the same way, in amber from 32 bars.

### Fixes

- With SLICE GAP on SILENCE, a slice fades out into the gap instead of stopping with a click.

## v0.11.0

Record your launches, snapshots and knob turns as you play, and play the arrangement back.

### Compatibility changes

- A session saved with an arrangement does not open in older versions. Without one it still does.

### Arranger

- SHIFT + PATTERN records your launches, stops, snapshots and knob turns, and PATTERN plays them back on the beat.
- BAR 4 opens a fourth view with the arrangement, a lane for each pad.
- SHIFT + PATTERN while it plays records more on top, and LOOP repeats it.
- Sessions keep the arrangement, and NUDGE − undoes a recording of it.

## v0.10.0

Name your sessions, and see which tracks each one holds before you load it.

### Sessions

- The PROJECT page shows each session's tracks and how many takes it has, instead of a number alone.
- RENAME gives a session a name, typed on the screen or with SELECT. SAVE OVER keeps it.
- Tap a session to choose it, then LOAD, RENAME or DELETE under the list.

### Screen

- A long take name keeps its BPM and number on the pads, so two takes of one track look different.

## v0.9.0

Swap stems between takes. Bring in the drums of one, and the other drops its own on the same beat.

### Takes

- The BPM a take was recorded at shows next to its number, above the small pads.

### Stem swap

- One stem of each type plays on MAIN at a time. Bring in the drums of one take, and the other take drops its own.
- A stem of a take that isn't on MAIN launches the take with that stem alone, on the launch quantize.
- SHIFT + a pad of a split take changes only that take.
- NUDGE − undoes the whole swap, the launch included.

## v0.8.0

Split a take into drums, bass, vocals and other, and play its stems on the pads.

### Stems

- SCALE opens the stem page, where SHIFT + a pad splits a take into drums, bass, vocals and other while it plays.
- A computer on the network running djs1000-stems does the splitting. Split takes play without it.
- Tap a pad there to drop a stem or bring it back.
- Sessions and snapshots keep the stems, and NUDGE − undoes a change to them.

## v0.7.0

HOT SLICE turns the pads into variations of the selected take, and SLICE now edits its loop too.

### Compatibility changes

- SLICE GAP starts on SILENCE for new takes, not LOOP. A SLICE GAP you chose in the settings stays.

### Takes

- The SLICE page has START, LENGTH and POSITION on knobs 4 to 6, and shows where the loop sits in the whole take.
- HOT SLICE, or REGROOVE on the SLICE page, puts variations of the selected take on the pads.
- Four rows of pads shuffle, stutter, reverse or mute a take's slices, from subtle to wild. The rows add up.
- Tap a pad to turn its variation on or off, or hold it for a fill.
- Each pad is a fixed pattern. DISTURB moves away from it one slice at a time, and back.
- Sessions and snapshots keep the variation, and NUDGE − undoes a change to it.
- The waveform shows the variation as you hear it, in the pads' colours.

## v0.6.0

Takes have their own effects, and MAIN has one more on the panel's FX controls.

### Effects

- FX opens the FX page, where each take gets up to three effects in a row, with their settings on the knobs.
- The effects are ECHO, REVERB, DUCKER, CHORUS, FLANGER, PHASER, DRIVE, LO-FI, EQ and COMP.
- Each effect has a picture on the page that shows what its knobs do.
- FX ON turns on an effect over all of MAIN, SHIFT + FX picks ECHO, REVERB, REPEAT or DUCKER, and FX LEVEL sets how much.
- Echo times, repeats, the ducker, the flanger and the phaser follow the tempo.
- Sessions and snapshots keep the takes' effects, and NUDGE − undoes a change to them.

### Takes

- SLICE's waveform shows what the slices and the gaps between them play.

### Sessions

- SAVE OVER on the PROJECT page replaces the session you last saved or loaded, and asks first.

## v0.5.0

Takes can follow the tempo without changing pitch, and Rephrase keeps time on its own when no deck leads.

### Compatibility changes

- With no tempo master, launches, stops and snapshots wait for the own clock's next bar. They used to happen at once.

### Takes

- WARP sets how each take follows the tempo. REPITCH plays it like a record, and SLICE cuts it into slices that start
  on the beat and keep their pitch.
- SLICE opens a page for the selected take, with its slices, WARP, MARKER for their length and SLICE GAP for what
  fills them at a slower tempo.
- The settings hold the WARP, MARKER and SLICE GAP that new takes start with.
- MAIN and takes can be recorded with no deck playing.

### Tempo

- When the tempo master stops, Rephrase's own clock goes on from its last beat at its tempo.
- SYNC switches between following the tempo master and the own clock.
- The tempo fader, RANGE and RESET set the own clock's tempo. SHIFT + NUDGE, held, moves its beat back or ahead.

### Fixes

- A damaged setting in a session no longer leaves its take out.
- A snapshot, undo or redo pressed right on a beat is no longer ignored now and then.

## v0.4.0

Snapshots keep up to 16 states of the pads, takes included, and switch between them on the bar, like scenes.

### Takes

- A step key stores the pads in an empty snapshot and arms a stored one. SHIFT + the key stores over it, and SHIFT +
  holding it deletes it.
- The armed snapshot's step key blinks slowly once the pads no longer match it.
- SCENE shows the snapshots in a table, to store, arm or delete one with SELECT.
- Sessions save and load the snapshots with their takes.
- SHIFT + holding SELECT on a session in PROJECT deletes it from the stick.
- LAUNCH QUANTIZE in the settings sets when pads, snapshots and STOP take effect: the next beat, bar, 2 bars or 4
  bars.

### Screen

- Text sits centred in its line and in the selection bar.

## v0.3.0

Edits can be undone, and the pads can be saved to the USB stick as a session and loaded again.

### Takes

- NUDGE − undoes the last edit and NUDGE + redoes it, up to 100 edits. A take comes back at once, in phase on a
  playing pad.
- PROJECT saves the pads as a numbered session on the stick, or loads a saved one. Loading can be undone.

### Screen

- BACK returns to the previous page or view, and HOME closes every page over the mode's view.

## v0.2.0

Rephrase can now record its own sound: its MAIN output or a single take, to bounce takes into one or keep a take's
pitch and filter.

### Takes

- INPUT goes past deck 4 to MAIN and TAKE 1 to 16, drawn in violet, cut on the master's beats. It holds while a take
  records, and the take recorded from stays as it is until the new one is complete.
- A take recorded from another keeps its LEVEL, PITCH and FILTER.
- REC arms the first empty pad. Pressed again, it cancels that take.

### Fixes

- A knob's value no longer slides sideways by a pixel as its number turns.
- GRID shows gray at its startup value, and OFFSET at its own, like the other knobs at their reset value.

## v0.1.0

This first preview of Rephrase lets you sample a deck on LINE IN and play the takes back in time with the tempo
master.

### Link

- Follows the decks on Pro DJ Link, the master or a chosen player, with their tempo, beats and loops.
- Sets up the LINK port itself, with DHCP or a link-local address.

### Takes

- 16 pads, each a take of LINE IN cut on the input deck's beats, live or retro with SHIFT.
- A pad says why for a moment when a take cannot be made.
- New takes loop in the headphones. Performing, a pad starts a take from its top or stops it, on the master's next bar,
  or at once when the master stops giving beats.
- In SAMPLING, a pad with a take records it again, the old take playing until the new one is whole.
- A PHONES page on MUTE puts takes in the headphones or takes them out, in phase.
- The touch strip blends the headphones between the cue and MAIN, on the PHONES page or with SHIFT. It starts in the
  middle on every run.
- STOP stops the takes on the next bar, or at once when pressed twice. PLAY pauses, or starts them again after STOP.
- Takes play at the master's tempo and stay on its bars, or at half or double with TEMPO MATCH.
- LEVEL, PITCH, FILTER, START, LENGTH and POSITION knobs for each take.
- SHIFT turns a knob in fine steps where it has them, and a tap on a knob's name puts it back.

### Screen

- SAMPLING and performing modes, each with its own view: A the timeline, B the deck lanes, C large pads, on BAR 1 to 3.
- Large text readable from a step back, with the bar, the master's tempo and the PHONES blend in the header.
- The selected take's name scrolls when it is too long.
- A shows up to eight take rows, giving them first to the selected take, recordings and the takes you hear.
- The system figures, the network address and the version are on the Settings page.
- One look for each state of a pad, the same on the screen and on the panel.
- The browse knob moves a cursor over the decks and the takes, and SHIFT + browse zooms the timeline.
- In SAMPLING, the input's lane shades what a retro take would take and marks where the input changed deck.
- Meters for the input and the output, with an input monitor in the headphones.
- Hold HOME to open the settings. Changes are saved to the USB stick.
