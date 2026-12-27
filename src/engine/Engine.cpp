#include "engine/Engine.h"

#include "base/os/Memory.h"
#include "base/os/Time.h"
#include "engine/Monitor.h"

#include <algorithm>
#include <cmath>

namespace engine
{
namespace
{
void raise(std::atomic<float>& peak, float value) noexcept
{
    if (value > peak.load(std::memory_order_relaxed))
        peak.store(value, std::memory_order_relaxed);
}

// How the frame clock follows the wake-ups: an earlier one pulls it half way, a later one a little.
constexpr double kEarlierPull = 0.5, kLaterPull = 0.002;
constexpr double kClockJumpNs = 50e6; // further than this (an xrun, a stall): start again from this period
} // namespace

void Engine::setLineIn(int left, int right) noexcept
{
    lineIn_ = {left, right < 0 ? left : right};
}

void Engine::setOutputs(int mainLeft, int mainRight, int phonesLeft, int phonesRight) noexcept
{
    outputs_ = {mainLeft, mainRight, phonesLeft, phonesRight};
}

void Engine::setLatency(int inputFrames, int roundTripFrames) noexcept
{
    inputLatency_ = std::max(0, inputFrames);
    roundTrip_ = std::max(0, roundTripFrames);
}

// The effect is as the drop wants it. One that ends leaves nothing over the first hit.
void Engine::settleMainFx() noexcept
{
    if (! dropFx_.waits)
        return;
    dropFx_.waits = false;
    mainFx_.set(dropFx_.fx, dropFx_.on);
    if (! dropFx_.on)
        mainFx_.cut();
}

// Takes cut from MAIN follow its own loop. `first` is MAIN's next frame, heard a round trip later on the grid.
void Engine::followMainLoop(std::uint64_t first) noexcept
{
    const LoopState s = looper_.state();
    if (source_ != kSourceMain || ! s.spec.on())
        return bank_.setMainLoop({});
    bank_.setMainLoop(TakeBank::MainLoop{Looper::wholeBeats(s.spec),
                                         static_cast<double>(first) + roundTrip_ + looper_.framesToStart(), s.waits});
}

// MAIN's loop over the n frames from `first`, before the effect. New takes come whole on the frame it changes with
// them.
void Engine::loopMain(std::uint64_t first, int n, const FxClock& clock) noexcept
{
    const Transport transport = bank_.transport();
    const bool heard = transport != Transport::Paused, stopped = heard && transport != Transport::Playing;
    if (mainStopped_ && ! stopped)
        looper_.begin();
    mainStopped_ = stopped;
    const std::int64_t left = bank_.framesToLoop(first);
    const int kept = static_cast<int>(std::min<std::int64_t>(left, n));
    looper_.process(mainL_.data(), mainR_.data(), kept, clock, heard, left);
    if (kept == n)
        return;
    bank_.keepLoop();
    looper_.land(nextLoop_);
    looper_.process(mainL_.data() + kept, mainR_.data() + kept, n - kept,
                    {clock.beat + kept * clock.perFrame, clock.perFrame}, heard, TakeBank::kNever);
}

// Where MAIN is at its next frame, and when that frame leaves the unit
void Engine::publishBeat(std::uint64_t next) noexcept
{
    const FxClock clock = bank_.fxClock(static_cast<std::int64_t>(next) + roundTrip_);
    const double nsPerFrame = 1e9 / sampleRate_, heard = static_cast<double>(next) + roundTrip_ - inputLatency_;
    base::BeatPoint& p = beat_.write();
    p.atNs = static_cast<std::int64_t>(clockNs_ + heard * nsPerFrame);
    p.beat = looper_.roundBeat();
    p.nsPerBeat = clockSet_ && bank_.hasBeats() && clock.perFrame > 0 ? nsPerFrame / clock.perFrame : 0;
    p.playing = bank_.transport() == Transport::Playing;
    beat_.publish();
}

std::uint32_t Engine::takeCapacity() const noexcept
{
    return static_cast<std::uint32_t>(std::ceil(kLongestTake * framesPerBeat(kSlowestBpm, sampleRate_))) + kSeamFrames;
}

void Engine::prepare(const hal::AudioFormat& format)
{
    sampleRate_ = format.rate > 0 ? format.rate : 44100.0;
    waveFrames_ = std::max(1, static_cast<int>(std::lround(sampleRate_ / kWaveColumnsPerSecond)));
    for (WaveTap* t : {&lineWave_, &mainWave_})
    {
        t->split = WaveSplitter(sampleRate_);
        t->filled = 0;
    }
    // The ring: a take of 32 beats at the slowest tempo, and some seconds more, so a take can be cut after the fact.
    const auto frames = static_cast<std::size_t>(takeCapacity() + kRingMarginSeconds * sampleRate_);
    ringStorage_.assign(2 * frames, 0.0f);
    base::os::prefault(ringStorage_.data(), ringStorage_.size() * sizeof(float));
    ring_.attach(ringStorage_.data(), frames);
    internalStorage_.assign(2 * frames, 0.0f);
    base::os::prefault(internalStorage_.data(), internalStorage_.size() * sizeof(float));
    internal_.attach(internalStorage_.data(), frames, static_cast<std::uint64_t>(roundTrip_));
    bank_.attachInternal(&internal_);
    source_ = kSourceLineIn;
    effectStorage_.assign(TakeBank::kEffectFloats + kFxLineFloats, 0.0f);
    base::os::prefault(effectStorage_.data(), effectStorage_.size() * sizeof(float));
    bank_.attachEffects(effectStorage_.data());
    mainFx_.attach(effectStorage_.data() + TakeBank::kEffectFloats);
    const std::size_t looped = takeCapacity();
    static_assert(Looper::kBeats == kLongestTake);
    loopStorage_.assign(4 * looped, 0.0f);
    base::os::prefault(loopStorage_.data(), loopStorage_.size() * sizeof(float));
    looper_.attach(loopStorage_.data(), loopStorage_.data() + 2 * looped, looped);
    nextLoop_ = {};
    settings_.rate = sampleRate_;
    settings_.roundTripFrames = roundTrip_;
    settings_.graceFrames = static_cast<int>(kGraceMs * sampleRate_ / 1000.0);
    bank_.setSettings(settings_);
    clockSet_ = false;
}

double Engine::frameAt(std::int64_t ns) const noexcept
{
    return (static_cast<double>(ns) - clockNs_) * sampleRate_ * 1e-9;
}

void Engine::command(const TakeCommand& c, std::uint64_t now) noexcept
{
    using K = TakeCommand::Kind;
    switch (c.kind)
    {
    case K::Arm:
        (void)bank_.arm(c.slot, c.buffer, c.capacity, now, source_ != kSourceLineIn, c.spare);
        break;
    case K::Source:
    {
        const int source = std::clamp(c.source, kSourceLineIn, kSourceTake + kTakes - 1);
        if (source != source_)
            internal_.forget(); // what the ring held was the old source's
        if (source == kSourceLineIn && source_ != kSourceLineIn)
            bank_.lineInChanged(); // LINE IN may have changed decks meanwhile
        source_ = source;
        break;
    }
    case K::Retro:
        (void)bank_.retro(c.slot, c.buffer, c.capacity, ring_, c.spare);
        break;
    case K::Cancel:
        bank_.cancel(c.slot);
        break;
    case K::Main:
        bank_.toggleMain(c.slot);
        break;
    case K::Phones:
        bank_.togglePhones(c.slot);
        break;
    case K::Clear:
        bank_.clear(c.slot);
        break;
    case K::Restore:
        (void)bank_.restore(c.slot, c.restored);
        break;
    case K::Rebind:
        (void)bank_.rebind(c.slot, c.take, c.buffer, c.stems);
        break;
    case K::Switch:
        bank_.switchTo(c.slot, c.pad);
        break;
    case K::SwitchGo:
        bank_.switchGo(c.goBeats);
        if (c.drop)
        {
            bank_.drop(0);
            dropFx_ = {true, c.fx, c.fxOn};
        }
        if (c.setLoop)
        {
            nextLoop_ = c.loop;
            bank_.landLoop(c.goBeats);
        }
        break;
    case K::SwitchCancel:
        if (! bank_.switchCancel())
            break;
        ++switchCancels_;
        nextLoop_ = {}; // a STOP or a drop on its way still ends the loop
        if (! bank_.stopping() && ! bank_.dropping())
            bank_.keepLoop();
        break;
    case K::Loop:
        if (c.loopLast)
            looper_.last(c.loop.length);
        else
            looper_.set(c.loop);
        break;
    case K::MainFx:
        if (dropFx_.waits && ! c.fxOn)
            dropFx_.fx = c.fx, dropFx_.on = false;
        else
        {
            dropFx_.waits = false;
            mainFx_.set(c.fx, c.fxOn);
        }
        break;
    case K::Drop:
        bank_.drop(c.pads);
        dropFx_ = {true, c.fx, c.fxOn};
        nextLoop_ = {};
        bank_.landLoop();
        break;
    case K::Play:
        if (bank_.stopping()) // undone, and the loop's end with it
            bank_.keepLoop();
        bank_.play();
        break;
    case K::Stop:
        settleMainFx();
        bank_.stop();
        nextLoop_ = {}; // with the takes, on their bar or now
        if (bank_.stopping())
            bank_.landLoop();
        else
        {
            bank_.keepLoop();
            looper_.set({});
        }
        break;
    case K::Controls:
        (void)bank_.setControls(c.slot, c.controls, c.countBeats, c.take);
        break;
    case K::Grid:
    case K::MasterGrid:
    {
        Grid g;
        g.framesPerBeat = framesPerBeat(c.bpm, sampleRate_);
        g.valid = c.valid && clockSet_ && g.framesPerBeat > 0 && c.barBeat >= 1 && c.barBeat <= 4;
        g.anchor = {frameAt(c.beatNs) + inputLatency_, c.barBeat, c.trackBeat};
        g.loopBeats = c.loopBeats;
        g.loopFirst = c.loopFirst;
        g.packetNs = c.beatNs;
        g.deck = c.deck;
        g.track = c.track;
        if (c.kind == K::Grid)
            bank_.setGrid(g);
        else
            bank_.setMasterGrid(g);
        break;
    }
    case K::Settings:
        settings_.lengthBeats = std::clamp(c.lengthBeats, 1, kLongestTake);
        settings_.learnLength = c.learnLength;
        settings_.halfDouble = c.halfDouble;
        settings_.warp = c.warp;
        settings_.launchBeats = std::clamp(c.launchBeats, 1, 16);
        settings_.gridBeats = std::clamp(c.gridBeats, 1, 16);
        settings_.offsetFrames = static_cast<int>(std::lround(c.offsetMs * sampleRate_ / 1000.0));
        bank_.setSettings(settings_);
        break;
    }
}

void Engine::process(const hal::AudioIO& io) noexcept
{
    const auto t0 = base::os::monotonicNs();
    std::array<const float*, 2> in{};
    for (std::size_t c = 0; c < 2; ++c)
    {
        const int ch = lineIn_[c];
        if (ch >= 0 && ch < static_cast<int>(io.inputs.size()))
            in[c] = io.inputs[static_cast<std::size_t>(ch)];
    }
    // The frame clock: this period's first frame was read when it woke.
    const std::uint64_t first = ring_.written();
    if (io.wakeNs != 0)
    {
        const double at = static_cast<double>(io.wakeNs) - static_cast<double>(first) * 1e9 / sampleRate_;
        if (! clockSet_ || std::fabs(at - clockNs_) > kClockJumpNs)
            clockNs_ = at;
        else
            clockNs_ += (at < clockNs_ ? kEarlierPull : kLaterPull) * (at - clockNs_);
        clockSet_ = true;
    }
    ring_.write(in[0], in[1], static_cast<std::size_t>(std::max(io.frames, 0)));

    if (in[0] != nullptr || in[1] != nullptr)
    {
        std::array<float, 2> peak{};
        for (int i = 0; i < io.frames; ++i)
        {
            const std::array<float, 2> x{in[0] != nullptr ? in[0][i] : 0.0f, in[1] != nullptr ? in[1][i] : 0.0f};
            for (std::size_t c = 0; c < 2; ++c)
                peak[c] = std::max(peak[c], std::fabs(x[c]));
            tap(lineWave_, x[0], x[1]);
        }
        for (std::size_t c = 0; c < 2; ++c)
            if (in[c] != nullptr)
                raise(peaks_[c], peak[c]);
    }

    for (float* out : io.outputs) // the callback writes every sample: silence, then the takes on top
        if (out != nullptr)
            std::fill(out, out + io.frames, 0.0f);
    std::array<float*, 4> out{};
    for (std::size_t k = 0; k < out.size(); ++k)
        if (outputs_[k] >= 0 && outputs_[k] < static_cast<int>(io.outputs.size()))
            out[k] = io.outputs[static_cast<std::size_t>(outputs_[k])];

    bank_.startPeriod();
    for (TakeCommand c; commands_.pop(c);)
    {
        command(c, first);
        ++applied_;
    }
    followMainLoop(first);
    // The takes' PHONES go through the alignment with the monitor, in parts the scratch buffers hold. MAIN's copy for
    // the strip's blend goes through the same alignment, so both sides of the blend keep one timing.
    const bool monitor = monitor_.load(std::memory_order_relaxed);
    const bool takesHeard = phonesTakes_.load(std::memory_order_relaxed);
    const float share = phonesShare_.load(std::memory_order_relaxed);
    const auto at = [](float* p, int done) { return p != nullptr ? p + done : nullptr; };
    const auto atIn = [](const float* p, int done) { return p != nullptr ? p + done : nullptr; };
    for (int done = 0; done < io.frames;)
    {
        const int n = std::min(io.frames - done, kScratchFrames);
        std::fill(phonesL_.begin(), phonesL_.begin() + n, 0.0f);
        std::fill(phonesR_.begin(), phonesR_.begin() + n, 0.0f);
        std::fill(mainL_.begin(), mainL_.begin() + n, 0.0f);
        std::fill(mainR_.begin(), mainR_.begin() + n, 0.0f);
        std::fill(mainHeldL_.begin(), mainHeldL_.begin() + n, 0.0f);
        std::fill(mainHeldR_.begin(), mainHeldR_.begin() + n, 0.0f);
        const bool tap = source_ >= kSourceTake;
        if (tap)
        {
            std::fill(tapL_.begin(), tapL_.begin() + n, 0.0f);
            std::fill(tapR_.begin(), tapR_.begin() + n, 0.0f);
        }
        bank_.process(ring_, first + static_cast<std::uint64_t>(done), n, mainL_.data(), mainR_.data(), phonesL_.data(),
                      phonesR_.data(), source_ - kSourceTake, tap ? tapL_.data() : nullptr,
                      tap ? tapR_.data() : nullptr);
        // MAIN's effect, on everything there: the speakers, PHONES' MAIN side and what is recorded from it
        const FxClock clock = bank_.fxClock(static_cast<std::int64_t>(first) + done + roundTrip_);
        loopMain(first + static_cast<std::uint64_t>(done), n, clock);
        // Up to the drop, MAIN's effect as it was, and from its frame on as the drop leaves it
        const int held = bank_.framesToDrop(first + static_cast<std::uint64_t>(done), n);
        mainFx_.process(mainL_.data(), mainR_.data(), held, clock, sampleRate_);
        if (! bank_.dropping())
            settleMainFx();
        if (held < n)
            mainFx_.process(mainL_.data() + held, mainR_.data() + held, n - held,
                            {clock.beat + held * clock.perFrame, clock.perFrame}, sampleRate_);
        // The internal source, kept for the takes cut from it. Silence while the source is LINE IN.
        if (tap)
            internal_.write(tapL_.data(), tapR_.data(), static_cast<std::size_t>(n));
        else if (source_ == kSourceMain)
            internal_.write(mainL_.data(), mainR_.data(), static_cast<std::size_t>(n));
        else
            internal_.write(nullptr, nullptr, static_cast<std::size_t>(n));
        for (int i = 0; i < n; ++i) // MAIN: the takes are all that Rephrase puts there
        {
            if (out[0] != nullptr)
                out[0][done + i] = mainL_[static_cast<std::size_t>(i)];
            if (out[1] != nullptr)
                out[1][done + i] = mainR_[static_cast<std::size_t>(i)];
        }
        float* pl = at(out[2], done);
        float* pr = at(out[3], done);
        fadeTakes(phonesL_.data(), phonesR_.data(), n, takesHeard, phonesTakesGain_);
        phonesAlign_.process(phonesL_.data(), phonesR_.data(), pl, pr, n, monitor, roundTrip_);
        mainAlign_.process(mainL_.data(), mainR_.data(), mainHeldL_.data(), mainHeldR_.data(), n, monitor, roundTrip_);
        monitorInto(atIn(in[0], done), atIn(in[1], done), pl, pr, n, monitor, monitorGain_);
        phonesMix_.process(pl, pr, mainHeldL_.data(), mainHeldR_.data(), n, share);
        done += n;
    }
    // MAIN's columns and meter, for the screen: the takes are all that Rephrase puts there
    std::array<float, 2> mainSide{};
    for (int i = 0; i < io.frames; ++i)
    {
        const std::array<float, 2> x{out[0] != nullptr ? out[0][i] : 0.0f, out[1] != nullptr ? out[1][i] : 0.0f};
        for (std::size_t c = 0; c < 2; ++c)
            mainSide[c] = std::max(mainSide[c], std::fabs(x[c]));
        tap(mainWave_, x[0], x[1]);
    }
    for (std::size_t c = 0; c < 2; ++c)
        raise(mainPeaks_[c], mainSide[c]);
    publishBeat(first + static_cast<std::uint64_t>(std::max(io.frames, 0)));
    publishTakes(bank_, snapshot_, events_,
                 [&](TakesSnapshot& s)
                 {
                     const auto r = bank_.retroRange(takeCapacity(), ring_);
                     const double end = static_cast<double>(first) + io.frames;
                     s.retroWhy = r.why;
                     s.applied = applied_;
                     s.switchCancels = switchCancels_;
                     s.dropping = bank_.dropping();
                     s.loop = looper_.state();
                     s.retroFromAgoMs =
                         static_cast<float>((end - static_cast<double>(r.startFrame)) * 1000.0 / sampleRate_);
                     s.retroToAgoMs =
                         static_cast<float>((end - static_cast<double>(r.endFrame)) * 1000.0 / sampleRate_);
                 });

    if (io.frames > 0)
    {
        const auto load =
            static_cast<float>(static_cast<double>(base::os::monotonicNs() - t0) * 1e-9 * sampleRate_ / io.frames);
        loadAvg_.store(loadAvg_.load(std::memory_order_relaxed) * 0.99f + load * 0.01f, std::memory_order_relaxed);
        raise(loadMax_, load);
        raise(meterMax_, load);
        spread_.add(load);
        loadSum_.store(loadSum_.load(std::memory_order_relaxed) + static_cast<std::uint32_t>(load * 10000.0f),
                       std::memory_order_relaxed);
        loadCount_.store(loadCount_.load(std::memory_order_relaxed) + 1, std::memory_order_release);
    }
}

Engine::Load Engine::takeMeterLoad() noexcept
{
    const auto count = loadCount_.load(std::memory_order_acquire);
    const auto sum = loadSum_.load(std::memory_order_relaxed);
    Load l;
    if (count != meterCount_)
        l.average = static_cast<float>(sum - meterSum_) / 10000.0f / static_cast<float>(count - meterCount_);
    l.peak = meterMax_.exchange(0.0f);
    meterSum_ = sum;
    meterCount_ = count;
    return l;
}
} // namespace engine
