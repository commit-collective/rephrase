// What the home screen shows: the app's name and version, the players on Pro DJ Link and the one it follows, LINE IN's
// waveform and meter, the takes on the pads and the knobs' settings, and the status row. The app fills it once per
// frame (app/Home), and the screen reads only this.
#pragma once

#include "base/WaveColumn.h"
#include "gui/screens/home/WaveInk.h"
#include "gui/screens/project/SessionRow.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace gui::home
{
inline constexpr float kSilentDb = -120.0f; // below the meter's range

// INPUT, what takes are cut from: 0 MASTER or a player's number for the track on that deck, past every player's number
// LINE IN, then what Rephrase plays itself: a track from a drive's library, its MAIN, or one take's sound (kInputTake +
// the take's slot).
inline constexpr int kInputLine = 99, kInputLibrary = 100, kInputMain = 101, kInputTake = 102;
inline bool deckInput(int input) noexcept
{
    return input < kInputLine;
}
inline bool internalInput(int input) noexcept
{
    return input >= kInputLibrary;
}
// MASTER, DECK n, LINE IN, LIBRARY, MAIN or TAKE n, as the strip and the header show it
inline std::string inputText(int input)
{
    if (input == 0)
        return "MASTER";
    if (input == kInputLine)
        return "LINE IN";
    if (input == kInputLibrary)
        return "LIBRARY";
    if (input == kInputMain)
        return "MAIN";
    return (input > kInputMain ? "TAKE " + std::to_string(input - kInputTake + 1) : "DECK " + std::to_string(input));
}

struct Level
{
    float db = kSilentDb;     // the meter's level (instant attack, token release)
    float peakDb = kSilentDb; // the held peak
};

// Pro DJ Link: Rephrase's own place on it, the players, and the player it follows.
struct LinkView
{
    enum class Phase : std::uint8_t
    {
        Off,        // link=0, or its ports could not be had
        NoNetwork,  // the network has no address
        NoCable,    // the LINK port is not connected
        Addressing, // the network is getting an address
        Listening,  // before it announces itself, or on an address it may still drop
        On,         // on the link as `number`
        NoNumber,   // no number free to announce itself with
    };
    Phase phase = Phase::Off;
    bool hadCable = false; // since Rephrase started
    bool connecting() const noexcept { return phase == Phase::Addressing || phase == Phase::Listening; }
    // Something is wrong with it. A cable that was never there is not.
    bool warns() const noexcept
    {
        return phase == Phase::NoNetwork || phase == Phase::NoNumber || (phase == Phase::NoCable && hadCable);
    }
    int number = 0;
    std::array<std::uint8_t, 4> address{};

    struct Chip
    {
        int number = 0;
        bool master = false, onAir = false, playing = false;
    };
    std::array<Chip, 6> players{}; // the players on the link, by number
    int playerCount = 0;
    int masterNumber = 0; // the tempo master Rephrase follows, 1 to 6, 0 none
    enum class Clock : std::uint8_t
    {
        Master, // the tempo master's beats
        Midi,   // a MIDI clock that comes in
        Own,    // Rephrase's own
    };
    Clock clock = Clock::Master;  // what the takes play on
    Clock source = Clock::Master; // what they follow when it is there: SYNC SOURCE, or its own with SYNC off
    double masterTempo = 0;       // the BPM of the one they play on, 0 unknown

    // Decks 1 to 4 for the header, [0] deck 1, whether on the link or not.
    struct Deck
    {
        bool present = false, hasStatus = false;
        bool playing = false, master = false, onAir = false, sync = false;
        double tempo = 0; // BPM, 0 unknown
        int barBeat = 0;  // 1 to 4, 0 unknown
        bool looping = false;
        std::uint32_t loopBeats = 0; // 0 when not known
        std::array<char, 21> model{};
    };
    std::array<Deck, 4> decks{};
    int devices = 0; // other devices: mixers, computers

    bool autoPick = true;   // follows the tempo master
    bool fromTrack = false; // a deck or LIBRARY: its takes come from the track on a drive
    bool direct = false;    // and that can be read now
    bool lineIn = false;    // LINE IN is the input, cut on the clock the takes play on
    int followed = 0;       // the player it follows, 0 for none and for LINE IN. The master while the input is internal
    int internal = 0; // kInputLibrary, kInputMain or kInputTake + a slot when the input is inside Rephrase, else 0

    // The followed player.
    std::array<char, 21> model{};
    bool present = false, hasStatus = false, hasTrack = false;
    bool playing = false, onAir = false, master = false, sync = false, looping = false;
    double tempo = 0, pitch = 0;                // BPM (0 unknown), percent
    std::uint32_t beat = 0;                     // in the track, 0 unknown
    int barBeat = 0;                            // 1 to 4, 0 unknown
    std::uint32_t loopBeats = 0, loopFirst = 0; // 0 when not known
    // Its track, as the drive it is on names it (link/Titles.h).
    enum class Title : std::uint8_t
    {
        None,    // no track, or not a rekordbox one
        Reading, // the drive's database is being read
        Found,
        Failed,
    };
    Title titleState = Title::None;
    std::string title, artist;
    std::uint32_t trackId = 0;
    int trackSource = 0, trackSlot = 0; // the player whose drive has it, and its slot (2 SD, 3 USB)
};

// A pad's take.
struct TakeCell
{
    enum class State : std::uint8_t
    {
        Empty,
        Armed,
        Recording,
        Playing,
    };
    State state = State::Empty;
    bool onMain = false;                      // plays on MAIN
    bool muted = false;                       // PAUSE silences it: it runs on, unheard
    bool reading = false;                     // armed: its track is being read from the player
    bool startWait = false, stopWait = false; // starts or stops on the master's next bar
    // A new take of a playing pad, armed or recording: it replaces this one once whole
    State next = State::Empty;
    bool nextWaiting = false;
    int nextBeats = 0;
    float nextProgress = 0, nextWaitBeats = 0;
    bool waiting = false;  // armed, but the deck gives no beats
    bool tempoOff = false; // the master's tempo is off the take's by more than kTempoOffPercent
    int beats = 0;
    float roundBeats = 0;     // playing: its round in beats, LENGTH included
    float roundStart = 0;     // playing: where its round starts in the take, a share of it (START)
    float tempoScale = 1;     // playing: 2 counted at double its tempo, 0.5 at half (TEMPO MATCH)
    float positionShare = 0;  // playing: POSITION, a share of the whole take, later when positive
    bool sliced = false;      // playing: on SLICE (engine::Warp)
    float markerBeats = 0.5f; // playing: its slices' length
    float stepBeats = 0.5f;   // playing: its groove's steps
    enum class SliceGap       // what fills a slice that ends before the next marker
    {
        Silence,
        Loop,
        PingPong,
    };
    SliceGap sliceGap = SliceGap::Loop;
    float speed = 1;        // playing: how fast its beats go by, 1 at its own tempo
    std::string notice;     // why a take could not be made, for a moment (app/TakeNotice.h)
    float bpm = 0;          // playing: the tempo it was cut at, whatever TEMPO MATCH counts it at. 0 unknown
    float progress = 0;     // recording: the share cut. Playing: where it plays in its round
    float waitBeats = 0;    // armed: beats until it starts
    float launchBeats = -1; // playing: beats until it launches from its top, -1 when it does not wait to
    bool stacked = false;   // playing: goes on or off MAIN with the drop (app/DropGate.h)
    int heardBars = 0;      // playing: how long MAIN has heard it the same way (app/Wear.h)
    bool stale = false;     // and that is long
    std::string name;       // playing: its name (app/TakeName.h)
    std::string title;      // its name without the numbers after the title
    // Playing: the waveform of the whole take, for its pad and its clips on the timeline
    static constexpr int kOverview = 384;
    std::array<base::WaveColumn, kOverview> overview{};
};

// What a pad shows of its take, the same on the screen's pads, big or small, and on the panel's: one look for each.
// A new take of a playing pad shows as it records.
enum class PadLook : std::uint8_t
{
    Empty,     // dark
    Armed,     // waits to record: red, blinking
    Recording, // red
    Stopped,   // dim
    Starting,  // waits for the bar to play: fast flash
    Playing,   // on MAIN: green
    Stopping,  // waits for the bar to stop: fast flash
    Stacked,   // waits for the drop, on or off MAIN: slow flash
};
inline PadLook padLook(const TakeCell& c) noexcept
{
    using S = TakeCell::State;
    switch (c.state == S::Playing && c.next != S::Empty ? c.next : c.state)
    {
    case S::Empty:
        return PadLook::Empty;
    case S::Armed:
        return PadLook::Armed;
    case S::Recording:
        return PadLook::Recording;
    case S::Playing:
        break;
    }
    if (c.stacked)
        return PadLook::Stacked;
    if (c.startWait)
        return PadLook::Starting;
    if (c.stopWait)
        return PadLook::Stopping;
    return c.onMain ? PadLook::Playing : PadLook::Stopped;
}

// A take plays at the master's tempo, sped up or slowed down. Past this far from its own it says TEMPO: the change of
// pitch is plain to hear.
inline constexpr float kTempoOffPercent = 8.0f;

// Whether a playing take's place in its round is worth showing: only when it is heard.
inline bool showsPlace(const TakeCell& c) noexcept
{
    return c.onMain && ! c.muted;
}

// MAIN goes on with a loop of what it played, and what plays is heard in the headphones alone. As engine::CueState
enum class Cue : std::uint8_t
{
    Off,
    Waits, // to turn on
    On,
    Leaves,
};

struct TakesView
{
    std::array<TakeCell, 16> cells{}; // pad 1 first
    int focus = -1;                   // the armed or recording take, or a new take of a playing pad, else -1
    int selected = -1;                // the last pad pressed, its name shown in the strip
    bool showSelected = true;         // SELECTED TAKE: it has a row on A and C while it is not heard
    float deckTempo = 0;              // the followed deck's
    int lengthBeats = 4;              // KNOB 2: a take's length when the deck has no loop, or always when set by hand
    bool learnLength = true;          // the deck's loop sets it
    int loopBeats = 0;                // the deck's loop when a take takes its length, else 0
    int gridBeats = 4;                // KNOB 3: the boundaries
    int offsetMs = 0;                 // KNOB 4: where takes are cut
};

// STRIP HOLD (app/DropGate.h)
struct GateView
{
    bool on = false;
    bool dropping = false; // off: the drop waits for its beat
    int snapshot = -1;     // the one stacked, -1 for none
};
// The snapshots on the step keys, and what each would change
struct SnapshotsView
{
    static constexpr int kKeys = 16, kPages = 4;
    struct Cell
    {
        bool stored = false;
        // Pads, one bit each: on MAIN now and in the snapshot, only in the snapshot, only on MAIN now. A pad whose
        // take differs in the snapshot comes in.
        std::uint32_t stays = 0, comesIn = 0, goesOut = 0;
    };
    int page = 0;
    int current = -1; // of all the snapshots, -1 for none
    int armed = -1;
    bool drops = false;   // the armed one waits for the drop
    float waitBeats = -1; // until the armed one switches in, -1 when it is not known
    std::array<Cell, kKeys> cells{};
    std::array<bool, kPages> any{}; // the pages that hold some
};
// MAIN's effect, always in the header
struct MainFxView
{
    std::string name;
    int percent = 0;
    bool on = false;
    bool leaving = false; // it goes off with the drop
};

// Rephrase's own transport, a CDJ's: PLAY starts on the master's next bar, pauses, and unmutes after a pause.
struct TransportView
{
    enum class State : std::uint8_t
    {
        Stopped,  // no take plays on MAIN
        Starting, // a take waits for the master's next bar to play
        Playing,
        Paused, // the takes on air muted, running on
    };
    State state = State::Stopped;
    bool stops = false;    // STOP waits for its bar
    float startBeats = -1; // Starting: beats until it plays
};

inline constexpr int kTimelinePx = 780; // its widest on the screen
// SAMPLING: what a take keeps of the input, over its waveform on the timeline (app/PastBars.h). Places are in beats of
// the input from now, `beatScale` of the timeline's to one of them.
struct CaptureView
{
    static constexpr int kBackBars = 6, kAheadBars = 6; // what shows on each side of now
    // With a window on what Rephrase played, which has nothing ahead: what shows before now, and the most it goes back
    static constexpr int kPastBars = 15, kPastAheadBars = 1;
    bool beats = false;  // the input gives beats
    bool heard = false;  // LINE IN, the deck's track or Rephrase itself can be recorded
    bool track = false;  // takes come from a track, not from LINE IN
    std::string missing; // why the track cannot be taken, empty when it can
    float beatScale = 1;
    enum class Mark : std::uint8_t // what a stretch of bars is
    {
        Coming, // what the next take would record, or the armed one will
        Chosen, // the past ones a pad keeps
        Recording,
        Window, // the part of the deck's track, or of what Rephrase played, that a pad takes at once
    };
    struct Bars
    {
        Mark mark = Mark::Coming;
        float from = 0, to = 0;
        bool shown() const noexcept { return to > from; } // none when empty
        bool recent() const noexcept { return to > -4; }  // the last ones, not from further back
    };
    // Bars played while the deck goes round its loop, where they are in the track: from inside the loop, and no longer
    // than it. Ones that go on past its end go on from its start.
    Bars inLoop(Bars b) const noexcept
    {
        const float loop = loopTo - loopFrom;
        if (! b.shown() || loop <= 0)
            return b;
        constexpr float kNear = 0.05f; // now moves on between two beats, and a boundary may be a hair before the loop
        float into = std::fmod(b.from - loopFrom, loop);
        into = into < 0 ? into + loop : into;
        if (into > loop - kNear || b.to - b.from >= loop)
            into = 0;
        const float from = loopFrom + into;
        return {b.mark, from, from + std::min(b.to - b.from, loop)};
    }
    Bars kept;                      // what a pad records or keeps now
    Bars other;                     // and what it would with SHIFT, or without it
    float loopFrom = 0, loopTo = 0; // the input's loop, none when empty
    bool window = false;            // `kept` is a window on the deck's track, and there is no `other`
    bool pinned = false;            // it was moved: the page stands still round it
    float now = 0;                  // where the deck is then. All the places here are from the middle of the page
    bool phones = false;            // PHONES go round a window that was moved, on a track or not,
    float phonesAt = 0;             // and are here in it
    std::array<base::WaveColumn, kTimelinePx> whole{}; // the whole track
    float wholePhones = 0;                             // where PHONES are in it, as the next ones
    float wholeFrom = 0, wholeTo = 0, wholeNow = 0;    // the window and the deck in it, from 0 to 1
    bool round = false;                                // `kept` goes round it (inLoop), and there is no `other`
    int recording = -1;                                // the pad that records: 0 to 15
    int recPad = -1;      // the one REC would record on, free or over its take. None while it would cancel.
    int takeBeats = 4;    // how long the next take is
    bool recHeld = false; // REC is held: a press records on any pad, over its take too
    int held = -1;        // SHIFT holds this pad to delete its take
    float heldShare = 0;  // and how far it is, 1 once it can be let go
    int beatsDone = 0;    // recording: the beat it is on, from 1
    int beatsTotal = 0;   // and its length
};

// The start page: the ways to begin
enum class StartCard : std::uint8_t
{
    Sampling,
    Sessions, // PROJECT
    View,
    Settings,
    Controls,
};
inline constexpr int kStartCards = 5;
struct StartView
{
    enum class Input : std::uint8_t
    {
        Ready,
        Connecting, // LINK is not up yet, and nothing on LINE IN
        NoCable,    // the LINK port is not connected, and nothing on LINE IN
        NoPlayers,  // nothing on LINK, and nothing on LINE IN
        Silent,     // LINE IN is the input, and has no sound
        NoTrack,    // the input deck's cannot be read
        NoBeats,
    };
    static constexpr int kBackBars = 2, kAheadBars = 2; // what its waveform shows on each side of now
    Input input = Input::NoPlayers;
    std::vector<project::SessionRow> sessions; // those used last
    int focus = 0;                             // the one a push of SELECT loads
    std::string message;                       // why there are none
    std::string progress;                      // while one loads
};

// Where Rephrase stands among the decks: the master's bars across, now fixed, the input's waveform in the past, and
// the takes as clips, where they were cut and where they play next. Places are in beats from now (app/Timeline.h).
inline constexpr int kTimelineRows = 16; // the clips' rows: one for each take, by pad
inline constexpr int kShownRows = 8;     // the most rows A and C show: the takes that matter most, the rest counted
// Layout A: all that is heard, from where it starts together to where it does again. It stands still.
struct SequenceView
{
    float beats = 16;              // its length
    float at = 0;                  // the playhead
    bool moves = false;            // it shows: something plays, waits or records
    enum class Wait : std::uint8_t // what a take waits for or does
    {
        None,
        Records,
        Recording,
        Starts,
        Stops,
        DropsIn,
        DropsOut,
    };
    struct Row
    {
        int pad = 0;        // 0 to 15
        bool plays = false; // its loops show
        bool heard = false;
        float first = 0, round = 4; // where its first loop starts, at 0 or before, and a loop's beats
        Wait wait = Wait::None;
        float waitBeats = -1;   // until it starts, or until it is whole. -1 not known
        float from = 0, to = 0; // the place of what it waits for, none when empty
    };
    std::array<Row, kShownRows> rows{};
    int rowCount = 0, hidden = 0;
    // fillSequence's own: now and where the sequence started, in beats, the take it started with, and where in its loop
    // each take was then
    double now = 0, origin = 0;
    int leads = -1;
    std::array<double, 16> starts{};
};

struct TimelineView
{
    bool beats = false; // the master's grid is known. Else the scale is 120 BPM and there are no bars
    float backBeats = 16, aheadBeats = 16;
    float phase = 0; // now, in beats from the master's last downbeat: 0 to 4
    // The bar now is in, counted since Rephrase started: a bar's shade is tied to its number, so it travels with it
    std::int64_t bar = 0;
    bool counting = false;     // the clock is seen to run: not Rephrase's own while nothing uses it
    std::int64_t barShown = 0; // BAR, from 1 when the playback began, 0 for none
    // The counts, by deck (the master at 0), and the phase each was last seen at. fillTimeline's own
    std::array<std::int64_t, 5> barCount{};
    std::array<float, 5> lastPhase{};
    // How far now is into its pixel: what scrolls by the master's beats steps to the next pixel together
    float intoPx = 0;
    // Where the bars (as the counts) and the waveforms (by deck) are held against the steady clock. fillTimeline's own
    std::array<double, 5> gridHeld{};
    std::array<std::int64_t, 5> waveHeld{};
    std::int64_t pastHeld = 0, outputHeld = 0;
    int widthPx = kTimelinePx;                          // the width it is drawn at
    int nowPx = 0;                                      // where now is, from the left
    std::array<base::WaveColumn, kTimelinePx> past{};   // the input's waveform on each pixel left of now
    std::array<base::WaveColumn, kTimelinePx> output{}; // MAIN's, what Rephrase played, the same way
    // A lane for each deck on the link, as Deckbench draws them (layout C): its own beats on the master's.
    struct Lane
    {
        int number = 0;
        bool beats = false;   // its beats come
        float phase = 0;      // now, in beats from its last downbeat
        std::int64_t bar = 0; // the bar now is in, as TimelineView::bar
        float intoPx = 0;     // the same for its own beats
        bool master = false, input = false, playing = false, onAir = false;
        bool live = false; // heard: it plays, on air when a mixer says what is
        double tempo = 0;
        float beatScale = 1;            // one of its beats, in the master's beats: its bars at its own tempo
        float loopFrom = 0, loopTo = 0; // the loop it is in, in its own beats from now, none when empty
        std::array<char, 21> model{};
        // Its track's waveform at each pixel, past and ahead, when its analysis was read
        bool hasWave = false;
        std::array<base::WaveColumn, kTimelinePx> wave{};
    };
    std::array<Lane, 4> lanes{};
    // SAMPLING: what SHIFT + an empty pad would take now, in beats from now, on the input's lane
    bool retroShown = false;
    float retroFrom = 0, retroTo = 0;
    // Where the input changed deck, in beats from now, and the deck it went to
    static constexpr int kMaxSwitches = 8;
    struct Switch
    {
        float at = 0;
        int deck = 0;
    };
    std::array<Switch, kMaxSwitches> switches{};
    int switchCount = 0;
    int laneCount = 0;
    struct Clip
    {
        enum class Kind : std::uint8_t
        {
            Cut,       // where it was cut
            Recording, // being cut, up to now
            Coming,    // what is left to cut, or an armed take's place
            Plays,     // the rounds it plays, one after the other
        };
        Kind kind = Kind::Plays;
        int pad = 0, row = 0;
        float from = 0, to = 0;               // beats from now
        float roundStart = 0, roundBeats = 0; // Plays: where a round starts and its length
        bool onMain = false;
        bool silent = false; // on air while the transport is stopped
    };
    static constexpr int kMaxClips = 3 * kTimelineRows; // a row holds a cut, what plays and what it launches at most
    int rowCount = 0;                                   // the takes shown, kShownRows at most
    int hiddenTakes = 0;                                // the takes with a row that did not fit
    std::array<Clip, kMaxClips> clips{};
    int clipCount = 0;
};

// An encoder under the screen: its name and value when it does something on the page, empty otherwise.
struct EncoderView
{
    std::string name, value;
    bool dim = false;      // a value at its default
    bool internal = false; // INPUT inside Rephrase: drawn in its accent
    bool held = false;     // it cannot move while a take records: drawn darker
    bool mark = false;     // what it does stands in amber in the picture: a square of it beside its name
};

// What an effect does, as the FX page draws it: a column a pixel, each from `lo` to `hi`, 0 the bottom of the box and 1
// its top. The front is what the effect makes, and the back what it is made from.
struct FxSpan
{
    float lo = 0, hi = 0; // the same: nothing there
    bool operator==(const FxSpan&) const = default;
};
inline constexpr int kFxPicturePx = 157;
enum class FxDraw : std::uint8_t
{
    Bars, // the columns as they are
    Line, // a line through their middles
    Area, // filled, with smooth edges
};
struct FxLayer : std::array<FxSpan, kFxPicturePx>
{
    FxDraw as = FxDraw::Bars;
};
struct FxPicture
{
    FxLayer back{}, front{};
    float base = -1; // the height of a thin line across, below 0 for none
    int parts = 1;   // the beats it shows, a thin line between them
};
// An effect on the FX page
struct FxTile
{
    std::string name;
    float amount = 0;  // 0 to 1
    bool empty = true; // no effect there
    FxPicture picture;
    float marker = -1; // where it is now, a share of the picture's width, below 0 for none
};
inline constexpr int kFxMainTile = 3, kFxTiles = kFxMainTile + 1; // a take's three effects, then MAIN's
inline constexpr std::size_t kFxWave = 559;                       // the columns of the take after its effects

// A page in the layout's place: one of the selected take, or the arrangement's
enum class HomePage
{
    None,
    Start,
    Slice,
    Groove, // HOT SLICE
    Stems,  // SCALE
    Fx,
    Arranger, // PATTERN
};

// The system's readings on the settings page, taken once a second.
struct SystemView
{
    bool valid = false;
    float cpu = 0, busiestCore = 0; // shares of the time, 0 to 1
    float ramUsedMb = 0, ramTotalMb = 0, ramPeakMb = 0;
    float dsp = 0, dspPeak = 0;        // the engine's share of each period over the last second, on average and at most
    float frameMs = 0, frameMaxMs = 0; // a frame's drawing time over the last second, on average and at most
    float fps = 0;
    std::uint64_t xruns = 0; // since start
    bool xrunLately = false; // one in the last minute
    float celsius = 0;       // the processor's temperature, 0 when not known
};

// The home screen's four layouts, picked on the screen or with BAR 1 to 4. SAMPLING has its own screen.
enum class Layout : std::uint8_t
{
    Sequence, // A: what MAIN plays as one sequence
    Pads,     // B: big pads
    Grid,     // C: the decks and the takes on one grid
    Loop,     // D: MAIN's loop, on the pads
};
inline constexpr int kLayouts = 4;
inline constexpr const char* kLayoutNames[kLayouts] = {"A", "B", "C", "D"};

// A length in beats as a CDJ shows a loop's: the number alone, 1/4, 1/2, 1, 2, 4 and so on, and to the sixteenth
// between them: 3/4, 1 1/2.
inline std::string beatsText(float beats)
{
    const long s = std::lround(beats * 16);
    const long whole = s / 16;
    long num = s % 16, den = 16;
    while (num != 0 && num % 2 == 0)
    {
        num /= 2;
        den /= 2;
    }
    if (num == 0)
        return std::to_string(whole);
    const std::string part = std::to_string(num) + "/" + std::to_string(den);
    return whole == 0 ? part : std::to_string(whole) + " " + part;
}
// The SLICE page's waveform, of the whole selected take
inline constexpr std::size_t kSliceWave = 2048;

// The selected take's groove, for SLICE and HOT SLICE: the variation on in each row, and what each slice plays
inline constexpr int kGrooveRows = 4, kGroovePicks = 4; // as the engine has them, asserted by the app
struct GrooveView
{
    static constexpr int kMaxSlices = 256;
    struct Slice
    {
        std::uint8_t from = 0;  // the step it plays
        std::uint8_t parts = 1; // how many times its start plays
        bool silent = false, back = false;
        std::int8_t row = -1; // the row that changed it, for its colour, -1 when none did
    };
    bool ready = false;                   // a playing take is selected
    bool pads = false;                    // the pads are the variations now, not the takes: the grid is lit
    std::array<int, kGrooveRows> pick{};  // 0 off, 1 subtle to 4 wild
    std::array<int, kGrooveRows> heard{}; // the same, as it plays now: VARY's variation or its own
    std::array<Slice, kMaxSlices> slices{};
    bool on() const noexcept
    {
        return std::any_of(heard.begin(), heard.end(), [](int p) { return p != 0; });
    }
};

// The stems of a take, for SCALE
inline constexpr int kStemTypes = 4; // in the engine's order, asserted by the app
struct TakeStems
{
    enum class State : std::uint8_t
    {
        NoTake,
        Whole,
        Queued,
        Splitting,
        Split,
    };
    State state = State::NoTake;
    int percent = -1; // of the split, -1 when not known
    std::array<bool, kStemTypes> on{};
    std::array<float, kStemTypes> level{}; // where each one's knob stands, 0 to 1, off or not
    std::array<float, kStemTypes> gain{};  // how much of each the take plays, 0 while it is off
    bool main = false;                     // on MAIN, or on its way there
    bool waiting = false;                  // its launch or its stop waits for the launch quantize

    // The first stem MAIN plays, or will play, from a take that does not play `type` there, -1 for none
    int instead(std::size_t type) const noexcept
    {
        if (state != State::Split || ! main || on[type])
            return -1;
        const auto first = std::find(on.begin(), on.end(), true);
        return first == on.end() ? -1 : static_cast<int>(first - on.begin());
    }
};
// The waveforms of a split take's stems, each as its overview is
using StemWaves = std::array<std::array<base::WaveColumn, TakeCell::kOverview>, kStemTypes>;

// The 16 beats MAIN goes round in, a pad each, and its loop on them. Places are in beats of the round.
inline constexpr int kLoopCells = 16, kLoopWave = 48 * kLoopCells; // the waveform's columns
struct LoopView
{
    enum class Cell : std::uint8_t
    {
        Off,   // a press would do nothing now
        Ready, // one can be pressed
        In,    // where a loop will start, once its OUT is pressed, or a pad held to move an end
        Loop,
    };
    // What a beat's pad shows, on its lamp and on its key
    enum class Look : std::uint8_t
    {
        Off,
        Ready,
        Loop,  // in the loop
        Waits, // in a loop that has not started, or its IN
        Heard, // where the loop is
        Main,  // where MAIN is, or would be without the loop
    };
    bool on = false;
    bool waits = false;               // until all of it has played
    bool leaves = false;              // it is let go on the next bar, in beatsLeft
    float beatsLeft = -1;             // -1 when not known
    bool heard = false;               // MAIN plays
    float from = 0, to = 0;           // the loop
    float askedFrom = 0, askedTo = 0; // the one it was made last, the same but while it `changes`
    bool changes = false;             // once that has played. The one before is heard until then
    float beat = 0;                   // where MAIN is, under the loop too
    float loopBeat = -1;              // where the loop is, -1 while none is heard
    int in = -1;                      // the pad that waits for its OUT, or is held to move an end, -1 for none
    std::string name;                 // the length of the one asked for
    std::array<Cell, kLoopCells> cells{};
    std::array<base::WaveColumn, kLoopWave> wave{};

    // On one pad together, MAIN has the first half of the beat and the loop the second
    Look look(int pad) const noexcept
    {
        const bool loopHere = over() && pad == static_cast<int>(loopBeat) % kLoopCells;
        const bool mainHere = (heard || over()) && pad == static_cast<int>(beat) % kLoopCells;
        if (mainHere && (! loopHere || firstHalf()))
            return Look::Main;
        if (loopHere)
            return Look::Heard;
        switch (cells[static_cast<std::size_t>(pad)])
        {
        case Cell::Off:
            return Look::Off;
        case Cell::Ready:
            return Look::Ready;
        case Cell::In:
            return Look::Waits;
        case Cell::Loop:
            return waits ? Look::Waits : Look::Loop;
        }
        return Look::Off;
    }
    bool firstHalf() const noexcept { return beat - static_cast<float>(static_cast<int>(beat)) < 0.5f; }
    // It is what is heard. The takes go on under it.
    bool over() const noexcept { return loopBeat >= 0; }
    float share() const noexcept { return over() && to > from ? (loopBeat - from) / (to - from) : 0; }
};

// The arrangement: a lane for each pad it has, where the pad is heard on MAIN and where a knob of it is turned. Places
// are in beats from its start.
struct ArrangerView
{
    struct Block
    {
        double from = 0, to = 0;
        int take = 0; // of `names`
    };
    struct Lane
    {
        int pad = 0;
        std::vector<Block> blocks;
        std::vector<double> turns;
    };
    std::vector<Lane> lanes;
    std::vector<std::string> names; // the takes'
    double beats = 0;               // its length, 0 for none
    bool loop = false;
    bool playing = false, recording = false;
    double at = 0;  // playing or recording: where it is, below 0 until its first bar
    float wav = -1; // how much of its WAV is written, 0 to 1, below 0 for none being made

    bool grows() const noexcept { return recording && ! loop; }
    // The beats its lanes are wide. A recording that grows has room ahead, twice as much each time it is full, so
    // where it is moves on evenly.
    double span() const noexcept
    {
        double wide = grows() ? 32 : 4;
        while (grows() && (wide < beats || wide <= at))
            wide *= 2;
        return grows() ? wide : std::max(wide, beats);
    }
    // Where a block ends: one still going on is recorded up to where it is
    bool goesOn(const Block& b) const noexcept { return grows() && b.to >= beats && at > beats - 4; }
    double endOf(const Block& b) const noexcept { return goesOn(b) ? std::max(at, b.from) : b.to; }
};

struct HomeView
{
    Layout layout = Layout::Sequence;     // under SAMPLING and the pages
    HomePage page = HomePage::None;       // over the layout
    std::array<FxTile, kFxTiles> fx{};    // for the FX page
    int fxTile = 0;                       // the one its knobs set
    WaveStyle waveStyle = WaveStyle::Rgb; // every waveform's
    std::array<base::WaveColumn, kSliceWave> sliceWave{};
    std::array<base::WaveColumn, kSliceWave> heardWave{}; // its stems as they are heard, when not all of them are full
    bool partHeard = false;                               // some of its stems are off or lower
    std::array<float, kStemTypes> heardStems{};           // how much of each it plays then
    std::span<const base::WaveColumn> audible() const { return partHeard ? heardWave : sliceWave; }
    std::array<base::WaveColumn, kFxWave> fxWet{}; // the selected take's round after its effects, only the levels
    struct MainFxWave
    {
        std::array<base::WaveColumn, kFxPicturePx> dry{}, wet{};
        float progress = 0;
    };
    MainFxWave fxMain; // MAIN's 16 beats before and after its effect, a column a pixel
    GrooveView groove;
    std::array<TakeStems, 16> stems{}; // for the stem page, a take each
    std::array<StemWaves, 16> stemWaves{};
    bool shift = false; // held, for what a page says SHIFT does
    int stemType = -1;  // the type its pads switch, -1 for none
    LoopView loop;
    std::string_view name, version;
    LinkView link;
    bool lineIn = false;              // the device opened LINE IN
    std::array<Level, 2> lineInLevel; // left, right
    std::array<Level, 2> mainLevel;   // left, right: what Rephrase plays on MAIN
    bool inputMonitor = false;        // LINE IN is in PHONES
    Cue cue = Cue::Off;
    float cueBeats = -1;   // until it turns on or off
    bool track = false;    // the pads select a take and launch nothing (app/TrackMode.h)
    bool sampling = false; // the mode: SAMPLING (recording) or performing (app/Modes.h)
    TakesView takes;
    TransportView transport;
    GateView gate;
    SnapshotsView snapshots;
    MainFxView mainFx;
    TimelineView timeline;
    SequenceView sequence;
    CaptureView capture;
    StartView start;
    ArrangerView arranger;
    std::array<EncoderView, 6> encoders; // knob 1 first
    SystemView system;
    std::string status; // the renderer: "DJS-1000 · GLES2"
    std::string note;   // a message for the DJ, shown beside the title until replaced
};
// How the screen is laid out: as the layout, or as the page over it
enum class Frame : std::uint8_t
{
    Sequence,
    Capture, // SAMPLING
    Start,
    Pads,
    Grid,
    Take, // SLICE, HOT SLICE and FX: the selected take over the whole width
    Loop, // MAIN's loop over the whole width
    Stems,
    Arranger,
};
inline Frame frameOf(const HomeView& view) noexcept
{
    switch (view.page)
    {
    case HomePage::None:
        break;
    case HomePage::Start:
        return Frame::Start;
    case HomePage::Stems:
        return Frame::Stems;
    case HomePage::Arranger:
        return Frame::Arranger;
    case HomePage::Slice:
    case HomePage::Groove:
    case HomePage::Fx:
        return Frame::Take;
    }
    if (view.sampling)
        return Frame::Capture;
    constexpr Frame kFrames[kLayouts] = {Frame::Sequence, Frame::Pads, Frame::Grid, Frame::Loop};
    return kFrames[static_cast<std::size_t>(view.layout)];
}
} // namespace gui::home
