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
constexpr int kClickFrames = 16;
constexpr float kClick = 0.8f;

// LINE IN carries a tone or clicks. MAIN is outputs 0 and 1, PHONES 2 and 3. The deck at 120 BPM is the input and the
// master.
struct Rig
{
    engine::Engine engine;
    std::uint64_t at = 0;
    int inputLatency = 0;
    // LINE IN: a click on each of the deck's beats on the left until frame clicksEnd, and silence on the right. Else a
    // tone on both.
    bool clicks = false;
    std::int64_t clicksEnd = INT64_MAX;
    std::vector<float> mainL, mainR, phonesL, phonesR;

    explicit Rig(int inputFrames = 0, int roundTrip = 0) : inputLatency(inputFrames)
    {
        engine.setLineIn(0, 1);
        engine.setOutputs(0, 1, 2, 3);
        engine.setLatency(inputFrames, roundTrip);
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
        {
            const auto frame = static_cast<std::int64_t>(at) + i, sinceBeat = frame - inputLatency;
            const auto k = static_cast<std::size_t>(i);
            if (clicks)
                l[k] = sinceBeat >= 0 && frame < clicksEnd && sinceBeat % static_cast<std::int64_t>(kFpb) < kClickFrames
                           ? kClick
                           : 0.0f;
            else
                l[k] = r[k] = 0.5f * static_cast<float>(std::sin(static_cast<double>(frame) * 0.05));
        }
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
        mainR.insert(mainR.end(), mr.begin(), mr.end());
        phonesL.insert(phonesL.end(), pl.begin(), pl.end());
        phonesR.insert(phonesR.end(), pr.begin(), pr.end());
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
// Where each sound starts: the frames that pass `threshold` after at least a beat's half of quiet
std::vector<std::int64_t> onsets(const std::vector<float>& v, float threshold = 0.1f)
{
    std::vector<std::int64_t> out;
    std::int64_t quiet = static_cast<std::int64_t>(kFpb);
    for (std::size_t i = 0; i < v.size(); ++i)
    {
        if (std::fabs(v[i]) >= threshold && quiet >= static_cast<std::int64_t>(kFpb / 2))
            out.push_back(static_cast<std::int64_t>(i));
        quiet = std::fabs(v[i]) >= threshold ? 0 : quiet + 1;
    }
    return out;
}

// A playing pad cut and cancelled again and again, under the real-time guard: it plays on as it was, on MAIN.
void cancelledAgain()
{
    Rig rig;
    std::vector<float> first(2 * static_cast<std::size_t>(rig.engine.takeCapacity()));
    std::vector<float> second(first.size());
    rig.runUntil(kFpb / 2);
    send(rig, engine::TakeCommand::Kind::Arm, 0, &first, rig.engine.takeCapacity());
    rig.runUntil(9.5 * kFpb);
    send(rig, engine::TakeCommand::Kind::Main, 0);
    rig.runUntil(13 * kFpb); // on MAIN from beat 12
    const auto played = rig.engine.takes().takes[0];
    CHECK(played.state == engine::TakeState::Playing && played.onMain);
    for (int i = 0; i < 200; ++i)
    {
        send(rig, engine::TakeCommand::Kind::Arm, 0, &second, rig.engine.takeCapacity());
        rig.period();
        send(rig, engine::TakeCommand::Kind::Cancel, 0);
        rig.period();
    }
    const auto now = rig.engine.takes().takes[0];
    CHECK(now.state == engine::TakeState::Playing && now.id == played.id && now.onMain);
    CHECK(now.next == engine::TakeState::Empty);
    const double from = rig.mainL.size() - 4 * kFpb;
    CHECK(loudest(rig.mainL, from, static_cast<double>(rig.mainL.size())) > 0.1f);
}

// Whether every sound in v from beat `from` to `to` starts within `tolerance` frames of its beat moved by `offset`
// frames, one per beat
bool landsOn(const std::vector<float>& v, int from, int to, int offset, int tolerance)
{
    int found = 0;
    for (const auto o : onsets(v))
    {
        const double beat = std::round(static_cast<double>(o - offset) / kFpb);
        if (beat < from || beat > to)
            continue;
        if (std::fabs(static_cast<double>(o) - (beat * kFpb + offset)) > tolerance)
            return false;
        ++found;
    }
    return found == to - from + 1;
}

// The audio regression: clicks on the deck's beats at 44.1 kHz in periods of 64, with the unit's latencies. A take
// plays its clicks a round trip ahead of where the input brings them, minus the input's latency, so they are heard on
// the beat. With the input monitor on, the take in PHONES is held back to land with the input. The input goes quiet
// once the take is cut, so PHONES has only the take until it goes to MAIN, which PHONES then carries as well.
void clicksLandOnTheBeat()
{
    constexpr int kInput = 64, kRoundTrip = 192, kTolerance = 4; // a launch fades in over kLaunchFadeFrames
    constexpr int kAhead = kInput - kRoundTrip;
    Rig rig(kInput, kRoundTrip);
    rig.clicks = true;
    rig.clicksEnd = static_cast<std::int64_t>(9 * kFpb);
    std::vector<float> buffer(2 * static_cast<std::size_t>(rig.engine.takeCapacity()));
    rig.runUntil(kFpb / 2);
    send(rig, engine::TakeCommand::Kind::Arm, 0, &buffer, rig.engine.takeCapacity());
    rig.runUntil(10.5 * kFpb); // recorded from beat 4 to 8, then playing in PHONES from beat 9
    rig.engine.setInputMonitor(true);
    rig.runUntil(13 * kFpb);
    send(rig, engine::TakeCommand::Kind::Main, 0);
    rig.runUntil(24 * kFpb); // on MAIN from beat 16

    CHECK(landsOn(rig.phonesL, 9, 10, kAhead, kTolerance));
    CHECK(landsOn(rig.phonesL, 11, 15, kInput, kTolerance));
    CHECK(landsOn(rig.mainL, 16, 23, kAhead, kTolerance));
    // A shift of one period is caught
    CHECK(! landsOn(rig.phonesL, 11, 15, kInput - kPeriod, kTolerance));
    CHECK(! landsOn(rig.mainL, 16, 23, kAhead + kPeriod, kTolerance));
    // Silent before the launch and between the clicks, at the click's level on them, nothing on the right
    const double click = 19 * kFpb + kAhead;
    CHECK(loudest(rig.mainL, 0, 16 * kFpb + kAhead - kTolerance) == 0.0f);
    CHECK(std::fabs(loudest(rig.mainL, click, click + kClickFrames + kTolerance) - kClick) < 0.01f);
    CHECK(loudest(rig.mainL, click + 2 * kClickFrames + engine::kSeamFrames, click + kFpb - kTolerance) < 1e-4f);
    CHECK(loudest(rig.mainR, 0, static_cast<double>(rig.mainR.size())) == 0.0f);
    CHECK(loudest(rig.phonesR, 0, static_cast<double>(rig.phonesR.size())) == 0.0f);
}
} // namespace

int main()
{
    guardCatchesAllocation();
    monitorInPhones();
    takeOnMain();
    everyTakeAtOnce();
    cancelledAgain();
    clicksLandOnTheBeat();
    if (failures != 0)
        return 1;
    std::printf("engine_test: ok\n");
    return 0;
}
