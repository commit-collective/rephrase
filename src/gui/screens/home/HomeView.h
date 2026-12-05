// What the home screen shows: the app's name and version, the players on Pro DJ Link and the one it follows, LINE IN's
// waveform and meter, the takes on the pads and the knobs' settings, and the status row. The app fills it once per frame (app/Home), and the screen reads only this.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace gui::home
{
inline constexpr float kSilentDb = -120.0f; // below the meter's range

struct Level
{
    float db = kSilentDb;     // the meter's level (instant attack, token release)
    float peakDb = kSilentDb; // the held peak
};

// LINE IN's waveform: the last kWaveColumns columns, each the lowest and highest sample of 10 ms, left and right.
// A ring: `next` is where the next column goes, so it is also the oldest.
inline constexpr int kWaveColumns = 400;

struct Wave
{
    struct Column
    {
        float lo = 0, hi = 0;
    };
    std::array<std::array<Column, kWaveColumns>, 2> columns {};
    int next = 0;
};

// Pro DJ Link: Rephrase's own place on it, the players, and the player it follows.
struct LinkView
{
    enum class Phase : std::uint8_t
    {
        Off,       // link=0, or its ports could not be had
        NoNetwork,  // the network has no address
        NoCable,    // the LINK port is not connected
        Addressing, // the network is getting an address
        Listening, // the first 2 s, before it announces itself
        On,        // on the link as `number`
        NoNumber,  // no number free to announce itself with
    };
    Phase phase = Phase::Off;
    int number = 0;
    std::array<std::uint8_t, 4> address {};

    struct Chip
    {
        int number = 0;
        bool master = false, onAir = false, playing = false;
    };
    std::array<Chip, 6> players {}; // the players on the link, by number
    int playerCount = 0;

    // Decks 1 to 4 for the header, [0] deck 1, whether on the link or not.
    struct Deck
    {
        bool present = false, hasStatus = false;
        bool playing = false, master = false, onAir = false, sync = false;
        double tempo = 0; // BPM, 0 unknown
        int barBeat = 0;  // 1 to 4, 0 unknown
        std::array<char, 21> model {};
    };
    std::array<Deck, 4> decks {};
    int devices = 0; // other devices: mixers, computers

    bool autoPick = true; // follows the tempo master
    int followed = 0;     // the player it follows, 0 for none

    // The followed player.
    std::array<char, 21> model {};
    bool present = false, hasStatus = false, hasTrack = false;
    bool playing = false, onAir = false, master = false, sync = false, looping = false;
    double tempo = 0, pitch = 0; // BPM (0 unknown), percent
    std::uint32_t beat = 0;      // in the track, 0 unknown
    int barBeat = 0;             // 1 to 4, 0 unknown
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
    bool onMain = false;    // plays on MAIN
    bool startWait = false, stopWait = false; // starts or stops on the master's next bar
    bool inPhones = false;  // in the headphones
    // A new take of a playing pad, armed or recording: it replaces this one once whole
    State next = State::Empty;
    bool nextWaiting = false;
    int nextBeats = 0;
    float nextProgress = 0, nextWaitBeats = 0;
    bool waiting = false;   // armed, but the deck gives no beats
    bool tempoOff = false;  // the master's tempo is off the take's by more than kTempoOffPercent
    int beats = 0;
    float roundBeats = 0;   // playing: its round in beats, LENGTH included
    float roundStart = 0;   // playing: where its round starts in the take, a share of it (START)
    float tempoScale = 1;   // playing: 2 counted at double its tempo, 0.5 at half (TEMPO MATCH)
    float positionShare = 0; // playing: POSITION, a share of the whole take, later when positive
    std::string notice;     // why a take could not be made, for a moment (app/TakeNotice.h)
    float bpm = 0;
    float progress = 0;     // recording: the share cut. Playing: where it plays in its round
    float waitBeats = 0;    // armed: beats until it starts
    float launchBeats = -1; // playing: beats until it launches from its top, -1 when it does not wait to
    std::string name;       // playing: its name (app/TakeName.h)
    // Playing: the loudest sample of each of kOverview parts of one round, for its clips on the timeline
    static constexpr int kOverview = 96;
    std::array<float, kOverview> overview {};
};

// What a pad shows of its take, the same on the screen's pads, big or small, and on the panel's: one look for each.
// A new take of a playing pad shows as it records. Being in the headphones is a mark of its own (TakeCell::inPhones).
enum class PadLook : std::uint8_t
{
    Empty,     // dark
    Armed,     // waits to record: red, blinking
    Recording, // red
    Stopped,   // dim
    Starting,  // waits for the bar to play: fast flash
    Playing,   // on MAIN: green
    Stopping,  // waits for the bar to stop: fast flash
};
inline PadLook padLook(const TakeCell& c) noexcept
{
    using S = TakeCell::State;
    switch (c.state == S::Playing && c.next != S::Empty ? c.next : c.state)
    {
    case S::Empty: return PadLook::Empty;
    case S::Armed: return PadLook::Armed;
    case S::Recording: return PadLook::Recording;
    case S::Playing: break;
    }
    if (c.startWait)
        return PadLook::Starting;
    if (c.stopWait)
        return PadLook::Stopping;
    return c.onMain ? PadLook::Playing : PadLook::Stopped;
}

// A take plays at the master's tempo, sped up or slowed down. Past this far from its own it says TEMPO: the change of
// pitch is plain to hear.
inline constexpr float kTempoOffPercent = 8.0f;

struct TakesView
{
    std::array<TakeCell, 16> cells {}; // pad 1 first
    int focus = -1;          // the armed or recording take, or a new take of a playing pad, else -1
    bool phonesPage = false; // the pads put takes in and out of the headphones
    std::string_view hint;   // what a pad does now
    int browseTake = -1;     // the browse knob's cursor on a take, else -1
    int selected = -1;       // the last pad pressed, its name shown in the strip
    float deckTempo = 0;     // the followed deck's
    int lengthBeats = 4;     // KNOB 2: a take's length when the deck has no loop, or always when set by hand
    bool learnLength = true; // the deck's loop sets it
    int loopBeats = 0;       // the deck's loop when a take takes its length, else 0
    int gridBeats = 4;       // KNOB 3: the boundaries
    int offsetMs = 0;        // KNOB 4: where takes are cut
};

// Rephrase's own transport, a CDJ's: PLAY starts on the master's next bar, pauses, and unmutes after a pause.
struct TransportView
{
    enum class State : std::uint8_t
    {
        Stopped,  // no take plays on MAIN
        Starting, // a take waits for the master's next bar to play
        Playing,
        Paused,   // the takes on air muted, running on
    };
    State state = State::Stopped;
    float startBeats = -1; // Starting: beats until it plays
};

// Where Rephrase stands among the decks: the master's bars across, now fixed, the input's waveform in the past, and
// the takes as clips, where they were cut and where they play next. Places are in beats from now (app/Timeline.h).
inline constexpr int kTimelinePx = 720; // its widest on the screen
inline constexpr int kTimelineRows = 16; // the clips' rows: one for each take, by pad
struct TimelineView
{
    bool beats = false;       // the master's grid is known. Else the scale is 120 BPM and there are no bars
    float backBeats = 16, aheadBeats = 16;
    float phase = 0;          // now, in beats from the master's last downbeat: 0 to 4
    // The bar now is in, counted since Rephrase started: a bar's shade is tied to its number, so it travels with it
    std::int64_t bar = 0;
    // The counts, by deck (the master at 0), and the phase each was last seen at. fillTimeline's own
    std::array<std::int64_t, 5> barCount {};
    std::array<float, 5> lastPhase {};
    int widthPx = kTimelinePx; // the width it is drawn at
    int nowPx = 0;            // where now is, from the left
    std::array<float, kTimelinePx> past {}; // the input's loudest sample on each pixel left of now, 0 to 1
    std::array<float, kTimelinePx> output {}; // MAIN's, what Rephrase played, the same way
    // A lane for each deck on the link, as Deckbench draws them (layout B): its own beats on the master's.
    struct Lane
    {
        int number = 0;
        bool beats = false;    // its beats come
        float phase = 0;       // now, in beats from its last downbeat
        std::int64_t bar = 0;  // the bar now is in, as TimelineView::bar
        bool master = false, input = false, playing = false, onAir = false;
        double tempo = 0;
        float beatScale = 1;   // one of its beats, in the master's beats: its bars at its own tempo
        std::array<char, 21> model {};
        // Its track's waveform at each pixel, past and ahead, 0 to 1, when its analysis was read
        bool hasWave = false;
        std::array<float, kTimelinePx> wave {};
    };
    std::array<Lane, 4> lanes {};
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
    std::array<Switch, kMaxSwitches> switches {};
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
        float from = 0, to = 0;           // beats from now
        float roundStart = 0, roundBeats = 0; // Plays: where a round starts and its length
        bool onMain = false;
        bool silent = false;  // on air while the transport is stopped
    };
    static constexpr int kMaxClips = 2 * kTimelineRows; // a row holds a cut and what plays, or what records and comes
    int rowCount = 0; // the takes shown: every pad with a take
    std::array<Clip, kMaxClips> clips {};
    int clipCount = 0;
};

// An encoder under the screen: its name and value when it does something on the page, empty otherwise.
struct EncoderView
{
    std::string name, value;
    bool dim = false; // a value at its default
};

// The system meter in the header, read once a second.
struct SystemView
{
    bool valid = false;
    float cpu = 0, busiestCore = 0; // shares of the time, 0 to 1
    float ramUsedMb = 0, ramTotalMb = 0, ramPeakMb = 0;
    float dsp = 0, dspPeak = 0;     // the engine's share of each period over the last second, on average and at most
    float frameMs = 0, frameMaxMs = 0; // a frame's drawing time over the last second, on average and at most
    float fps = 0;
    std::uint64_t xruns = 0;        // since start
    bool xrunLately = false;        // one in the last minute
};

// The home screen's three layouts, picked on the screen or with BAR 1 to 3.
enum class Layout : std::uint8_t
{
    Timeline, // A: one big timeline
    Lanes,    // B: a lane for each deck, and one for the takes
    Pads,     // C: big pads
};
inline constexpr int kLayouts = 3;
inline constexpr const char* kLayoutNames[kLayouts] = {"A", "B", "C"};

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
// The width the timeline is drawn at in each layout (app/Home fills it at that width).
inline constexpr int kLayoutWidth[kLayouts] = {470, 470, 702};
// Places on the screen that a touch finds, shared by the drawing (HomeScreen) and the touch (app/Home).
struct Box
{
    float x = 0, y = 0, w = 0, h = 0;
    bool holds(int px, int py) const noexcept
    {
        const auto fx = static_cast<float>(px), fy = static_cast<float>(py);
        return fx >= x && fx < x + w && fy >= y && fy < y + h;
    }
};
// The tiles under the header, in A and C: decks 1 to 4, then Rephrase's own (4).
inline constexpr float kTilesLeft = 40, kTilesRight = 760, kTilesTop = 60, kTilesHeight = 76, kTilesGap = 8;
inline constexpr float kTilesWidth = (kTilesRight - kTilesLeft - 4 * kTilesGap) / 5;
inline Box tileBox(int i) noexcept
{
    return {std::round(kTilesLeft + static_cast<float>(i) * (kTilesWidth + kTilesGap)), kTilesTop, kTilesWidth, kTilesHeight};
}
// The meters at the left edge, a pair in every layout: IN (LINE IN) then OUT (MAIN, what Rephrase plays). Each is a
// label over a column of two thin sides, L and R. They start under the title row and end with the content.
inline constexpr float kMeterX = 40, kMeterW = 10, kMeterPitch = 20, kMeterLabelH = 14, kMeterBottom = 430;
inline constexpr float kMetersRight = kMeterX + kMeterPitch + kMeterW; // the content starts a little right of it
inline constexpr float meterTop(Layout layout) noexcept
{
    return layout == Layout::Lanes ? 86 : layout == Layout::Pads ? 164 : 166;
}
inline constexpr Box meterBox(Layout layout, int which) noexcept // 0 IN, 1 OUT, label included
{
    return {kMeterX + static_cast<float>(which) * kMeterPitch, meterTop(layout), kMeterW, kMeterBottom - meterTop(layout)};
}
// A touch on the IN meter, with a finger's width round it, but not into OUT.
inline bool inMeterAt(Layout layout, int x, int y) noexcept
{
    const Box m = meterBox(layout, 0);
    return Box {m.x - 8, m.y - 4, m.w + 13, m.h + 8}.holds(x, y);
}

// The share of layout A's timeline that the input's lane takes: more while SAMPLING, the takes' rows have the rest.
inline constexpr float inputLaneShare(bool sampling) noexcept { return sampling ? 0.45f : 0.25f; }

// Layout B's lanes: a lane for each deck on the link, then Rephrase's output at the bottom.
inline constexpr Box kLanesBox {78, 86, 450, 344};
inline constexpr float kLanesGap = 4;
inline float outputLaneHeight() noexcept { return std::clamp(kLanesBox.h * 0.26f, 52.0f, 90.0f); }
inline Box laneBox(int i, int count) noexcept
{
    const float decks = kLanesBox.h - outputLaneHeight() - kLanesGap;
    const float h = count <= 0 ? 0 : std::min(90.0f, (decks - static_cast<float>(count - 1) * kLanesGap) / static_cast<float>(count));
    return {kLanesBox.x, kLanesBox.y + static_cast<float>(i) * (h + kLanesGap), kLanesBox.w, h};
}
inline Box outputLaneBox() noexcept
{
    return {kLanesBox.x, kLanesBox.y + kLanesBox.h - outputLaneHeight(), kLanesBox.w, outputLaneHeight()};
}

// Layout A's timeline: the input's lane at the top (a share of the height, kLaneGap under it), then a row per take.
inline constexpr Box kTimelineBox {78, 166, 450, 264};
inline constexpr float kLaneGap = 6;
inline Box timelineRowsBox(bool sampling) noexcept
{
    const float lane = std::round(kTimelineBox.h * inputLaneShare(sampling));
    return {kTimelineBox.x, kTimelineBox.y + lane + kLaneGap, kTimelineBox.w, kTimelineBox.h - lane - kLaneGap};
}
// The rows share the box, a pixel apart when there is room.
inline float rowGap(const Box& rows, int count) noexcept
{
    return rows.h / static_cast<float>(std::max(count, 1)) >= 6 ? 1.0f : 0.0f;
}
inline Box rowBox(const Box& rows, int count, int row) noexcept
{
    const int n = std::max(count, 1);
    const float gap = rowGap(rows, n);
    const float h = (rows.h - static_cast<float>(n - 1) * gap) / static_cast<float>(n);
    return {rows.x, rows.y + static_cast<float>(row) * (h + gap), rows.w, h};
}
// Layout C's pads, four by four as on the panel (pad 1 bottom left), and the miniature pads of A and B.
inline constexpr Box kBigPadsBox {78, 206, 682, 224};
inline constexpr float kBigPadGap = 6;
inline Box bigPadBox(const Box& r, int i) noexcept
{
    const float w = (r.w - 3 * kBigPadGap) / 4, h = (r.h - 3 * kBigPadGap) / 4;
    return {std::round(r.x + static_cast<float>(i % 4) * (w + kBigPadGap)),
            std::round(r.y + static_cast<float>(3 - i / 4) * (h + kBigPadGap)), std::round(w), std::round(h)};
}
inline constexpr float kMiniLeft = 540, kMiniTop = 288, kMiniGap = 4, kMiniH = 32;
inline constexpr float kMiniW = (760 - kMiniLeft - 3 * kMiniGap) / 4;
inline Box miniPadBox(int i) noexcept
{
    return {kMiniLeft + static_cast<float>(i % 4) * (kMiniW + kMiniGap),
            kMiniTop + static_cast<float>(3 - i / 4) * (kMiniH + kMiniGap), kMiniW, kMiniH};
}

// The take under a touch, 0 to 15, or -1: its row on A's timeline, or its pad in C, or its miniature pad in A and B.
inline int takeAt(Layout layout, const TimelineView& t, bool sampling, int x, int y) noexcept
{
    if (layout == Layout::Pads)
    {
        for (int i = 0; i < 16; ++i)
            if (bigPadBox(kBigPadsBox, i).holds(x, y))
                return i;
        return -1;
    }
    for (int i = 0; i < 16; ++i)
        if (miniPadBox(i).holds(x, y))
            return i;
    if (layout != Layout::Timeline)
        return -1;
    const Box rows = timelineRowsBox(sampling);
    for (int i = 0; i < t.clipCount; ++i)
    {
        const auto& c = t.clips[static_cast<std::size_t>(i)];
        if (rowBox(rows, t.rowCount, c.row).holds(x, y))
            return c.pad >= 1 && c.pad <= 16 ? c.pad - 1 : -1; // pads count from 1
    }
    return -1;
}

// The knob whose label or value is under a touch, 1 to 6, or 0: the encoder strip at the bottom, each knob's column
// centred over it, 139 pixels apart from 54
inline int encoderAt(int x, int y) noexcept
{
    constexpr float kTop = 438, kFirst = 54, kPitch = 139;
    if (static_cast<float>(y) < kTop)
        return 0;
    const auto k = static_cast<int>(std::lround((static_cast<float>(x) - kFirst) / kPitch)) + 1;
    return std::clamp(k, 1, 6);
}

// The layout selector, in the screen's right margin above the encoder strip: three boxes, one over the other.
inline constexpr float kLayoutBoxX = 772, kLayoutBoxY = 350, kLayoutBoxSize = 22, kLayoutBoxGap = 4;
inline constexpr float layoutBoxTop(int i) noexcept { return kLayoutBoxY + static_cast<float>(i) * (kLayoutBoxSize + kLayoutBoxGap); }
// The layout under a touch, or -1. A finger gets a few pixels round each box.
inline int layoutAt(int x, int y) noexcept
{
    constexpr float kSlack = 4;
    const auto fx = static_cast<float>(x), fy = static_cast<float>(y);
    if (fx < kLayoutBoxX - kSlack || fx > kLayoutBoxX + kLayoutBoxSize + kSlack)
        return -1;
    for (int i = 0; i < kLayouts; ++i)
        if (fy >= layoutBoxTop(i) - kSlack * 0.5f && fy <= layoutBoxTop(i) + kLayoutBoxSize + kSlack * 0.5f)
            return i;
    return -1;
}

// The deck under a touch, 1 to 4, or 0: its tile in A and C, its lane in B.
inline int deckAt(Layout layout, const TimelineView& t, int x, int y) noexcept
{
    if (layout == Layout::Lanes)
    {
        for (int i = 0; i < t.laneCount; ++i)
            if (laneBox(i, t.laneCount).holds(x, y))
                return t.lanes[static_cast<std::size_t>(i)].number;
        return 0;
    }
    for (int i = 0; i < 4; ++i)
        if (tileBox(i).holds(x, y))
            return i + 1;
    return 0;
}

struct HomeView
{
    Layout layout = Layout::Timeline;
    std::string_view name, version;
    LinkView link;
    bool lineIn = false;               // the device opened LINE IN
    std::array<Level, 2> lineInLevel;  // left, right
    std::array<Level, 2> mainLevel;    // left, right: what Rephrase plays on MAIN
    bool inputMonitor = false;         // LINE IN is in PHONES
    float phonesMix = 0.5f;            // PHONES on the strip: 1 the cue alone, 0 MAIN alone
    int browseDeck = 0;                // the browse knob's cursor on a deck tile, 1 to 4, else 0
    bool sampling = false;             // the mode: SAMPLING (recording) or performing (app/Modes.h)
    Wave wave;                         // LINE IN's last 4 seconds
    TakesView takes;
    TransportView transport;
    TimelineView timeline;
    std::array<EncoderView, 6> encoders; // knob 1 first
    SystemView system;
    std::string status;                // the renderer: "DJS-1000 · GLES2"
    std::string note;                  // a message for the DJ, shown beside the title until replaced
};
} // namespace gui::home
