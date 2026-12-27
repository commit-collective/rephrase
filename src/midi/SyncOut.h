// What a device needs to keep time with MAIN, as the bytes to send now: the MIDI clock, start and stop, and if asked
// the beats of MAIN's round. A BufferBox reads the beats, so its pads and MAIN's loop pads stand for the same ones.
//
//   clock   24 pulses a beat as long as there is a tempo, MAIN playing or not
//   start   with the pulse of the first beat heard on MAIN, also after a pause
//   beats   notes 0 to 15 on channel 16, each after its beat's pulse. Before note 0, control change 103 says how many
//           beats the round has. A round that starts again early, at a snapshot or a drop, starts again from note 0.
//
// It holds no thread and no port: app/MidiSync calls it and sends what it returns.
#pragma once

#include "base/BeatPoint.h"

#include <array>
#include <cstdint>
#include <initializer_list>
#include <span>

namespace midi
{
class SyncOut
{
public:
    struct Out
    {
        std::array<std::uint8_t, 32> bytes{};
        int size = 0;
        std::int64_t nextNs = 0; // how long until the next pulse, 0 without a tempo
        std::span<const std::uint8_t> message() const noexcept
        {
            return {bytes.data(), static_cast<std::size_t>(size)};
        }
    };

    // What is due at `now`. `point` is the newest one.
    Out step(const base::BeatPoint& point, std::int64_t now, bool beats) noexcept;
    Out stop() noexcept; // nothing follows until the next step()

private:
    static constexpr int kPulses = 24;                    // a beat's
    static constexpr int kMostLate = kPulses / 2;         // further ahead than this, the time went back
    static constexpr std::int64_t kStaleNs = 500'000'000; // the audio has stopped
    static constexpr std::uint8_t kChannel = 15, kLengthController = 103, kVelocity = 100;

    static void add(Out& out, std::initializer_list<std::uint8_t> bytes) noexcept;
    void silence(Out& out) noexcept;
    void halt(Out& out) noexcept;

    int pulse_ = -1; // the last one sent, in its beat. -1: none yet
    int note_ = -1;  // the one that sounds
    bool started_ = false;
};
} // namespace midi
