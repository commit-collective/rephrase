// What the home screen shows: the app's name and version, the players on Pro DJ Link and the one it follows, LINE IN's
// waveform and meter, the takes on the pads and the knobs' settings, and the status row. The app fills it once per frame (app/Home), and the screen reads only this.
#pragma once

#include <array>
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

// Pro DJ Link: rephrase's own place on it, the players, and the player it follows.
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
    bool onMain = false, pending = false; // on air, and a change of that waiting for its line
    bool waiting = false;   // armed, but the deck gives no beats
    bool tempoOff = false;  // the deck's tempo is off the take's by more than kTempoOffPercent
    int beats = 0;
    float bpm = 0;
    float progress = 0;     // recording: the share cut. Playing: where it plays
    float waitBeats = 0;    // armed: beats until it starts
};

inline constexpr float kTempoOffPercent = 0.5f;

struct TakesView
{
    std::array<TakeCell, 16> cells {}; // pad 1 first
    int focus = -1;          // the armed or recording take, else -1
    float deckTempo = 0;     // the followed deck's
    int lengthBeats = 4;     // KNOB 1: a take's length when the deck has no loop
    int loopBeats = 0;       // the deck's loop when a take takes its length, else 0
    int gridBeats = 4;       // KNOB 2: the boundaries
    int offsetMs = 0;        // KNOB 3: where takes are cut
};

// rephrase's own transport, a synced CDJ's: PLAY starts on the master's next bar.
struct TransportView
{
    enum class State : std::uint8_t
    {
        Stopped,  // takes play only in the headphones
        Starting, // PLAY pressed, waits for the master's next bar
        Playing,
    };
    State state = State::Playing;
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

struct HomeView
{
    std::string_view name, version;
    LinkView link;
    bool lineIn = false;               // the device opened LINE IN
    std::array<Level, 2> lineInLevel;  // left, right
    Wave wave;                         // LINE IN's last 4 seconds
    TakesView takes;
    TransportView transport;
    std::array<EncoderView, 6> encoders; // knob 1 first
    SystemView system;
    std::string status;                // the renderer: "DJS-1000 · GLES2"
    std::string note;                  // a message for the DJ, shown in the header until replaced
};
} // namespace gui::home
