#include "midi/SyncOut.h"

#include <algorithm>
#include <cmath>

namespace midi
{
namespace
{
constexpr std::uint8_t kClock = 0xF8, kStart = 0xFA, kStop = 0xFC;
constexpr std::uint8_t kNoteOff = 0x80, kNoteOn = 0x90, kControl = 0xB0;
} // namespace

void SyncOut::add(Out& out, std::initializer_list<std::uint8_t> bytes) noexcept
{
    if (out.size + static_cast<int>(bytes.size()) > static_cast<int>(out.bytes.size()))
        return;
    std::copy(bytes.begin(), bytes.end(), out.bytes.begin() + out.size);
    out.size += static_cast<int>(bytes.size());
}

void SyncOut::silence(Out& out) noexcept
{
    if (note_ >= 0)
        add(out, {kNoteOff | kChannel, static_cast<std::uint8_t>(note_), 0});
    note_ = -1;
}

void SyncOut::halt(Out& out) noexcept
{
    silence(out);
    if (started_)
        add(out, {kStop});
    started_ = false;
}

SyncOut::Out SyncOut::stop() noexcept
{
    Out out;
    halt(out);
    pulse_ = -1;
    return out;
}

SyncOut::Out SyncOut::step(const base::BeatPoint& point, std::int64_t now, bool beats) noexcept
{
    if (point.nsPerBeat <= 0 || now - point.atNs > kStaleNs)
        return stop();
    Out out;
    if (! point.playing)
        halt(out);
    double place = std::fmod(point.beat + static_cast<double>(now - point.atNs) / point.nsPerBeat, base::kRoundBeats);
    if (place < 0)
        place += base::kRoundBeats;
    const double pulses = place * kPulses;
    const int at = std::min(static_cast<int>(pulses), base::kRoundBeats * kPulses - 1);
    const int pulse = at % kPulses, beat = at / kPulses;
    const double nsPerPulse = point.nsPerBeat / kPulses;
    out.nextNs = std::max<std::int64_t>(static_cast<std::int64_t>((at + 1 - pulses) * nsPerPulse), 1);
    if (pulse_ < 0)
        pulse_ = pulse;
    const int ahead = (pulse - pulse_ + kPulses) % kPulses;
    if (ahead > kMostLate) // the clock was pulled back a little: this pulse is sent already
        return out;
    // A beat starts with its first pulse only. Between two, `beat` can be wrong: a round that starts again is known
    // before it is heard, and counts back from its top until then.
    bool top = false;
    for (int i = 0; i < ahead; ++i)
    {
        pulse_ = (pulse_ + 1) % kPulses;
        top = top || pulse_ == 0;
        if (pulse_ == 0 && point.playing && ! started_)
        {
            add(out, {kStart});
            started_ = true;
        }
        add(out, {kClock});
    }
    if (! beats || pulse_ >= kPulses / 2)
        silence(out);
    if (started_ && top && beats)
    {
        silence(out);
        if (beat == 0)
            add(out, {kControl | kChannel, kLengthController, base::kRoundBeats});
        add(out, {kNoteOn | kChannel, static_cast<std::uint8_t>(beat), kVelocity});
        note_ = beat;
    }
    return out;
}
} // namespace midi
