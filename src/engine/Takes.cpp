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

void TakeBank::play() noexcept
{
    if (transport_ == Transport::Stopped)
        setTransport(grid_.valid ? Transport::Starting : Transport::Playing);
    else
        setTransport(Transport::Stopped); // PLAY again pauses at once: for synced takes the same as STOP
}

void TakeBank::stop() noexcept
{
    setTransport(Transport::Stopped);
}

void TakeBank::setGrid(const Grid& g) noexcept
{
    // A new bar: the packet of another downbeat, more than a quarter of a beat from the last one. The same packet
    // sent again is not one: its arrival time says so, where the frame clock's latest estimate could have moved.
    const bool timed = g.packetNs != 0 && grid_.packetNs != 0 && g.framesPerBeat > 0;
    const double apartBeats = timed ? std::fabs(static_cast<double>(g.packetNs - grid_.packetNs)) * 1e-9 * settings_.rate /
                                          g.framesPerBeat
                                    : std::fabs(g.anchor.frame - grid_.anchor.frame) /
                                          (g.framesPerBeat > 0 ? g.framesPerBeat : 1.0);
    const bool newBar = g.valid && g.anchor.barBeat == 1 && (! grid_.valid || apartBeats > 0.25);
    if (g.valid && ! grid_.valid)
        playingSince_ = g.anchor.frame;
    // A move needs two bars in a row that agree: the beats stopping, or a bar missed, starts over.
    const bool missed = newBar && lastBar_ >= 0 && g.anchor.frame - lastBar_ > g.framesPerBeat * 4.5;
    if (! g.valid || missed)
        for (auto& t : takes_)
            t.moveSeen = false;
    if (! g.valid)
        lastBar_ = -1;
    grid_ = g;
    if (transport_ == Transport::Starting && (newBar || ! g.valid))
        setTransport(Transport::Playing); // on the bar, or at once when the beats stop
    if (! newBar)
        return;
    lastBar_ = g.anchor.frame;
    const std::int64_t cut = std::llround(g.anchor.frame) + settings_.offsetFrames;
    for (std::size_t i = 0; i < takes_.size(); ++i)
    {
        auto& t = takes_[i];
        if (t.state != TakeState::Playing || t.clearing || t.length == 0)
            continue;
        const auto n = static_cast<std::int64_t>(t.length);
        const double near = static_cast<double>(mod(cut - t.origin, n)) / t.framesPerBeat;
        const int beat = takeBeatOf(g.anchor, t.start, t.beats, near);
        const std::int64_t target = cut - std::llround(beat * t.framesPerBeat);
        std::int64_t delta = mod(target - t.origin, n);
        if (delta > n / 2)
            delta -= n;
        if (std::abs(delta) <= kDriftFrames)
        {
            t.moveSeen = false;
            continue;
        }
        std::int64_t apart = mod(delta - t.move, n); // around the loop
        if (apart > n / 2)
            apart -= n;
        if (! t.moveSeen || std::abs(apart) > kDriftFrames)
        {
            t.moveSeen = true; // moved only when the next bar agrees
            t.move = delta;
            continue;
        }
        t.moveSeen = false;
        if (t.jumpLeft == 0)
            t.oldOrigin = t.origin;
        t.origin += delta;
        t.jumpLeft = kJumpFrames;
        t.untilSwitch = -1;
        push(TakeEvent::Kind::Realigned, static_cast<int>(i), static_cast<double>(delta));
    }
}

bool TakeBank::arm(int slot, float* buffer, std::uint32_t capacityFrames, std::uint64_t now) noexcept
{
    auto& t = takes_[index(slot)];
    if (t.state != TakeState::Empty || buffer == nullptr || capacityFrames == 0)
        return false;
    t = {};
    t.state = TakeState::Armed;
    t.buffer = buffer;
    t.capacity = capacityFrames;
    t.armedAt = now;
    return true;
}

void TakeBank::cancel(int slot) noexcept
{
    auto& t = takes_[index(slot)];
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
    t.pending = ! t.pending;
    t.untilSwitch = -1;
}

void TakeBank::clear(int slot) noexcept
{
    auto& t = takes_[index(slot)];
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
    t.beats = beats;
    t.framesPerBeat = grid_.framesPerBeat;
    t.length = static_cast<std::uint32_t>(std::llround(beats * grid_.framesPerBeat));
    t.copied = 0;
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

bool TakeBank::retro(int slot, float* buffer, std::uint32_t capacityFrames, const CaptureRing& ring) noexcept
{
    auto& t = takes_[index(slot)];
    if (t.state != TakeState::Empty || buffer == nullptr || capacityFrames == 0)
        return false;
    // The last boundary whose cut is already in the ring.
    const double now = static_cast<double>(ring.written()) - settings_.offsetFrames;
    const auto end = lastStart(grid_, now, settings_.gridBeats);
    if (! end)
    {
        push(TakeEvent::Kind::Refused, slot, 0);
        return false;
    }
    Take next {};
    next.buffer = buffer;
    next.capacity = capacityFrames;
    const int beats = fittingBeats(next);
    const auto k = std::llround((end->frame - grid_.anchor.frame) / grid_.framesPerBeat);
    const Beat start = grid_.beatAt(k - beats);
    const std::int64_t startFrame = std::llround(start.frame) + settings_.offsetFrames;
    if (beats == 0 || startFrame < static_cast<std::int64_t>(ring.oldest()))
    {
        push(TakeEvent::Kind::Refused, slot, 1);
        return false;
    }
    if (start.frame < playingSince_ - grid_.framesPerBeat * 0.25)
    {
        push(TakeEvent::Kind::Refused, slot, 2);
        return false;
    }
    t = next;
    begin(t, slot, start, startFrame, beats);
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
    const auto n = static_cast<std::size_t>(std::min<std::uint64_t>(end - from, kChunkFrames));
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
    t.origin = t.startFrame;
    t.phones = t.main = 0;
    t.toMain = t.pending = t.clearing = false;
    t.jumpLeft = 0;
    t.untilSwitch = -1;
    t.moveSeen = false;
    push(TakeEvent::Kind::Finished, slot, t.beats);
}

std::int64_t TakeBank::framesToNextLine(const Take& t, std::uint64_t outFrame) const noexcept
{
    const auto n = static_cast<std::int64_t>(t.length);
    const std::int64_t at = mod(static_cast<std::int64_t>(outFrame) + settings_.roundTripFrames - t.origin, n);
    const int cycle = std::max(1, std::min(settings_.gridBeats, 4));
    std::int64_t first = -1;
    for (int k = 0; k < t.beats; ++k)
    {
        if ((t.start.barBeat - 1 + k) % cycle != 0)
            continue;
        const std::int64_t line = std::llround(k * t.framesPerBeat);
        if (first < 0)
            first = line;
        if (line >= at)
            return line - at;
    }
    return (first < 0 ? 0 : first) + n - at;
}

void TakeBank::render(Take& t, int slot, std::uint64_t first, int frames, float* mainL, float* mainR, float* phonesL,
                      float* phonesR) noexcept
{
    const auto n = static_cast<std::int64_t>(t.length);
    const auto base = static_cast<std::int64_t>(first) + settings_.roundTripFrames;
    std::int64_t p = mod(base - t.origin, n), q = mod(base - t.oldOrigin, n);
    if (t.pending && t.untilSwitch < 0)
        t.untilSwitch = framesToNextLine(t, first);
    const float* buf = t.buffer;
    for (int i = 0; i < frames; ++i)
    {
        float l = buf[2 * p], r = buf[2 * p + 1];
        if (t.jumpLeft > 0)
        {
            const float w = static_cast<float>(t.jumpLeft) / kJumpFrames;
            l = l * (1 - w) + buf[2 * q] * w;
            r = r * (1 - w) + buf[2 * q + 1] * w;
            --t.jumpLeft;
        }
        if (t.pending && t.untilSwitch-- == 0)
        {
            t.toMain = ! t.toMain;
            t.pending = false;
            t.untilSwitch = -1;
            push(TakeEvent::Kind::OnAir, slot, t.toMain ? 1 : 0);
        }
        // Stopped, a take on air is silent everywhere. One held off air still plays in the headphones, to prepare it.
        const bool silent = t.clearing || (t.toMain && transport_ != Transport::Playing);
        t.phones = toward(t.phones, silent ? 0.0f : 1.0f);
        t.main = toward(t.main, t.clearing || ! t.toMain || transport_ != Transport::Playing ? 0.0f : 1.0f);
        if (phonesL != nullptr)
            phonesL[i] += l * t.phones;
        if (phonesR != nullptr)
            phonesR[i] += r * t.phones;
        if (mainL != nullptr)
            mainL[i] += l * t.main;
        if (mainR != nullptr)
            mainR[i] += r * t.main;
        if (++p == n)
            p = 0;
        if (++q == n)
            q = 0;
    }
    if (t.clearing && t.phones == 0 && t.main == 0)
        t.state = TakeState::Empty;
}

void TakeBank::process(const CaptureRing& ring, std::uint64_t first, int frames, float* mainL, float* mainR,
                       float* phonesL, float* phonesR) noexcept
{
    const std::uint64_t end = first + static_cast<std::uint64_t>(std::max(frames, 0));
    now_ = end;
    for (std::size_t i = 0; i < takes_.size(); ++i)
    {
        auto& t = takes_[i];
        const int slot = static_cast<int>(i);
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
        else if (t.state == TakeState::Playing)
            render(t, slot, first, frames, mainL, mainR, phonesL, phonesR);
    }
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
        break;
    case TakeState::Playing:
        i.onMain = t.toMain;
        i.pending = t.pending;
        i.progress = static_cast<float>(
            static_cast<double>(mod(static_cast<std::int64_t>(now_) + settings_.roundTripFrames - t.origin,
                                    static_cast<std::int64_t>(t.length))) /
            static_cast<double>(t.length));
        break;
    }
    return i;
}
} // namespace engine
