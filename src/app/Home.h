// The home screen's behaviour: the player it follows on Pro DJ Link, the takes on the pads and their undo history,
// the LINE IN meter's ballistics, quitting, and the lamps. UI thread.
//
//   SELECT (turn)    the player to follow: MASTER (the tempo master), then each player on the link by number
//   SAMPLING         the mode: SAMPLING (lit) records, performing plays (app/Modes.h). SHIFT: the input monitor alone
//   a pad            empty, in SAMPLING: arm a take, which starts on the input deck's next boundary. Once whole it is
//                    silent until its pad launches it. Armed or recording: cancel it. A take: launch it from its top on
//                    the master's next bar, or stop it there when it plays. Again before then: undone
//   MUTE             TRACK, as TRACK does on the SP-16: the pads select a take and launch nothing (app/TrackMode.h).
//                    The FX and SLICE pages turn it on
//   SCENE            CUE: MAIN goes on with a loop of what it played, and all Rephrase does is heard in the headphones
//                    alone. Again: MAIN has it on the next bar. SHIFT: back to what MAIN plays
//   REC              arm the first empty pad, in both modes, or with none the pad app/Wear.h picks. Again while it is
//                    armed or recording: cancel it. SHIFT: a retro take there instead
//   the strip        plays MAIN's effect: the finger's height is its amount (app/StripFx.h)
//   STRIP HOLD       the pads, a step key and the end of MAIN's effect wait. Again: they all drop together
//                    (app/DropGate.h). The strip's effect stays with no finger until then
//   SHIFT + HOT SLICE  another variation for the take MAIN heard longest (engine/Groove.h)
//   SHIFT + a pad    empty, in both modes: a retro take of the beats that just played. Holding a take, held for a
//   second: delete
//                    it. The DJS has no delete button of its own
//   KNOBS 1 TO 4     in SAMPLING. Performing, knobs 1 to 5 are the selected take's LEVEL, PITCH, FILTER, START and
//                    LENGTH (engine/TakeVoice.h), SHIFT + a turn is the fine step. A tap
//                    on a knob's label puts it back. On the SLICE page, knobs 1 to 3 are its WARP, MARKER and
//                    SLICE GAP
//   KNOB 1           INPUT: MASTER, then the deck the input follows, 1 to 4, then MAIN and takes 1 to 16, cut on
//                    the master's beats. A deck fires input.select for the MIDI mapping, MASTER with each new master.
//                    A touch on a deck's tile, or its lane in layout C, picks it too
//   KNOB 2           LENGTH: LOOP learns it from the deck's loop, else 1, 2, 4, 8, 16 or 32 beats. Turning it sets it
//                    by hand, over the loop. Turned down past 1 beat, it learns again
//   KNOB 3           GRID, the boundaries: every 1, 2, 4, 8 or 16 beats
//   KNOB 4           where takes are cut, in ms, later when positive. SHIFT + turn moves it by 1
//   PLAY             stopped: launch the takes on air from their top on the master's next bar (at once without its
//                    beats), always synced, never MASTER. Playing: pause, the takes on air muted but running on.
//                    Paused: unmute them at once, where they are then
//   STOP             stop: the takes are silent. The next PLAY launches from the top
//   BAR 1 to 3       the layout: A the sequence, B big pads, C the grid. So does a touch on the A B C boxes at the
//                    right of the screen. It leaves SAMPLING. The last one is remembered
//   NUDGE -          undo the last edit: a take recorded, re-recorded or deleted, or a knob's turn. It comes back at
//                    once, in its phase on a playing pad, stopped on an empty one. Refused while a take records
//   NUDGE +          redo
//   SYNC             lit: the takes play on the tempo master's beats, and on Rephrase's own clock while there are none.
//                    Off: on its own clock (app/OwnClock.h)
//   SYNC SOURCE      the setting: the master is the players' on LINK, or a device's MIDI clock (app/ClockIn.h)
//   TEMPO, RANGE     the own clock's tempo and the fader's reach. RESET: back to the tempo it took over at
//   SHIFT + NUDGE    held: the own clock runs ahead (+) or falls back (-)
//   SHIFT + BACK     quit to the boot menu. POWER (handled by Main) is the boot menu's standby
//
// Pad lamps: off empty, white blinking armed, red recording, dim blue stopped, green playing. A change waiting
// for its line blinks fast in the colour it goes to.
#pragma once

#include "app/Arranger.h"
#include "app/AudioPool.h"
#include "app/Browse.h"
#include "app/ClockIn.h"
#include "app/DeleteHolds.h"
#include "app/DirectCut.h"
#include "app/DirectWindow.h"
#include "app/DropGate.h"
#include "app/FxKnobs.h"
#include "app/FxPictures.h"
#include "app/GroovePads.h"
#include "app/History.h"
#include "app/HomeCommands.h"
#include "app/InputPick.h"
#include "app/LoopPads.h"
#include "app/MixFile.h"
#include "app/Modes.h"
#include "app/OwnClock.h"
#include "app/PadPage.h"
#include "app/Pages.h"
#include "app/Params.h"
#include "app/PastBars.h"
#include "app/RollBack.h"
#include "app/RoundWave.h"
#include "app/Sessions.h"
#include "app/StemSplitter.h"
#include "app/StemSwap.h"
#include "app/StripFx.h"
#include "app/TakeName.h"
#include "app/TakeNotice.h"
#include "app/TakeWave.h"
#include "app/TapTempo.h"
#include "app/Timeline.h"
#include "app/TrackMode.h"
#include "app/TrackReader.h"
#include "app/Wear.h"
#include "engine/Engine.h"
#include "engine/Takes.h"
#include "gui/screens/home/HomeView.h"
#include "hal/Controls.h"
#include "surface/LampRules.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace engine
{
class Engine;
struct TakeEvent;
} // namespace engine

namespace prolink
{
class Link;
struct Player;
} // namespace prolink

namespace app
{
// What leads while SYNC is lit (SYNC SOURCE, as in the settings' list)
enum class SyncSource : std::uint8_t
{
    Link,
    Midi,
};

struct HomeSettings
{
    int lengthBeats = 4;
    int gridBeats = 4;
    int offsetMs = 0;
    int timelineBackBars = 4, timelineAheadBars = 8;            // the timeline's span around now
    gui::home::Layout layout = gui::home::Layout::Pads;         // the one performing starts on
    bool inputMonitor = false;                                  // LINE IN in PHONES
    std::vector<int> lastSessions;                              // those used last, the last one first
    int pitchRange = 12;                                        // PITCH's reach, in semitones
    double sampleRate = 44100;                                  // the audio's, for POSITION in ms
    bool halfDouble = false;                                    // TEMPO MATCH HALF/DOUBLE
    int launchBeats = 4;                                        // LAUNCH QUANTIZE
    bool cueQuantize = false;                                   // CUE QUANTIZE
    gui::home::WaveStyle waveStyle = gui::home::WaveStyle::Rgb; // WAVEFORM
    bool showSelected = true;                                   // SELECTED TAKE
    MainFx mainFx;                                              // the effects on MAIN, as last left
    engine::TakeWarp warp;                                      // a new take's WARP, MARKER and SLICE GAP
    bool stemsAhead = false;                                    // STEMS AHEAD
    SyncSource syncSource = SyncSource::Link;                   // SYNC SOURCE
    std::string takeName{kDefaultTakeName};                     // the takes' names (app/TakeName.h)
    std::string arrangementsFolder;                             // where their WAV files go, empty for nowhere
    std::string sessionsFolder;                                 // where sessions are saved, empty for nowhere
};

// A track from a drive's list, for INPUT's LIBRARY
struct ListedInput
{
    prolink::TrackKey key;
    std::string title, artist;
};

class Home
{
public:
    // `link` is null when the app is not on Pro DJ Link. `files` saves and loads the sessions.
    // `reader` reads the players' tracks
    Home(engine::Engine& engine, prolink::Link* link, const HomeSettings& defaults, FileWriter& files,
         std::unique_ptr<StemSplitter> splitter, std::unique_ptr<TrackReader> reader);

    void control(const hal::ControlEvent& e, double nowMs);
    void frame(double nowMs); // once per frame: reads the engine and the link into the view, sends the deck's beats
    void lamps(surface::LampFrame& f) const;

    const gui::home::HomeView& view() const noexcept { return view_; }
    bool quitRequested() const noexcept { return quit_; }
    void touch(int x, int y);
    bool touchKnob(int x, int y); // the knobs' strip, the same on every page: false off it
    // The saved sessions, for PROJECT. A save keeps the pads as they are, a load is one undo step.
    const Sessions& sessions() const noexcept { return sessions_; }
    void refreshSessions() { sessions_.refresh(); }
    void sessionInfoFirst(int number) noexcept { sessions_.infoFirst(number); }
    void saveSession(int over = 0); // as a new one, or over session `over`
    void loadSession(int number);
    // The pads, the snapshots or the arrangement are not all in a saved session, as the last step has them
    bool changed() const;
    bool unsaved();                 // the same with a knob still being turned, which becomes a step first
    void newSession();              // empty pads, no snapshots and no arrangement, one step to undo
    void removeSession(int number); // deleted from the stick, not undone
    void renameSession(int number, std::string name);
    // The snapshots, for their page and the step keys: the one armed last, -1 for none, and whether it waits for its
    // bar
    const Snapshots& snapshots() const noexcept { return steps_.snapshots(); }
    int scene() const noexcept { return scene_; }
    // The page of snapshots on the step keys, from 0
    int snapshotPage() const noexcept { return snapshotPage_; }
    void setSnapshotPage(int page) noexcept { snapshotPage_ = page; }
    void browse(int clicks);
    void pickSnapshotPage(int page); // SHIFT + BAR: a step key held does nothing more
    void store(int index);           // the pads as they are, in snapshot `index`
    void removeSnapshot(int index);  // a step of its own
    // A step key, or the push on their page, on snapshot `index`. Where there is none, the pads are stored in
    // it. Pressed, it arms the one there. With SHIFT, a tap stores the pads over it and a hold of a second deletes it.
    void stepDown(int index, bool shift, double nowMs);
    void stepUp(int index, double nowMs);
    void cancelStepHolds() noexcept { stepHolds_.cancel(); }
    // The layout shown and the SLICE, HOT SLICE or FX page over it, for the way back (app/Pages.h)
    Page page() const noexcept { return {over_, static_cast<int>(view_.layout), view_.sampling}; }
    const char* pageName() const noexcept { return view_.sampling ? "sampling" : nameOf(over_); } // for the log
    bool arranging() const noexcept { return arranger_.playing() || arranger_.recording(); }
    void pickLayout(int index); // as BAR 1 to 4
    // Shows a layout or SAMPLING, or the SLICE, HOT SLICE or FX page over them
    void show(const Page& p)
    {
        setSampling(p.sampling);
        setOver(overHome(p.kind) ? PageKind::Layout : p.kind);
        setLayout(p.layout);
    }
    // INPUT's LIBRARY, for its page
    bool loadTrack(ListedInput track); // false when INPUT cannot change now
    bool fromLibrary() const noexcept { return picked_ == gui::home::kInputLibrary; }
    const prolink::TrackKey& listedKey() const noexcept { return listed_.key; }
    struct DeckDrive
    {
        prolink::Drive drive;
        int deck = 0; // the player it is in
    };
    std::vector<DeckDrive> deckDrives() const; // the drives in the players, by player
    base::os::Ipv4 linkAddress() const noexcept { return base::os::Ipv4{view_.link.address}; }
    // The settings page's changes that are taken at once
    void setInputMonitor(bool on);
    void setTakeName(std::string pattern) { takeName_ = std::move(pattern); }
    void setTimelineSpan(int backBars, int aheadBars);
    void setStemsAhead(bool on) noexcept { stemsAhead_ = on; } // the takes recorded from now on
    void setSyncSource(SyncSource source) noexcept { syncSource_ = source; }
    // A message of a MIDI input, read at `ms`
    void midiIn(std::span<const std::uint8_t> bytes, int port, double ms) noexcept
    {
        clockIn_.message(bytes, port, ms);
    }
    void setPitchRange(int semitones) { pitchRange_ = std::clamp(semitones, 1, 24); }
    void setTempoMatch(bool halfDouble)
    {
        halfDouble_ = halfDouble;
        sendSettings();
    }
    void setWaveStyle(gui::home::WaveStyle style) noexcept { view_.waveStyle = style; }
    void setShowSelected(bool on) noexcept { view_.takes.showSelected = on; }
    void setLaunchQuantize(int beats)
    {
        launchBeats_ = beats;
        sendSettings();
    }
    void setCueQuantize(bool on)
    {
        cueQuantize_ = on;
        sendSettings();
    }
    void setWarp(const engine::TakeWarp& w) // the takes to come
    {
        warp_ = w;
        sendSettings();
    }
    // Whether the layout, the mode or the input monitor changed since the last call, for the settings to remember them.
    bool takeKeptChange() { return std::exchange(keptChanged_, false); }
    // A new session was started or a saved one loaded since the last call
    bool takeSessionChange() { return std::exchange(sessionChanged_, false); }
    // The same as the app is about to leave: a change of MAIN's effects that waits for the knob to rest counts too
    bool takeLastKeptChange()
    {
        const bool waiting = std::exchange(mainFxMs_, -1.0) >= 0;
        return takeKeptChange() || waiting;
    }
    const MainFx& mainFx() const noexcept { return mainFx_; }
    void setStatus(std::string status) { view_.status = std::move(status); }
    void notify(std::string text) { view_.note = std::move(text); }
    // A session or an arrangement's WAV is on its way to the stick
    bool writesStick() const noexcept { return sessions_.writing() || mix_.running(); }
    // A take, one still read from its track included, or the arrangement
    bool records() const noexcept { return recording() || arranger_.recording(); }
    // USB STOP was pressed since the last call
    bool takeUsbStop() noexcept { return std::exchange(usbStop_, false); }
    // After USB STOP nothing is saved until the stick is in use again (app/StickRelease.h)
    void setStickReleased(bool released) noexcept { stickReleased_ = released; }
    void setSystem(const gui::home::SystemView& s) { view_.system = s; }

    // The actions fired since the last call, for the MIDI mapping (midi/MidiMap.h): a name and a number.
    struct Action
    {
        std::string name;
        int arg = 0;
    };
    std::vector<Action> takeActions() { return std::exchange(actions_, {}); }
    // Sends each action the moment it fires, before the engine hears of what goes with it: input.select reaches the
    // selector before the grid of the deck it selects. Without a sink they wait for takeActions().
    void setActionSink(std::function<void(const Action&)> sink) { sink_ = std::move(sink); }
    // Lets go of all that is held, as its release may never come
    void cancelHolds()
    {
        holds_.cancel();
        stepHolds_.cancel();
        for (int pad = 0; pad < GroovePads::kPads; ++pad) // a fill ends, as if its pad was let go
            groovePadUp(pad, lastFrameMs_);
        ownClock_.nudge(0, lastFrameMs_);
        if (stripFx_.lift(gate_.on()))
            mainFxSent_ = false;
        track_.letGo();
        recKey_.letGo();
        loopPads_.letGo();
    }
    // Panel events were lost: a release may be among them, so no hold goes on and SHIFT counts as up
    void inputLost()
    {
        cancelHolds();
        shift_ = false;
    }
    // A parameter's change: every knob's turn and tap comes here, and a setting or MIDI can send one
    void edit(const ParamEdit& e);

private:
    void resetKnob(int knob);
    float* takeFrames(int slot); // a free buffer for a new take, nullptr if none
    static std::string memoryNote(std::uint64_t holding);
    void logMade();                                 // logs the buffer takeFrames made, if any
    void keepAudio(const engine::TakesSnapshot& s); // a whole take's frames copied to their own asset
    bool sendAudio(int slot, std::uint32_t id, AudioPool::Handle asset);
    Session session(const engine::TakesSnapshot& s) const; // the pads' takes as the history keeps them
    bool keepEdits();                                      // keepSteps() with a knob still turning
    bool keepSteps(double nowMs, bool fills = false); // a new step once an edit is done. False while it is not done yet
    void step(bool redo);                             // NUDGE - and NUDGE +
    // The pads brought from one session to another. Stopped: the new takes come in stopped, the playing ones fade out
    // `fromTop`: a new take on MAIN has its top on the bar nearest now
    void apply(const Session& from, const Session& to, bool stopped = false, bool fromTop = false);
    // The app's side of a command that brings a pad to `want`: its knobs set, its take put back, or emptied
    enum class Took : std::uint8_t
    {
        Knobs,
        Take,
        Empty,
    };
    void took(int slot, const PadTake& want, Took what);
    bool snapshotReady(int index); // whether it can switch in now. It says why not
    // The pads switch to snapshot `index` on the launch quantize, with `drop` as HOLD ends. False when refused
    bool arm(int index, bool drop = false);
    // While one waits for its bar: its own key cancels it, another's takes its place. False when none does
    bool rearm(int index);
    bool tookSince() const;
    void settleWaiting(); // once the engine answered the cancel
    void settleReplaced(bool undone);
    void unswitch();          // the pads as they were before the snapshot that waited
    bool hasTakes(int index); // whether snapshot `index` has all its audio. It says when not
    bool hasTakes(const Snapshot& snap, const std::string& name);
    void followCue();
    void dropCue();
    void holdCued(const Snapshot& snap); // cued_, with its takes' audio kept as long
    // The pads of `which` go from one session to another on the launch quantize, all on the same beat, those of `main`
    // on MAIN from there. Those of `restart` that keep their take on MAIN start it again from its top, the others play
    // on. One bit a pad in the masks. `beats`: a quantize of its own, 0 for the launch quantize
    // False when the engine has no room for all of it: nothing is sent then.
    bool switchPads(const Session& from, const Session& to, std::uint32_t main, std::uint32_t which,
                    std::uint32_t restart = 0, int beats = 0, bool drop = false,
                    const engine::LoopSpec* loop = nullptr, // what MAIN's loop becomes, null to leave it
                    // For a snapshot that takes the place of the one that waits, `from`: the pads before that one. Its
                    // cancel goes along, and the engine may have either on its pads by then
                    const Session* replaced = nullptr,
                    bool keepCue = false); // CUE stays on, also when it was about to end
    // The arrangement (HomeArranger.cpp)
    double arrangerNow() const noexcept // in beats of the master, a bar at each multiple of 4
    {
        return static_cast<double>(view_.timeline.bar) * 4 + static_cast<double>(view_.timeline.phase);
    }
    Arranger::Live livePads() const;
    std::uint32_t arrangeable(std::uint32_t settled) const noexcept; // of those pads, the ones no take records on
    void runArranger(double nowMs);
    void followArrangement(const Arranger::Due& due, const Arranger::Live& live);
    void followSteps(const Session& now);
    void playArrangement();                             // SHIFT + PATTERN: plays or stops it, or stops recording
    void recordArrangement();                           // RECORD: records one, or over the one that plays
    void arrange(std::shared_ptr<const Arrangement> a); // another arrangement, or none, a step of its own
    void endArrangement();
    void stopArranger();
    void touchArranger(int x, int y);
    bool startArrangement(); // from the next bar, false when it cannot
    void writeArrangement(); // WAV: plays it once into a file, or gives that up
    void runMix();
    void dropMix(const char* why);
    void fillArranger(const Arrangement* a, double nowMs);
    bool transport(engine::TakeCommand::Kind kind,
                   bool keepCue = false);    // PLAY or STOP, false when it could not be sent
    const char* switchText() const noexcept; // why a press is refused while they wait
    bool switching() const noexcept;         // a snapshot armed waits for its bar
    bool switchWaits(int slot);              // the pad's part of a snapshot waits for its bar: a note says so
    void cancelLaunches();                   // STOP: what waits still switches, off MAIN
    bool recordingHolds(const char* what);   // a take records, so `what` has to wait: a note says so
    bool canStep(const char* what);          // no take records, no edit or snapshot waits: else a note says so
    std::uint32_t onMain() const noexcept;   // the pads on MAIN, or going on, one bit each
    Snapshot heardNow() const;               // what a step key stores: a take on MAIN as VARY has it now
    bool freeHistory();                      // the oldest step let go for memory, false when none
    bool uncopied() const;                   // a playing take memory could not copy
    bool stickWritable();                    // or says how to get it back after USB STOP
    bool copied(const engine::TakesSnapshot& s) const; // every playing take's audio has its own asset
    bool takeLoaded(const LoadedSession& loaded);      // a loaded session applied, false while it cannot be
    bool replaceSession(const LoadedSession& with);    // the pads and all that goes with them, as takeLoaded()
    // An undo's command to the pad is not taken yet: what the snapshot shows of it is from before
    bool applying(int slot, const engine::TakesSnapshot& s) const noexcept
    {
        const auto i = static_cast<std::size_t>(slot);
        return static_cast<std::int32_t>(s.applied - applyAt_[i]) < 0 || s.takes[i].switching;
    }
    ParamContext context() const noexcept; // what the knobs' parameters need beyond their values
    void selectInput(int steps);
    void setInput(int number);
    void sendSource();
    bool inputSent() const noexcept; // INPUT's source and its deck's beats are both on their way to the engine
    bool recording() const noexcept; // a take is armed or recording, a new one of a pad included
    bool recordedFrom(int slot) const noexcept; // the take INPUT is on while another pad records from it
    void tapTempo(double nowMs);
    void followLink(double nowMs); // the decks' beats, the clock that leads and what the engine gets of them, as one
    void readLink(double nowMs);
    void leadClock(double nowMs); // the beats the takes play on: the master's, or Rephrase's own
    void playOn(const ClockBeat& beat) noexcept;
    // The own clock stands still on the panel while nothing plays, records or waits for its bar, and starts from the
    // first beat of a bar with the next thing that does. A master's counts all along
    static constexpr double kWakeMs = 50; // time enough for the beats and the command to reach the engine
    bool clockUsed() const noexcept;
    void countBars();                                 // BAR, and whether the clock is seen to run
    void wakeClock(double leadMs = kWakeMs) noexcept; // starts it, if it stands still, on a bar that far from now
    bool sendArm(engine::TakeCommand c);              // from REC's press on, when that is what armed it
    bool sendOnBar(const engine::TakeCommand& c);     // a command that waits for a bar
    void pad(int slot, double nowMs);
    void rec();
    void recPress(bool retro);
    void recLetGo();
    void recPad(int slot);     // a pad pressed with REC held
    void cancelTake(int slot); // the take that waits or records on it
    // What just played, or ended at `end`, on this pad, over the take it holds
    bool retro(int slot, const std::optional<PastBars::Span>& bars = {});
    // SHIFT + REC: what just played, or ended at `end`, on the first empty pad or over one that gives way
    bool recRetro(const std::optional<PastBars::Span>& bars = {});
    bool onNextPad(const char* what, const std::function<bool(int slot, bool spare)>& take);
    int recPad() const;   // the slot REC records on if let go now, with SHIFT or without. -1: it cancels, or none can.
    int reusable() const; // the pad that gives way to a new take when none is empty, -1 for none
    // A new take over a playing one, which plays on until it is whole. `spare`: only if MAIN can spare it by then
    bool again(int slot, engine::TakeCommand::Kind kind = engine::TakeCommand::Kind::Arm, bool spare = false,
               const std::optional<PastBars::Span>& bars = {});
    void stripHold(); // the gate before a drop (app/DropGate.h)
    void drop();      // it is off: what waited lands on the launch quantize
    void checkHold(); // what changed since it was pressed leaves the drop
    void endHold();   // at once, and nothing drops
    void fillGate();
    void fillSnapshots();
    static bool headedToMain(const engine::TakeInfo& t) noexcept;
    void wear(double nowMs); // how long MAIN has heard each take
    // The take of pad `from`, held with SHIFT, on empty pad `to` too, a take of its own there that waits off MAIN
    void padLetGo(int slot, double nowMs); // deletes its take after a second with SHIFT
    void copyPad(int from, int to);
    void act(PadAct what, int slot);
    void rollGroove(int slot, int what, double nowMs); // another variation, which it names
    void random(double nowMs);                         // MODE, on HOT SLICE and on the stem page
    void randomBack();
    void setStems(const StemPads& to, const StemPads& was);
    void vary(double nowMs);               // SHIFT + HOT SLICE: the one heard longest gets another Regroove
    void groovePad(int pad, double nowMs); // on HOT SLICE: a variation of the selected take
    void groovePadUp(int pad, double nowMs);
    void setGroove(int slot, int what, const engine::Groove& g); // `what`: the edit, for the undo step
    void fillGroove();
    void exitLoop();
    void loopPress(int beat); // on view D (HomeLoop.cpp)
    void loopRelease(int beat);
    void sendLoop(const engine::LoopSpec& to);
    void editLoop(int knob, ParamEdit::Kind kind, int value);
    void fillLoopKnobs();
    engine::LoopSpec loopNow() const noexcept; // as the last press leaves it
    bool loopLeaves() const noexcept;          // on the next bar, as the last press leaves it
    bool mainHeard() const noexcept;
    void fillLoop();
    void stemPad(int slot, double nowMs);               // on SCALE: with a type chosen, that stem of the take on or off
    void splitTake(int slot);                           // into its stems, by the computer of the settings
    void splitAhead(int slot, AudioPool::Handle asset); // a new take, to the computer before its stems are asked for
    StemSplitter::Job splitJob(int slot, AudioPool::Handle asset);
    void readSplits(); // what the computer sent back
    void readAhead(const StemSplitter::Result& r);
    void fillStems();
    void readStemWaves(std::uint32_t budget);
    void pickStemType(int type);
    bool splitting(AudioPool::Handle asset) const noexcept;
    StemPads stemPads() const noexcept;                        // as they will be once what waits is through
    void swapStem(int slot, engine::Stem stem, StemPress how); // a pad of a split take (app/StemSwap.h)
    bool record(int slot, bool retro, const std::optional<PastBars::Span>& bars = {});
    // SAMPLING's bars (app/PastBars.h): the input's last ones, those chosen, and the take they become
    void followPast(double nowMs);
    std::pair<float, float> lastBars() const noexcept;
    int startSessions() const noexcept;
    void fillStart(double nowMs);
    void loadShown(int row);
    void fillCapture(double nowMs);
    void fillLoop(double nowMs);
    void fillWindow();
    gui::home::CaptureView::Bars nextBars(double nowMs, int focus);
    gui::home::CaptureView::Bars comingBars(double nowMs) const;
    void touchWave(int x, int y);
    void chooseLast();
    bool pastKept();
    void keepBars(int slot); // -1: where SHIFT + REC would put them
    // Takes read from the players' tracks (HomeDirect.cpp)
    void prepareDirect(); // has the tracks that takes may be read from opened, and says whether the input's can be read
    // That track: the input deck's, or the library's
    std::size_t trackPlace() const noexcept; // in keys_ and waves_, past their end for none
    const DeckClock& trackClock() const noexcept;
    TrackReader::Track trackAt(std::size_t place) const;
    struct TrackState
    {
        TrackReader::State state; // Unknown while it is read
        const char* why;          // why it cannot be taken, to show
    };
    TrackState trackState() const;
    void refuseTrack();
    engine::Grid inputGrid() const;
    bool takePlayed(int slot, bool retro, bool spare, const std::optional<PastBars::Span>& bars);
    void readTake(int slot, bool spare, DirectCut cut, double beatsLeft);
    void openWindow();
    void moveWindow(int clicks, bool fine) noexcept;
    void hearTrack(double nowMs);
    void centreOnWindow(DeckClock& deck, double nowMs) const;
    bool takeWindow(int slot, bool spare);
    bool ownSound() const noexcept;                                         // INPUT is on MAIN or a take
    bool pastWindow() const noexcept;                                       // and its window shows
    bool windowed() const noexcept { return window_.on() || pastWindow(); } // a pad or REC takes what the window is on
    void hearPast();
    bool barsChosen() const noexcept { return windowed() || past_.chosen(); } // what a pad or REC takes is on screen
    bool cancelDirect(int slot);                                              // false when the pad waits for none
    void takeSnapshot();
    void coverDirects();
    void liftDirects();
    void landDirects(double nowMs);
    bool landDirect(int slot, double nowMs);
    void turn(int knob, int steps);
    void sendSettings();
    void fillEncoders(double nowMs);
    void sendGrid(double nowMs);
    void readTakes(double nowMs);
    void readTitle();
    void setLayout(int index);
    bool groovePage() const noexcept { return over_ == PageKind::Groove; }     // HOT SLICE
    bool slicePages() const noexcept { return slices(over_); }                 // SLICE or HOT SLICE: one waveform
    bool groovePads() const noexcept { return groovePage() && ! track_.on(); } // the pads are variations
    // The page over the layout, and what it and view D ask of TRACK. FX and SLICE set the selected take, so the pads
    // pick it there, and on the stem page until a type is chosen for them. The pads of the others have their own use,
    // but the arranger's.
    void setOver(PageKind page) noexcept
    {
        over_ = page;
        startFocus_ = 0;
        if (! stemsPage())
            view_.stemType = -1; // the page opens on what every take plays
        askTrack();
    }
    void askTrack() noexcept
    {
        if (loopPage() || groovePage() || (stemsPage() && view_.stemType >= 0))
            track_.page(false);
        else if (fxPage() || over_ == PageKind::Slice || stemsPage())
            track_.page(true);
        else
            track_.page({});
    }
    bool fxPage() const noexcept { return over_ == PageKind::Fx; }
    bool stemsPage() const noexcept { return over_ == PageKind::Stems; } // SCALE
    // View D: the pads and the knobs are MAIN's loop's
    bool loopPage() const noexcept
    {
        return over_ == PageKind::Layout && gui::home::frameOf(view_) == gui::home::Frame::Loop;
    }
    // About the takes to come: SAMPLING and the start page
    bool nextTakes() const noexcept { return view_.sampling || onStart(); }
    bool onStart() const noexcept { return over_ == PageKind::Start; }
    // A page in the layout's place, with the selected take's knobs
    bool takePage() const noexcept { return slicePages() || fxPage() || stemsPage(); }
    // PATTERN: the arrangement in the layout's place. The pads and the knobs stay the layout's.
    bool arrangerPage() const noexcept { return over_ == PageKind::Arranger; }
    void selectTake(int slot);
    bool stemsReady(int slot);          // false, and why, when the take has no stems to set
    bool beginEdit(int slot, int what); // a playing take's knob moves: false when it cannot
    void editFx(int knob, ParamEdit::Kind kind, int value, bool fine); // the FX page's knobs
    FxNow fxNow(double nowMs) const;
    void fillFx(double nowMs);
    void changeMainFx(const MainFx& to);
    void sendMainFx();
    bool mainFxPlays() const noexcept;
    bool mainFxLeaves() const noexcept // with the drop, asked for or on its way
    {
        return (gate_.on() && (gate_.stack().fxOff || stripFx_.playing())) || leavingFx_.type != engine::FxType::None;
    }
    engine::FxSlot mainFxNow() const noexcept;
    engine::TakeCommand mainFxCommand(engine::TakeCommand::Kind kind) const noexcept;
    const std::array<ParamId, 6>& knobs() const noexcept;
    const std::array<ParamId, 6>& samplingKnobs() const noexcept;
    int knobTarget() const noexcept;
    void readSliceWave(std::uint32_t& budget);
    using Detail = TakeDetail<gui::home::kSliceWave, engine::kStems>;
    void showHeardWave(const engine::TakeInfo* in, const Detail* detail);
    void readDetail(int slot, std::uint32_t& budget);
    void readDetails(std::uint32_t budget);
    void setSampling(bool on);
    void setMode(ModeState to);
    void overview(int slot, const float* frames, std::uint32_t n, std::uint32_t& budget);
    void event(const engine::TakeEvent& e);
    // A playing take the pad's knobs, overview and cut marks are not for yet: a new take in its place resets them
    void adopt(int slot, const engine::TakeInfo& take);

    engine::Engine& engine_;
    prolink::Link* link_;
    gui::home::HomeView view_;
    std::array<double, 4> peakAt_{}; // IN left, right, OUT left, right
    double lastFrameMs_ = -1;
    // The knobs of a take as last set, in the beats it was counted in then. Shown and turned in its count now.
    std::array<int, engine::kTakes> controlsBeats_{};
    engine::TakeControls shownControls(int slot) const noexcept;
    std::array<engine::TakeControls, engine::kTakes> controls_{}; // performing mode's knobs, each take's
    int pitchRange_ = 12;
    bool halfDouble_ = false;
    int launchBeats_ = 4; // LAUNCH QUANTIZE
    bool cueQuantize_ = false;
    engine::TakeWarp warp_; // the takes to come: WARP, MARKER and SLICE GAP
    void setControls(int slot, const engine::TakeControls& c);
    int picked_ = gui::home::kInputLine; // INPUT, as HomeView.h numbers it
    bool startsOnLine_ = true;           // INPUT was not moved yet: to MASTER with the first player
    double sampleRate_ = 44100;
    std::array<double, 6> turnMs_{-1, -1, -1, -1, -1, -1}; // each knob's last turn: a fast turn moves further
    std::array<double, 16> noticeUntilMs_{};               // a pad's refusal shows until then
    int inputDeck_ = 0;                                    // the deck the input follows, for its switches
    std::array<TimelineInput::Switch, gui::home::TimelineView::kMaxSwitches> switches_{};
    int nextSwitch_ = 0;
    int startGrid_ = 4, startOffsetMs_ = 0; // GRID and OFFSET as the settings start them: SHIFT + turn goes back
    AutoSelect autoSelect_;                 // input.select in MASTER
    bool shift_ = false, quit_ = false;
    PadPage page_; // the pads' slots
    TrackMode track_;
    OwnClock ownClock_;
    ClockIn clockIn_;
    SyncSource syncSource_ = SyncSource::Link;
    gui::home::LinkView::Clock clock_ = gui::home::LinkView::Clock::Master; // what the takes play on
    TapTempo taps_;                                                         // MASTER's, for the own clock
    std::uint32_t clockAsked_ = 0; // the commands sent with the last one that waits for a bar
    bool clockTapped_ = false;     // the own clock was tapped: it counts until STOP
    bool clockRuns_ = false;       // clockUsed() at the last frame
    std::int64_t firstBar_ = 0;    // the timeline's bar that BAR counts from
    int startFocus_ = 0;           // the start page's session in focus
    bool noTakes_ = true;          // the first one closes the start page
    bool sessionChanged_ = false;
    bool listAsked_ = false; // the sessions, for the start page
    double soundMs_ = -1;    // LINE IN last had sound, -1 for never
    DeleteHolds<> holds_;
    int overTold_ = -1; // the pad the panel said is deleted when let go
    GroovePads groovePads_;
    LoopPads loopPads_;
    RoundWave<gui::home::kLoopWave> loopWave_;
    RoundWave<gui::home::kFxWave> wetWave_;                // the FX page's take, after its effects
    std::uint32_t wetTake_ = 0;                            // that take's id, 0 for none
    float wetRound_ = 0;                                   // and its round in beats
    RoundWave<gui::home::kFxPicturePx> mainDry_, mainWet_; // MAIN's 16 beats before and after its effect
    void readWetWave();
    engine::LoopSpec loopSent_; // the last press's, until the engine has taken command loopAt_
    bool loopLeavesSent_ = false;
    std::uint32_t loopAt_ = 0;
    int snapshotPage_ = 0; // the step keys'
    DeleteHolds<kSnapshots>
        stepHolds_;                 // SHIFT + a step key: a tap stores the pads over its snapshot, a hold deletes it
    bool settingsSent_ = false;     // whether the engine has the last take settings
    bool sourceSent_ = true;        // whether the engine has INPUT's source
    std::uint32_t sourceAt_ = 0;    // the command it went with
    bool takeColumnsStale_ = false; // the queue still has the last source's columns
    std::uint32_t armSent_ = 0;     // Engine::sent() after the last new take: INPUT holds until the engine has it
    RecKey recKey_;
    static constexpr double kRecTapMs = 500; // held longer, REC counts from its release
    double recMs_ = -1;                      // when REC was pressed
    double askedMs_ = -1;                    // REC's press, while the release of a tap arms a take. -1: now
    int recSlot_ = -1;                       // the take REC armed last
    DropGate gate_;
    StripFx stripFx_;
    engine::FxSlot leavingFx_; // MAIN's effect as it plays until the drop lands, NONE otherwise
    Wear wear_;
    std::uint32_t varyRoll_ = 0;
    struct GrooveRoll // a take's variations, for the way back
    {
        int slot = -1;
        std::uint32_t id = 0;
        decltype(engine::Groove::pick) pick{};
        bool operator==(const GrooveRoll&) const = default;
    };
    struct StemRoll // the stems of the split takes on MAIN
    {
        std::uint32_t takes = 0;
        std::array<std::uint32_t, engine::kTakes> ids{};
        std::array<engine::StemMask, engine::kTakes> on{};
        bool operator==(const StemRoll&) const = default;
    };
    GrooveRoll grooveRoll(int slot) const;
    StemRoll stemRoll(const StemPads& pads) const;
    RollBack<GrooveRoll> grooveBack_;
    RollBack<StemRoll> stemsBack_;
    int scene_ = -1;               // the snapshot armed or stored last
    std::uint32_t armedAt_ = 0;    // the engine's command count once the last switch of the pads was sent
    std::uint32_t switchMain_ = 0; // the pads that switch leaves on MAIN, one bit each
    enum class SwitchFor : std::uint8_t
    {
        Snapshot,
        Stems, // its pads can still add to it
        Arrangement,
        Cue, // dropped
    };
    SwitchFor switchFor_ = SwitchFor::Snapshot; // what asked for it
    struct Waiting
    {
        int index = -1;       // the snapshot armed, -1 for none. One a drop brings is never here: it cannot be undone
        int scene = -1;       // scene_ before it
        Session before{};     // the pads before it
        bool step = false;    // it is a step of the history
        bool cancels = false; // a cancel is on its way to the engine, at armedAt_
        std::uint32_t counted = 0; // TakesSnapshot::switchCancels before it
        int then = -1;             // the snapshot sent in its place, -1 for none
        Session to{};              // its pads
        int next = -1;             // the snapshot pressed before the engine answered, -1 for none
    };
    Waiting waiting_;
    engine::CueState cue_ = engine::CueState::Off;
    Snapshot cued_;                  // what MAIN goes on with while CUE is on
    int cuedScene_ = -1;             // and scene_ then
    bool stemStep_ = false;          // the history's last step is a stem switch, and what is added to it amends it
    std::uint32_t stemLaunched_ = 0; // the pads it brings to MAIN, one bit each
    std::string takeName_;
    std::array<std::string, 16> names_{};  // each take's, given when it is whole
    std::array<TakeSource, 16> sources_{}; // each take's track and deck when its cut began
    int takesCut_ = 0;
    std::vector<Action> actions_;
    std::function<void(const Action&)> sink_;
    void fire(Action a)
    {
        if (sink_)
            sink_(a);
        else
            actions_.push_back(std::move(a));
    }

    // A deck's last beat, as the link thread heard it.
    struct Beats
    {
        bool valid = false;
        double beatMs = 0;
        int barBeat = 0;
        std::uint32_t trackBeat = 0;
        double bpm = 0;
        std::uint32_t loopBeats = 0, loopFirst = 0;
        int deck = 0;
        std::uint64_t track = 0; // engine/BeatGrid.h Grid::track
        bool operator==(const Beats&) const noexcept = default;
    };
    static Beats beatsOf(const prolink::Player& p, int number, double nowMs);
    Beats beats_, masterBeats_;                         // the input's, and those the takes play on
    PastBars past_;                                     // the input's last bars
    std::int64_t heardPastNs_ = 0, heardPastEndNs_ = 0; // what PHONES go round of them, 0 for none
    double sourceMs_ = 0;                               // when MAIN or the take became the input
    prolink::TrackKey heardOf_; // the track in PHONES, its analysis and its number there (engine/TrackSound.h)
    const prolink::TrackWave* heardWave_ = nullptr;
    std::uint8_t heardId_ = 0;
    WindowRound round_;         // where PHONES are in a window that was moved
    double heardBeat_ = -1;     // the same, in beats of the track. -1 when they play no such window
    DirectWindow window_;       // or the part of its track that a pad takes
    prolink::TrackKey wholeOf_; // the track in view_.capture.whole
    struct Sent
    {
        Beats beats;
        bool once = false;
    };
    Sent sentInput_, sentMaster_;
    AudioPool audio_;                        // the takes' frames
    std::unique_ptr<StemSplitter> splitter_; // reads audio_ while it splits, so it goes first
    std::vector<AudioPool::Handle> splits_;  // handed to it, one reference each until it is done with them
    bool stemsAhead_ = false;
    std::vector<AudioPool::Handle> ahead_; // the takes the computer keeps, no reference held
    int sending_ = 0;                      // on their way there, one reference each
    std::unique_ptr<TrackReader> reader_;
    std::array<prolink::TrackKey, prolink::Titles::kWaves> keys_{}; // the decks' tracks, and the library's
    struct Direct
    {
        std::uint32_t ticket = 0; // 0: none
        bool spare = false;       // its pad gives way, unless MAIN has it
        bool covers = false;      // snap_ shows its pad armed
        std::uint32_t over = 0;   // the take it replaces, 0 for an empty pad
        int beats = 0;
        double beatsLeft = 0; // until the deck has played it, as of `atMs`
        double atMs = 0;
        double bpm = 0; // the deck's, which may be another than the master's
        prolink::TrackKey key;
        TakeSource source;
        std::vector<float> audio; // read, on its way into the pad
    };
    std::array<Direct, engine::kTakes> directs_{};
    std::uint32_t lastTicket_ = 0;
    std::string aheadError_; // why the last take did not get there, shown once
    struct PadAudio
    {
        AudioPool::Handle asset; // the pad's take's own copy of its frames
        std::uint32_t id = 0;    // that take's
    };
    std::array<PadAudio, engine::kTakes> padAudio_{};
    History steps_{audio_}; // the undo history, holding its takes' assets in audio_
    Arranger arranger_{audio_};
    const Arrangement* arranged_ = nullptr;            // the arrangement as the last frame saw it, only compared
    std::array<PadTake, engine::kTakes> arrangedTo_{}; // what it last asked of each pad of arrangedPads_
    std::uint32_t arrangedPads_ = 0;
    bool arrangedFirst_ = false;   // it changed a take or a knob since it was started
    bool arrangedFollows_ = false; // and that is kept as a step
    double lanesMs_ = 0;
    std::array<std::uint32_t, engine::kTakes> applyAt_{}; // Engine::sent() after an undo's command to the pad
    std::uint32_t appliedAt_ = 0;                         // the same for the last undo's last command
    // The knobs' last change: a turn is one step once it rests, or once another setting or pad turns
    double editMs_ = -1;
    // The session on the stick that has what the steps had at a revision: the one saved or loaded last. `saving_`: the
    // revision being saved, 0 for one not kept as a step.
    struct Saved
    {
        int number = 0;
        std::uint32_t revision = 0;
    } saved_;
    std::uint32_t saving_ = 0;
    int editSlot_ = -1;
    // The knob last turned on it: a ParamId, or past them all the FX page's knobs, the groove's rows, the stems and
    // VARY
    int editWhat_ = 0;
    static constexpr int kFxEdit = 1000, kGrooveEdit = 2000, kStemEdit = 3000, kVaryEdit = 4000, kRandomEdit = 5000,
                         kStemMixEdit = 5001;
    MainFx mainFx_;
    bool mainFxOn_ = false, mainFxSent_ = false;
    double mainFxMs_ = -1; // its last change not kept yet
    int fxTile_ = 0;       // the FX page's effect its knobs set
    FxPictures fxPictures_;
    // The engine's takes as this frame read them, a copy: nothing read from it changes or goes during a call
    engine::TakesSnapshot snap_{};
    Sessions sessions_; // saved on the stick, their takes loaded into audio_
    MixFile mix_;       // the arrangement's WAV, at the sessions' rate
    int madeSlot_ = -1; // the pad whose buffer takeFrames made, logged once its command is sent
    double madeMs_ = 0;
    std::array<std::uint32_t, 16> seen_{}; // the playing take the pad's knobs are for, 0 for the next one
    PageKind over_ = PageKind::Start;      // one of Home's own, over the layout: SLICE, HOT SLICE, SCALE, FX
    std::vector<Detail> details_{static_cast<std::size_t>(engine::kTakes)}; // every take's finer waveform
    struct SliceShown // how much of the selected take's is on the SLICE page's waveform
    {
        std::uint32_t id = 0;
        const float* stems = nullptr;
        std::size_t whole = 0, heard = 0;          // the parts that come next
        std::array<float, engine::kStems> gains{}; // what the heard one was added up with
    };
    SliceShown sliceShown_;
    struct StemRead
    {
        AudioPool::Handle of; // the split take the stems' waveforms are of
        std::size_t next = 0; // the part that comes next
    };
    std::array<StemRead, engine::kTakes> stemReads_{};
    int zoom_ = 0;                             // the browse knob in view C: the timeline's span, zoomedBars()
    std::array<bool, 16> hitsToLog_{};         // a take just finished: log where its hits fall
    std::array<bool, 16> overviewDone_{};      // its overview is drawn from its frames
    std::array<WaveRead, 16> overviewParts_{}; // the parts of it drawn so far, a few each turn
    std::array<float, 16> overviewPeak_{};     // the loudest sample in those parts
    std::array<CutMarks, 16> cuts_{};          // where each take was cut, for the timeline
    WaveHistory history_;                      // LINE IN's waveform, for the timeline
    WaveHistory takeHistory_;                  // the take's that INPUT is on
    int backBars_ = 4, aheadBars_ = 8;
    std::array<DeckClock, prolink::Titles::kDeckWaves> deckClocks_{};
    std::array<std::array<bool, 2>, prolink::kMaxPlayer + 1> driveIn_{}; // by player: a drive in its USB and SD slots
    ListedInput listed_;                                                 // the library's track, no key without one
    DeckClock libraryClock_;                                             // the library's track, which no deck plays
    WaveHistory mainHistory_;                                            // what the takes played on MAIN
    std::array<std::shared_ptr<const prolink::TrackWave>, prolink::Titles::kWaves> waves_{}; // what the clocks point to
    bool keptChanged_ = false;
    bool usbStop_ = false, stickReleased_ = false;
};
} // namespace app
