#include "app/MidiSync.h"

#include "base/Log.h"
#include "base/os/Time.h"
#include "base/threads/Spawn.h"
#include "engine/Engine.h"
#include "midi/Ports.h"
#include "midi/SyncOut.h"

#include <algorithm>

namespace app
{
namespace
{
constexpr std::int64_t kIdleNs = 50'000'000;   // nothing to send: how soon a change is seen
constexpr std::int64_t kLongestNs = 5'000'000; // between two looks at the engine
constexpr std::int64_t kShortestNs = 100'000;
constexpr std::string_view kPort = "din";
} // namespace

MidiSyncMode midiSyncMode(std::string_view value) noexcept
{
    return value == "clock" ? MidiSyncMode::Clock : value == "beats" ? MidiSyncMode::Beats : MidiSyncMode::Off;
}

MidiSync::MidiSync(const base::threads::ThreadMap& map, const engine::Engine& engine, midi::Ports& ports,
                   MidiSyncMode mode)
    : engine_(engine), ports_(ports), mode_(mode)
{
    auto t = base::threads::spawn(map, base::threads::Role::MidiOut, [this] { run(); }, "midi-out");
    if (t)
        thread_ = std::move(t.value());
    else
        APP_LOG_WARN("midi", "MIDI sync FAILED: %s", t.error().message.c_str());
}

MidiSync::~MidiSync()
{
    quit_.store(true, std::memory_order_relaxed);
    if (thread_.joinable())
        thread_.join();
}

void MidiSync::run() noexcept
{
    midi::SyncOut sync;
    const auto send = [this](const midi::SyncOut::Out& out)
    {
        if (out.size > 0)
            ports_.send(out.message(), kPort);
    };
    while (! quit_.load(std::memory_order_relaxed))
    {
        const auto mode = mode_.load(std::memory_order_relaxed);
        const auto now = base::os::monotonicNs();
        const auto out =
            mode == MidiSyncMode::Off ? sync.stop() : sync.step(engine_.beat(), now, mode == MidiSyncMode::Beats);
        send(out);
        base::os::sleepUntilNs(now + (out.nextNs > 0 ? std::clamp(out.nextNs, kShortestNs, kLongestNs) : kIdleNs));
    }
    send(sync.stop());
}
} // namespace app
