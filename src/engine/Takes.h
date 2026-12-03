// The takes: a pad is a slot. An empty slot is armed, starts on the followed deck's next boundary, is cut from LINE
// IN's ring as it arrives, then loops locked to the deck. Plain code, run by the audio thread with the frames passed
// in, so it is tested on the host (tests/takes_test.cpp). Nothing here allocates: the UI hands each take its buffer.
//
// Frames. Everything is counted in LINE IN's frames (CaptureRing). The grid's beats are already moved to the frames
// that carry them (the engine adds the input's latency). A take plays ahead by the round trip, the input's latency
// and the output's, so that what leaves the unit is in time with what the deck plays.
//
// A take's life:
//   Empty → Armed (a pad) → Recording (the deck's next boundary, moved by the offset) → Playing (the take is whole)
//   Empty → Recording (a retro take: the beats that ended on the deck's last boundary, copied from the ring at once)
//   Armed or Recording → Empty (the pad again: cancelled, never heard)
//   Playing → Empty (cleared: it fades out)
// A take plays in the headphones from the moment it is whole. Sending it to MAIN, or taking it off, waits for its
// next line of the grid (a beat, two, or the bar). It moves back in line with a short crossfade when two bars of the
// deck in a row find it off by the same amount, more than kDriftFrames. One bar alone moves nothing: a beat packet
// that comes late, or a beat count that is briefly wrong, would throw it off. While the deck is paused, it loops on
// its own.
#pragma once

#include "engine/BeatGrid.h"
#include "engine/CaptureRing.h"

#include <array>
#include <cstdint>

namespace engine
{
inline constexpr int kTakes = 16;
inline constexpr int kSeamFrames = 128;   // recorded past the end and blended into the start: a loop without a click
inline constexpr int kRampFrames = 256;   // a take fading in or out of an output
inline constexpr int kJumpFrames = 256;   // the crossfade when a take moves back in line
inline constexpr int kDriftFrames = 220;  // 5 ms: a take further from the deck's bar than this is moved
inline constexpr int kChunkFrames = 16384; // the most a take copies from the ring in one period

enum class TakeState : std::uint8_t
{
    Empty,
    Armed,
    Recording,
    Playing,
};

struct TakeSettings
{
    double rate = 44100.0;
    int lengthBeats = 4; // a take's length when the deck has no loop
    int gridBeats = 4;   // the boundaries: 1, 2, 4 (the bar), 8 or 16 beats
    int offsetFrames = 0; // where takes are cut, later when positive
    int roundTripFrames = 0;
    int graceFrames = 0; // a pad hit this late after a boundary still takes it
};

// What the UI shows of a take.
struct TakeInfo
{
    TakeState state = TakeState::Empty;
    bool onMain = false;  // on air (it is always in the headphones while it plays)
    bool pending = false; // going to or off MAIN at its next line
    bool waiting = false; // armed, but the deck gives no beats: it does not play, or is not followed
    int beats = 0;
    std::uint32_t frames = 0; // one round
    float bpm = 0;        // the tempo it was cut at
    float progress = 0;   // recording: the share cut. Playing: where it plays
    float waitBeats = 0;  // armed: beats until it starts
};

struct TakeEvent
{
    enum class Kind : std::uint8_t
    {
        Started,   // value: the start's place in the bar
        Finished,  // value: its length in beats
        Cancelled,
        Lost,      // the ring no longer held its frames
        Refused,   // a retro take: value 0 when the deck gives no beats, 1 when the ring does not reach back far
                   // enough, 2 when the deck has not played that long
        Realigned, // value: how far it moved, in frames
        OnAir,     // value: 1 on MAIN, 0 off
        Transport, // value: the transport's state (Transport)
    };
    Kind kind = Kind::Started;
    int slot = 0;
    double value = 0;
};

// rephrase's transport, a synced CDJ's: PLAY starts on the next bar of the deck the grid comes from (at once when
// there are no beats), and pressed again stops at once. STOP stops too. Stopped, the takes on air are silent and the
// takes held off air still play in the headphones. The takes run on in time either way.
enum class Transport : std::uint8_t
{
    Stopped,
    Starting,
    Playing,
};

class TakeBank
{
public:
    void play() noexcept; // PLAY/PAUSE: starts, or stops at once

    void stop() noexcept;
    Transport transport() const noexcept { return transport_; }

    void setSettings(const TakeSettings& s) noexcept { settings_ = s; }
    const TakeSettings& settings() const noexcept { return settings_; }
    // The followed deck's beats. A new anchor on the first beat of a bar brings the playing takes back in line.
    void setGrid(const Grid& g) noexcept;

    // Arms an empty slot. `buffer` holds 2 * capacity floats. `now` is the frame the pad was hit at.
    bool arm(int slot, float* buffer, std::uint32_t capacityFrames, std::uint64_t now) noexcept;
    // Cuts an empty slot's take from what already played: the take's length of beats that ended on the deck's last
    // boundary. Refused (an event) without the deck's beats, when the ring does not hold them all, or when the deck
    // has not played them all since it last started.
    bool retro(int slot, float* buffer, std::uint32_t capacityFrames, const CaptureRing& ring) noexcept;
    void cancel(int slot) noexcept;     // an armed or recording take: dropped
    void toggleMain(int slot) noexcept; // a playing take: to MAIN or off it at its next line, or the change undone
    void clear(int slot) noexcept;      // any take: gone, a playing one after a fade

    // One period: [first, first + frames). The ring already holds these frames. Adds the takes to the outputs.
    void process(const CaptureRing& ring, std::uint64_t first, int frames, float* mainL, float* mainR, float* phonesL,
                 float* phonesR) noexcept;

    TakeInfo info(int slot) const noexcept;
    bool popEvent(TakeEvent& out) noexcept;

    // The frames of a whole take, for the UI once it is Playing: the take never writes them again until it is armed.
    const float* frames(int slot) const noexcept { return takes_[index(slot)].buffer; }
    std::uint32_t length(int slot) const noexcept { return takes_[index(slot)].length; }

private:
    struct Take
    {
        TakeState state = TakeState::Empty;
        float* buffer = nullptr;
        std::uint32_t capacity = 0;
        std::uint64_t armedAt = 0;
        Beat start;                   // the deck's beat it started on
        std::int64_t startFrame = 0;  // where it was cut
        int beats = 0;
        double framesPerBeat = 0;
        std::uint32_t length = 0;     // frames in one round
        std::uint32_t copied = 0;
        std::int64_t origin = 0;      // a frame where a round starts
        std::int64_t oldOrigin = 0;   // during a jump
        int jumpLeft = 0;
        float phones = 0, main = 0;   // gains now
        bool toMain = false;          // the MAIN gain it goes to
        bool pending = false;
        std::int64_t untilSwitch = -1; // frames until the pending change, -1 until counted
        bool clearing = false;
        bool moveSeen = false;        // the last bar found it off by `move`
        std::int64_t move = 0;
    };

    static std::size_t index(int slot) noexcept { return static_cast<std::size_t>(slot) % kTakes; }
    void push(TakeEvent::Kind kind, int slot, double value = 0) noexcept;
    int fittingBeats(const Take& t) const noexcept;
    void begin(Take& t, int slot, const Beat& start, std::int64_t startFrame, int beats) noexcept;
    void startTake(Take& t, int slot, const Beat& b, const CaptureRing& ring) noexcept;
    void copy(Take& t, int slot, const CaptureRing& ring) noexcept;
    void render(Take& t, int slot, std::uint64_t first, int frames, float* mainL, float* mainR, float* phonesL,
                float* phonesR) noexcept;
    double searchFrom(const Take& t) const noexcept;
    std::int64_t framesToNextLine(const Take& t, std::uint64_t outFrame) const noexcept;

    TakeSettings settings_;
    Grid grid_;
    Transport transport_ = Transport::Stopped;
    void setTransport(Transport t) noexcept;
    double playingSince_ = 0; // the first beat of the deck's current run of beats
    double lastBar_ = -1;     // the frame of the last downbeat seen, -1 when the beats stopped
    std::uint64_t now_ = 0; // the end of the last period
    std::array<Take, kTakes> takes_ {};
    std::array<TakeEvent, 64> events_ {};
    std::size_t eventHead_ = 0, eventTail_ = 0;
};
} // namespace engine
