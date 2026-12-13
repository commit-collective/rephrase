// Host tests of the whole engine (scripts/host-tests.sh), in periods of 64 frames as on the DJS-1000: the input
// monitor reaches PHONES, a take recorded and sent to MAIN plays there, and every take at once with retro copies,
// replacements, pitch and filter plays through. Built with APP_RT_CHECKS, so an allocation in the callback aborts
// the test, as on the unit's debug builds.
#include "base/rt/RealtimeContract.h"
#include "engine/Engine.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
int failures = 0;

#define CHECK(x)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (x))                                                                                                     \
        {                                                                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);                                                   \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (0)

constexpr double kRate = 44100;
constexpr int kPeriod = 64;
constexpr double kFpb = 22050; // 120 BPM
constexpr std::int64_t kStartNs = 1000000000;

// LINE IN carries a tone. MAIN is outputs 0 and 1, PHONES 2 and 3. The deck at 120 BPM is the input and the master.
struct Rig
{
    engine::Engine engine;
    std::uint64_t at = 0;
    std::vector<float> mainL, phonesL;

    explicit Rig(int inputLatency = 0, int roundTrip = 0)
    {
        engine.setLineIn(0, 1);
        engine.setOutputs(0, 1, 2, 3);
        engine.setLatency(inputLatency, roundTrip);
        hal::AudioFormat f;
        f.rate = kRate;
        f.periodFrames = kPeriod;
        f.periods = 2;
        f.inputChannels = 2;
        f.outputChannels = 4;
        engine.prepare(f);
    }
    std::int64_t ns(double frame) const { return kStartNs + static_cast<std::int64_t>(frame * 1e9 / kRate); }
    void beat()
    {
        const double b = std::floor(static_cast<double>(at) / kFpb);
        for (const auto kind : {engine::TakeCommand::Kind::Grid, engine::TakeCommand::Kind::MasterGrid})
        {
            engine::TakeCommand c;
            c.kind = kind;
            c.valid = true;
            c.beatNs = ns(b * kFpb);
            c.barBeat = static_cast<int>(static_cast<long>(b) % 4) + 1;
            c.trackBeat = static_cast<std::uint32_t>(b) + 1;
            c.bpm = 120;
            c.deck = 1;
            CHECK(engine.send(c));
        }
    }
    void period()
    {
        std::array<float, kPeriod> l{}, r{}, ml{}, mr{}, pl{}, pr{};
        for (int i = 0; i < kPeriod; ++i)
            l[static_cast<std::size_t>(i)] = r[static_cast<std::size_t>(i)] =
                0.5f * static_cast<float>(std::sin(static_cast<double>(at + static_cast<std::uint64_t>(i)) * 0.05));
        const std::array<const float*, 2> in{l.data(), r.data()};
        const std::array<float*, 4> out{ml.data(), mr.data(), pl.data(), pr.data()};
        hal::AudioIO io;
        io.inputs = in;
        io.outputs = out;
        io.frames = kPeriod;
        io.wakeNs = ns(static_cast<double>(at));
        if (at > 0)
            beat();
        {
            const base::rt::ScopedRealtimeThread realtime; // as the codec callback does
            engine.process(io);
        }
        mainL.insert(mainL.end(), ml.begin(), ml.end());
        phonesL.insert(phonesL.end(), pl.begin(), pl.end());
        at += kPeriod;
    }
    void runUntil(double frame)
    {
        while (static_cast<double>(at) < frame)
            period();
    }
};

float loudest(const std::vector<float>& v, double from, double to)
{
    float m = 0;
    for (auto i = static_cast<std::size_t>(from); i < static_cast<std::size_t>(to) && i < v.size(); ++i)
        m = std::max(m, std::fabs(v[i]));
    return m;
}

// The guard is on in this build: an allocation in a real-time scope counts as a violation
void guardCatchesAllocation()
{
    base::rt::setAbortOnViolation(false);
    const std::size_t before = base::rt::violationCount();
    {
        const base::rt::ScopedRealtimeThread realtime;
        delete new volatile int(1);
    }
    CHECK(base::rt::violationCount() > before);
    base::rt::setAbortOnViolation(true);
}

void monitorInPhones()
{
    Rig rig;
    rig.engine.setInputMonitor(true);
    rig.runUntil(kRate);
    CHECK(loudest(rig.phonesL, kRate / 2, kRate) > 0.1f);
    CHECK(loudest(rig.mainL, 0, kRate) == 0.0f);
}

void takeOnMain()
{
    Rig rig;
    std::vector<float> buffer(2 * static_cast<std::size_t>(rig.engine.takeCapacity()));
    rig.runUntil(kFpb / 2);
    engine::TakeCommand arm;
    arm.kind = engine::TakeCommand::Kind::Arm;
    arm.slot = 0;
    arm.buffer = buffer.data();
    arm.capacity = rig.engine.takeCapacity();
    CHECK(rig.engine.send(arm));
    rig.runUntil(9 * kFpb); // recorded from beat 4 to 8
    CHECK(rig.engine.takes().takes[0].state == engine::TakeState::Playing);
    engine::TakeCommand main;
    main.kind = engine::TakeCommand::Kind::Main;
    main.slot = 0;
    CHECK(rig.engine.send(main));
    rig.runUntil(16 * kFpb); // on MAIN from beat 12
    CHECK(loudest(rig.mainL, 12.5 * kFpb, 16 * kFpb) > 0.1f);
}
void send(Rig& rig, engine::TakeCommand::Kind kind, int slot, std::vector<float>* buffer = nullptr,
          std::uint32_t capacity = 0)
{
    engine::TakeCommand c;
    c.kind = kind;
    c.slot = slot;
    if (buffer != nullptr)
    {
        c.buffer = buffer->data();
        c.capacity = capacity;
    }
    CHECK(rig.engine.send(c));
}

// Every pad at once with the DJS's latency: 12 takes recorded together, 4 retro copies, 8 replacements fading over
// the takes they replace, and PITCH and FILTER on all, on MAIN and in PHONES
void everyTakeAtOnce()
{
    Rig rig(64, 192); // the unit's input latency and round trip
    const auto capacity = static_cast<std::uint32_t>(8 * kFpb);
    std::vector<std::vector<float>> buffers(engine::kTakes + 8, std::vector<float>(2 * std::size_t{capacity}));
    using Kind = engine::TakeCommand::Kind;
    rig.engine.setInputMonitor(true);
    rig.runUntil(kFpb / 2);
    for (int slot = 0; slot < 12; ++slot)
        send(rig, Kind::Arm, slot, &buffers[static_cast<std::size_t>(slot)], capacity);
    rig.runUntil(9.5 * kFpb);
    std::array<std::uint32_t, engine::kTakes> first{};
    for (int slot = 0; slot < 12; ++slot)
    {
        first[static_cast<std::size_t>(slot)] = rig.engine.takes().takes[static_cast<std::size_t>(slot)].id;
        CHECK(rig.engine.takes().takes[static_cast<std::size_t>(slot)].state == engine::TakeState::Playing);
        send(rig, Kind::Main, slot);
        if (slot % 3 == 0)
            send(rig, Kind::Phones, slot);
    }
    for (int slot = 12; slot < engine::kTakes; ++slot)
        send(rig, Kind::Retro, slot, &buffers[static_cast<std::size_t>(slot)], capacity);
    for (int slot = 0; slot < 8; ++slot)
        send(rig, Kind::Arm, slot, &buffers[static_cast<std::size_t>(engine::kTakes + slot)], capacity);
    for (int slot = 0; slot < engine::kTakes; ++slot)
    {
        engine::TakeCommand c;
        c.kind = Kind::Controls;
        c.slot = slot;
        c.controls.cents = slot % 2 == 0 ? 1200 : -700;
        c.controls.filter = slot % 4 - 2;
        CHECK(rig.engine.send(c));
    }
    rig.runUntil(30 * kFpb);
    for (int slot = 0; slot < engine::kTakes; ++slot)
    {
        const engine::TakeInfo& t = rig.engine.takes().takes[static_cast<std::size_t>(slot)];
        CHECK(t.state == engine::TakeState::Playing);
        CHECK(t.onMain == (slot < 12));
        CHECK(slot < 8 ? t.id != first[static_cast<std::size_t>(slot)] : t.id != 0); // replaced, kept or retro
    }
    CHECK(loudest(rig.mainL, 20 * kFpb, 30 * kFpb) > 0.1f);
    CHECK(loudest(rig.phonesL, 20 * kFpb, 30 * kFpb) > 0.1f);
    bool finite = true;
    for (const float s : rig.mainL)
        finite = finite && std::isfinite(s);
    CHECK(finite);
}
} // namespace

int main()
{
    guardCatchesAllocation();
    monitorInPhones();
    takeOnMain();
    everyTakeAtOnce();
    if (failures != 0)
        return 1;
    std::printf("engine_test: ok\n");
    return 0;
}
