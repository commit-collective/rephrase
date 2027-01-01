#include "engine/Takes.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>

namespace engine
{
namespace
{
std::int64_t mod(std::int64_t a, std::int64_t m) noexcept
{
    const auto r = a % m;
    return r < 0 ? r + m : r;
}

float toward(float value, float target) noexcept
{
    constexpr float step = 1.0f / kRampFrames;
    return value < target ? std::min(target, value + step) : std::max(target, value - step);
}

// The deck's beats go on in `to` as `from` said they would: no stop, no jump
bool runsOn(const Grid& from, const Grid& to) noexcept
{
    if (! from.valid || from.framesPerBeat <= 0 || from.deck != to.deck)
        return false;
    const double beats = (to.anchor.frame - from.anchor.frame) / from.framesPerBeat;
    const auto k = std::llround(beats);
    return std::fabs(beats - static_cast<double>(k)) < 0.25 && from.beatAt(k).barBeat == to.anchor.barBeat;
}
} // namespace

// Where an armed take looks for its boundary: from the pad hit, less the grace. Never before the deck's last beat,
// so a deck that starts again after the pad was hit starts the take from then on, not on beats it never played. But a
// boundary that passed before the bank heard of the hit is the one meant, when the deck's beats ran on through it.
double TakeBank::searchFrom(const Take& t) const noexcept
{
    const double early = grid_.framesPerBeat * 0.25;
    const double hit = static_cast<double>(t.armedAt) - settings_.graceFrames, beat = grid_.anchor.frame - early;
    if (hit >= beat)
        return hit;
    const auto b = nextStart(grid_, hit, settings_.gridBeats);
    const bool passed = b && b->frame <= static_cast<double>(t.askedAt) && b->frame >= steadySince_ - early;
    return passed ? hit : beat;
}

// The boundary an armed take is cut on. Cut from inside Rephrase, a cut that would reach back before its source was
// picked waits for the first boundary after that, however far OFFSET reaches back.
std::optional<Beat> TakeBank::cutAt(const Take& t) const noexcept
{
    auto b = nextStart(grid_, searchFrom(t), settings_.gridBeats);
    if (b && t.internal && internal_ != nullptr)
    {
        const double first = static_cast<double>(internal_->oldest()) - static_cast<double>(settings_.offsetFrames);
        if (b->frame < first)
            b = nextStart(grid_, first, settings_.gridBeats);
    }
    return b;
}

void TakeBank::push(TakeEvent::Kind kind, int slot, double value, double aux) noexcept
{
    if (eventHead_ - eventTail_ == events_.size())
        return; // the UI fell behind: the oldest are kept
    events_[eventHead_++ % events_.size()] = {kind, slot, value, aux};
}

bool TakeBank::popEvent(TakeEvent& out) noexcept
{
    if (eventTail_ == eventHead_)
        return false;
    out = events_[eventTail_++ % events_.size()];
    return true;
}

void TakeBank::setTransport(Transport t) noexcept
{
    if (t == transport_)
        return;
    transport_ = t;
    push(TakeEvent::Kind::Transport, -1, static_cast<double>(t));
}

void TakeBank::updateTransport() noexcept
{
    bool on = loopPlays_, starting = false, waiting = loopPlays_ && scheduler_.looping();
    for (int i = 0; i < kTakes; ++i)
        if (const auto& t = takes_[index(i)]; t.state == TakeState::Playing && ! t.clearing)
        {
            on = on || t.toMain;
            starting = starting || scheduler_.launching(i);
            waiting = waiting || scheduler_.stopping(i);
        }
    if (! on && ! starting) // nothing left to pause, after a delete
        paused_ = false;
    if (! waiting)
        stopping_ = false;
    setTransport(paused_    ? Transport::Paused
                 : on       ? Transport::Playing
                 : starting ? Transport::Starting
                            : Transport::Stopped);
}

void TakeBank::setLoopPlays(bool plays) noexcept
{
    if (plays == loopPlays_)
        return;
    loopPlays_ = plays;
    updateTransport();
}

void TakeBank::play() noexcept
{
    if (paused_) // heard again at once, where they are now
        paused_ = false;
    else if (stopping_) // STOP undone before its bar
    {
        for (int i = 0; i < kTakes; ++i)
            scheduler_.cancelStop(i);
        stopping_ = false;
    }
    else if (transport_ == Transport::Playing || transport_ == Transport::Starting) // muted: they run on, unheard
        paused_ = true;
    else // what STOP stopped, from the top on the next bar
    {
        const double here = static_cast<double>(now_) + settings_.roundTripFrames;
        for (std::size_t i = 0; i < takes_.size(); ++i)
            if ((resume_ >> i & 1u) != 0 && takes_[i].state == TakeState::Playing && ! takes_[i].clearing &&
                ! takes_[i].toMain)
                scheduler_.requestLaunch(static_cast<int>(i), here);
    }
    updateTransport();
}

bool TakeBank::silent() const noexcept
{
    bool waits = staged_ != 0;
    for (int i = 0; i < kTakes; ++i)
        waits = waits || scheduler_.switching(i);
    return transport_ == Transport::Stopped && ! stopping_ && ! waits;
}

void TakeBank::stop() noexcept
{
    const double here = static_cast<double>(now_) + settings_.roundTripFrames;
    std::uint32_t on = 0;
    for (std::size_t i = 0; i < takes_.size(); ++i)
    {
        const auto& t = takes_[i];
        if (t.state == TakeState::Playing && ! t.clearing && t.toMain)
            on |= 1u << i;
    }
    if (on != 0)
        resume_ = on;
    const bool now = paused_ || stopping_;          // a second STOP, or paused: at once
    for (std::size_t i = 0; i < takes_.size(); ++i) // a waiting snapshot still switches, off MAIN
        if (scheduler_.switching(static_cast<int>(i)) || (staged_ & (1u << i)) != 0)
            switch_[i].main = false;
    for (std::size_t i = 0; i < takes_.size(); ++i)
    {
        auto& t = takes_[i];
        if (t.state != TakeState::Playing)
            continue;
        const int slot = static_cast<int>(i);
        scheduler_.cancelLaunch(slot);
        if (! t.toMain)
            continue;
        if (now)
        {
            t.toMain = false;
            scheduler_.cancelStop(slot);
            push(TakeEvent::Kind::OnAir, slot, 0);
        }
        else
        {
            if (! scheduler_.stopping(slot))
                scheduler_.requestStop(slot, here);
            stopping_ = true;
        }
    }
    if (now)
        keepLoop(); // it ends at once with them, not on the bar the first STOP asked for
    else if (loopPlays_)
    {
        landLoop();
        stopping_ = true;
    }
    paused_ = false;
    updateTransport();
}

float TakeBank::startBeats() const noexcept
{
    if (master().framesPerBeat <= 0)
        return -1;
    const double at = static_cast<double>(now_) + settings_.roundTripFrames;
    double first = -1;
    for (int i = 0; i < kTakes; ++i)
        if (const auto& t = takes_[index(i)]; t.state == TakeState::Playing && scheduler_.launching(i) && ! t.clearing)
        {
            const double beats = scheduler_.beatsToLaunch(i, at);
            first = first < 0 ? beats : std::min(first, beats);
        }
    return static_cast<float>(first);
}

void TakeBank::setGrid(const Grid& g) noexcept
{
    if (g.valid && ! grid_.valid)
        playingSince_ = g.anchor.frame;
    if (g.valid && ! runsOn(inputGrid_, g))
        steadySince_ = g.anchor.frame;
    // Another deck, or another track it names: what LINE IN held before is not its. The last track named counts,
    // across the stop or load between two tracks that names none.
    const bool otherTrack = g.track != 0 && lastTrack_ != 0 && g.track != lastTrack_;
    if (g.track != 0)
        lastTrack_ = g.track;
    if (g.deck != grid_.deck || otherTrack)
        lineInChanged();
    inputGrid_ = g;
    grid_ = g;
    followLoop();
}

void TakeBank::setMainLoop(const std::optional<MainLoop>& loop) noexcept
{
    if (! loop && ! mainLoop_)
        return;
    mainLoop_ = loop;
    followLoop();
}

// The loop the takes follow: MAIN's own, else the deck's, or none when the length is set by hand
void TakeBank::followLoop() noexcept
{
    const bool deck = settings_.learnLength && ! mainLoop_;
    grid_.loopBeats = deck ? inputGrid_.loopBeats : 0;
    grid_.loopFirst = deck ? inputGrid_.loopFirst : 0;
    grid_.loopAt.reset();
    grid_.loopWaits = false;
    if (settings_.learnLength && mainLoop_)
    {
        grid_.loopBeats = static_cast<std::uint32_t>(mainLoop_->beats);
        grid_.loopAt = mainLoop_->at;
        grid_.loopWaits = mainLoop_->waits;
    }
}

void TakeBank::lineInChanged() noexcept
{
    playingSince_ = std::max(playingSince_, static_cast<double>(now_));
    steadySince_ = std::max(steadySince_, static_cast<double>(now_));
    audioSince_ = static_cast<std::int64_t>(now_); // OFFSET cannot reach back past it
}

void TakeBank::setSettings(const TakeSettings& s) noexcept
{
    settings_ = s;
    scheduler_.setRate(s.rate);
    scheduler_.setLaunchBeats(s.launchBeats);
    const Grid g = inputGrid_;
    setGrid(g);
}

void TakeBank::setMasterGrid(const Grid& g) noexcept
{
    // A new bar: the packet of another downbeat, more than a quarter of a beat from the last one. The same packet
    // sent again is not one: its arrival time says so, where the frame clock's latest estimate could have moved.
    const bool timed = g.packetNs != 0 && master().packetNs != 0 && g.framesPerBeat > 0;
    const double apartBeats =
        timed ? std::fabs(static_cast<double>(g.packetNs - master().packetNs)) * 1e-9 * settings_.rate / g.framesPerBeat
              : std::fabs(g.anchor.frame - master().anchor.frame) / (g.framesPerBeat > 0 ? g.framesPerBeat : 1.0);
    const bool newBar = g.valid && g.anchor.barBeat == 1 && (! master().valid || apartBeats > 0.25);
    // A move needs two bars in a row that agree: the beats stopping, or a bar missed, starts over.
    const bool missed = newBar && lastBar_ >= 0 && g.anchor.frame - lastBar_ > g.framesPerBeat * 4.5;
    if (! g.valid || missed)
        for (auto& t : takes_)
            t.moveSeen = false;
    if (! g.valid)
        lastBar_ = -1;
    scheduler_.setClock(g);
    if (g.valid)
        beats_ = g;
    if (! newBar)
        return;
    const double barError = lastBar_ >= 0 ? g.anchor.frame - lastBar_ - 4 * g.framesPerBeat : 0;
    bool traced = false;
    lastBar_ = g.anchor.frame;
    const double cut = g.anchor.frame + settings_.offsetFrames;
    for (std::size_t i = 0; i < takes_.size(); ++i)
    {
        auto& t = takes_[i];
        if (t.state != TakeState::Playing || t.clearing || scheduler_.launching(static_cast<int>(i)) || t.length == 0)
            continue;
        // Launched on a bar: a bar of the master falls on a bar of the take, the one nearest to where it plays. A take
        // that does not start on a bar keeps its top that many of its beats after one. In its own frames, so a new
        // tempo keeps it.
        const double at = clockAt(t, cut);
        const double every = std::min(t.beats, 4) * t.framesPerBeat;
        const double from = -t.shiftBeats * t.framesPerBeat;
        const double target = from + std::round((at - from) / every) * every;
        const double delta = target - at;       // its frames, ahead when positive
        const double deltaOut = delta / t.rate; // the output's
        if (! traced)
        {
            traced = true;
            push(TakeEvent::Kind::Bar, static_cast<int>(i), deltaOut, barError);
        }
        if (std::fabs(deltaOut) <= kDriftFrames)
        {
            t.moveSeen = false;
            t.pull = delta; // a small offset, a tempo change's lag: eased back
            continue;
        }
        const double everyOut = every / t.rate;
        double apart = wrapAround(deltaOut - t.move, everyOut); // around the bar
        if (apart > everyOut / 2)
            apart -= everyOut;
        if (! t.moveSeen || std::fabs(apart) > kDriftFrames)
        {
            t.moveSeen = true; // moved only when the next bar agrees
            t.move = deltaOut;
            continue;
        }
        t.moveSeen = false;
        beginJump(t);
        t.clock += delta;
        t.pull = 0;
        push(TakeEvent::Kind::Realigned, static_cast<int>(i), -deltaOut);
    }
}

bool TakeBank::inUse(int slot, const float* buffer) const noexcept
{
    const auto& t = takes_[index(slot)];
    const auto& n = next_[index(slot)];
    return (t.state != TakeState::Empty && t.buffer == buffer) || (n.state != TakeState::Empty && n.buffer == buffer);
}

bool TakeBank::canSpare(int slot) const noexcept
{
    const auto& t = takes_[index(slot)];
    return ! t.toMain && ! t.clearing && ! scheduler_.launching(slot) && ! scheduler_.stopping(slot) &&
           ! scheduler_.switching(slot) && (staged_ & (1u << index(slot))) == 0;
}

bool TakeBank::arm(int slot, float* buffer, std::uint32_t capacityFrames, std::uint64_t now, bool internal,
                   bool spare) noexcept
{
    auto& old = takes_[index(slot)];
    auto& fresh = next_[index(slot)];
    if (buffer == nullptr || capacityFrames == 0 || inUse(slot, buffer))
        return false;
    Take* t = nullptr;
    if (old.state == TakeState::Empty)
        t = &old;
    else if (old.state == TakeState::Playing && ! old.clearing && fresh.state == TakeState::Empty) // a new take of it
        t = &fresh;
    else
        return false;
    if (spare && t == &fresh && ! canSpare(slot))
    {
        push(TakeEvent::Kind::Refused, slot, kRefusedOnMain);
        return false;
    }
    *t = {};
    t->spare = spare;
    if (current(*t, slot))
    {
        scheduler_.cancelLaunch(slot);
        scheduler_.cancelStop(slot);
    }
    t->state = TakeState::Armed;
    t->buffer = buffer;
    t->capacity = capacityFrames;
    t->armedAt = now;
    t->askedAt = std::max(now, now_);
    t->internal = internal;
    return true;
}

void TakeBank::cancel(int slot) noexcept
{
    auto& fresh = next_[index(slot)];
    auto& t = fresh.state == TakeState::Armed || fresh.state == TakeState::Recording ? fresh : takes_[index(slot)];
    if (t.state != TakeState::Armed && t.state != TakeState::Recording)
        return;
    t.state = TakeState::Empty;
    push(TakeEvent::Kind::Cancelled, slot);
}

void TakeBank::toggleMain(int slot) noexcept
{
    auto& t = takes_[index(slot)];
    if (t.state != TakeState::Playing || t.clearing)
        return;
    const double here = static_cast<double>(now_) + settings_.roundTripFrames;
    if (scheduler_.launching(slot)) // undone
        scheduler_.cancelLaunch(slot);
    else if (scheduler_.stopping(slot))
        scheduler_.cancelStop(slot);
    else if (t.toMain) // off MAIN on the next bar
        scheduler_.requestStop(slot, here);
    else // from its top on the next bar
        scheduler_.requestLaunch(slot, here);
    updateTransport();
}

void TakeBank::drop(std::uint32_t pads) noexcept
{
    for (int i = 0; i < kTakes; ++i)
        if ((pads & (1u << i)) != 0)
            toggleMain(i);
    scheduler_.requestDrop(static_cast<double>(now_) + settings_.roundTripFrames);
}

int TakeBank::framesToDrop(std::uint64_t first, int frames) noexcept
{
    if (! scheduler_.dropping())
        return frames;
    const auto played = static_cast<std::int64_t>(first) + settings_.roundTripFrames;
    const std::int64_t at = scheduler_.dropAt(static_cast<std::uint64_t>(played)) - played;
    if (at >= frames)
        return frames;
    scheduler_.cancelDrop();
    return static_cast<int>(std::max<std::int64_t>(at, 0));
}

void TakeBank::landLoop(int beats) noexcept
{
    scheduler_.requestLoop(static_cast<double>(now_) + settings_.roundTripFrames, beats);
}

std::int64_t TakeBank::framesToLoop(std::uint64_t first) noexcept
{
    if (! scheduler_.looping())
        return kNever;
    const auto played = static_cast<std::int64_t>(first) + settings_.roundTripFrames;
    return std::max<std::int64_t>(scheduler_.loopAt(static_cast<std::uint64_t>(played)) - played, 0);
}

double TakeBank::beatsFromLoop(std::uint64_t first) noexcept
{
    const auto played = static_cast<std::int64_t>(first) + settings_.roundTripFrames;
    return scheduler_.beatsFromLoop(static_cast<std::uint64_t>(played));
}

void TakeBank::leaveLoop() noexcept
{
    scheduler_.requestLoopEnd(static_cast<double>(now_) + settings_.roundTripFrames);
}

std::int64_t TakeBank::framesToLoopEnd(std::uint64_t first) noexcept
{
    if (! scheduler_.loopEnding())
        return kNever;
    const auto played = static_cast<std::int64_t>(first) + settings_.roundTripFrames;
    return std::max<std::int64_t>(scheduler_.loopEndAt(static_cast<std::uint64_t>(played)) - played, 0);
}

double TakeBank::beatsToLoopEnd() const noexcept
{
    return scheduler_.beatsToLoopEnd(static_cast<double>(now_) + settings_.roundTripFrames);
}

void TakeBank::leaveCue() noexcept
{
    scheduler_.requestCueEnd(static_cast<double>(now_) + settings_.roundTripFrames);
}

std::int64_t TakeBank::framesToCueEnd(std::uint64_t first) noexcept
{
    if (! scheduler_.cueEnding())
        return kNever;
    const auto played = static_cast<std::int64_t>(first) + settings_.roundTripFrames;
    return std::max<std::int64_t>(scheduler_.cueEndAt(static_cast<std::uint64_t>(played)) - played, 0);
}

double TakeBank::beatsToCueEnd() const noexcept
{
    return scheduler_.beatsToCueEnd(static_cast<double>(now_) + settings_.roundTripFrames);
}

int TakeBank::mainQuarters() const noexcept
{
    int all = 0;
    for (std::size_t i = 0; i < takes_.size(); ++i)
    {
        const auto& t = takes_[i];
        if (onMain_[i].take == 0 || t.framesPerBeat <= 0)
            continue;
        const int round = std::max(static_cast<int>(std::lround(4 * t.loop / t.framesPerBeat)), 1);
        all = all == 0 ? round : std::lcm(all, round);
        if (all > 4 * kLongestTake)
            return 4 * kLongestTake;
    }
    return all;
}

void TakeBank::followMain() noexcept
{
    for (std::size_t i = 0; i < takes_.size(); ++i)
    {
        const auto& t = takes_[i];
        OnMain now;
        if (t.state == TakeState::Playing && ! t.clearing && t.toMain && ! paused_)
            now = {t.id, launches_[i], t.controls};
        if (now == onMain_[i])
            continue;
        onMain_[i] = now;
        ++mainChanges_;
    }
}

void TakeBank::clear(int slot) noexcept
{
    auto& fresh = next_[index(slot)];
    if (fresh.state == TakeState::Armed || fresh.state == TakeState::Recording)
    {
        fresh.state = TakeState::Empty;
        push(TakeEvent::Kind::Cancelled, slot);
    }
    auto& t = takes_[index(slot)];
    resume_ &= ~(1u << index(slot));
    if (t.state == TakeState::Playing)
        t.clearing = true;
    else
        cancel(slot);
}

// The take's length in beats, halved until it fits its buffer. 0 when not even a beat fits.
int TakeBank::fittingBeats(const Take& t) const noexcept
{
    int beats = takeBeats(grid_.loopBeats, settings_.lengthBeats);
    auto frames = [&] { return std::llround(beats * grid_.framesPerBeat) + kSeamFrames; };
    while (beats > 1 && frames() > static_cast<std::int64_t>(t.capacity))
        beats /= 2;
    return frames() > static_cast<std::int64_t>(t.capacity) ? 0 : beats;
}

void TakeBank::begin(Take& t, int slot, const Beat& start, std::int64_t startFrame, int beats,
                     double framesPerBeat) noexcept
{
    t.state = TakeState::Recording;
    t.id = ++lastId_ == 0 ? ++lastId_ : lastId_; // 0 stays for none
    t.start = start;
    t.beats = t.cutBeats = beats;
    t.framesPerBeat = t.cutFramesPerBeat = framesPerBeat;
    t.tempoScale = 1;
    t.length = static_cast<std::uint32_t>(std::llround(beats * framesPerBeat));
    t.copied = 0;
    t.controls = t.given = freshControls(settings_.warp);
    t.groove.launch(t.controls.groove);
    t.givenBeats = beats;
    t.slice = t.oldSlice = sliceOf(t);
    t.step = t.oldStep = stepOf(t);
    t.ownSpeed = t.oldOwnSpeed = t.controls.warp.mode == Warp::Slice;
    t.sliced = t.oldSliced = {};
    t.loop = t.oldLoop = beats * framesPerBeat;
    t.startAt = t.oldStartAt = 0;
    t.level = 1;
    t.rate = t.oldRate = 1;
    t.pitch.reset();
    t.filter.reset();
    t.startFrame = startFrame;
    push(TakeEvent::Kind::Started, slot, start.barBeat);
}

void TakeBank::startTake(Take& t, int slot, const Beat& b, const CaptureRing& ring) noexcept
{
    const int beats = fittingBeats(t);
    if (beats == 0)
    {
        t.state = TakeState::Empty;
        push(TakeEvent::Kind::Lost, slot);
        return;
    }
    begin(t, slot, b,
          std::max<std::int64_t>(std::llround(b.frame) + settings_.offsetFrames,
                                 static_cast<std::int64_t>(ring.oldest())),
          beats, grid_.framesPerBeat);
}

TakeBank::RetroRange TakeBank::retroRange(std::uint32_t capacityFrames, const CaptureRing& ring,
                                          const std::optional<RetroSpan>& span) const noexcept
{
    RetroRange r;
    r.why = 0;
    if (! grid_.valid)
        return r;
    // The last boundary whose cut is already in the ring.
    const double now = static_cast<double>(ring.written()) - settings_.offsetFrames;
    double end = 0;
    if (span)
    {
        r.start = span->start;
        end = span->endFrame;
        r.beats = span->beats;
        r.framesPerBeat = r.beats > 0 ? (end - r.start.frame) / r.beats : 0;
    }
    else
    {
        Take sized{};
        sized.capacity = capacityFrames;
        r.beats = fittingBeats(sized);
        r.framesPerBeat = grid_.framesPerBeat;
        const auto beats = retroBeats(grid_, now, settings_.gridBeats, r.beats);
        if (! beats)
            return r;
        r.start = beats->start;
        end = beats->endFrame;
    }
    r.startFrame = std::llround(r.start.frame) + settings_.offsetFrames;
    r.endFrame = std::llround(end) + settings_.offsetFrames;
    r.why = -1;
    if (r.beats == 0 || r.framesPerBeat <= 0 || r.startFrame < static_cast<std::int64_t>(ring.oldest()) ||
        end > now + grid_.framesPerBeat ||
        std::llround(r.beats * r.framesPerBeat) + kSeamFrames > static_cast<std::int64_t>(capacityFrames))
        r.why = 1;
    else if (r.start.frame < playingSince_ - r.framesPerBeat * 0.25 ||
             (&ring != internal_ && r.startFrame < audioSince_)) // LINE IN's own run
        r.why = 2;
    return r;
}

bool TakeBank::retro(int slot, float* buffer, std::uint32_t capacityFrames, const CaptureRing& ring, bool spare,
                     const std::optional<RetroSpan>& span) noexcept
{
    const bool over = takes_[index(slot)].state == TakeState::Playing;
    auto& t = over ? next_[index(slot)] : takes_[index(slot)];
    if (t.state != TakeState::Empty || buffer == nullptr || capacityFrames == 0 || inUse(slot, buffer) ||
        (over && takes_[index(slot)].clearing))
        return false;
    const auto r = retroRange(capacityFrames, ring, span);
    if (r.why >= 0)
    {
        push(TakeEvent::Kind::Refused, slot, r.why);
        return false;
    }
    if (over && spare && ! canSpare(slot))
    {
        push(TakeEvent::Kind::Refused, slot, kRefusedOnMain);
        return false;
    }
    t = {};
    t.spare = spare;
    t.internal = &ring == internal_;
    if (! over)
    {
        scheduler_.cancelLaunch(slot);
        scheduler_.cancelStop(slot);
    }
    t.buffer = buffer;
    t.capacity = capacityFrames;
    begin(t, slot, r.start, r.startFrame, r.beats, r.framesPerBeat); // copied in the period, with the other jobs
    if (span)
    {
        t.passedBeats = span->beats + span->after;
        t.passedFrame = span->lastFrame + settings_.offsetFrames;
        t.passedFpb = grid_.framesPerBeat;
    }
    return true;
}

double TakeBank::ranOn(const Take& t, double frame) const noexcept
{
    if (t.passedBeats <= 0 || t.passedFpb <= 0)
        return frame - static_cast<double>(t.startFrame);
    // The input's tempo may have moved since the take's beats played: its beats count, not the time
    return (t.passedBeats + (frame - t.passedFrame) / t.passedFpb) * t.framesPerBeat;
}

void TakeBank::copy(Take& t, int slot, const CaptureRing& ring) noexcept
{
    const std::uint32_t total = t.length + kSeamFrames;
    const auto from = static_cast<std::uint64_t>(t.startFrame) + t.copied;
    const auto end = std::min<std::uint64_t>(ring.written(), static_cast<std::uint64_t>(t.startFrame) + total);
    if (from >= end)
        return;
    if (! ring.holds(from, end))
    {
        t.state = TakeState::Empty;
        push(TakeEvent::Kind::Lost, slot);
        return;
    }
    const auto n = static_cast<std::size_t>(
        std::min<std::uint64_t>(end - from, static_cast<std::uint64_t>(std::max(std::min(copyLeft_, copyShare_), 0))));
    if (n == 0) // the period's budget is spent: the rest next period
        return;
    copyLeft_ -= static_cast<int>(n);
    ring.read(from, n, t.buffer + 2 * static_cast<std::size_t>(t.copied));
    t.copied += static_cast<std::uint32_t>(n);
    if (t.copied < total)
        return;
    if (t.spare && &t == &next_[index(slot)] && ! canSpare(slot)) // launched meanwhile: the old take stays
    {
        t = {};
        push(TakeEvent::Kind::Refused, slot, kRefusedOnMain);
        return;
    }
    blendSeam(t.buffer, t.buffer + 2 * static_cast<std::size_t>(t.length));
    // It runs on from its top with the input so far, unheard: the master's tempo takes over from here
    t.clockFrame = static_cast<std::int64_t>(now_) + settings_.roundTripFrames;
    t.clock = t.oldClock = ranOn(t, static_cast<double>(t.clockFrame));
    startPlaying(t, slot);
    push(TakeEvent::Kind::Finished, slot, t.beats);
}

void TakeBank::startPlaying(Take& t, int slot) noexcept
{
    t.state = TakeState::Playing;
    t.pull = 0;
    t.main = 0;
    t.toMain = t.clearing = false;
    if (current(t, slot))
    {
        scheduler_.cancelStop(slot);
        replaced_[index(slot)] = {};
    }
    t.jumpLeft = 0;
    t.moveSeen = false;
    // It runs on at once, a loop from where its clock is. With a master, on the master's beat nearest to where it is,
    // and the master's bars keep it that many of its beats from one. A deck at another tempo or out of the master's
    // phase ended between two of the master's beats: the take moves there now, at its seam, and not a bar later by up
    // to half a bar.
    if (current(t, slot))
        scheduler_.cancelLaunch(slot);
    t.shiftBeats = 0;
    chooseTempo(t);
    t.rate = t.oldRate = targetRate(t); // at the master's tempo from here
    if (master().valid && master().framesPerBeat > 0 && t.framesPerBeat > 0)
    {
        const double bar = master().anchor.frame - (master().anchor.barBeat - 1) * master().framesPerBeat;
        const double at = clockAt(t, bar + settings_.offsetFrames);
        const auto beat = std::llround(at / t.framesPerBeat);
        t.shiftBeats = static_cast<int>(mod(-beat, std::min(t.beats, 4)));
        const double delta = static_cast<double>(beat) * t.framesPerBeat - at;
        if (std::fabs(delta / t.rate) > kDriftFrames)
        {
            t.rebase = true; // straight there: it fades in from silence, with nothing to fade from
            t.clock += delta;
        }
        else
            t.pull = delta;
    }
}

const TakeBank::Replaced* TakeBank::replacedOne(int slot, std::uint32_t id) const noexcept
{
    for (const auto& r : replaced_[index(slot)].takes)
        if (r.id != 0 && r.id == id)
            return &r;
    return nullptr;
}

// `now` took the place of `was`: the ones before count from it. One that comes back leaves its place to `was`
void TakeBank::replacedBy(int slot, const Take& was, const Take& now) noexcept
{
    if (was.framesPerBeat <= 0 || now.framesPerBeat <= 0)
        return;
    const auto frame = static_cast<double>(now_) + settings_.roundTripFrames;
    const auto past = std::llround(clockAt(was, frame) / was.framesPerBeat - clockAt(now, frame) / now.framesPerBeat);
    auto& replaced = replaced_[index(slot)];
    Replaced* place = nullptr;
    for (auto& r : replaced.takes)
    {
        r.beats += past;
        if (r.id == was.id || (r.id == now.id && place == nullptr))
            place = &r;
    }
    if (place == nullptr)
    {
        place = &replaced.takes[replaced.next];
        replaced.next = (replaced.next + 1) % kReplacedKept;
    }
    *place = {was.id, past, was.tempoScale};
}

bool TakeBank::restore(int slot, const Restored& r) noexcept
{
    auto& old = takes_[index(slot)];
    auto& fading = next_[index(slot)];
    const auto recording = [](const Take& t) { return t.state == TakeState::Armed || t.state == TakeState::Recording; };
    if (r.buffer == nullptr || ! timingFits(r.length, r.cutBeats, r.cutFramesPerBeat) || recording(old) ||
        recording(fading))
        return false;
    if (r.stopped) // PLAY does not launch it for the take STOP stopped there
        resume_ &= ~(1u << index(slot));
    const bool inPhase = ! r.stopped && old.state == TakeState::Playing && ! old.clearing && old.framesPerBeat > 0;
    effects_[index(slot)].replaced = true;
    // The take there fades out, as a replaced one does. One still fading from before is cut short.
    if (old.state == TakeState::Playing)
    {
        fading = old;
        fading.clearing = true;
    }
    auto& t = old;
    t = {};
    t.id = r.id;
    lastId_ = std::max(lastId_, r.id);
    t.buffer = r.buffer;
    t.stems = r.stems;
    t.capacity = t.length = r.length;
    t.beats = t.cutBeats = r.cutBeats;
    t.framesPerBeat = t.cutFramesPerBeat = r.cutFramesPerBeat;
    t.given = r.controls;
    t.givenBeats = r.countBeats > 0 ? r.countBeats : r.cutBeats;
    fitControls(t, rescaleControls(t.given, t.givenBeats, t.beats));
    if (inPhase) // where the one it replaces is, in beats, on MAIN as it was
    {
        t.state = TakeState::Playing;
        t.toMain = fading.toMain;
        const Replaced* before = r.fromTop ? nullptr : replacedOne(slot, r.id);
        if (before != nullptr) // back as it was counted, whatever the master's tempo is now
            countAt(t, before->tempoScale);
        else
            chooseTempo(t);
        t.rate = t.oldRate = targetRate(t);
        const double scale = t.framesPerBeat / fading.framesPerBeat;
        t.clockFrame = fading.clockFrame;
        const auto past = before != nullptr ? before->beats : 0;
        t.clock = t.oldClock = fading.clock * scale + static_cast<double>(past) * t.framesPerBeat;
        t.pull = fading.pull * scale;
        t.shiftBeats = static_cast<int>(mod(static_cast<double>(fading.shiftBeats - past), std::min(t.beats, 4)));
        if (r.fromTop && t.beats > 4)
        {
            const double bar = 4 * t.framesPerBeat;
            t.clock = t.oldClock = mod(t.clock - std::round(t.clock / bar) * bar, t.length);
        }
        replacedBy(slot, fading, t);
    }
    else // stopped, its beats on the master's
    {
        t.clockFrame = static_cast<std::int64_t>(now_) + settings_.roundTripFrames;
        startPlaying(t, slot);
    }
    t.loop = t.oldLoop = roundOf(t);
    t.startAt = t.oldStartAt = startOf(t);
    t.slice = t.oldSlice = sliceOf(t);
    t.step = t.oldStep = stepOf(t);
    t.ownSpeed = t.oldOwnSpeed = t.controls.warp.mode == Warp::Slice;
    t.position = t.oldPosition = t.controls.position;
    t.level = levelGain(t.controls.level10);
    t.stemMix.aim(t.stems != nullptr, t.controls.stems, t.controls.stemLevels);
    t.stemMix.settle();
    t.rebase = true;
    return true;
}

void TakeBank::switchTo(int slot, const Switch& s) noexcept
{
    switch_[index(slot)] = s;
    staged_ |= 1u << index(slot);
}

void TakeBank::switchGo(int beats) noexcept
{
    const double here = static_cast<double>(now_) + settings_.roundTripFrames;
    for (std::size_t i = 0; i < takes_.size(); ++i)
    {
        if ((staged_ & (1u << i)) == 0)
            continue;
        const int slot = static_cast<int>(i);
        const auto& t = takes_[i];
        auto& s = switch_[i];
        if (s.take == Switch::Take::Put && t.state == TakeState::Playing && ! t.clearing && t.id == s.restored.id &&
            t.buffer == s.restored.buffer) // there already
        {
            s.take = Switch::Take::Keep;
            s.controls = s.restored.controls;
            s.countBeats = s.restored.countBeats;
        }
        const bool on = t.state == TakeState::Playing && ! t.clearing && t.toMain;
        const bool has = s.take == Switch::Take::Put ||
                         (s.take == Switch::Take::Keep && t.state == TakeState::Playing && ! t.clearing);
        const bool want = s.main && has;
        scheduler_.cancelLaunch(slot);
        scheduler_.cancelStop(slot);
        if (want && (! on || s.restart) &&
            s.take == Switch::Take::Keep) // a new take asks for its own launch once it is there
            scheduler_.requestLaunch(slot, here, beats);
        else if (! want && on && s.take == Switch::Take::Keep)
            scheduler_.requestStop(slot, here, beats);
        scheduler_.requestSwitch(slot, here, beats);
    }
    staged_ = 0;
    updateTransport();
}

bool TakeBank::switchCancel() noexcept
{
    bool any = false;
    for (int slot = 0; slot < kTakes; ++slot)
    {
        if (! scheduler_.switching(slot))
            continue;
        any = true;
        scheduler_.cancelSwitch(slot);
        scheduler_.cancelLaunch(slot);
        if (! stopping_) // a STOP pressed since still stops them
            scheduler_.cancelStop(slot);
    }
    updateTransport();
    return any;
}

void TakeBank::applySwitch(int slot) noexcept
{
    auto s = switch_[index(slot)];
    switch (s.take)
    {
    case Switch::Take::Keep:
        if (takes_[index(slot)].state == TakeState::Playing)
            (void)setControls(slot, s.controls, s.countBeats);
        break;
    case Switch::Take::Put:
        s.restored.stopped = true; // from its top on the bar
        if (restore(slot, s.restored) && s.main)
            scheduler_.launchOnSwitch(slot);
        break;
    case Switch::Take::Clear:
        scheduler_.cancelLaunch(slot);
        clear(slot);
        break;
    }
    scheduler_.cancelSwitch(slot);
}

bool TakeBank::rebind(int slot, std::uint32_t id, float* buffer, const float* stems) noexcept
{
    auto& t = takes_[index(slot)];
    if (buffer == nullptr || t.state != TakeState::Playing || t.clearing || t.id != id)
        return false;
    t.buffer = buffer;
    t.stems = stems;
    t.capacity = t.length;
    return true;
}

double TakeBank::roundOf(const Take& t) noexcept
{
    return t.controls.lengthQuarters <= 0
               ? t.beats * t.framesPerBeat
               : std::min(std::max(t.controls.lengthQuarters * t.framesPerBeat / 4, 1.0), t.beats * t.framesPerBeat);
}

double TakeBank::sliceOf(const Take& t) noexcept
{
    if (t.controls.warp.mode == Warp::Slice)
        return t.controls.warp.markerQuarters * t.framesPerBeat / 4;
    // On REPITCH only a groove cuts it, at its steps, and the last one plays to its end once the groove is taken off
    return t.groove.now().on() || (t.slice > 0 && t.sliced.changed) ? stepOf(t) : 0;
}
double TakeBank::stepOf(const Take& t) noexcept
{
    return t.controls.stepSize() * t.framesPerBeat / 4;
}

std::uint32_t TakeBank::startOf(const Take& t) noexcept
{
    return static_cast<std::uint32_t>(std::llround(t.controls.start16 * t.framesPerBeat / 16)) % std::max(t.length, 1u);
}

void TakeBank::beginJump(Take& t) noexcept
{
    if (t.jumpLeft == 0)
    {
        t.oldClock = t.clock;
        t.oldLoop = t.loop;
        t.oldStartAt = t.startAt;
        t.oldPosition = t.position;
        t.oldSlice = t.slice;
        t.oldStep = t.step;
        t.oldSliced = t.sliced;
        t.oldOwnSpeed = t.ownSpeed;
        t.oldRate = t.rate;
        t.oldPitch = t.pitch;
        t.oldFilter = t.filter;
    }
    t.jumpLeft = t.jumpFrames = kJumpFrames;
    t.rebase = true;
}

bool TakeBank::setControls(int slot, const TakeControls& given, int countBeats, std::uint32_t take) noexcept
{
    auto& t = takes_[index(slot)];
    if (t.state == TakeState::Empty || (take != 0 && take != t.id))
        return false;
    t.given = given;
    t.givenBeats = countBeats > 0 ? countBeats : t.beats;
    fitControls(t, rescaleControls(given, t.givenBeats, t.beats));
    return true;
}

void TakeBank::fitControls(Take& t, const TakeControls& c) noexcept
{
    const Groove was = t.controls.groove;
    t.controls = c;
    t.controls.level10 = std::clamp(c.level10, kLevelOff, kLevelMax10);
    t.controls.cents = std::clamp(c.cents, -kCentsMax, kCentsMax);
    t.controls.filter = std::clamp(c.filter, -kFilterSteps, kFilterSteps);
    t.controls.start16 = std::clamp(c.start16, 0, std::max(t.beats * 16 - 1, 0));
    t.controls.position = std::clamp(c.position, -kPositionMax, kPositionMax);
    t.controls.lengthQuarters = std::clamp(c.lengthQuarters, 0, t.beats * 4);
    t.controls.stems = c.stems & kAllStems;
    for (auto& level : t.controls.stemLevels)
        level = static_cast<std::int16_t>(std::clamp<int>(level, kLevelOff, kStemLevelMax));
    if (! isMarker(c.warp.markerQuarters))
        t.controls.warp.markerQuarters = TakeWarp{}.markerQuarters;
    if (! isMarker(c.stepQuarters))
        t.controls.stepQuarters = 0;
    for (auto& pick : t.controls.groove.pick)
        if (pick > kGroovePicks)
            pick = 0;
    if (! isVary(c.groove.varyBars))
        t.controls.groove.varyBars = 0;
    if (t.controls.groove != was)
        t.groove.restart(t.controls.groove);
}

void TakeBank::chooseTempo(Take& t) const noexcept
{
    double scale = t.tempoScale;
    if (! settings_.halfDouble)
        scale = 1;
    else if (master().valid && master().framesPerBeat > 0 && t.cutFramesPerBeat > 0)
    {
        // The master's tempo over the take's own, and how far each choice is from it, as a ratio
        const double own = t.cutFramesPerBeat / master().framesPerBeat;
        double best = std::fabs(std::log(own));
        scale = 1;
        if (const double d = std::fabs(std::log(own / 2)); d < best)
        {
            best = d;
            scale = 2;
        }
        if (const double d = std::fabs(std::log(own * 2)); t.cutBeats % 2 == 0 && d < best)
            scale = 0.5;
    }
    countAt(t, scale);
}

void TakeBank::countAt(Take& t, double scale) const noexcept
{
    if (scale == t.tempoScale)
        return;
    const int beats = static_cast<int>(std::lround(t.cutBeats * scale));
    t.beats = beats;
    fitControls(t, rescaleControls(t.given, t.givenBeats, beats));
    t.framesPerBeat = t.cutFramesPerBeat / scale;
    t.tempoScale = scale;
}

double TakeBank::targetRate(const Take& t) const noexcept
{
    if (! master().valid || master().framesPerBeat <= 0 || t.framesPerBeat <= 0)
        return t.rate;
    return std::clamp(t.framesPerBeat / master().framesPerBeat, kSlowestRate, double{kFastestRate});
}

double TakeBank::stepClock(Take& t, std::int64_t base, int frames) const noexcept
{
    if (base != t.clockFrame) // a gap in the periods: its clocks run on through it
    {
        const auto gap = static_cast<double>(base - t.clockFrame);
        t.clock += gap * t.rate;
        t.oldClock += gap * t.oldRate;
        t.clockFrame = base;
    }
    // Tempo follow: the rate moves toward the master's tempo over about 50 ms, so a fader never clicks. The clock just
    // runs on faster or slower, so nothing jumps.
    {
        const double want = targetRate(t);
        double next = t.rate + (want - t.rate) * std::min(1.0, frames / 2048.0);
        if (std::fabs(next - want) < 1e-7)
            next = want;
        if (next != t.rate)
        {
            t.rate = next;
        }
    }
    // A small offset from the master's bars, as a tempo change leaves: taken back a little each period, at most
    // 0.2 % of its speed, which no one hears
    double extra = 0;
    if (t.pull != 0)
    {
        const double most = 0.002 * frames * t.rate;
        const double ease = std::clamp(t.pull, -most, most);
        t.pull -= ease;
        extra = ease / frames;
    }
    return t.rate + extra;
}

void TakeBank::followVary(Take& t, int slot, int frames) noexcept
{
    if (t.framesPerBeat <= 0)
        return;
    // A slice takes its groove as it starts, a fade before its marker: the turn is there by then. The slice that plays
    // ends as it began.
    const double ahead = (frames + 2 * kSliceFade) * t.rate;
    // A launch that did not wait for its bar plays up to it first: VARY counts from the bar
    const double bars = std::max(0.0, std::floor((t.clock + ahead) / (4 * t.framesPerBeat)));
    t.groove.follow(t.controls.groove, static_cast<std::int64_t>(bars),
                    static_cast<std::uint32_t>(slot)); // the pad and not the take's id, which a session does not keep
}

void TakeBank::followControls(Take& t) noexcept
{
    // START and LENGTH: a change moves where the take reads with a crossfade, its phase on the bars kept
    const double loop = roundOf(t);
    const std::uint32_t startAt = startOf(t);
    const double position = t.controls.position; // POSITION: the audio moves, the loop stays
    const double slice = sliceOf(t), step = stepOf(t);
    const bool ownSpeed = t.controls.warp.mode == Warp::Slice;
    if ((loop != t.loop || startAt != t.startAt || position != t.position || slice != t.slice || step != t.step ||
         ownSpeed != t.ownSpeed) &&
        t.jumpLeft == 0)
    {
        beginJump(t);
        t.loop = loop;
        t.startAt = startAt;
        t.position = position;
        t.sliced.waits = t.slice <= 0 && slice > 0 && ! ownSpeed; // a groove put on waits for a marker
        t.slice = slice;
        t.step = step;
        t.ownSpeed = ownSpeed;
    }
}

TakeAudio TakeBank::audioOf(const Take& t) noexcept
{
    return {t.buffer, t.length, t.stemMix.wholeOnly() ? nullptr : t.stems, &t.stemMix};
}

TakeReader TakeBank::readerOf(Take& t, double speed) noexcept
{
    const TakeAudio audio = audioOf(t);
    return {{audio, t.startAt, static_cast<float>(t.loop)},
            t.loop,
            wrapAround(t.position, t.loop),
            speed,
            t.slice,
            t.controls.warp.gap,
            &t.sliced,
            t.ownSpeed ? 1 : speed,
            4 / t.controls.stepSize(),
            t.groove.now(),
            t.step};
}

TakeReader TakeBank::oldReaderOf(Take& t) noexcept
{
    const TakeAudio audio = audioOf(t);
    return {{audio, t.oldStartAt, static_cast<float>(t.oldLoop)},
            t.oldLoop,
            wrapAround(t.oldPosition, t.oldLoop),
            t.oldRate,
            t.oldSlice,
            t.controls.warp.gap,
            &t.oldSliced,
            t.oldOwnSpeed ? 1 : t.oldRate,
            4 / t.controls.stepSize(),
            t.groove.now(),
            t.oldStep};
}

void TakeBank::render(Take& t, int slot, std::uint64_t first, int frames, float* mainL, float* mainR) noexcept
{
    const auto base = static_cast<std::int64_t>(first) + settings_.roundTripFrames;
    double step = stepClock(t, base, frames);
    followVary(t, slot, frames);
    followControls(t);
    // The bar a launch, a stop or a switch waits for, the slot's own take's: an old one fading out waits for none
    const bool mine = current(t, slot);
    // The stems of a switch are there on its bar: a stem that leaves is out by then, and the hit of the one that takes
    // its place plays alone
    int stemsFrom = frames; // the frame of the period their glide starts at
    const TakeControls* stemsOf = &t.controls;
    if (const auto& s = switch_[index(slot)]; mine && scheduler_.switching(slot) && s.take == Switch::Take::Keep)
    {
        const auto from = scheduler_.switchAt(slot, static_cast<std::uint64_t>(base)) - StemMix::kGlideFrames - base;
        stemsFrom = static_cast<int>(std::clamp<std::int64_t>(from, 0, frames));
        if (stemsFrom < frames)
            stemsOf = &s.controls;
    }
    const auto aimStems = [&t](const TakeControls& of) { t.stemMix.aim(t.stems != nullptr, of.stems, of.stemLevels); };
    aimStems(stemsFrom == 0 ? *stemsOf : t.controls);
    const float ratio = pitchRatio(static_cast<float>(t.controls.cents) / 100), gain = levelGain(t.controls.level10);
    TakeReader now = readerOf(t, step), old = oldReaderOf(t);
    double c = t.clock, co = t.oldClock;
    double p = wrapAround(c, t.loop), q = wrapAround(co, t.oldLoop);
    const auto rate = static_cast<float>(settings_.rate);
    bool launch = mine && scheduler_.launching(slot), stopWait = mine && scheduler_.stopping(slot);
    const double launchBar = launch ? scheduler_.launchBar(slot, static_cast<std::uint64_t>(base)) : 0;
    const std::int64_t launchAt = launch ? scheduler_.launchAt(slot, static_cast<std::uint64_t>(base)) : 0;
    const std::int64_t stopAt = stopWait ? scheduler_.stopAt(slot, static_cast<std::uint64_t>(base)) : 0;
    // Heard nowhere for the whole period, and no launch or stop due in it: only its clocks move on. Its grains start
    // again where it plays once it is heard, as they do on a launch from silence.
    const std::int64_t end = base + frames;
    // Recorded from: its sound goes to the tap too, heard or not. One fading out after a new take is not.
    const bool tapped = slot == tapSlot_ && ! t.clearing;
    float* tapL = tapped ? tapL_ : nullptr;
    float* tapR = tapped ? tapR_ : nullptr;
    if (tapL == nullptr && t.main == 0 && (t.clearing || ! t.toMain || paused_) && ! (launch && launchAt < end) &&
        ! (stopWait && stopAt < end))
    {
        t.clock = c + step * frames;
        t.oldClock = co;
        t.clockFrame = end;
        t.level = gain;
        t.jumpLeft = 0;
        t.freshMain = false;
        t.rebase = true;
        t.pitch.settle(ratio, frames);
        t.filter.settle(t.controls.filter);
        t.stemMix.settle();
        if (t.clearing)
            t.state = TakeState::Empty;
        return;
    }
    // Settled for the whole period: no event due, no jump and every gain where it goes. It plays as the frame loop
    // below would play it, without the work of the changes. With no pitch and the filter centred, it is read straight.
    const float mainTo = t.clearing || ! t.toMain || paused_ ? 0.0f : 1.0f;
    if (! (launch && launchAt < end) && ! (stopWait && stopAt - kRampFrames < end) && t.jumpLeft == 0 &&
        t.level == gain && t.stemMix.settled() && stemsFrom == frames && t.main == mainTo && t.fadeMain == 0)
    {
        const bool plain = now.plain(t.pitch, ratio), centred = t.filter.centred(t.controls.filter);
        if (t.rebase)
        {
            now.rebase(t.pitch, p);
            t.rebase = false;
        }
        // One loop for each kind of voice, so none tests per frame what it is
        const auto span = [&](auto&& voice)
        {
            for (int i = 0; i < frames; ++i)
            {
                float l, r;
                voice(p, l, r);
                l *= t.level;
                r *= t.level;
                if (mainL != nullptr)
                    mainL[i] += l * t.main;
                if (mainR != nullptr)
                    mainR[i] += r * t.main;
                if (tapL != nullptr)
                {
                    tapL[i] += l;
                    tapR[i] += r;
                }
                c += step;
                now.step(t.pitch, p);
            }
        };
        const auto filtered = [&](auto&& voice)
        {
            if (centred)
                span(voice);
            else
                span(
                    [&](double at, float& l, float& r)
                    {
                        voice(at, l, r);
                        t.filter.next(t.controls.filter, rate, l, r);
                    });
        };
        if (plain)
            filtered([&](double at, float& l, float& r) { now.readPlain(t.pitch, at, l, r); });
        else
            filtered([&](double at, float& l, float& r) { now.read(t.pitch, at, ratio, l, r); });
        t.clock = c;
        t.clockFrame = end;
        if (t.clearing && t.main == 0)
            t.state = TakeState::Empty;
        return;
    }
    for (int i = 0; i < frames; ++i)
    {
        const std::int64_t f = base + i;
        if (i == stemsFrom)
            aimStems(*stemsOf);
        bool launched = false;
        const auto fromTop = [&](double bar) // it starts again from its top on the bar
        {
            if (t.main > 0 || tapped) // heard or recorded from: a short crossfade into the top
            {
                t.freshMain = t.main == 0;
                t.clock = c;
                t.oldClock = co;
                beginJump(t);
                if (t.freshMain && throughEffects_) // one sound goes into them for MAIN and INPUT: MAIN's sharp start
                    t.jumpLeft = t.jumpFrames = kLaunchFadeFrames;
                old = oldReaderOf(t);
                co = t.oldClock;
                q = wrapAround(co, t.oldLoop);
            }
            else // from silence: the grains start at its top, and its stems are there
            {
                t.rebase = true;
                t.stemMix.settle();
            }
            const double scale = t.tempoScale;
            chooseTempo(t);
            if (t.tempoScale != scale) // counted anew: at its new tempo at once
                t.rate = targetRate(t);
            c = (static_cast<double>(f) - (bar + settings_.offsetFrames)) * t.rate;
            t.shiftBeats = 0;
            if (current(t, slot))
                replaced_[index(slot)] = {};
            t.pull = 0; // and no correction from before: the rest of the period at its rate
            step = t.rate;
            now.rate = step;
            if (! t.ownSpeed)
                now.own = step;
            t.groove.launch(t.controls.groove);
            now.groove = t.groove.now();
            t.sliced.waits = false; // a groove plays from the launch's top
            p = wrapAround(c, t.loop);
            launched = true;
        };
        if (launch && f >= launchAt)
        {
            fromTop(launchBar);
            launch = false;
            scheduler_.cancelLaunch(slot);
            ++launches_[index(slot)];
            t.toMain = true;
            push(TakeEvent::Kind::OnAir, slot, 1);
        }
        if (stopWait && f >= stopAt)
        {
            t.toMain = stopWait = false;
            scheduler_.cancelStop(slot);
            push(TakeEvent::Kind::OnAir, slot, 0);
        }
        // Its place in the round, read through the pitch's grains. A jump fades out the old place as it sounded
        if (t.rebase)
        {
            now.rebase(t.pitch, p);
            t.rebase = false;
        }
        float l, r;
        now.read(t.pitch, p, ratio, l, r);
        t.filter.next(t.controls.filter, rate, l, r);
        float ml = l, mr = r; // what MAIN hears
        if (t.jumpLeft > 0)
        {
            float lo, ro;
            old.read(t.oldPitch, q, ratio, lo, ro);
            t.oldFilter.next(t.controls.filter, rate, lo, ro);
            const float w = static_cast<float>(t.jumpLeft) / static_cast<float>(t.jumpFrames),
                        mw = t.freshMain ? 0.0f : w;
            ml = l * (1 - mw) + lo * mw;
            mr = r * (1 - mw) + ro * mw;
            l = l * (1 - w) + lo * w;
            r = r * (1 - w) + ro * w;
            if (--t.jumpLeft == 0)
                t.freshMain = false;
        }
        t.stemMix.next();
        easeToward(t.level, gain, 0.002f);
        l *= t.level;
        r *= t.level;
        ml *= t.level;
        mr *= t.level;
        // MAIN while it plays and the transport is not paused. Leaving on a bar: faded out by the bar, so its hit
        // stays out
        const bool leaving = stopWait && f >= stopAt - kRampFrames;
        const float main = t.clearing || ! t.toMain || paused_ || leaving ? 0.0f : 1.0f;
        if (launched && t.main == 0) // onto a silent MAIN from its top: on the bar, in a short fade
        {
            t.main = main;
            t.fadeMain = kLaunchFadeFrames;
        }
        t.main = toward(t.main, main);
        const float fade =
            t.fadeMain > 0 ? static_cast<float>(kLaunchFadeFrames - --t.fadeMain) / kLaunchFadeFrames : 1.0f;
        const float mg = t.main * fade;
        if (mainL != nullptr)
            mainL[i] += ml * mg;
        if (mainR != nullptr)
            mainR[i] += mr * mg;
        if (tapL != nullptr)
        {
            tapL[i] += l;
            tapR[i] += r;
        }
        c += step;
        now.step(t.pitch, p);
        if (t.jumpLeft > 0) // the old place matters only while a jump fades it out
        {
            co += t.oldRate;
            old.step(t.oldPitch, q);
        }
    }
    t.clock = c;
    t.oldClock = co;
    t.clockFrame = base + frames;
    if (t.clearing && t.main == 0)
        t.state = TakeState::Empty;
}

void TakeBank::advance(Take& t, int slot, const CaptureRing& ring, std::uint64_t end) noexcept
{
    if (t.state == TakeState::Armed && grid_.valid)
    {
        if (const auto b = cutAt(t))
        {
            // The deck's own packet for that beat came, or it is overdue: a lost packet does not hold the take.
            const bool heard = grid_.anchor.frame >= b->frame - grid_.framesPerBeat * 0.25;
            const bool overdue = static_cast<double>(end) > b->frame + grid_.framesPerBeat * 0.5;
            if (heard || overdue)
                startTake(t, slot, *b, source(t, ring));
        }
    }
    if (t.state == TakeState::Recording)
        copy(t, slot, source(t, ring));
}

FxClock TakeBank::fxClock(std::int64_t frame) const noexcept
{
    FxClock c;
    c.perFrame = 2.0 / settings_.rate; // 120 BPM before the first beat
    if (beats_.framesPerBeat > 0)
    {
        c.perFrame = 1.0 / beats_.framesPerBeat;
        c.beat = beats_.anchor.barBeat - 1 + (static_cast<double>(frame) - beats_.anchor.frame) * c.perFrame;
    }
    return c;
}

bool TakeBank::leaves(int slot) const noexcept
{
    return std::any_of(tails_.begin(), tails_.end(), [slot](const Tail& t) { return t.slot == slot; });
}

TakeBank::Tail* TakeBank::ringOut(int slot, Tail::Feed feed) noexcept
{
    const auto free = std::find_if(tails_.begin(), tails_.end(), [](const Tail& t) { return t.slot < 0; });
    if (free == tails_.end())
        return nullptr;
    auto& e = effects_[index(slot)];
    e.chain.handOver(free->effects.chain);
    free->effects.toMain = e.toMain;
    free->slot = slot;
    free->feed = feed;
    free->fade = 0;
    return &*free;
}

// The takes are rendered dry on their own, with their fades, and go through the effects once. What comes out is then
// heard where the take is, on MAIN and by INPUT. Once it is heard nowhere, the effects ring out where it last was.
void TakeBank::renderThrough(int slot, std::uint64_t first, int frames, float* mainL, float* mainR) noexcept
{
    using Feed = Tail::Feed;
    auto& t = takes_[index(slot)];
    auto& old = next_[index(slot)];
    auto& e = effects_[index(slot)];
    const bool playing = t.state == TakeState::Playing, fading = old.state == TakeState::Playing;
    if (e.chain.idle() && ! playing && ! fading && ! leaves(slot))
        return;
    const auto count = static_cast<std::size_t>(frames);
    auto& [toMainL, toMainR, tapL, tapR, tailL, tailR] = dry_;
    for (auto& d : dry_)
        std::fill_n(d.begin(), count, 0.0f);
    const FxClock clock = fxClock(static_cast<std::int64_t>(first) + settings_.roundTripFrames);
    const bool tapped = slot == tapSlot_ && playing;
    float *const outL = tapL_, *const outR = tapR_;
    const auto watch = [&](const auto& l, const auto& r)
    {
        if (slot != watchSlot_)
            return;
        for (std::size_t i = 0; i < count; ++i)
        {
            watchL_[i] += l[i];
            watchR_[i] += r[i];
        }
    };
    // tailL and tailR through a tail, to where it is heard and to what INPUT records
    const auto ring = [&](Tail& tail)
    {
        tail.effects.chain.process(tailL.data(), tailR.data(), frames, clock, settings_.rate);
        watch(tailL, tailR);
        for (std::size_t i = 0; i < count; ++i)
        {
            const float l = tailL[i], r = tailR[i];
            mainL[i] += tail.effects.toMain * l;
            mainR[i] += tail.effects.toMain * r;
            if (tapped)
            {
                outL[i] += l;
                outR[i] += r;
            }
        }
        if (tail.feed == Feed::None && ! tail.effects.chain.rings())
            tail.slot = -1;
    };

    // The take before, through the effects it had
    const auto replaced = std::find_if(tails_.begin(), tails_.end(), [slot](const Tail& tail)
                                       { return tail.slot == slot && tail.feed == Feed::Old; });
    const bool apart = replaced != tails_.end();
    if (apart)
    {
        if (fading)
            render(old, slot, first, frames, tailL.data(), tailR.data());
        else
            replaced->feed = Feed::None;
        ring(*replaced);
    }

    const bool both = fading && ! apart;
    const float mainWas = std::max(t.main, both ? old.main : 0.0f);
    if (tapped)
    {
        tapL_ = tapL.data();
        tapR_ = tapR.data();
    }
    if (playing)
        render(t, slot, first, frames, toMainL.data(), toMainR.data());
    if (both)
        render(old, slot, first, frames, toMainL.data(), toMainR.data());
    tapL_ = outL;
    tapR_ = outR;
    // Heard there from this period on: one that fades out, for a stop on the bar, is not any more
    const float mainIs = std::max(t.main, both ? old.main : 0.0f);
    const bool onMain = mainIs > 0 && mainIs >= mainWas;
    const bool goesOn = onMain || tapped;                        // sound still goes in
    if (goesOn && ! e.chain.rings() && ! onMain && mainWas == 0) // nothing of it is left on MAIN
        e.toMain = 0;
    if (goesOn && e.chain.idle()) // nothing rings: at once where it is heard
        e.toMain = onMain ? 1.0f : 0.0f;

    // Where MAIN's part begins, so its effects do not start before a launch on the bar
    int begin = 0;
    if (onMain && mainWas == 0)
        while (begin < frames && toMainL[static_cast<std::size_t>(begin)] == 0 &&
               toMainR[static_cast<std::size_t>(begin)] == 0)
            ++begin;

    // What rings where the take no longer is goes on there by itself
    if (e.chain.rings())
    {
        if (tapped && ! onMain && e.toMain > 0)
        {
            if (ringOut(slot, Feed::Left) != nullptr)
                e.toMain = 0;
        }
        else if (tapped && onMain && mainWas == 0 && e.toMain == 0 && begin < frames) // MAIN hears nothing of it
            if (auto* const tail = ringOut(slot, Feed::Tap); tail != nullptr)
            {
                tail->fade = begin + kLaunchFadeFrames;
                e.toMain = 1;
            }
    }

    auto &inL = tapped ? tapL : toMainL, &inR = tapped ? tapR : toMainR;
    const bool offMain = ! onMain && mainWas > 0;
    // What feeds a tail goes over from the pad's effects to it, or back: together they get the take once
    const auto give = [&](std::size_t i, float l, float r)
    {
        tailL[i] = l;
        tailR[i] = r;
        inL[i] -= l;
        inR[i] -= r;
    };
    for (auto& tail : tails_)
    {
        if (tail.slot != slot || tail.feed == Feed::Old)
            continue;
        if ((tail.feed == Feed::Left && ! offMain) || (tail.feed == Feed::Tap && tail.fade == 0))
            tail.feed = Feed::None;
        std::fill_n(tailL.begin(), count, 0.0f);
        std::fill_n(tailR.begin(), count, 0.0f);
        if (tail.feed == Feed::Left)
        {
            for (std::size_t i = 0; i < count; ++i)
                give(i, toMainL[i], toMainR[i]);
        }
        else if (tail.feed == Feed::Tap)
            for (std::size_t i = 0; i < count && tail.fade > 0; ++i, --tail.fade)
            {
                const float share = std::min(static_cast<float>(tail.fade) / kLaunchFadeFrames, 1.0f);
                give(i, share * inL[i], share * inR[i]);
            }
        ring(tail);
    }

    e.chain.process(inL.data(), inR.data(), frames, clock, settings_.rate);
    watch(inL, inR);
    if (tapped)
        for (std::size_t i = 0; i < count; ++i)
        {
            outL[i] += inL[i];
            outR[i] += inR[i];
        }
    float& gain = e.toMain;
    const float to = onMain ? 1.0f : goesOn ? 0.0f : gain;
    for (int i = begin; i < frames; ++i)
    {
        gain = to > gain ? std::min(to, gain + 1.0f / kLaunchFadeFrames) : std::max(to, gain - 1.0f / kRampFrames);
        mainL[i] += gain * inL[static_cast<std::size_t>(i)];
        mainR[i] += gain * inR[static_cast<std::size_t>(i)];
    }
}

void TakeBank::process(const CaptureRing& ring, std::uint64_t first, int frames, float* mainL, float* mainR,
                       int tapSlot, float* tapL, float* tapR) noexcept
{
    tapSlot_ = tapL != nullptr && tapR != nullptr ? tapSlot : -1;
    tapL_ = tapL;
    tapR_ = tapR;
    const std::uint64_t end = first + static_cast<std::uint64_t>(std::max(frames, 0));
    now_ = end;
    // The period's copying, shared by every job that may copy in it: each one moves on every period, so none waits
    // behind another until the ring lets its oldest frames go
    int jobs = 0;
    for (std::size_t i = 0; i < takes_.size(); ++i)
    {
        const auto& job = takes_[i].state == TakeState::Playing ? next_[i] : takes_[i];
        jobs += job.state == TakeState::Armed || job.state == TakeState::Recording ? 1 : 0;
    }
    copyShare_ = copyLeft_ / std::max(jobs, 1);
    for (std::size_t i = 0; i < takes_.size(); ++i)
    {
        auto& t = takes_[i];
        auto& fresh = next_[i];
        const int slot = static_cast<int>(i);
        // A snapshot's switch due in this period, as the period plays it: at its start, so the launches on the bar
        // find the pad as it will be
        const auto played = static_cast<std::int64_t>(first) + settings_.roundTripFrames;
        if (scheduler_.switching(slot) &&
            scheduler_.switchAt(slot, static_cast<std::uint64_t>(played)) < played + frames)
            applySwitch(slot);
        if (t.state == TakeState::Playing) // a whole take is not cut again
            advance(fresh, slot, ring, end);
        else
            advance(t, slot, ring, end);
        // The new take is whole: it takes the old one's place, on MAIN as it was, while the old one fades out. Its
        // launch or stop waits on in the scheduler, the slot's
        if (fresh.state == TakeState::Playing && ! fresh.clearing && fresh.length > 0 && t.state == TakeState::Playing)
        {
            std::swap(t, fresh);
            replacedBy(slot, fresh, t);
            t.toMain = fresh.toMain;
            if (t.spare) // PLAY brings back what STOP stopped, not what took its place unasked
                resume_ &= ~(1u << i);
            fresh.clearing = true;
            effects_[i].replaced = true;
        }
        auto& chain = effects_[i].chain;
        if (t.state == TakeState::Playing)
        {
            if (std::exchange(effects_[i].replaced, false) && chain.cuts(t.controls.fx))
                (void)ringOut(slot, Tail::Feed::Old);
            chain.set(t.controls.fx);
        }
        if (chain.attached() && ! (chain.idle() && t.controls.fx == FxSlots{} && ! leaves(slot)) &&
            frames <= kPeriodMax)
        {
            throughEffects_ = true;
            renderThrough(slot, first, frames, mainL, mainR);
            throughEffects_ = false;
            continue;
        }
        chain.passBy();
        if (t.state == TakeState::Playing)
            render(t, slot, first, frames, mainL, mainR);
        if (fresh.state == TakeState::Playing)
            render(fresh, slot, first, frames, mainL, mainR);
    }
    updateTransport();
    followMain();
}

TakeInfo TakeBank::info(int slot) const noexcept
{
    const auto& t = takes_[index(slot)];
    TakeInfo i;
    i.state = t.state;
    i.switching = scheduler_.switching(slot);
    if (i.switching)
        i.switchBeats =
            static_cast<float>(scheduler_.beatsToSwitch(slot, static_cast<double>(now_) + settings_.roundTripFrames));
    if (t.state != TakeState::Empty)
    {
        i.buffer = t.buffer;
        i.stems = t.stems;
        for (int s = 0; s < kStems; ++s)
            i.stemGains[static_cast<std::size_t>(s)] = t.stemMix.heard(s);
    }
    if (const auto& n = next_[index(slot)]; n.state != TakeState::Empty)
        i.nextBuffer = n.buffer;
    i.id = t.state == TakeState::Empty ? 0 : t.id;
    i.beats = t.beats;
    i.cutBeats = t.state == TakeState::Playing ? t.cutBeats : 0;
    i.frames = t.length;
    i.bpm = t.framesPerBeat > 0 ? static_cast<float>(settings_.rate * 60.0 / t.framesPerBeat) : 0.0f;
    i.clearing = t.state == TakeState::Playing && t.clearing;
    i.cutFramesPerBeat = t.state == TakeState::Playing ? t.cutFramesPerBeat : 0.0;
    switch (t.state)
    {
    case TakeState::Empty:
        break;
    case TakeState::Armed:
        i.waiting = ! grid_.valid;
        if (const auto b = cutAt(t))
            i.waitBeats =
                static_cast<float>(std::max(0.0, (b->frame - static_cast<double>(now_)) / grid_.framesPerBeat));
        break;
    case TakeState::Recording:
        i.progress = t.length > 0 ? std::min(1.0f, static_cast<float>(t.copied) / static_cast<float>(t.length)) : 0;
        i.cutAgoMs = static_cast<float>((static_cast<double>(now_) - static_cast<double>(t.startFrame)) * 1000.0 /
                                        settings_.rate);
        break;
    case TakeState::Playing:
        i.onMain = t.toMain;
        i.startWait = scheduler_.launching(slot);
        i.launches = launches_[index(slot)];
        i.stopWait = scheduler_.stopping(slot);
        if (const auto& n = next_[index(slot)]; n.state == TakeState::Armed || n.state == TakeState::Recording)
        {
            i.next = n.state;
            i.nextBeats = n.beats;
            i.nextWaiting = n.state == TakeState::Armed && ! grid_.valid;
            if (n.state == TakeState::Armed)
            {
                if (const auto b = cutAt(n))
                    i.nextWaitBeats =
                        static_cast<float>(std::max(0.0, (b->frame - static_cast<double>(now_)) / grid_.framesPerBeat));
            }
            else if (n.length > 0)
                i.nextProgress = std::min(1.0f, static_cast<float>(n.copied) / static_cast<float>(n.length));
        }
        i.cutAgoMs = static_cast<float>((static_cast<double>(now_) - static_cast<double>(t.startFrame)) * 1000.0 /
                                        settings_.rate);
        if (scheduler_.launching(slot))
            i.launchBeats = static_cast<float>(
                std::max(0.0, scheduler_.beatsToLaunch(slot, static_cast<double>(now_) + settings_.roundTripFrames)));
        if (t.loop > 0)
            i.progress = static_cast<float>(
                wrapAround(clockAt(t, static_cast<double>(now_) + settings_.roundTripFrames), t.loop) / t.loop);
        i.roundBeats = t.framesPerBeat > 0 ? static_cast<float>(t.loop / t.framesPerBeat) : 0;
        i.roundStart =
            t.beats > 0 && t.framesPerBeat > 0 ? static_cast<float>(t.startAt / (t.beats * t.framesPerBeat)) : 0;
        i.rate = static_cast<float>(t.rate);
        i.warp = t.controls.warp;
        i.stepQuarters = t.controls.stepSize();
        i.groove = t.groove.now();
        i.tempoScale = static_cast<float>(t.tempoScale);
        if (t.beats > 0 && t.framesPerBeat > 0)
            i.positionShare = static_cast<float>(t.position / (t.beats * t.framesPerBeat));
        break;
    }
    return i;
}
} // namespace engine
