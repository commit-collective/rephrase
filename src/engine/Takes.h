// The takes: a pad is a slot. An empty slot is armed, starts on the input deck's next boundary, is cut from LINE IN's
// ring as it arrives, then loops on the master deck's bars, as a normal CDJ plays. Plain code, run by the audio thread
// with the frames passed in, so it is tested on the host (tests/takes_test.cpp). Nothing here allocates: the UI hands
// each take its buffer.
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
//   Playing, armed again → a new take cut beside it, which replaces it once whole and plays on where it played
// Two decks give beats: the input deck, whose boundaries the takes are cut on, and the master, whose bars they play
// on. The decks are taken to be synced. Once whole, a take is stopped: it runs on unheard, in the deck's phase.
// Started, it launches from its top on the master's next bar, like a clip launched with a bar's quantize, and plays on
// MAIN. Stopped, it leaves MAIN on the master's next bar. MAIN is the mix of what plays here. Where that mix is heard,
// the speakers or only the headphones, is the engine's to say (engine/Engine.h).
// A take moves back in line with a short crossfade when two of the master's
// bars in a row find it off by the same amount, more than kDriftFrames. One bar alone moves nothing: a beat packet
// that comes late, or a beat count that is briefly wrong, would throw it off. A smaller offset is eased back a little
// each period. Without the master's beats, it loops on its own and starts or stops at once.
// Tempo follow: a take plays at the master's tempo, read faster or slower like a record (its pitch moves with it).
// Its rate moves to a new tempo over about 50 ms, and its place in the round is kept while it moves.
#pragma once

#include "engine/BeatGrid.h"
#include "engine/CaptureRing.h"
#include "engine/Scheduler.h"
#include "engine/TakeVoice.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace engine
{
inline constexpr int kSeamFrames = 128; // recorded past the end and blended into the start: a loop without a click
// Blends `tail`, what followed the end, into `start`: the round joins up as it was played. Both hold kSeamFrames,
// interleaved stereo.
inline void blendSeam(float* start, const float* tail) noexcept
{
    for (int i = 0; i < kSeamFrames; ++i)
    {
        const float w = static_cast<float>(i) / kSeamFrames;
        for (int c = 0; c < 2; ++c, ++start, ++tail)
            *start = *start * w + *tail * (1 - w);
    }
}

inline constexpr int kPeriodMax = 1024;            // the most frames one process() may bring
inline constexpr int kRampFrames = 256;            // a take fading in or out of MAIN
inline constexpr int kLaunchFadeFrames = 32;       // a take starting from silence on its bar: no click, the hit kept
inline constexpr int kJumpFrames = 256;            // the crossfade when a take moves back in line
inline constexpr int kDriftFrames = 220;           // 5 ms: a take further from the deck's bar than this is moved
inline constexpr int kCopyFramesPerPeriod = 16384; // the most the takes copy from the ring in one period, all together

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
    int lengthBeats = 4;     // a take's length when the deck has no loop, or always when not learnt
    bool learnLength = true; // a deck's loop sets the length and where takes start
    int gridBeats = 4;       // the boundaries: 1, 2, 4 (the bar), 8 or 16 beats
    int offsetFrames = 0;    // where takes are cut, later when positive
    int roundTripFrames = 0;
    int graceFrames = 0; // a pad hit this late after a boundary still takes it
    // TEMPO MATCH. Off (NORMAL), a take plays at the master's tempo over its own. On (HALF/DOUBLE), a launch from its
    // top picks half, its own or double its tempo, whichever is nearest the master's, and keeps it until it launches
    // again.
    bool halfDouble = false;
    int launchBeats = 4;     // LAUNCH QUANTIZE: launches, stops and switches fall every 1, 4 (the bar), 8 or 16 beats
    bool cueQuantize = true; // and in CUE too. Off, they fall at once there, in time all the same
    TakeWarp warp;           // a new take's
};

// What the UI shows of a take.
struct TakeInfo
{
    TakeState state = TakeState::Empty;
    std::uint32_t id = 0;       // the recorded take's, from 1: a new one for each cut, 0 when empty
    bool onMain = false;        // plays on MAIN
    bool startWait = false;     // starts from its top on the master's next bar
    bool stopWait = false;      // leaves MAIN on the master's next bar
    std::uint32_t launches = 0; // how often the pad started from its top on MAIN: one more is a launch that landed
    bool switching = false;     // a snapshot's switch waits for the master's next bar
    float switchBeats = -1;     // beats until that bar, -1 when no switch waits or without the master's tempo
    // A new take of a playing pad, armed or recording: it replaces this one once whole
    TakeState next = TakeState::Empty;
    bool nextWaiting = false;
    int nextBeats = 0;
    float nextProgress = 0, nextWaitBeats = 0;
    bool waiting = false;   // armed, but the deck gives no beats: it does not play, or is not followed
    float launchBeats = -1; // playing: beats until it launches from its top, -1 when it does not wait to
    float cutAgoMs = -1;    // recording or playing: how long ago its cut started
    int beats = 0;
    int cutBeats = 0;         // playing: its beats as cut, before TEMPO MATCH HALF/DOUBLE
    std::uint32_t frames = 0; // one round
    float bpm = 0;            // the tempo it was cut at
    float progress = 0;       // recording: the share cut. Playing: where it plays in its round
    float roundBeats = 0;     // playing: its round in beats, shorter than `beats` when LENGTH halved it
    float rate = 1;           // playing: how fast it is read to keep the master's tempo, 1 at its own
    float roundStart = 0;     // playing: where its round starts in the take, a share of it, moved with START
    float tempoScale = 1;     // playing: 2 counted at double its tempo, 0.5 at half (TEMPO MATCH HALF/DOUBLE), else 1
    float positionShare = 0;  // playing: POSITION as a share of the whole take, later when positive
    float waitBeats = 0;      // armed: beats until it starts
    bool clearing = false;    // playing: deleted, it fades out
    TakeWarp warp;            // playing: how it follows the tempo
    int stepQuarters = 0;     // playing: its groove's steps, in quarter beats
    Groove groove{};          // playing: the one heard now, VARY's too
    double cutFramesPerBeat = 0; // playing: a beat in frames when it was cut, for it to be restored
    // The frames the pad's takes use: its own take's, and its new take's or its old one's as it fades out. nullptr
    // for none. The UI cuts a new take into neither, and reads a playing take's frames from `buffer`.
    const float* buffer = nullptr;
    const float* nextBuffer = nullptr;
    const float* stems = nullptr;          // what it reads of its stems, null when it is not split
    std::array<float, kStems> stemGains{}; // how much of each is heard, 1 for all while it plays its own audio
};

inline constexpr int kRefusedOnMain = 3; // TakeEvent::Kind::Refused: the take was to give way, and MAIN has it

struct TakeEvent
{
    enum class Kind : std::uint8_t
    {
        Started,  // value: the start's place in the bar
        Finished, // value: its length in beats
        Cancelled,
        Lost,      // the ring no longer held its frames
        Refused,   // a retro take: value 0 when the deck gives no beats, 1 when the ring does not reach back far
                   // enough, 2 when the deck has not played that long. kRefusedOnMain for either kind of take
        Realigned, // value: how far it moved, in frames
        OnAir,     // value: 1 on MAIN from its top, 0 off
        Transport, // value: the transport's state (Transport)
        Bar,       // a master's bar, to trace the drift: value, the first playing take's offset from it in output
                   // frames, ahead when positive. aux, the bar's distance from four beats after the last, in frames.
    };
    Kind kind = Kind::Started;
    int slot = 0;
    double value = 0;
    double aux = 0;
};

// Rephrase's transport, as the takes stand: Playing while a take plays on MAIN, Starting while one waits to, else
// Stopped. Paused mutes MAIN at once, the takes running on in phase, until PLAY. STOP stops the takes on MAIN on the
// master's next bar, or at once on a second STOP or while paused. PLAY then starts them again from their top.
enum class Transport : std::uint8_t
{
    Stopped,
    Starting,
    Playing,
    Paused,
};

class TakeBank
{
public:
    void play() noexcept; // PLAY/PAUSE: pauses, goes on, or starts again what STOP stopped

    void stop() noexcept;
    Transport transport() const noexcept { return transport_; }
    bool stopping() const noexcept { return stopping_; } // STOP waits for its bar
    bool silent() const noexcept;                        // nothing plays, and nothing waits to

    void setSettings(const TakeSettings& s) noexcept;
    const TakeSettings& settings() const noexcept { return settings_; }
    // The input deck's beats: where takes are cut.
    void setGrid(const Grid& g) noexcept;
    // MAIN's own loop, while takes are cut from MAIN: they follow it in place of the deck's. Its length in whole beats
    // (0 for one that is not), and a frame of the grid it starts on.
    struct MainLoop
    {
        int beats = 0;
        double at = 0;
        bool waits = false; // it has not played yet: `at` is the first time
    };
    void setMainLoop(const std::optional<MainLoop>& loop) noexcept;
    // MAIN's loop plays, even with no take left under it: PLAY pauses it and STOP waits for its bar, as for the takes
    void setLoopPlays(bool plays) noexcept;
    // LINE IN may carry another deck from now: what it held before is no longer the deck's or track's that play.
    void lineInChanged() noexcept;
    // The master's beats: where takes play. A new anchor on the first beat of a bar brings them back in line.
    void setMasterGrid(const Grid& g) noexcept;
    // Beats until the first take waiting to start starts, -1 when none waits.
    float startBeats() const noexcept;
    std::uint32_t lastId() const noexcept { return lastId_; } // the last id a take was given

    // Arms an empty slot, or a new take of a playing one in another buffer: the old one plays until the new one is
    // whole. `buffer` holds 2 * capacity floats. `now` is the frame the pad was hit at. `internal`: it is cut from
    // the internal ring (attachInternal) rather than from LINE IN's. `spare`: over a take MAIN can spare, or refused
    // (an event).
    bool arm(int slot, float* buffer, std::uint32_t capacityFrames, std::uint64_t now, bool internal = false,
             bool spare = false) noexcept;
    // Where a take armed as internal is cut from: a ring of what Rephrase plays itself, numbered as LINE IN's ring is,
    // so the same grid cuts it. Set before the audio starts.
    void attachInternal(const CaptureRing* ring) noexcept { internal_ = ring; }
    // Cuts an empty slot's take from what already played: the take's length of beats that ended on the deck's last
    // boundary. Refused (an event) without the deck's beats, when the ring does not hold them all, or when the deck
    // has not played them all since it last started. `ring` is LINE IN's, or the internal one (attachInternal). Over a
    // playing take, and `spare`, as arm does. `span`: these beats instead.
    bool retro(int slot, float* buffer, std::uint32_t capacityFrames, const CaptureRing& ring, bool spare = false,
               const std::optional<RetroSpan>& span = {}) noexcept;
    // What a retro take would take now, in a buffer of `capacityFrames`: its first beat, its beats and its frames in
    // the capture, or why it would be refused (TakeEvent::Kind::Refused's value), -1 when it would not be.
    struct RetroRange
    {
        int why = -1;
        Beat start;
        int beats = 0;
        double framesPerBeat = 0;
        std::int64_t startFrame = 0, endFrame = 0;
    };
    RetroRange retroRange(std::uint32_t capacityFrames, const CaptureRing& ring,
                          const std::optional<RetroSpan>& span = {}) const noexcept;
    void cancel(int slot) noexcept; // an armed or recording take, or a playing one's new take: dropped
    // A stopped take starts from its top on the master's next bar, on MAIN. A take on MAIN leaves it on that bar.
    // Again before that: undone.
    void toggleMain(int slot) noexcept;
    // The drop: the pads of `pads`, one bit each, on or off MAIN on the same launch boundary
    void drop(std::uint32_t pads) noexcept;
    bool dropping() const noexcept { return scheduler_.dropping(); }
    bool onMain(int slot) const noexcept { return takes_[static_cast<std::size_t>(slot)].main > 0; } // heard there now
    // The frames of the period from `first` before the drop, all of them when it does not fall in it. It is over then
    int framesToDrop(std::uint64_t first, int frames) noexcept;
    // MAIN's loop changes on the launch boundary, as switchGo's parts do, until keepLoop
    void landLoop(int beats = 0) noexcept;
    void keepLoop() noexcept { scheduler_.cancelLoop(); }
    // The frames from `first` to there, kNever when nothing is asked for
    static constexpr std::int64_t kNever = INT64_MAX;
    std::int64_t framesToLoop(std::uint64_t first) noexcept;
    // The loop is let go on the launch boundary, until stayInLoop
    void leaveLoop() noexcept;
    void stayInLoop() noexcept { scheduler_.cancelLoopEnd(); }
    bool leavingLoop() const noexcept { return scheduler_.loopEnding(); }
    // What is asked from now on falls at once instead of on LAUNCH QUANTIZE (engine/Scheduler.h)
    void setAtOnce(bool on) noexcept { scheduler_.setAtOnce(on); }
    double beatsFromLoop(std::uint64_t first) noexcept; // from the frame it changes to its round, when it did not wait
    double beatsToLoopEnd() const noexcept;             // -1 without the master's tempo
    std::int64_t framesToLoopEnd(std::uint64_t first) noexcept;
    // The cue ends on the launch boundary (engine/Engine.h), until keepCue
    void leaveCue() noexcept;
    void keepCue() noexcept { scheduler_.cancelCueEnd(); }
    bool leavingCue() const noexcept { return scheduler_.cueEnding(); }
    double beatsToCueEnd() const noexcept; // -1 without the master's tempo
    std::int64_t framesToCueEnd(std::uint64_t first) noexcept;
    // The beats after which what MAIN plays comes round, in quarters: the first whole number of rounds of every take on
    // it, kLongestTake at most. 0 with none.
    int mainQuarters() const noexcept;
    // Goes up when what MAIN plays is changed: a take there or not, another one, launched again, its knobs, a pause.
    // Not for what a take does by itself, as VARY's turns. As of the last period.
    std::uint32_t mainChanges() const noexcept { return mainChanges_; }
    void clear(int slot) noexcept; // any take: gone, a playing one after a fade
    // A whole take put back on a pad, as undo or a loaded session brings it. On an empty pad it comes back stopped. On
    // a playing one it takes the playing take's place at once, while that one fades out: where it would be had it never
    // been replaced, when it was there since the pad's last launch, or else in the playing take's phase. Refused while
    // the pad records.
    struct Restored
    {
        std::uint32_t id = 0; // the take's own, kept from when it was cut
        float* buffer = nullptr;
        std::uint32_t length = 0; // frames in one round, all of `buffer`
        int cutBeats = 0;
        double cutFramesPerBeat = 0;
        TakeControls controls;
        int countBeats = 0;           // the beats the knobs were set in, 0 for its cut beats
        bool stopped = false;         // it comes in stopped, not in the place of a playing one (a loaded session)
        const float* stems = nullptr; // `length` frames of its stems (engine/Stems.h), null when it is not split
        bool fromTop = false;         // in a playing one's place, its top is on the bar nearest now
    };
    bool restore(int slot, const Restored& r) noexcept;
    // A pad's part of a snapshot, on the master's next bar, with the launches and stops it needs on that bar. A new
    // take comes in stopped and launches from its top. A take kept plays on in its phase, its knobs gliding, or starts
    // again from its top with `restart`. switchTo stages a pad's part, and switchGo asks every part staged for the same
    // bar, so a snapshot never falls on two. Asked again before the bar, the last one wins. At once without bars. STOP
    // takes a waiting switch off MAIN.
    struct Switch
    {
        enum class Take : std::uint8_t
        {
            Keep,  // the pad's take stays, `controls` are its knobs
            Put,   // `restored` takes its place, or stays as with Keep when it is there already
            Clear, // the pad empties
        };
        Take take = Take::Keep;
        Restored restored;     // Put
        TakeControls controls; // Keep
        int countBeats = 0;    // Keep: the beats the knobs were set in, 0 for as it is counted now
        bool main = false;     // on MAIN from the bar
        bool restart = false;  // Keep: from its top there, when it is on MAIN already
    };
    void switchTo(int slot, const Switch& s) noexcept;
    void switchGo(int beats = 0) noexcept; // on the next `beats`, 0 for LAUNCH QUANTIZE
    // Before their bar, what waits stays as it was before switchGo, but for the launches and stops that waited then.
    // False when nothing waits
    bool switchCancel() noexcept;
    bool switching(int slot) const noexcept { return scheduler_.switching(slot); }
    // The take `id` reads its audio from `buffer` and its stems from `stems` from now on: the same frames, moved or
    // just split. Refused for any other take.
    bool rebind(int slot, std::uint32_t id, float* buffer, const float* stems = nullptr) noexcept;
    // The knobs of performing mode, kept with the take until it is cut again (engine/TakeVoice.h). START and LENGTH
    // move with a short crossfade, the others are smoothed.
    // `countBeats`: the take's beats the UI counted them in. Counted anew since (TEMPO MATCH), they are moved to the
    // new count, so a knob turned as a take launches keeps the audio it meant. 0: as it is counted now.
    // `take`: the take they were set for. Another take in its place by now ignores them. 0: whichever plays.
    // False when ignored.
    bool setControls(int slot, const TakeControls& c, int countBeats = 0, std::uint32_t take = 0) noexcept;

    // One period: [first, first + frames). The ring already holds these frames. Adds the takes to MAIN.
    // `tapSlot`'s take is also added to `tapL` and `tapR`, as it sounds before MAIN, whether heard or not.
    void process(const CaptureRing& ring, std::uint64_t first, int frames, float* mainL, float* mainR, int tapSlot = -1,
                 float* tapL = nullptr, float* tapR = nullptr) noexcept;

    // Before each period: `slot`'s take, as its effects leave it, is added to `l` and `r`, with what rings on after it.
    // Nothing is without effects. -1 for no take.
    void watch(int slot, float* l, float* r) noexcept
    {
        watchSlot_ = slot;
        watchL_ = l;
        watchR_ = r;
    }

    // The takes' effects: kEffectFloats of memory for them, set before the first period. Without it every
    // take plays dry.
    static constexpr std::size_t kTails =
        4; // the pads whose old effects can ring out at once while they go on with new ones
    static constexpr std::size_t kEffectFloats = (kTakes + kTails) * FxChain::kFloats;
    void attachEffects(float* floats) noexcept
    {
        for (auto& e : effects_)
        {
            e.chain.attach(floats);
            floats += FxChain::kFloats;
        }
        for (auto& tail : tails_)
        {
            tail.effects.chain.attach(floats);
            floats += FxChain::kFloats;
        }
    }
    // The master's beats at an output frame, the round trip included. They run on at its last tempo once it stops.
    FxClock fxClock(std::int64_t frame) const noexcept;
    bool hasBeats() const noexcept { return beats_.framesPerBeat > 0; } // the master's, or fxClock() makes them up

    // Once at the top of each audio period, before its commands: the takes' copying budget starts again
    void startPeriod() noexcept { copyLeft_ = kCopyFramesPerPeriod; }
    TakeInfo info(int slot) const noexcept;
    bool popEvent(TakeEvent& out) noexcept;

    // The frames of a whole take, for the UI once it is Playing: the take never writes them again until it is armed.
    const float* frames(int slot) const noexcept { return takes_[index(slot)].buffer; }
    std::uint32_t length(int slot) const noexcept { return takes_[index(slot)].length; }

private:
    // What was recorded: its audio and where it was cut. Its id stays with it until it is cut again.
    struct RecordedTake
    {
        std::uint32_t id = 0;
        float* buffer = nullptr;
        std::uint32_t capacity = 0;
        Beat start;                  // the deck's beat it started on
        std::int64_t startFrame = 0; // where it was cut
        int cutBeats = 0;            // as it was cut
        double cutFramesPerBeat = 0;
        std::uint32_t length = 0;     // frames in one round
        const float* stems = nullptr; // null when it is not split
    };
    // The cut while it is armed and recording
    struct CaptureJob
    {
        std::uint64_t armedAt = 0; // when the pad was hit
        std::uint64_t askedAt = 0; // when the bank heard of it: REC tells once it is let go
        std::uint32_t copied = 0;
        bool internal = false; // cut from the internal ring
        // A retro take of a RetroSpan: the input was on this beat, counted from the take's start, at this frame
        int passedBeats = 0; // 0 for any other take
        double passedFrame = 0;
        double passedFpb = 0; // the input's frames per beat then: it can stop before the copy is done
        bool spare = false;   // took the place of a take MAIN could spare
    };
    // How it plays once whole. Its launches and stops wait in the scheduler.
    struct PlaybackVoice
    {
        int beats = 0; // as it is counted now: its cut beats, doubled or halved by TEMPO MATCH
        double framesPerBeat = 0;
        double tempoScale = 1; // its beats over its cut beats: 0.5, 1 or 2
        // Where it plays: `clock` of its frames since a top of the take, at the frame `clockFrame`. It runs on at
        // `rate` and is never wrapped, so every round, whole or shortened, is a fraction of it. `oldClock` is the old
        // place during a jump.
        double clock = 0, oldClock = 0;
        std::int64_t clockFrame = 0;
        int jumpLeft = 0, jumpFrames = kJumpFrames;
        float main = 0;      // MAIN's gain now
        int fadeMain = 0;    // frames left of the short fade in from silence at a launch
        bool toMain = false; // plays on MAIN
        bool clearing = false;
        bool moveSeen = false; // the last bar found it off by `move`
        double move = 0;       // in output frames
        int shiftBeats = 0;    // its top this many beats after a bar of the master: 0 once launched
        TakeControls controls; // the knobs, in its beats as counted now
        GrooveTurns groove;    // the groove it plays now, with VARY its own or a variation of it
        TakeControls given;    // the knobs as last set, in `givenBeats`: what a new count rescales
        int givenBeats = 0;
        double loop = 0;           // frames in a round as it plays: its beats, or fewer with LENGTH
        std::uint32_t startAt = 0; // where a round starts in its frames, moved with START
        double oldLoop = 0;        // during a jump
        std::uint32_t oldStartAt = 0;
        double position = 0, oldPosition = 0; // POSITION in frames, as it plays and during a jump
        double slice = 0, oldSlice = 0;       // SLICE's frames between markers, 0 for REPITCH, and during a jump
        double step = 0, oldStep = 0;         // the groove's frames between steps, and during a jump
        SlicePlace sliced, oldSliced;
        bool ownSpeed = false, oldOwnSpeed = false; // its slices at the take's own speed, as on SLICE
        float level = 1;                            // LEVEL's gain now
        double rate = 1,
               oldRate = 1;         // tempo follow: its frames a frame of the master's, the master's tempo over its own
        double pull = 0;            // its frames it still has to come back by, a little each period, inaudibly
        GrainPitch pitch, oldPitch; // the old one plays the old place during a jump
        bool rebase = false;        // a jump began: the grains go on from the new place
        StemMix stemMix;            // how much of each stem plays, at the old place too during a jump
        DjFilter filter, oldFilter; // the old one filters the old place during a jump
        bool freshMain = false;     // launched onto a silent MAIN: MAIN hears none of the old place in the jump
    };
    struct Take : RecordedTake, CaptureJob, PlaybackVoice
    {
        TakeState state = TakeState::Empty;
    };

    static std::size_t index(int slot) noexcept { return static_cast<std::size_t>(slot) % kTakes; }
    // One of the pad's takes plays, fades out from or records into `buffer`: no new take is cut into it
    bool inUse(int slot, const float* buffer) const noexcept;
    // MAIN does not play the slot's take, and nothing is on its way to change that
    bool canSpare(int slot) const noexcept;
    void push(TakeEvent::Kind kind, int slot, double value = 0, double aux = 0) noexcept;
    int fittingBeats(const Take& t) const noexcept;
    void begin(Take& t, int slot, const Beat& start, std::int64_t startFrame, int beats, double framesPerBeat) noexcept;
    void startTake(Take& t, int slot, const Beat& b, const CaptureRing& ring) noexcept;
    void copy(Take& t, int slot, const CaptureRing& ring) noexcept;
    // Where a take just whole would be at `frame`, had it played on with the input: its frames since its top
    double ranOn(const Take& t, double frame) const noexcept;
    void startPlaying(Take& t, int slot) noexcept;        // whole, `clock` set: plays on at the master's tempo and bars
    static double roundOf(const Take& t) noexcept;        // a round's frames as it plays, LENGTH's
    static double sliceOf(const Take& t) noexcept;        // a slice's frames as it plays, 0 on a plain REPITCH
    static double stepOf(const Take& t) noexcept;         // a groove step's frames
    static std::uint32_t startOf(const Take& t) noexcept; // where a round starts in its frames, START's
    void render(Take& t, int slot, std::uint64_t first, int frames, float* mainL, float* mainR) noexcept;
    // The pad's takes through its effects
    void renderThrough(int slot, std::uint64_t first, int frames, float* mainL, float* mainR) noexcept;
    void followLoop() noexcept;
    double searchFrom(const Take& t) const noexcept;
    std::optional<Beat> cutAt(const Take& t) const noexcept; // the boundary an armed take is cut on
    const Grid& master() const noexcept { return scheduler_.clock(); }
    // The slot's own take, not its new one or its old one fading out: the one the scheduler's requests are for
    bool current(const Take& t, int slot) const noexcept { return &t == &takes_[index(slot)]; }
    void updateTransport() noexcept;     // from the takes as they stand
    void applySwitch(int slot) noexcept; // its bar has come
    void advance(Take& t, int slot, const CaptureRing& ring, std::uint64_t end) noexcept; // armed and recording
    // The ring a take is cut from
    const CaptureRing& source(const Take& t, const CaptureRing& lineIn) const noexcept
    {
        return t.internal && internal_ != nullptr ? *internal_ : lineIn;
    }
    // A jump: the old place fades out over kJumpFrames while the new one fades in.
    static void beginJump(Take& t) noexcept;
    static void fitControls(Take& t, const TakeControls& c) noexcept; // `c` kept to the take as counted now
    // TEMPO MATCH, on a launch from its top: the tempo it is counted at until the next launch.
    void chooseTempo(Take& t) const noexcept;
    void countAt(Take& t, double scale) const noexcept; // at that many times its cut beats
    // Tempo follow. The rate a take goes to: its own beat over the master's, kept when the master gives no beats.
    double targetRate(const Take& t) const noexcept;
    // Its clock to the period at `base`, its rate eased toward the master's: the frames it moves a frame in it
    double stepClock(Take& t, std::int64_t base, int frames) const noexcept;
    static void followVary(Take& t, int slot,
                           int frames) noexcept; // VARY's turn, when a bar starts in the period or just after
    // START, LENGTH, POSITION and WARP as they are now: a change starts a jump to them
    static void followControls(Take& t) noexcept;
    // What it reads, at its place and rate now, or as it was before a jump
    static TakeAudio audioOf(const Take& t) noexcept; // what it reads now, its stems only while it plays them
    static TakeReader readerOf(Take& t, double speed) noexcept;
    static TakeReader oldReaderOf(Take& t) noexcept;
    // Its clock at the output frame `frame` (round trip included), at its rate now
    static double clockAt(const Take& t, double frame) noexcept
    {
        return t.clock + (frame - static_cast<double>(t.clockFrame)) * t.rate;
    }

    TakeSettings settings_;
    Grid grid_;
    Scheduler scheduler_; // the project clock, the master's beats: launches and stops wait on its bars
    Grid inputGrid_;      // the input deck's grid as it came: grid_ is it with the loop that takes follow, if any
    std::optional<MainLoop> mainLoop_;
    Transport transport_ = Transport::Stopped;
    bool loopPlays_ = false;
    bool paused_ = false;
    bool stopping_ = false;                        // STOP waits for its bar: a second STOP is at once, PLAY undoes it
    std::array<Switch, kTakes> switch_{};          // what each pad's switch does on its bar
    std::array<std::uint32_t, kTakes> launches_{}; // as TakeInfo says
    std::uint32_t staged_ = 0;                     // the pads whose switch waits for switchGo
    struct OnMain                                  // what makes a pad sound as it does on MAIN
    {
        std::uint32_t take = 0, launches = 0; // `take` 0 when it is not heard
        TakeControls controls;
        bool operator==(const OnMain&) const = default;
    };
    std::array<OnMain, kTakes> onMain_{}; // as of the last period
    std::uint32_t mainChanges_ = 0;
    void followMain() noexcept;
    std::uint32_t resume_ = 0; // the takes STOP stopped, one bit each: PLAY starts them again
    void setTransport(Transport t) noexcept;
    double playingSince_ = 0;         // the first beat of the deck's current run of beats
    double steadySince_ = 0;          // the first of those that all fell where the ones before said
    std::int64_t audioSince_ = 0;     // the first input frame of the deck and track that play now, 0 when not known
    std::uint64_t lastTrack_ = 0;     // the last track the input deck named, 0 for none yet
    double lastBar_ = -1;             // the frame of the master's last downbeat seen, -1 when its beats stopped
    std::uint64_t now_ = 0;           // the end of the last period
    std::array<Take, kTakes> next_{}; // a playing pad's new take, then the old one as it fades out
    std::array<Take, kTakes> takes_{};
    // A pad's effects. They stay with the pad, so an echo rings on when its take stops or one with the same effects
    // comes in.
    struct PadEffects
    {
        FxChain chain;
        float toMain = 0;      // how much MAIN hears of them: kept as it was last while they ring out
        bool replaced = false; // another take came to the pad: its effects are not set yet
    };
    std::array<PadEffects, kTakes> effects_{};
    // Where the takes replaced on a pad since its last launch would be now: their beats past the one that plays there
    struct Replaced
    {
        std::uint32_t id = 0;
        std::int64_t beats = 0;
        double tempoScale = 1; // as it was counted there: `beats` is in that count
    };
    static constexpr std::size_t kReplacedKept = 16;
    struct ReplacedTakes
    {
        std::array<Replaced, kReplacedKept> takes{};
        std::size_t next = 0; // the oldest one gives way
    };
    std::array<ReplacedTakes, kTakes> replaced_{};
    const Replaced* replacedOne(int slot, std::uint32_t id) const noexcept; // null when it was not there
    void replacedBy(int slot, const Take& was, const Take& now) noexcept;
    // What still rings of a sound that is over, while the pad goes on with another: the effects move here with where
    // they are heard, fade out with what fed them, and the pad's begin again.
    struct Tail
    {
        // What feeds it as it fades out
        enum class Feed
        {
            None,
            Left, // what the take leaves on MAIN, while it goes on for INPUT
            Old,  // the take before, replaced on the pad
            Tap,  // the place it was at for INPUT, before its launch onto MAIN
        };
        PadEffects effects;
        int slot = -1;
        Feed feed = Feed::None;
        int fade = 0; // Tap: frames left of it
    };
    std::array<Tail, kTails> tails_{};
    bool leaves(int slot) const noexcept;              // a tail of its own still rings
    Tail* ringOut(int slot, Tail::Feed feed) noexcept; // the pad's effects to a free tail, null when there is none
    Grid beats_;                                       // the master's, as it last gave any
    // The pad being rendered through its effects: for MAIN, the tap and a tail
    std::array<std::array<float, kPeriodMax>, 6> dry_{};
    bool throughEffects_ = false; // the take rendered now goes into its effects
    std::array<TakeEvent, 64> events_{};
    std::size_t eventHead_ = 0, eventTail_ = 0;
    int copyLeft_ = kCopyFramesPerPeriod;  // what the takes may still copy this period
    int copyShare_ = kCopyFramesPerPeriod; // what each job may copy of it
    std::uint32_t lastId_ = 0;             // the last id a take was given, recorded or restored
    const CaptureRing* internal_ = nullptr;
    int tapSlot_ = -1; // this period's tapped take, -1 for none
    int watchSlot_ = -1;
    float *watchL_ = nullptr, *watchR_ = nullptr;
    float *tapL_ = nullptr, *tapR_ = nullptr;
};
} // namespace engine
