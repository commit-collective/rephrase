#include "engine/Takes.h"

#include <algorithm>
#include <cmath>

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
} // namespace

// Where an armed take looks for its boundary: from the pad hit, less the grace. Never before the deck's last beat,
// so a deck that starts again after the pad was hit starts the take from then on, not on beats it never played.
double TakeBank::searchFrom(const Take& t) const noexcept
{
    return std::max(static_cast<double>(t.armedAt) - settings_.graceFrames,
                    grid_.anchor.frame - grid_.framesPerBeat * 0.25);
}

void TakeBank::push(TakeEvent::Kind kind, int slot, double value) noexcept
{
    if (eventHead_ - eventTail_ == events_.size())
        return; // the UI fell behind: the oldest are kept
    events_[eventHead_++ % events_.size()] = {kind, slot, value};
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
    bool on = false, starting = false, waiting = false;
    for (const auto& t : takes_)
        if (t.state == TakeState::Playing && ! t.clearing)
        {
            on = on || t.toMain;
            starting = starting || t.launch;
            waiting = waiting || t.stopWait;
        }
    if (! on && ! starting) // nothing left to pause, after a delete
        paused_ = false;
    if (! waiting)
        stopping_ = false;
    setTransport(paused_ ? Transport::Paused : on ? Transport::Playing : starting ? Transport::Starting : Transport::Stopped);
}

void TakeBank::play() noexcept
{
    if (paused_) // heard again at once, where they are now
        paused_ = false;
    else if (stopping_) // STOP undone before its bar
    {
        for (auto& t : takes_)
            t.stopWait = false;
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
                launch(takes_[i], here);
    }
    updateTransport();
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
    const bool now = paused_ || stopping_; // a second STOP, or paused: at once
    for (std::size_t i = 0; i < takes_.size(); ++i)
    {
        auto& t = takes_[i];
        if (t.state != TakeState::Playing)
            continue;
        t.launch = false;
        if (! t.toMain)
            continue;
        if (now)
        {
            t.toMain = t.stopWait = false;
            push(TakeEvent::Kind::OnAir, static_cast<int>(i), 0);
        }
        else
        {
            if (! t.stopWait)
            {
                t.stopWait = true;
                t.stopFrom = here;
                t.stopPacket = master_.packetNs;
            }
            stopping_ = true;
        }
    }
    paused_ = false;
    updateTransport();
}

double TakeBank::nextBar(double frame, std::int64_t packetNs) const noexcept
{
    if (! master_.valid)
        return frame;
    Grid m = master_;
    m.loopBeats = m.loopFirst = 0; // the bars, whatever the master loops
    // An anchor already there when asked is a beat gone by: the same packet sent again, its frame estimated a little
    // later, is not a bar to come.
    // A repeat can come in a later receive, with a later time: anything within a quarter beat of it is the same.
    const bool gone = packetNs != 0 && m.framesPerBeat > 0 &&
                      std::fabs(static_cast<double>(m.packetNs - packetNs)) * 1e-9 * settings_.rate <
                          m.framesPerBeat * 0.25;
    const auto b = nextStart(m, gone ? std::max(frame, m.anchor.frame + m.framesPerBeat * 0.5) : frame, 4);
    return b ? b->frame : frame;
}

void TakeBank::launch(Take& t, double from) noexcept
{
    t.launch = true;
    t.launchFrom = from;
    t.launchPacket = master_.packetNs;
}

float TakeBank::startBeats() const noexcept
{
    if (master_.framesPerBeat <= 0)
        return -1;
    const double at = static_cast<double>(now_) + settings_.roundTripFrames;
    double first = -1;
    for (const auto& t : takes_)
        if (t.state == TakeState::Playing && t.launch && ! t.clearing)
        {
            const double beats = std::max(0.0, (nextBar(t.launchFrom, t.launchPacket) - at) / master_.framesPerBeat);
            first = first < 0 ? beats : std::min(first, beats);
        }
    return static_cast<float>(first);
}

void TakeBank::setGrid(const Grid& g) noexcept
{
    if (g.valid && ! grid_.valid)
        playingSince_ = g.anchor.frame;
    if (g.deck != grid_.deck) // another deck: what LINE IN held before is not its
        playingSince_ = std::max(playingSince_, static_cast<double>(now_));
    inputGrid_ = g;
    grid_ = g;
    if (! settings_.learnLength) // set by hand: the deck's loop sets nothing
        grid_.loopBeats = grid_.loopFirst = 0;
}

void TakeBank::setSettings(const TakeSettings& s) noexcept
{
    settings_ = s;
    const Grid g = inputGrid_;
    setGrid(g);
}

void TakeBank::setMasterGrid(const Grid& g) noexcept
{
    // A new bar: the packet of another downbeat, more than a quarter of a beat from the last one. The same packet
    // sent again is not one: its arrival time says so, where the frame clock's latest estimate could have moved.
    const bool timed = g.packetNs != 0 && master_.packetNs != 0 && g.framesPerBeat > 0;
    const double apartBeats = timed ? std::fabs(static_cast<double>(g.packetNs - master_.packetNs)) * 1e-9 *
                                          settings_.rate / g.framesPerBeat
                                    : std::fabs(g.anchor.frame - master_.anchor.frame) /
                                          (g.framesPerBeat > 0 ? g.framesPerBeat : 1.0);
    const bool newBar = g.valid && g.anchor.barBeat == 1 && (! master_.valid || apartBeats > 0.25);
    // A move needs two bars in a row that agree: the beats stopping, or a bar missed, starts over.
    const bool missed = newBar && lastBar_ >= 0 && g.anchor.frame - lastBar_ > g.framesPerBeat * 4.5;
    if (! g.valid || missed)
        for (auto& t : takes_)
            t.moveSeen = false;
    if (! g.valid)
        lastBar_ = -1;
    master_ = g;
    if (! newBar)
        return;
    lastBar_ = g.anchor.frame;
    const double cut = g.anchor.frame + settings_.offsetFrames;
    for (std::size_t i = 0; i < takes_.size(); ++i)
    {
        auto& t = takes_[i];
        if (t.state != TakeState::Playing || t.clearing || t.launch || t.length == 0)
            continue;
        // Launched on a bar: a bar of the master falls on a bar of the take, the one nearest to where it plays. A take
        // cued off the bar keeps its top that many of its beats after one. In its own frames, so a new tempo keeps it.
        const double at = clockAt(t, cut);
        const double every = std::min(t.beats, 4) * t.framesPerBeat;
        const double from = -t.shiftBeats * t.framesPerBeat;
        const double target = from + std::round((at - from) / every) * every;
        const double delta = target - at;              // its frames, ahead when positive
        const double deltaOut = delta / t.rate;        // the output's
        if (std::fabs(deltaOut) <= kDriftFrames)
        {
            t.moveSeen = false;
            t.pull = delta; // a small offset, a tempo change's lag: eased back
            continue;
        }
        const double everyOut = every / t.rate;
        double apart = wrapped(deltaOut - t.move, everyOut); // around the bar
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

bool TakeBank::arm(int slot, float* buffer, std::uint32_t capacityFrames, std::uint64_t now) noexcept
{
    auto& old = takes_[index(slot)];
    auto& fresh = next_[index(slot)];
    if (buffer == nullptr || capacityFrames == 0)
        return false;
    Take* t = nullptr;
    if (old.state == TakeState::Empty)
        t = &old;
    else if (old.state == TakeState::Playing && ! old.clearing && fresh.state == TakeState::Empty &&
             buffer != old.buffer) // a new take of it, never over the one playing
        t = &fresh;
    else
        return false;
    *t = {};
    t->state = TakeState::Armed;
    t->buffer = buffer;
    t->capacity = capacityFrames;
    t->armedAt = now;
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
    if (t.launch) // undone
        t.launch = false;
    else if (t.stopWait)
        t.stopWait = false;
    else if (t.toMain) // off MAIN on the next bar
    {
        t.stopWait = true;
        t.stopFrom = here;
        t.stopPacket = master_.packetNs;
    }
    else // from its top on the next bar
        launch(t, here);
    updateTransport();
}

void TakeBank::togglePhones(int slot) noexcept
{
    auto& t = takes_[index(slot)];
    if (t.state == TakeState::Playing && ! t.clearing)
        t.inPhones = ! t.inPhones;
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

void TakeBank::begin(Take& t, int slot, const Beat& start, std::int64_t startFrame, int beats) noexcept
{
    t.state = TakeState::Recording;
    t.start = start;
    t.beats = t.cutBeats = beats;
    t.framesPerBeat = t.cutFramesPerBeat = grid_.framesPerBeat;
    t.tempoScale = 1;
    t.length = static_cast<std::uint32_t>(std::llround(beats * grid_.framesPerBeat));
    t.copied = 0;
    t.controls = {};
    t.loop = t.oldLoop = beats * grid_.framesPerBeat;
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
          beats);
}

TakeBank::RetroRange TakeBank::retroRange(std::uint32_t capacityFrames, const CaptureRing& ring) const noexcept
{
    RetroRange r;
    // The last boundary whose cut is already in the ring.
    const double now = static_cast<double>(ring.written()) - settings_.offsetFrames;
    const auto end = lastStart(grid_, now, settings_.gridBeats);
    if (! end)
    {
        r.why = 0;
        return r;
    }
    Take sized {};
    sized.capacity = capacityFrames;
    r.beats = fittingBeats(sized);
    const auto k = std::llround((end->frame - grid_.anchor.frame) / grid_.framesPerBeat);
    r.start = grid_.beatAt(k - r.beats);
    r.startFrame = std::llround(r.start.frame) + settings_.offsetFrames;
    r.endFrame = std::llround(end->frame) + settings_.offsetFrames;
    if (r.beats == 0 || r.startFrame < static_cast<std::int64_t>(ring.oldest()))
        r.why = 1;
    else if (r.start.frame < playingSince_ - grid_.framesPerBeat * 0.25)
        r.why = 2;
    return r;
}

bool TakeBank::retro(int slot, float* buffer, std::uint32_t capacityFrames, const CaptureRing& ring) noexcept
{
    auto& t = takes_[index(slot)];
    if (t.state != TakeState::Empty || buffer == nullptr || capacityFrames == 0)
        return false;
    const auto r = retroRange(capacityFrames, ring);
    if (r.why >= 0)
    {
        push(TakeEvent::Kind::Refused, slot, r.why);
        return false;
    }
    t = {};
    t.buffer = buffer;
    t.capacity = capacityFrames;
    begin(t, slot, r.start, r.startFrame, r.beats);
    copy(t, slot, ring);
    return true;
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
        std::min<std::uint64_t>(end - from, static_cast<std::uint64_t>(std::max(copyLeft_, 0))));
    if (n == 0) // the period's budget is spent: the rest next period
        return;
    copyLeft_ -= static_cast<int>(n);
    ring.read(from, n, t.buffer + 2 * static_cast<std::size_t>(t.copied));
    t.copied += static_cast<std::uint32_t>(n);
    if (t.copied < total)
        return;
    // Whole: what followed the end fades into the start, so the round joins up as the deck played it.
    for (int i = 0; i < kSeamFrames; ++i)
    {
        const float w = static_cast<float>(i) / kSeamFrames;
        for (std::size_t c = 0; c < 2; ++c)
        {
            float& s = t.buffer[2 * static_cast<std::size_t>(i) + c];
            s = s * w + t.buffer[2 * (static_cast<std::size_t>(t.length) + static_cast<std::size_t>(i)) + c] * (1 - w);
        }
    }
    t.state = TakeState::Playing;
    // It plays on from its top at its own pace so far: the master's tempo takes over from here
    t.clockFrame = static_cast<std::int64_t>(now_) + settings_.roundTripFrames;
    t.clock = t.oldClock = static_cast<double>(t.clockFrame - t.startFrame);
    t.pull = 0;
    t.phones = t.main = 0;
    t.toMain = t.clearing = t.stopWait = false;
    t.inPhones = true;
    t.jumpLeft = 0;
    t.moveSeen = false;
    // It plays on from its end at once, in the headphones: a loop from where it ended, in the deck's phase.
    // The master's bars keep it where its top fell among them, in whole beats.
    t.launch = false;
    t.launched = true;
    t.shiftBeats = 0;
    chooseTempo(t);
    t.rate = t.oldRate = targetRate(t); // at the master's tempo from here
    if (master_.valid && master_.framesPerBeat > 0)
    {
        const double bar = master_.anchor.frame - (master_.anchor.barBeat - 1) * master_.framesPerBeat;
        t.shiftBeats = static_cast<int>(mod(
            std::llround((static_cast<double>(t.startFrame - settings_.offsetFrames) - bar) / master_.framesPerBeat), 4));
    }
    push(TakeEvent::Kind::Finished, slot, t.beats);
}

void TakeBank::beginJump(Take& t) noexcept
{
    if (t.jumpLeft == 0)
    {
        t.oldClock = t.clock;
        t.oldLoop = t.loop;
        t.oldStartAt = t.startAt;
        t.oldPosition = t.position;
        t.oldRate = t.rate;
        t.oldPitch = t.pitch;
        t.oldFilter = t.filter;
    }
    t.jumpLeft = kJumpFrames;
    t.rebase = true;
}

void TakeBank::setControls(int slot, const TakeControls& given, int countBeats) noexcept
{
    auto& t = takes_[index(slot)];
    if (t.state == TakeState::Empty)
        return;
    t.given = given;
    t.givenBeats = countBeats > 0 ? countBeats : t.beats;
    fitControls(t, rescaleControls(given, t.givenBeats, t.beats));
}

void TakeBank::fitControls(Take& t, const TakeControls& c) noexcept
{
    t.controls = c;
    t.controls.level10 = std::clamp(c.level10, TakeControls::kLevelOff, kLevelMax10);
    t.controls.cents = std::clamp(c.cents, -kCentsMax, kCentsMax);
    t.controls.filter = std::clamp(c.filter, -kFilterSteps, kFilterSteps);
    t.controls.start16 = std::clamp(c.start16, 0, std::max(t.beats * 16 - 1, 0));
    t.controls.position = std::clamp(c.position, -kPositionMax, kPositionMax);
    t.controls.lengthQuarters = std::clamp(c.lengthQuarters, 0, t.beats * 4);
}

void TakeBank::chooseTempo(Take& t) const noexcept
{
    double scale = t.tempoScale;
    if (! settings_.halfDouble)
        scale = 1;
    else if (master_.valid && master_.framesPerBeat > 0 && t.cutFramesPerBeat > 0)
    {
        // The master's tempo over the take's own, and how far each choice is from it, as a ratio
        const double own = t.cutFramesPerBeat / master_.framesPerBeat;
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
    if (! master_.valid || master_.framesPerBeat <= 0 || t.framesPerBeat <= 0)
        return t.rate;
    return std::clamp(t.framesPerBeat / master_.framesPerBeat, 0.5, 2.0);
}

void TakeBank::render(Take& t, int slot, std::uint64_t first, int frames, float* mainL, float* mainR, float* phonesL,
                      float* phonesR) noexcept
{
    const auto base = static_cast<std::int64_t>(first) + settings_.roundTripFrames;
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
    // START and LENGTH: a change moves where the take reads with a crossfade, its phase on the bars kept
    {
        const double loop = t.controls.lengthQuarters <= 0
                                ? t.beats * t.framesPerBeat
                                : std::min(std::max(t.controls.lengthQuarters * t.framesPerBeat / 4, 1.0),
                                           t.beats * t.framesPerBeat);
        const std::uint32_t startAt =
            static_cast<std::uint32_t>(std::llround(t.controls.start16 * t.framesPerBeat / 16)) % std::max(t.length, 1u);
        const double position = t.controls.position; // POSITION: the audio moves, the loop stays
        if ((loop != t.loop || startAt != t.startAt || position != t.position) && t.jumpLeft == 0)
        {
            beginJump(t);
            t.loop = loop;
            t.startAt = startAt;
            t.position = position;
        }
    }
    const std::uint32_t whole = t.length;
    const TakeAudio audio {t.buffer, whole};
    const TakeLoop round {audio, t.startAt, static_cast<float>(t.loop)};
    TakeLoop oldRound {audio, t.oldStartAt, static_cast<float>(t.oldLoop)};
    const float ratio = pitchRatio(static_cast<float>(t.controls.cents) / 100), gain = levelGain(t.controls.level10);
    double step = t.rate + extra;
    // Where the audio is read in the round: its place, less POSITION, around the round
    const double moved = wrapped(t.position, t.loop);
    double oldMoved = wrapped(t.oldPosition, t.oldLoop);
    const auto inRound = [](double x, double loop) { return x < 0 ? x + loop : x; };
    auto speed = static_cast<float>(step);
    auto oldSpeed = static_cast<float>(t.oldRate);
    double c = t.clock, co = t.oldClock;
    double p = wrapped(c, t.loop), q = wrapped(co, t.oldLoop);
    const auto rate = static_cast<float>(settings_.rate);
    // The bar a launch or a stop waits for. One already gone by is a new master's: the next of its bars from now
    const auto due = [&](double& from, std::int64_t& packet) {
        double at = nextBar(from, packet);
        if (master_.valid && at < static_cast<double>(base))
        {
            from = static_cast<double>(base);
            packet = 0;
            at = nextBar(from, packet);
        }
        return std::llround(at);
    };
    const std::int64_t launchAt = t.launch ? due(t.launchFrom, t.launchPacket) : 0;
    const std::int64_t stopAt = t.stopWait ? due(t.stopFrom, t.stopPacket) : 0;
    for (int i = 0; i < frames; ++i)
    {
        const std::int64_t f = base + i;
        bool launched = false;
        if (t.launch && f >= launchAt)
        {
            if (t.phones > 0 || t.main > 0) // heard: a short crossfade into the top
            {
                t.freshMain = t.main == 0;
                t.clock = c;
                t.oldClock = co;
                beginJump(t);
                oldRound = {audio, t.oldStartAt, static_cast<float>(t.oldLoop)};
                oldMoved = wrapped(t.oldPosition, t.oldLoop);
                oldSpeed = static_cast<float>(t.oldRate);
                co = t.oldClock;
                q = wrapped(co, t.oldLoop);
            }
            else // from silence: the grains start at its top
                t.rebase = true;
            const double scale = t.tempoScale;
            chooseTempo(t);
            if (t.tempoScale != scale) // counted anew: at its new tempo at once
            {
                t.rate = targetRate(t);
                step = t.rate;
                speed = static_cast<float>(step);
            }
            c = static_cast<double>(f - (launchAt + settings_.offsetFrames)) * t.rate; // its top on the bar
            t.shiftBeats = 0;
            t.pull = 0;
            p = wrapped(c, t.loop);
            t.launch = false;
            t.launched = launched = true;
            if (! t.toMain)
            {
                t.toMain = true;
                push(TakeEvent::Kind::OnAir, slot, 1);
            }
        }
        if (t.stopWait && f >= stopAt)
        {
            t.toMain = t.stopWait = false;
            push(TakeEvent::Kind::OnAir, slot, 0);
        }
        // Its place in the round, read through the pitch's grains. A jump fades out the old place as it sounded
        if (t.rebase)
        {
            t.pitch.rebase(inRound(p - moved, t.loop), round.loop, speed);
            t.rebase = false;
        }
        float l, r;
        t.pitch.next(round, inRound(p - moved, t.loop), ratio, l, r, speed);
        t.filter.next(t.controls.filter, rate, l, r);
        float ml = l, mr = r; // what MAIN hears
        if (t.jumpLeft > 0)
        {
            float lo, ro;
            t.oldPitch.next(oldRound, inRound(q - oldMoved, t.oldLoop), ratio, lo, ro, oldSpeed);
            t.oldFilter.next(t.controls.filter, rate, lo, ro);
            const float w = static_cast<float>(t.jumpLeft) / kJumpFrames, mw = t.freshMain ? 0.0f : w;
            ml = l * (1 - mw) + lo * mw;
            mr = r * (1 - mw) + ro * mw;
            l = l * (1 - w) + lo * w;
            r = r * (1 - w) + ro * w;
            if (--t.jumpLeft == 0)
                t.freshMain = false;
        }
        t.level += (gain - t.level) * 0.002f;
        l *= t.level;
        r *= t.level;
        ml *= t.level;
        mr *= t.level;
        // MAIN while it plays and the transport is not paused. PHONES while it is in them.
        const bool off = t.clearing || ! t.launched;
        const float phones = off || ! t.inPhones ? 0.0f : 1.0f;
        // Leaving MAIN on a bar: faded out by the bar, so its hit stays out
        const bool leaving = t.stopWait && f >= stopAt - kRampFrames;
        const float main = off || ! t.toMain || paused_ || leaving ? 0.0f : 1.0f;
        if (launched && t.phones == 0 && t.main == 0) // from silence: on the bar, in a short fade
        {
            t.phones = phones;
            t.fadePhones = kLaunchFadeFrames;
        }
        if (launched && t.main == 0) // onto a silent MAIN from its top: on the bar, in a short fade
        {
            t.main = main;
            t.fadeMain = kLaunchFadeFrames;
        }
        t.phones = toward(t.phones, phones);
        t.main = toward(t.main, main);
        const auto fade = [](int& left) {
            return left > 0 ? static_cast<float>(kLaunchFadeFrames - --left) / kLaunchFadeFrames : 1.0f;
        };
        const float pg = t.phones * fade(t.fadePhones), mg = t.main * fade(t.fadeMain);
        if (phonesL != nullptr)
            phonesL[i] += l * pg;
        if (phonesR != nullptr)
            phonesR[i] += r * pg;
        if (mainL != nullptr)
            mainL[i] += ml * mg;
        if (mainR != nullptr)
            mainR[i] += mr * mg;
        c += step;
        p += step;
        if (p >= t.loop)
            p -= t.loop;
        co += t.oldRate;
        q += t.oldRate;
        if (q >= t.oldLoop)
            q -= t.oldLoop;
    }
    t.clock = c;
    t.oldClock = co;
    t.clockFrame = base + frames;
    if (t.clearing && t.phones == 0 && t.main == 0)
        t.state = TakeState::Empty;
}

void TakeBank::advance(Take& t, int slot, const CaptureRing& ring, std::uint64_t end) noexcept
{
    if (t.state == TakeState::Armed && grid_.valid)
    {
        if (const auto b = nextStart(grid_, searchFrom(t), settings_.gridBeats))
        {
            // The deck's own packet for that beat came, or it is overdue: a lost packet does not hold the take.
            const bool heard = grid_.anchor.frame >= b->frame - grid_.framesPerBeat * 0.25;
            const bool overdue = static_cast<double>(end) > b->frame + grid_.framesPerBeat * 0.5;
            if (heard || overdue)
                startTake(t, slot, *b, ring);
        }
    }
    if (t.state == TakeState::Recording)
        copy(t, slot, ring);
}

void TakeBank::process(const CaptureRing& ring, std::uint64_t first, int frames, float* mainL, float* mainR,
                       float* phonesL, float* phonesR) noexcept
{
    const std::uint64_t end = first + static_cast<std::uint64_t>(std::max(frames, 0));
    now_ = end;
    for (std::size_t i = 0; i < takes_.size(); ++i)
    {
        auto& t = takes_[i];
        auto& fresh = next_[i];
        const int slot = static_cast<int>(i);
        if (t.state == TakeState::Playing) // a whole take is not cut again
            advance(fresh, slot, ring, end);
        else
            advance(t, slot, ring, end);
        // The new take is whole: it takes the old one's place, on MAIN and in the headphones as it was, while the old
        // one fades out
        if (fresh.state == TakeState::Playing && ! fresh.clearing && fresh.length > 0 && t.state == TakeState::Playing)
        {
            std::swap(t, fresh);
            t.toMain = fresh.toMain;
            t.inPhones = fresh.inPhones;
            t.launch = fresh.launch;
            t.launchFrom = fresh.launchFrom;
            t.launchPacket = fresh.launchPacket;
            t.stopWait = fresh.stopWait;
            t.stopFrom = fresh.stopFrom;
            t.stopPacket = fresh.stopPacket;
            fresh.clearing = true;
            fresh.launch = fresh.stopWait = false;
        }
        if (t.state == TakeState::Playing)
            render(t, slot, first, frames, mainL, mainR, phonesL, phonesR);
        if (fresh.state == TakeState::Playing)
            render(fresh, slot, first, frames, mainL, mainR, phonesL, phonesR);
    }
    updateTransport();
}

TakeInfo TakeBank::info(int slot) const noexcept
{
    const auto& t = takes_[index(slot)];
    TakeInfo i;
    i.state = t.state;
    i.beats = t.beats;
    i.frames = t.length;
    i.bpm = t.framesPerBeat > 0 ? static_cast<float>(settings_.rate * 60.0 / t.framesPerBeat) : 0.0f;
    switch (t.state)
    {
    case TakeState::Empty: break;
    case TakeState::Armed:
        i.waiting = ! grid_.valid;
        if (const auto b = nextStart(grid_, searchFrom(t), settings_.gridBeats))
            i.waitBeats = static_cast<float>(std::max(0.0, (b->frame - static_cast<double>(now_)) /
                                                               grid_.framesPerBeat));
        break;
    case TakeState::Recording:
        i.progress = t.length > 0 ? std::min(1.0f, static_cast<float>(t.copied) / static_cast<float>(t.length)) : 0;
        i.cutAgoMs = static_cast<float>((static_cast<double>(now_) - static_cast<double>(t.startFrame)) * 1000.0 /
                                        settings_.rate);
        break;
    case TakeState::Playing:
        i.onMain = t.toMain;
        i.startWait = t.launch;
        i.stopWait = t.stopWait;
        i.inPhones = t.inPhones;
        if (const auto& n = next_[index(slot)]; n.state == TakeState::Armed || n.state == TakeState::Recording)
        {
            i.next = n.state;
            i.nextBeats = n.beats;
            i.nextWaiting = n.state == TakeState::Armed && ! grid_.valid;
            if (n.state == TakeState::Armed)
            {
                if (const auto b = nextStart(grid_, searchFrom(n), settings_.gridBeats))
                    i.nextWaitBeats = static_cast<float>(
                        std::max(0.0, (b->frame - static_cast<double>(now_)) / grid_.framesPerBeat));
            }
            else if (n.length > 0)
                i.nextProgress = std::min(1.0f, static_cast<float>(n.copied) / static_cast<float>(n.length));
        }
        i.cutAgoMs = static_cast<float>((static_cast<double>(now_) - static_cast<double>(t.startFrame)) * 1000.0 /
                                        settings_.rate);
        if (t.launch && master_.framesPerBeat > 0)
            i.launchBeats = static_cast<float>(std::max(
                0.0, (nextBar(t.launchFrom, t.launchPacket) - static_cast<double>(now_) - settings_.roundTripFrames) /
                         master_.framesPerBeat));
        else if (t.launch)
            i.launchBeats = 0;
        if (t.loop > 0)
            i.progress = static_cast<float>(
                wrapped(clockAt(t, static_cast<double>(now_) + settings_.roundTripFrames), t.loop) / t.loop);
        i.roundBeats = t.framesPerBeat > 0 ? static_cast<float>(t.loop / t.framesPerBeat) : 0;
        i.roundStart = t.beats > 0 && t.framesPerBeat > 0
                           ? static_cast<float>(t.startAt / (t.beats * t.framesPerBeat))
                           : 0;
        i.rate = static_cast<float>(t.rate);
        i.tempoScale = static_cast<float>(t.tempoScale);
        if (t.beats > 0 && t.framesPerBeat > 0)
            i.positionShare = static_cast<float>(t.position / (t.beats * t.framesPerBeat));
        break;
    }
    return i;
}
} // namespace engine
