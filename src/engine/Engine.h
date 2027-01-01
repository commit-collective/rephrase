// The audio engine. LINE IN goes into a ring all the time and is measured for the screen. Takes are cut from the ring
// and loop once launched (engine/Takes.h). A deck on LINE IN is never passed through, or it would be heard twice.
//
// MAIN and PHONES play the same. While CUE is on, MAIN goes on with a recording of the sequence it played, looping, and
// what plays is heard in PHONES alone. Everything else is as without it. CUE off, MAIN has what plays again from the
// launch boundary on.
//
// It is the audio device's hal::AudioCallback (the CodecGroup calls process() once per period on its real-time
// thread). The UI sends it commands through a lock-free queue: a pad, the followed deck's last beat, the settings. It
// sends back what happened to the takes through another, and their state through a triple buffer. The peaks and
// load figures are atomics the UI reads once per frame. process() never allocates, locks or does I/O.
//
// Time. The deck's beats come with the monotonic clock's time. process() keeps a map from that clock to LINE IN's
// frames, from when each period wakes: it follows the earliest wake-ups closely and later ones slowly, so a late
// wake-up hardly moves it. A beat then lands on the frame the input delivers it at, the input's latency later.
#pragma once

#include "base/BeatPoint.h"
#include "base/rt/LoadHistogram.h"
#include "base/rt/SpscQueue.h"
#include "base/rt/TripleBuffer.h"
#include "engine/Looper.h"
#include "engine/MixBlock.h"
#include "engine/Monitor.h"
#include "engine/Takes.h"
#include "engine/TakesSnapshot.h"
#include "engine/TrackSound.h"
#include "engine/WaveSplitter.h"
#include "hal/Audio.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <span>
#include <vector>

namespace engine
{
inline constexpr double kSlowestBpm = 70.0; // a take of 32 beats fits at this tempo and above
inline constexpr double kRingMarginSeconds = 4.0;
inline constexpr double kGraceMs = 60.0; // a pad hit this late after a boundary still takes it

// From the UI to the audio thread.
// Where takes are cut from: LINE IN, MAIN as Rephrase plays it, or one take's sound (kSourceTake + its slot)
inline constexpr int kSourceLineIn = 0, kSourceMain = 1, kSourceTake = 2;

struct TakeCommand
{
    enum class Kind : std::uint8_t
    {
        Arm,        // slot, buffer, capacity, spare, startNs: an empty pad, or a new take of a playing one
        Retro,      // slot, buffer, capacity, spare: the beats that just played, or those from startNs to endNs, which
                    // are lengthBeats and start on barBeat and trackBeat. The input's last beat was at beatNs,
                    // beatsAfter their end
        Cancel,     // slot
        Main,       // slot: starts from its top or stops, on the master's next bar
        Cue,        // on, once MAIN's sequence is recorded whole, or off on the launch boundary. Undone while it waits
        Clear,      // slot
        Grid,       // the input deck: where takes are cut
        MasterGrid, // the master: where takes play
        Settings,   // length, grid, offset
        Play,       // the transport: pauses, goes on, or starts again what STOP stopped
        Stop,       // the transport: the takes on MAIN stop on the next bar, at once the second time
        Controls,   // slot, controls: performing mode's knobs
        Source,     // source: what the takes armed from now on are cut from
        HearPast,   // startNs, endNs, beatNs: PHONES go round what the source played then in its place, with the input
                    // monitor on, and were at its start at beatNs. endNs 0: as it plays again
        Restore,    // slot, restored: a whole take put back
        Rebind,     // slot, take, buffer, stems: a whole take's audio, moved or just split
        Switch,     // slot, pad: its part of a snapshot, staged
        SwitchGo,   // the parts staged: on the next bar, all on the same one
        SwitchCancel, // what SwitchGo asked for, as long as its bar has not come
        MainFx,       // fx, fxOn: the effect on MAIN. Off waits for a drop that is on its way
        Drop, // pads, fx, fxOn: these go on or off MAIN and its effect is as given, all on the next launch boundary
        Loop, // loop: MAIN's loop. None lets go of it on the launch boundary
    };
    Kind kind = Kind::Grid;
    int slot = 0;
    float* buffer = nullptr;
    std::uint32_t capacity = 0;          // frames
    bool spare = false;                  // Arm, Retro: over a playing take only if MAIN can spare it
    std::int64_t startNs = 0, endNs = 0; // Retro: when its beats played, 0 for those up to the last boundary.
                                         // Arm: startNs is when it was asked for, 0 for now
    int beatsAfter = 0;                  // Retro, with endNs
    const float* stems = nullptr;        // Rebind
    // Grid: whether the deck plays and beats, its last beat (when, place in the bar and in the track), tempo, loop.
    bool valid = false;
    std::int64_t beatNs = 0;
    int barBeat = 0;
    std::uint32_t trackBeat = 0;
    double bpm = 0;
    std::uint32_t loopBeats = 0, loopFirst = 0;
    int deck = 0;            // the player
    std::uint64_t track = 0; // its track (engine/BeatGrid.h Grid::track)
    // Settings.
    int lengthBeats = 4, gridBeats = 4;
    bool learnLength = true;
    bool halfDouble = false; // TEMPO MATCH HALF/DOUBLE
    int launchBeats = 4;     // LAUNCH QUANTIZE
    bool cueQuantize = true; // CUE QUANTIZE
    int goBeats = 0;         // SwitchGo: where it falls, 0 for LAUNCH QUANTIZE
    double offsetMs = 0;
    TakeWarp warp;               // a new take's
    TakeControls controls;       // Controls
    int countBeats = 0;          // Controls: the take's beats they were set in, 0 for as it is counted now
    std::uint32_t take = 0;      // Controls: the take they were set for, 0 for whichever plays
    int source = kSourceLineIn;  // Source
    TakeBank::Restored restored; // Restore
    TakeBank::Switch pad;        // Switch
    FxSlot fx;                   // MainFx, Drop, SwitchGo with `drop`
    bool fxOn = false;           // the same
    std::uint32_t pads = 0;      // Drop: one bit each
    bool drop = false;           // SwitchGo: MAIN's effect changes as the pads switch
    bool keepCue = false;        // SwitchGo: a cue about to end goes on. Stop: with nothing playing it stays on too
    LoopSpec loop;               // Loop, SwitchGo with `setLoop`
    bool setLoop = false;        // SwitchGo: MAIN's loop becomes `loop` as the pads switch
};

class Engine final : public hal::AudioCallback
{
public:
    // The device's channels: LINE IN left and right, MAIN and PHONES left and right (-1 = none). Set before start.
    // [message]
    void setLineIn(int left, int right) noexcept;
    void setOutputs(int mainLeft, int mainRight, int phonesLeft, int phonesRight) noexcept;
    // The input's latency and the round trip (input and output), in frames, as the device reports them. [message]
    void setLatency(int inputFrames, int roundTripFrames) noexcept;
    bool hasLineIn() const noexcept { return lineIn_[0] >= 0; }

    // hal::AudioCallback
    void prepare(const hal::AudioFormat& format) override;
    void process(const hal::AudioIO& io) noexcept override;

    // LINE IN's highest absolute sample since the last call, channel 0 left, 1 right. [UI]
    float takeLineInPeak(int channel) noexcept { return peaks_[static_cast<std::size_t>(channel & 1)].exchange(0.0f); }
    // MAIN's peak on one side since the last call: what Rephrase plays there, for the OUT meter.
    float takeMainPeak(int channel) noexcept
    {
        return mainPeaks_[static_cast<std::size_t>(channel & 1)].exchange(0.0f);
    }
    // The input monitor: what the takes are cut from in PHONES, never LINE IN in MAIN (engine/Monitor.h).
    void setInputMonitor(bool on) noexcept { monitor_.store(on, std::memory_order_relaxed); }
    // The input deck's track in PHONES, in place of LINE IN
    TrackSound& trackSound() noexcept { return trackSound_; }
    // Whether the takes are heard in PHONES: not in SAMPLING mode, where only the input is
    void setPhonesTakes(bool on) noexcept { phonesTakes_.store(on, std::memory_order_relaxed); }
    float loadAverage() const noexcept { return loadAvg_.load(std::memory_order_relaxed); } // share of the period
    float takeLoadMax() noexcept { return loadMax_.exchange(0.0f); }
    // The engine's share of each period since the last call, on average and at most, for the system meter. [UI]
    struct Load
    {
        float average = 0, peak = 0;
    };
    Load takeMeterLoad() noexcept;
    // How the periods' loads spread since the last call: their 99th percentile and the late ones, for the log. [UI]
    base::rt::LoadHistogram::Spread takeLoadSpread() noexcept { return spread_.take(); }
    // The next column of LINE IN's waveform, oldest first. False when none is waiting. [UI]
    bool popWaveColumn(base::WaveColumn& out) noexcept { return lineWave_.columns.pop(out); }
    // The next of MAIN's, what the takes play there. [UI]
    bool popMainColumn(base::WaveColumn& out) noexcept { return mainWave_.columns.pop(out); }

    // The same before MAIN's effect. [UI]
    bool popMainDryColumn(base::WaveColumn& out) noexcept { return mainDryWave_.columns.pop(out); }
    // The next of the take that is the source. None comes while the source is another. [UI]
    bool popTakeColumn(base::WaveColumn& out) noexcept { return takeWave_.columns.pop(out); }

    // What the takes play, with MAIN's effect, for a file: in PHONES alone while CUE is on. From the next period on,
    // until it is turned off. popMix() gives it in order, and a gap in the blocks' numbers says that some were lost.
    // [UI]
    // The take whose sound after its effects popWetColumn() gives, -1 for none
    void watchTake(int slot) noexcept { watched_.store(slot, std::memory_order_relaxed); }
    bool popWetColumn(base::WaveColumn& out) noexcept { return wetWave_.columns.pop(out); }
    void setMixCopy(bool on) noexcept { mixCopy_.store(on, std::memory_order_relaxed); }
    bool popMix(MixBlock& out) noexcept { return mix_.pop(out); }

    // The takes. [UI]
    double rate() const noexcept { return sampleRate_; }
    double pastMs() const noexcept;              // how long what Rephrase plays is kept, for takes of it
    std::uint32_t takeCapacity() const noexcept; // frames a take's buffer holds: 32 beats at kSlowestBpm
    bool send(const TakeCommand& c) noexcept
    {
        if (! commands_.push(c))
            return false;
        ++sent_;
        if (c.kind != TakeCommand::Kind::Grid && c.kind != TakeCommand::Kind::MasterGrid)
            editSent_ = sent_;
        return true;
    }
    // Edits that belong together: all of them reach the audio thread in the same period, or none is sent
    bool sendAll(std::span<const TakeCommand> commands) noexcept
    {
        if (! commands_.pushAll(commands))
            return false;
        sent_ += static_cast<std::uint32_t>(commands.size());
        editSent_ = sent_;
        return true;
    }
    // Whether a snapshot that has `applied` commands has every one sent but the decks' beats, which come all the time
    // and change no pad, with room in the queue for a command a pad
    bool editsApplied(std::uint32_t applied) const noexcept
    {
        return static_cast<std::int32_t>(applied - editSent_) >= 0 && sent_ - applied <= kCommands - 2 * kTakes;
    }
    std::uint32_t sent() const noexcept { return sent_; } // the commands sent so far: TakesSnapshot::applied follows
    bool popTakeEvent(TakeEvent& out) noexcept { return events_.pop(out); }
    const TakesSnapshot& takes() const noexcept { return snapshot_.read(); }
    const base::BeatPoint& beat() const noexcept { return beat_.read(); } // [MIDI sync thread]

private:
    void command(const TakeCommand& c, std::uint64_t now) noexcept;
    double frameAt(std::int64_t ns) const noexcept;
    double heardNs(std::uint64_t frame) const noexcept;
    void publishBeat(std::uint64_t next) noexcept;

    std::array<int, 2> lineIn_{-1, -1};
    std::array<int, 4> outputs_{-1, -1, -1, -1}; // MAIN L, R, PHONES L, R
    int inputLatency_ = 0, roundTrip_ = 0;
    double sampleRate_ = 44100.0;
    int waveFrames_ = 441; // frames in one column
    // A waveform in the making, and its columns on their way to the UI, which takes them every frame
    struct WaveTap
    {
        WaveSplitter split;
        int filled = 0;                                     // frames in the column so far
        base::rt::SpscQueue<base::WaveColumn, 256> columns; // 1.7 s of them
    };
    void tap(WaveTap& t, float left, float right) noexcept
    {
        t.split.add(left, right);
        if (++t.filled < waveFrames_)
            return;
        (void)t.columns.push(t.split.take()); // full only when the UI stalls: the column is dropped
        t.filled = 0;
    }
    // What the takes of the source are cut from, as it came so far
    const CaptureRing& sourceRing() const noexcept { return source_ == kSourceLineIn ? ring_ : internal_; }
    WaveTap lineWave_, mainWave_, mainDryWave_, wetWave_, takeWave_;
    std::atomic<int> watched_{-1};
    std::array<std::atomic<float>, 2> peaks_{};
    std::array<std::atomic<float>, 2> mainPeaks_{};
    void copyMix(std::uint64_t first, int frames, const FxClock& clock) noexcept;
    std::atomic<bool> mixCopy_{false};
    base::rt::SpscQueue<MixBlock, 2048> mix_; // 3 s, for a UI that stalls on the stick
    std::atomic<bool> monitor_{false};
    InputMonitor inputMonitor_; // the audio thread's, goes toward monitor_
    std::atomic<bool> phonesTakes_{true};
    float phonesTakesGain_ = 1; // the audio thread's, ramps toward phonesTakes_
    static constexpr int kScratchFrames = kPeriodMax;
    std::array<float, kScratchFrames> mainL_{}, mainR_{};           // what plays, then MAIN
    std::array<float, kScratchFrames> phonesL_{}, phonesR_{};       // what plays, for PHONES
    std::array<float, kScratchFrames> tapL_{}, tapR_{};             // the take recorded from, as it sounds
    std::array<float, kScratchFrames> wetL_{}, wetR_{};             // the take watched, after its effects
    std::array<float, 2 * std::size_t{kScratchFrames}> pastPart_{}; // what PHONES go round, interleaved
    PhonesAlign phonesAlign_;
    TrackSound trackSound_;
    std::atomic<float> loadAvg_{0}, loadMax_{0}, meterMax_{0};
    // The sum of the periods' loads in units of 1/10000 and their count. They wrap: the meter takes differences.
    std::atomic<std::uint32_t> loadSum_{0}, loadCount_{0};
    std::uint32_t meterSum_ = 0, meterCount_ = 0; // their values at the meter's last reading [UI]
    base::rt::LoadHistogram spread_;

    std::vector<float> ringStorage_; // sized in prepare(), never again
    CaptureRing ring_;
    // What Rephrase plays itself, when takes are cut from it: frame f of the outputs is numbered f + the round trip,
    // the LINE IN frame it lines up with, so the input grid cuts it as it cuts LINE IN
    std::vector<float> internalStorage_;
    CaptureRing internal_;
    int source_ = kSourceLineIn;
    struct
    {
        bool on = false;
        double from = 0, frames = 0; // in the ring, before OFFSET
        double start = 0;            // a frame it is at its start on
    } heardPast_;
    bool checkPast() noexcept;
    void hearPast(int frames, float* phonesL, float* phonesR, bool on) noexcept;
    TakeBank bank_;
    TakeSettings settings_;
    std::vector<float> effectStorage_; // the takes' effects' and MAIN's
    FxUnit mainFx_;
    struct
    {
        bool waits = false;
        FxSlot fx;
        bool on = false;
    } dropFx_; // what mainFx_ is set to with the drop
    void settleMainFx() noexcept;
    void followMainLoop(std::uint64_t first) noexcept;
    template <class Change>
    bool loopUpTo(Looper& looper, int n, const FxClock& clock, bool heard, std::int64_t left, Change change) noexcept;
    void loopMain(std::uint64_t first, int n, const FxClock& clock) noexcept;
    void changeLoop(const LoopSpec& to) noexcept;
    bool loopPlays() const noexcept; // though every take under it stopped, and paused or not
    std::vector<float> loopStorage_; // two recordings of MAIN, before its effect
    Looper looper_;
    // CUE
    int sequence() const noexcept;
    CueState cueState() const noexcept;
    void toggleCue() noexcept;
    void roomMain(std::uint64_t first, int n, const FxClock& clock) noexcept;
    static constexpr int kRoomBeats = kLongestTake + 2; // Looper::hold's room to start on a beat
    std::vector<float> roomStorage_;                    // two recordings of what plays, with MAIN's effect
    Looper room_;
    bool fxChanged_ = false;        // MAIN's effect was set
    std::uint32_t mainChanges_ = 0; // the takes' and the loop's, as room_ last knew them
    LoopState mainLoop_;
    bool roomPlays_ = false; // whether the room hears MAIN, held or not
    LoopSpec nextLoop_;      // what looper_ becomes on the boundary the bank waits for
    bool mainStopped_ = true;
    static constexpr std::uint32_t kCommands = 64;
    base::rt::SpscQueue<TakeCommand, kCommands> commands_;
    std::uint32_t sent_ = 0;          // [UI]
    std::uint32_t switchCancels_ = 0; // [audio] SwitchCancel's that came in time
    std::uint32_t editSent_ = 0;      // [UI] sent_ after the last one that is not a deck's beat
    std::uint32_t applied_ = 0;       // [audio]
    TakeEvents events_;
    base::rt::TripleBuffer<TakesSnapshot> snapshot_;
    base::rt::TripleBuffer<base::BeatPoint> beat_;
    bool clockSet_ = false;
    double clockNs_ = 0; // the monotonic time of frame 0
};
} // namespace engine
