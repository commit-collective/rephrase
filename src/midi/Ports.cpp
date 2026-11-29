#include "midi/Ports.h"

#include "base/os/Poller.h"
#include "base/threads/Spawn.h"
#include "midi/Parser.h"

#include <algorithm>
#include <array>

namespace midi
{
Ports::Ports(hal::MidiSystem& system, const base::threads::ThreadMap& map, engine::Synth& synth)
    : system_(system), map_(map), synth_(synth)
{
}

Ports::~Ports() { stop(); }

void Ports::stop()
{
    stopping_.store(true, std::memory_order_relaxed);
    for (auto& p : ports_)
        p->wake.signal();
    for (auto& p : ports_)
        if (p->reader.joinable())
            p->reader.join();
    ports_.clear();
}

std::uint8_t Ports::indexOf(const std::string& name)
{
    const auto it = std::find(names_.begin(), names_.end(), name);
    if (it != names_.end())
        return static_cast<std::uint8_t>(it - names_.begin());
    names_.push_back(name);
    return static_cast<std::uint8_t>(names_.size() - 1);
}

int Ports::inputCount() const noexcept
{
    return static_cast<int>(std::count_if(ports_.begin(), ports_.end(), [](const auto& p) { return p->info.input; }));
}

int Ports::outputCount() const noexcept
{
    return static_cast<int>(std::count_if(ports_.begin(), ports_.end(), [](const auto& p) { return p->info.output; }));
}

void Ports::refresh(std::vector<std::string>& log)
{
    // Ports whose card went away (the reader saw it, or a write did).
    for (auto it = ports_.begin(); it != ports_.end();)
    {
        auto& p = **it;
        if (p.gone.load(std::memory_order_relaxed) || p.port->lost())
        {
            p.gone.store(true, std::memory_order_relaxed);
            p.wake.signal();
            if (p.reader.joinable())
                p.reader.join();
            log.push_back("MIDI closed: " + p.info.name + " (" + p.info.id + ")");
            it = ports_.erase(it);
        }
        else
            ++it;
    }
    const auto changes = system_.changeCount();
    if (changes == seenChanges_)
        return;
    seenChanges_ = changes;
    for (const auto& info : system_.list())
    {
        if (std::any_of(ports_.begin(), ports_.end(), [&](const auto& p) { return p->info.id == info.id; }))
            continue;
        auto opened = system_.open(info.id);
        if (! opened)
        {
            log.push_back("MIDI FAILED: " + info.name + " (" + info.id + "): " + opened.error().message);
            continue;
        }
        auto p = std::make_unique<Port>();
        p->info = info;
        p->index = indexOf(info.name);
        p->port = std::move(opened.value());
        if (info.input && p->port->inputHandle() >= 0)
        {
            Port* raw = p.get();
            auto t = base::threads::spawn(map_, base::threads::Role::MidiIn, [this, raw] { read(*raw); }, "midi-in");
            if (t)
                p->reader = std::move(t.value());
            else
                log.push_back("MIDI in FAILED: " + info.name + ": " + t.error().message);
        }
        log.push_back("MIDI opened: " + info.name + " (" + info.id + (info.input ? ", in" : "") +
                      (info.output ? ", out" : "") + ")");
        ports_.push_back(std::move(p));
    }
}

// Reader thread: waits on the port and the quit event, parses, and sends channel messages on. SysEx and realtime
// bytes (clock, active sensing) are not used by the demo.
void Ports::read(Port& p) noexcept
{
    base::os::Poller poller;
    constexpr std::uint64_t kPortTag = 1, kQuitTag = 2;
    (void) poller.add(p.port->inputHandle(), base::os::kReadable, kPortTag);
    (void) poller.add(p.wake.nativeHandle(), base::os::kReadable, kQuitTag);
    Parser parser;
    std::array<std::uint8_t, 256> buffer {};
    std::array<base::os::PollReady, 2> ready {};
    const auto sink = [&](const Message& m)
    {
        if (m.kind != Message::Kind::Short || m.bytes.empty() || m.bytes[0] >= 0xF0)
            return;
        const std::uint8_t status = m.bytes[0], type = status & 0xF0;
        const std::uint8_t d0 = m.bytes.size() > 1 ? m.bytes[1] : 0, d1 = m.bytes.size() > 2 ? m.bytes[2] : 0;
        switch (type)
        {
        case 0x90: (void) (d1 > 0 ? synth_.noteOn(d0, d1) : synth_.noteOff(d0)); break;
        case 0x80: (void) synth_.noteOff(d0); break;
        case 0xE0: (void) synth_.pitchBend(static_cast<float>((d1 << 7 | d0) - 8192) / 8192.0f * 2.0f); break;
        case 0xB0:
            if (d0 == 123 || d0 == 120) // all notes off / all sound off
                (void) synth_.allNotesOff();
            break;
        default: break;
        }
        InMessage in;
        in.size = static_cast<std::uint8_t>(std::min<std::size_t>(m.bytes.size(), 3));
        std::copy_n(m.bytes.begin(), in.size, in.bytes);
        in.port = p.index;
        (void) toUi_.push(in);
    };
    while (! stopping_.load(std::memory_order_relaxed) && ! p.gone.load(std::memory_order_relaxed))
    {
        const int n = poller.wait(ready, 200'000'000); // 200 ms: also notices a lost port that never wakes the poller
        bool readable = false;
        for (int i = 0; i < n; ++i)
            readable = readable || ready[static_cast<std::size_t>(i)].tag == kPortTag;
        if (! readable && ! p.port->lost())
            continue;
        for (;;)
        {
            std::int64_t timeNs = 0;
            const int got = p.port->read(buffer, timeNs);
            if (got < 0)
            {
                p.gone.store(true, std::memory_order_relaxed);
                return;
            }
            if (got == 0)
                break;
            parser.feed(std::span<const std::uint8_t>(buffer.data(), static_cast<std::size_t>(got)), timeNs, sink);
        }
    }
}

void Ports::poll(std::vector<InMessage>& out)
{
    for (InMessage m; toUi_.pop(m);)
        out.push_back(m);
}

void Ports::send(std::span<const std::uint8_t> message)
{
    for (auto& p : ports_)
        if (p->info.output && ! p->gone.load(std::memory_order_relaxed) && p->port->write(message) < 0)
            p->gone.store(true, std::memory_order_relaxed); // unplugged: the next refresh() drops it
}
} // namespace midi
