// Host tests of the whole engine (scripts/host-tests.sh), in periods of 64 frames as on the DJS-1000: the input
// monitor reaches PHONES, a take recorded and sent to MAIN plays there, and every take at once with retro copies,
// replacements, pitch and filter plays through. Built with APP_RT_CHECKS, so an allocation in the callback aborts
// the test, as on the unit's debug builds.
#include "base/rt/RealtimeContract.h"
#include "engine/Engine.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <span>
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
constexpr std::array<float, 4> kClicks{0.8f, 0.6f, 0.4f, 0.2f}; // a level for each beat of the bar, to tell them apart

// LINE IN carries a tone or clicks. MAIN is outputs 0 and 1, PHONES 2 and 3. The deck at 120 BPM is the input and the
// master.
struct Rig
{
    engine::Engine engine;
    std::uint64_t at = 0;
    int inputLatency = 0;
    // LINE IN: a click on each of the deck's beats on the left, at its beat's level in the bar, and silence on the
    // right. Else a tone on both. Quiet from frame inputEnd.
    bool clicks = false;
    std::int64_t inputEnd = INT64_MAX;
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
            const auto fpb = static_cast<std::int64_t>(kFpb);
            if (frame >= inputEnd)
                continue;
            if (clicks)
                l[k] = sinceBeat >= 0 && sinceBeat % fpb < kClickFrames
                           ? kClicks[static_cast<std::size_t>(sinceBeat / fpb % 4)]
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

// A deck's beats on their way hold up no undo or snapshot, an edit does, and so do beats that fill the queue
void editsApplied()
{
    Rig rig;
    const auto applied = [&] { return rig.engine.editsApplied(rig.engine.takes().applied); };
    rig.beat();
    CHECK(rig.engine.takes().applied != rig.engine.sent() && applied());
    engine::TakeCommand edit;
    edit.kind = engine::TakeCommand::Kind::Clear;
    CHECK(rig.engine.send(edit) && ! applied());
    rig.runUntil(kFpb / 4);
    CHECK(applied());
    engine::TakeCommand beat;
    beat.kind = engine::TakeCommand::Kind::MasterGrid;
    std::uint32_t room = 0;
    while (rig.engine.send(beat))
        ++room;
    CHECK(! applied());
    // Edits that belong together go whole or not at all, even with room for some of them
    const std::array<engine::TakeCommand, 3> three{edit, edit, edit};
    Rig other;
    CHECK(other.engine.sendAll(three) && other.engine.sent() == 3);
    other.period();
    CHECK(other.engine.takes().applied == 3);
    for (std::uint32_t i = 0; i + 2 < room; ++i)
        CHECK(other.engine.send(beat));
    const auto sent = other.engine.sent();
    CHECK(! other.engine.sendAll(three) && other.engine.sent() == sent);
    CHECK(other.engine.sendAll(std::span(three).first(2)) && ! other.engine.send(beat));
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
    CHECK(rig.engine.takes().applied != rig.engine.sent()); // sent, not taken yet
    CHECK(! rig.engine.editsApplied(rig.engine.takes().applied));
    rig.runUntil(9 * kFpb); // recorded from beat 4 to 8
    CHECK(rig.engine.takes().takes[0].state == engine::TakeState::Playing);
    CHECK(rig.engine.takes().applied == rig.engine.sent());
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

// A take asked for just before a bar and sent after it starts on that bar. Sent without its time, it waits for the next
void armedFromThePress()
{
    Rig rig;
    std::array<std::vector<float>, 2> buffers;
    rig.runUntil(4.3 * kFpb);
    for (int slot = 0; slot < 2; ++slot)
    {
        auto& buffer = buffers[static_cast<std::size_t>(slot)];
        buffer.resize(2 * static_cast<std::size_t>(rig.engine.takeCapacity()));
        engine::TakeCommand c;
        c.kind = engine::TakeCommand::Kind::Arm;
        c.slot = slot;
        c.buffer = buffer.data();
        c.capacity = rig.engine.takeCapacity();
        c.startNs = slot == 0 ? rig.ns(3.9 * kFpb) : 0;
        CHECK(rig.engine.send(c));
    }
    rig.runUntil(8.5 * kFpb);
    const auto takes = rig.engine.takes();
    CHECK(takes.takes[0].state == engine::TakeState::Playing); // beats 4 to 8
    CHECK(takes.takes[1].state == engine::TakeState::Recording);
}

// HOLD, then its drop: two pads swap on MAIN and its effect ends, all on the bar's own frame
void buildAndDrop()
{
    Rig rig;
    using Kind = engine::TakeCommand::Kind;
    const auto capacity = static_cast<std::uint32_t>(8 * kFpb);
    std::array<std::vector<float>, 2> buffers{std::vector<float>(2 * std::size_t{capacity}),
                                              std::vector<float>(2 * std::size_t{capacity})};
    rig.runUntil(kFpb / 2);
    send(rig, Kind::Arm, 0, &buffers[0], capacity);
    send(rig, Kind::Arm, 1, &buffers[1], capacity);
    rig.runUntil(9 * kFpb);
    rig.inputEnd = static_cast<std::int64_t>(rig.at);
    send(rig, Kind::Main, 0);
    rig.runUntil(17 * kFpb);
    engine::TakeCommand c;
    c.kind = Kind::MainFx;
    c.fx = engine::freshFx(engine::FxType::Wash);
    c.fx.value[engine::kFxAmount] = 100;
    c.fxOn = true;
    CHECK(rig.engine.send(c));
    const engine::FxSlot wash = c.fx;
    rig.runUntil(18 * kFpb);
    c = {};
    c.kind = Kind::Drop;
    c.fx = wash;
    c.pads = 3;
    CHECK(rig.engine.send(c));
    rig.runUntil(19.5 * kFpb);
    CHECK(rig.engine.takes().dropping);
    CHECK(rig.engine.takes().takes[0].stopWait && rig.engine.takes().takes[1].startWait);
    rig.runUntil(24 * kFpb);
    CHECK(! rig.engine.takes().dropping);
    CHECK(! rig.engine.takes().takes[0].onMain && rig.engine.takes().takes[1].onMain);
    // The takes are the same on both sides, and only the effect's space is not
    const auto space = [&rig](double from, double to)
    {
        float most = 0;
        for (auto i = static_cast<std::size_t>(from); i < static_cast<std::size_t>(to); ++i)
            most = std::max(most, std::fabs(rig.mainL[i] - rig.mainR[i]));
        return most;
    };
    const float plain = loudest(rig.mainL, 13 * kFpb, 16 * kFpb);
    CHECK(space(18 * kFpb, 19.9 * kFpb) > 0.01f);
    CHECK(space(20 * kFpb + 300, 21 * kFpb) < 0.001f); // no tail over the drop
    CHECK(loudest(rig.mainL, 20 * kFpb + 200, 21 * kFpb) > plain * 0.9f);
    // Off before the drop lands: it waits for it. On again: it goes on over the drop
    c = {};
    c.kind = Kind::MainFx;
    c.fx = wash;
    c.fxOn = true;
    CHECK(rig.engine.send(c));
    rig.runUntil(25 * kFpb);
    c.kind = Kind::Drop;
    c.fxOn = false;
    CHECK(rig.engine.send(c));
    c.kind = Kind::MainFx;
    CHECK(rig.engine.send(c));
    rig.runUntil(28 * kFpb);
    CHECK(space(26 * kFpb, 27.9 * kFpb) > 0.01f);
    rig.runUntil(29 * kFpb);
    CHECK(loudest(rig.mainL, 28 * kFpb + 200, 29 * kFpb) > plain * 0.9f);
    c.kind = Kind::Drop;
    CHECK(rig.engine.send(c));
    c.kind = Kind::MainFx;
    c.fxOn = true;
    CHECK(rig.engine.send(c));
    rig.runUntil(35 * kFpb);
    CHECK(! rig.engine.takes().dropping);
    CHECK(space(34 * kFpb, 35 * kFpb) > 0.01f);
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
        c.controls.filter = slot % 2 == 0 ? 12 : -12;
        CHECK(rig.engine.send(c));
    }
    rig.runUntil(24 * kFpb);
    // The replacements start with their knobs at rest: turned again. The input goes quiet, so what PHONES has is takes.
    for (int slot = 0; slot < 8; ++slot)
    {
        CHECK(rig.engine.takes().takes[static_cast<std::size_t>(slot)].id != first[static_cast<std::size_t>(slot)]);
        engine::TakeCommand c;
        c.kind = Kind::Controls;
        c.slot = slot;
        c.controls.cents = slot % 2 == 0 ? 1200 : -700;
        c.controls.filter = slot % 2 == 0 ? 12 : -12;
        CHECK(rig.engine.send(c));
    }
    rig.inputEnd = static_cast<std::int64_t>(rig.at);
    rig.runUntil(30 * kFpb);
    for (int slot = 0; slot < engine::kTakes; ++slot)
    {
        const engine::TakeInfo& t = rig.engine.takes().takes[static_cast<std::size_t>(slot)];
        CHECK(t.state == engine::TakeState::Playing);
        CHECK(t.onMain == (slot < 12));
        CHECK(slot < 8 ? t.id != first[static_cast<std::size_t>(slot)] : t.id != 0); // replaced, kept or retro
    }
    CHECK(loudest(rig.mainL, 25 * kFpb, 30 * kFpb) > 0.1f);
    CHECK(loudest(rig.phonesL, 25 * kFpb, 30 * kFpb) > 0.1f);
    bool finite = true;
    for (const auto* channel : {&rig.mainL, &rig.mainR, &rig.phonesL, &rig.phonesR})
        for (const float s : *channel)
            finite = finite && std::isfinite(s);
    CHECK(finite);
}
// A playing pad cut and cancelled again and again, under the real-time guard, some while the new take waits for its
// bar and some while it records: MAIN and PHONES are what they are with no cut at all.
void cancelledAgain()
{
    using Kind = engine::TakeCommand::Kind;
    Rig rig, reference;
    std::vector<float> first(2 * static_cast<std::size_t>(rig.engine.takeCapacity())), second(first.size());
    std::vector<float> referenceFirst(first.size());
    for (auto* r : {&rig, &reference})
    {
        r->runUntil(kFpb / 2);
        send(*r, Kind::Arm, 0, r == &rig ? &first : &referenceFirst, r->engine.takeCapacity());
        r->runUntil(9.5 * kFpb);
        send(*r, Kind::Main, 0);
        r->engine.setInputMonitor(true);
        r->runUntil(13 * kFpb); // on MAIN from beat 12
    }
    const auto played = rig.engine.takes().takes[0];
    CHECK(played.state == engine::TakeState::Playing && played.onMain);
    const std::size_t from = rig.mainL.size();
    int armed = 0, recording = 0;
    for (int i = 0; i < 40; ++i)
    {
        send(rig, Kind::Arm, 0, &second, rig.engine.takeCapacity());
        const int periods = 64 + i * 97 % 600; // from a fifth of a beat to almost two
        for (int k = 0; k < periods; ++k)
        {
            rig.period();
            reference.period();
        }
        const auto next = rig.engine.takes().takes[0].next;
        CHECK(next == engine::TakeState::Armed || next == engine::TakeState::Recording);
        armed += next == engine::TakeState::Armed;
        recording += next == engine::TakeState::Recording;
        send(rig, Kind::Cancel, 0);
        rig.period();
        reference.period();
    }
    rig.runUntil(rig.at + 8 * kFpb);
    reference.runUntil(reference.at + 8 * kFpb);
    CHECK(armed > 5 && recording > 5);
    const auto now = rig.engine.takes().takes[0];
    CHECK(now.state == engine::TakeState::Playing && now.id == played.id && now.onMain);
    CHECK(now.next == engine::TakeState::Empty);
    std::size_t apart = 0; // samples that differ, NaN included
    for (const auto out : {&Rig::mainL, &Rig::mainR, &Rig::phonesL, &Rig::phonesR})
        for (std::size_t i = from; i < (rig.*out).size(); ++i)
            apart += ! ((rig.*out)[i] == (reference.*out)[i]);
    CHECK(apart == 0);
    CHECK(loudest(rig.mainL, static_cast<double>(from), static_cast<double>(rig.mainL.size())) > 0.1f);
}

// Whether `v` holds the clicks of beats `from` to `to`, each at frame beat x kFpb + offset within `tolerance`:
// positive, at its beat's level in the bar times `gain` (but the first, which may fade in), starting and ending where
// a click does, and silent around them. Each beat is looked at from half a beat before its click to half a beat after.
bool clicksAt(const std::vector<float>& v, int from, int to, int offset, int tolerance, float gain = 1.0f)
{
    for (int beat = from; beat <= to; ++beat)
    {
        const double click = beat * kFpb + offset;
        const auto start = static_cast<std::size_t>(click - kFpb / 2), end = static_cast<std::size_t>(click + kFpb / 2);
        if (end > v.size())
            return false;
        float peak = 0.0f, low = 0.0f, outside = 0.0f;
        double first = 1e9, last = -1e9; // where it is heard, from the click's start
        for (std::size_t i = start; i < end; ++i)
        {
            const double d = static_cast<double>(i) - click;
            if (d >= -tolerance && d < kClickFrames + tolerance)
            {
                peak = std::max(peak, v[i]);
                low = std::min(low, v[i]);
                if (v[i] > 1e-3f)
                {
                    first = std::min(first, d);
                    last = d;
                }
            }
            else
                outside = std::max(outside, std::fabs(v[i]));
        }
        const float level = gain * kClicks[static_cast<std::size_t>(beat % 4)];
        if (low < -1e-4f || outside > 1e-4f || peak < 0.1f || (beat > from && std::fabs(peak - level) > 0.01f))
            return false;
        if (std::fabs(first) > tolerance || std::fabs(last - (kClickFrames - 1)) > tolerance)
            return false;
    }
    return true;
}

// The audio regression: clicks on the deck's beats at 44.1 kHz in periods of 64, with the unit's latencies. A take
// plays its clicks a round trip ahead of where the input brings them, minus the input's latency, so they are heard on
// the beat. PHONES play the same, held back to land with the input while the input monitor is on. The input goes quiet
// once the take is cut, so PHONES have only the take. It plays nowhere until it is launched. Copies
// of what came out, each wrong in one way, prove the check sees it.
void clicksLandOnTheBeat()
{
    constexpr int kInput = 64, kRoundTrip = 192, kTolerance = 4; // a launch fades in over kLaunchFadeFrames
    constexpr int kAhead = kInput - kRoundTrip;
    std::printf("engine_test: %s, %.0f Hz, period %d, latency %d/%d, tolerance %d frames\n", __VERSION__, kRate,
                kPeriod, kInput, kRoundTrip, kTolerance);
    Rig rig(kInput, kRoundTrip);
    rig.clicks = true;
    rig.inputEnd = static_cast<std::int64_t>(9 * kFpb);
    std::vector<float> buffer(2 * static_cast<std::size_t>(rig.engine.takeCapacity()));
    rig.runUntil(kFpb / 2);
    send(rig, engine::TakeCommand::Kind::Arm, 0, &buffer, rig.engine.takeCapacity());
    rig.runUntil(13 * kFpb); // recorded from beat 4 to 8
    send(rig, engine::TakeCommand::Kind::Main, 0);
    rig.runUntil(18.5 * kFpb); // on MAIN from beat 16
    rig.engine.setInputMonitor(true);
    rig.runUntil(24 * kFpb);

    CHECK(clicksAt(rig.phonesL, 16, 18, kAhead, kTolerance));
    CHECK(clicksAt(rig.phonesL, 19, 23, kInput, kTolerance));
    CHECK(loudest(rig.phonesL, 9 * kFpb, 16 * kFpb + kAhead - kTolerance) == 0.0f);
    CHECK(clicksAt(rig.mainL, 16, 23, kAhead, kTolerance));
    CHECK(loudest(rig.mainL, 0, 16 * kFpb + kAhead - kTolerance) == 0.0f);
    CHECK(loudest(rig.mainR, 0, static_cast<double>(rig.mainR.size())) == 0.0f);
    CHECK(loudest(rig.phonesR, 0, static_cast<double>(rig.phonesR.size())) == 0.0f);

    // Wrong by a period, a click twice, upside down, a beat late, at another gain or cut short: each is caught
    CHECK(! clicksAt(rig.phonesL, 19, 23, kInput - kPeriod, kTolerance));
    CHECK(! clicksAt(rig.mainL, 16, 23, kAhead + kPeriod, kTolerance));
    const auto wrong = [&](const std::vector<float>& v, auto change, int from, int to, int offset, float gain = 1.0f)
    {
        std::vector<float> copy = v;
        change(copy);
        return ! clicksAt(copy, from, to, offset, kTolerance, gain);
    };
    const auto twice = [](std::vector<float>& c)
    {
        for (std::size_t i = c.size() - 1; i >= kPeriod; --i)
            c[i] += c[i - kPeriod];
    };
    const auto inverted = [](std::vector<float>& c)
    {
        for (auto& s : c)
            s = -s;
    };
    const auto beatLate = [](std::vector<float>& c)
    {
        const auto fpb = static_cast<std::size_t>(kFpb);
        std::copy_backward(c.begin(), c.end() - static_cast<std::ptrdiff_t>(fpb), c.end());
        std::fill(c.begin(), c.begin() + static_cast<std::ptrdiff_t>(fpb), 0.0f);
    };
    const auto shorter = [](std::vector<float>& c) // each click cut to its first half
    {
        for (std::size_t i = 1; i < c.size(); ++i)
            if (c[i] != 0.0f && c[i - 1] == 0.0f)
                std::fill(c.begin() + static_cast<std::ptrdiff_t>(i + kClickFrames / 2),
                          c.begin() + static_cast<std::ptrdiff_t>(std::min(c.size(), i + kClickFrames)), 0.0f);
    };
    const auto quieter = [](std::vector<float>& c)
    {
        for (auto& s : c)
            s *= 0.9f;
    };
    CHECK(wrong(rig.mainL, twice, 16, 23, kAhead));
    CHECK(wrong(rig.mainL, inverted, 16, 23, kAhead));
    CHECK(wrong(rig.mainL, beatLate, 16, 23, kAhead));
    CHECK(wrong(rig.mainL, quieter, 16, 23, kAhead));
    CHECK(wrong(rig.mainL, shorter, 16, 23, kAhead));
    CHECK(wrong(rig.phonesL, twice, 19, 23, kInput));
    CHECK(wrong(rig.phonesL, quieter, 19, 23, kInput));
}
// Takes cut from inside Rephrase, with the unit's latencies: a take of MAIN while a take plays there, and a take of
// one take's sound, heard nowhere, at its LEVEL. Each plays its clicks on the beat as the take it was cut from does.
void resampledOnTheBeat()
{
    constexpr int kInput = 64, kRoundTrip = 192, kTolerance = 4;
    constexpr int kAhead = kInput - kRoundTrip;
    using K = engine::TakeCommand::Kind;
    const auto source = [](Rig& rig, int from)
    {
        engine::TakeCommand c;
        c.kind = K::Source;
        c.source = from;
        CHECK(rig.engine.send(c));
    };
    const auto capacity = [](Rig& rig) { return rig.engine.takeCapacity(); };
    const auto buffer = [&](Rig& rig) { return std::vector<float>(2 * static_cast<std::size_t>(capacity(rig))); };
    {
        Rig rig(kInput, kRoundTrip);
        rig.clicks = true;
        rig.inputEnd = static_cast<std::int64_t>(9 * kFpb);
        auto first = buffer(rig), second = buffer(rig);
        rig.runUntil(kFpb / 2);
        send(rig, K::Arm, 0, &first, capacity(rig)); // beats 4 to 8 of LINE IN
        rig.runUntil(13 * kFpb);
        send(rig, K::Main, 0); // on MAIN from beat 16
        rig.runUntil(17.5 * kFpb);
        source(rig, engine::kSourceMain);
        send(rig, K::Arm, 1, &second, capacity(rig)); // beats 20 to 24 of MAIN
        rig.runUntil(25.5 * kFpb);
        CHECK(rig.engine.takes().takes[1].state == engine::TakeState::Playing);
        send(rig, K::Main, 0); // the first leaves MAIN on beat 28 as the second comes on
        send(rig, K::Main, 1);
        rig.runUntil(36 * kFpb);
        CHECK(clicksAt(rig.mainL, 16, 27, kAhead, kTolerance));
        CHECK(clicksAt(rig.mainL, 28, 35, kAhead, kTolerance));
        CHECK(! clicksAt(rig.mainL, 28, 35, kAhead + kPeriod, kTolerance));
    }
    {
        Rig rig(kInput, kRoundTrip);
        rig.clicks = true;
        rig.inputEnd = static_cast<std::int64_t>(9 * kFpb);
        auto first = buffer(rig), second = buffer(rig);
        rig.runUntil(kFpb / 2);
        send(rig, K::Arm, 0, &first, capacity(rig));
        rig.runUntil(10 * kFpb);
        engine::TakeCommand level;
        level.kind = K::Controls;
        level.slot = 0;
        level.controls.level10 = -60;
        CHECK(rig.engine.send(level));
        source(rig, engine::kSourceTake + 0);         // the first take plays nowhere, and is recorded from
        send(rig, K::Arm, 1, &second, capacity(rig)); // beats 12 to 16 of its sound
        rig.runUntil(17.5 * kFpb);
        CHECK(loudest(rig.phonesL, 11 * kFpb, 16 * kFpb) == 0.0f);
        CHECK(loudest(rig.mainL, 11 * kFpb, 16 * kFpb) == 0.0f);
        CHECK(rig.engine.takes().takes[1].state == engine::TakeState::Playing);
        send(rig, K::Main, 1); // on MAIN from beat 20
        rig.runUntil(28 * kFpb);
        CHECK(loudest(rig.mainL, 0, 20 * kFpb + kAhead - kTolerance) == 0.0f);
        CHECK(clicksAt(rig.mainL, 20, 27, kAhead, kTolerance, engine::levelGain(-60)));
    }
}
// The input monitor plays the source, and its last bars can be kept: a take heard nowhere, then MAIN. LINE IN comes in
// all along, and is in neither.
void sourceInPhones()
{
    using K = engine::TakeCommand::Kind;
    for (const bool main : {false, true})
    {
        Rig rig;
        rig.clicks = true;
        std::vector<float> first(2 * rig.engine.takeCapacity()), second(first.size());
        rig.runUntil(kFpb / 2);
        send(rig, K::Arm, 0, &first, rig.engine.takeCapacity()); // beats 4 to 8 of LINE IN
        rig.engine.setPhonesTakes(false);                        // as in SAMPLING
        rig.runUntil(9.5 * kFpb);
        rig.clicks = false; // a tone on LINE IN from here on
        if (main)
            send(rig, K::Main, 0); // from beat 12
        engine::TakeCommand c;
        c.kind = K::Source;
        c.source = main ? engine::kSourceMain : engine::kSourceTake;
        CHECK(rig.engine.send(c));
        rig.runUntil(15.5 * kFpb);
        CHECK(loudest(rig.phonesL, 10 * kFpb, 15.5 * kFpb) == 0.0f); // the monitor is off
        rig.engine.setInputMonitor(true);
        rig.runUntil(24.5 * kFpb);
        CHECK(clicksAt(rig.phonesL, 16, 23, 0, 1));
        base::WaveColumn column;
        CHECK(rig.engine.popTakeColumn(column) == ! main);
        send(rig, K::Retro, 1, &second, rig.engine.takeCapacity()); // beats 20 to 24 of it
        rig.engine.setPhonesTakes(true);
        if (! main)
            send(rig, K::Main, 0); // both heard once, not twice
        rig.runUntil(32.5 * kFpb);
        CHECK(rig.engine.takes().takes[1].state == engine::TakeState::Playing);
        CHECK(clicksAt(rig.phonesL, 28, 31, 0, 1));
        send(rig, K::Main, 0); // off MAIN as the one that was kept comes on
        send(rig, K::Main, 1);
        rig.runUntil(44 * kFpb);
        CHECK(clicksAt(rig.mainL, 36, 43, 0, 1));
        if (! main) // off MAIN and out of SAMPLING, it is still heard
        {
            rig.runUntil(53.5 * kFpb);
            CHECK(loudest(rig.mainL, 48 * kFpb, 53 * kFpb) > 0.0f);
            send(rig, K::Main, 1);
            rig.runUntil(65.5 * kFpb);
            CHECK(loudest(rig.mainL, 60 * kFpb, 65 * kFpb) == 0.0f);
            CHECK(clicksAt(rig.phonesL, 60, 64, 0, 1));
        }
    }
}
// PHONES go round what MAIN or a take played, on the beat, then play it live again
void pastInPhones()
{
    using K = engine::TakeCommand::Kind;
    for (const bool main : {false, true})
    {
        Rig rig;
        rig.clicks = true;
        std::vector<float> first(2 * rig.engine.takeCapacity());
        rig.runUntil(kFpb / 2);
        send(rig, K::Arm, 0, &first, rig.engine.takeCapacity()); // beats 4 to 8 of LINE IN
        rig.engine.setPhonesTakes(false);
        rig.engine.setInputMonitor(true);
        rig.runUntil(9.5 * kFpb);
        if (main)
            send(rig, K::Main, 0); // from beat 12
        engine::TakeCommand c;
        c.kind = K::Source;
        c.source = main ? engine::kSourceMain : engine::kSourceTake;
        CHECK(rig.engine.send(c));
        rig.runUntil(20.5 * kFpb);
        c = {};
        c.kind = K::HearPast;
        c.startNs = rig.ns(17 * kFpb); // its second and third beats
        c.endNs = rig.ns(19 * kFpb);
        c.beatNs = rig.ns(19 * kFpb);
        CHECK(rig.engine.send(c));
        rig.runUntil(28.5 * kFpb);
        for (int beat = 22; beat < 28; ++beat)
        {
            const float want = kClicks[beat % 2 == 1 ? 1 : 2];
            const double at = beat * kFpb;
            // The fade where it comes round takes some of its first beat
            const float heard = loudest(rig.phonesL, at - 10, at + kFpb / 2);
            CHECK(beat % 2 == 1 ? heard <= want + 0.01f && heard > 0 : std::fabs(heard - want) < 0.01f);
            CHECK(loudest(rig.phonesL, at + kFpb / 2, at + kFpb - 10) == 0.0f);
        }
        c.startNs = c.endNs = 0;
        CHECK(rig.engine.send(c));
        rig.runUntil(36.5 * kFpb);
        CHECK(clicksAt(rig.phonesL, 29, 35, 0, 1)); // as it plays
        c.startNs = rig.ns(17 * kFpb);              // gone once the ring is past it
        c.endNs = rig.ns(19 * kFpb);
        CHECK(rig.engine.send(c));
        const double gone = 17 * kFpb + rig.engine.pastMs() * kRate / 1000;
        rig.runUntil(gone + 9 * kFpb);
        const int beat = static_cast<int>(gone / kFpb) + 2;
        CHECK(clicksAt(rig.phonesL, beat, beat + 5, 0, 1));
    }
}

// MAIN's effect: on MAIN, in PHONES and in a take of MAIN
void effectOnMain()
{
    using K = engine::TakeCommand::Kind;
    Rig rig;
    rig.clicks = true;
    rig.inputEnd = static_cast<std::int64_t>(9 * kFpb);
    const auto capacity = rig.engine.takeCapacity();
    std::vector<float> first(2 * static_cast<std::size_t>(capacity)), second(first.size());
    // Between the beats, where the clicks' echoes fall and nothing else does
    const auto echoes = [](const std::vector<float>& v, int beat)
    { return loudest(v, (beat + 0.7) * kFpb, (beat + 0.9) * kFpb); };
    rig.runUntil(kFpb / 2);
    send(rig, K::Arm, 0, &first, capacity);
    rig.runUntil(10 * kFpb);
    send(rig, K::Main, 0); // on MAIN from beat 12
    rig.runUntil(14 * kFpb);
    engine::TakeCommand fx;
    fx.kind = K::MainFx;
    fx.fx = engine::freshFx(engine::FxType::Echo); // 3/4 of a beat
    fx.fx.value[engine::kFxAmount] = 100;
    fx.fxOn = true;
    CHECK(rig.engine.send(fx));
    rig.runUntil(18 * kFpb);
    engine::TakeCommand source;
    source.kind = K::Source;
    source.source = engine::kSourceMain;
    CHECK(rig.engine.send(source));
    send(rig, K::Arm, 1, &second, capacity); // beats 20 to 24 of MAIN
    rig.runUntil(25 * kFpb);
    CHECK(echoes(rig.mainL, 13) < 0.001f && echoes(rig.mainL, 17) > 0.05f);
    CHECK(echoes(rig.phonesL, 13) < 0.001f && echoes(rig.phonesL, 17) > 0.05f);
    CHECK(rig.engine.takes().takes[1].state == engine::TakeState::Playing);
    fx.fxOn = false;
    CHECK(rig.engine.send(fx));
    send(rig, K::Main, 0); // off MAIN on beat 28, and the take of MAIN on it with its echoes
    rig.runUntil(26 * kFpb);
    send(rig, K::Main, 1);
    rig.runUntil(44 * kFpb);
    CHECK(echoes(rig.mainL, 41) > 0.05f);
}

// MAIN's loop goes round the beat that just played, under its effect, and gives way whole to a snapshot, a drop and
// STOP
void loopOnMain()
{
    using K = engine::TakeCommand::Kind;
    Rig rig;
    rig.clicks = true;
    rig.inputEnd = static_cast<std::int64_t>(9 * kFpb);
    const auto capacity = rig.engine.takeCapacity();
    std::vector<float> buffer(2 * static_cast<std::size_t>(capacity));
    const auto click = [&rig](int beat) { return loudest(rig.mainL, (beat - 0.1) * kFpb, (beat + 0.1) * kFpb); };
    const auto loops = [&](int beat, std::size_t level) { return std::fabs(click(beat) - kClicks[level]) < 0.01f; };
    const auto loop = [&rig](engine::LoopSpec to)
    {
        engine::TakeCommand c;
        c.kind = K::Loop;
        c.loop = to;
        CHECK(rig.engine.send(c));
    };
    rig.runUntil(kFpb / 2);
    send(rig, K::Arm, 0, &buffer, capacity);
    rig.runUntil(10 * kFpb);
    send(rig, K::Main, 0); // on MAIN from beat 12
    rig.runUntil(18.5 * kFpb);
    loop({8, 40}); // the second beat of the bar
    rig.runUntil(20.5 * kFpb);
    CHECK(loops(17, 1) && loops(18, 2) && loops(19, 1) && loops(20, 1));
    CHECK((rig.engine.takes().loop.spec == engine::LoopSpec{8, 40})); // MAIN started on beat 12
    // A snapshot with a loop of its own: beats 3 and 4 of the bar that starts on beat 24
    engine::TakeCommand go;
    go.kind = K::SwitchGo;
    go.setLoop = true;
    go.loop = {16, 16};
    CHECK(rig.engine.send(go));
    rig.runUntil(31.5 * kFpb);
    CHECK(loops(23, 1) && loops(24, 0) && loops(25, 1) && loops(26, 2) && loops(27, 3) && loops(28, 2) && loops(29, 3));
    // Cancelled before its bar, it leaves the loop too. With no pad in it there would be nothing to cancel
    engine::TakeCommand pad;
    pad.kind = K::Switch;
    pad.pad.main = true;
    CHECK(rig.engine.send(pad));
    go.loop = {};
    CHECK(rig.engine.send(go));
    send(rig, K::SwitchCancel, 0);
    // One that says nothing of the loop leaves it
    go.setLoop = false;
    CHECK(rig.engine.send(go));
    rig.runUntil(34.5 * kFpb);
    CHECK(loops(32, 2) && loops(33, 3) && rig.engine.takes().switchCancels == 1);
    send(rig, K::Drop, 0);
    rig.runUntil(38.5 * kFpb);
    CHECK(loops(35, 3) && loops(36, 0) && loops(37, 1) && ! rig.engine.takes().loop.spec.on());
    loop({8, 8}); // beat 37's
    send(rig, K::Stop, 0);
    rig.runUntil(42 * kFpb);
    CHECK(loops(39, 1) && click(40) < 0.01f && ! rig.engine.takes().loop.spec.on());
}
// MAIN's loop is let go on the next bar. Changed or asked for again before it, it stays. One that still waits for its
// OUT goes at once.
void loopLetsGo()
{
    using K = engine::TakeCommand::Kind;
    Rig rig;
    rig.clicks = true;
    rig.inputEnd = static_cast<std::int64_t>(9 * kFpb);
    const auto capacity = rig.engine.takeCapacity();
    std::vector<float> buffer(2 * static_cast<std::size_t>(capacity));
    const auto loops = [&rig](int beat, std::size_t level)
    { return std::fabs(loudest(rig.mainL, (beat - 0.1) * kFpb, (beat + 0.1) * kFpb) - kClicks[level]) < 0.01f; };
    const auto loop = [&rig](engine::LoopSpec to)
    {
        engine::TakeCommand c;
        c.kind = K::Loop;
        c.loop = to;
        CHECK(rig.engine.send(c));
    };
    const auto now = [&rig] { return rig.engine.takes(); };
    rig.runUntil(kFpb / 2);
    send(rig, K::Arm, 0, &buffer, capacity);
    rig.runUntil(10 * kFpb);
    send(rig, K::Main, 0); // on MAIN from beat 12
    rig.runUntil(18.5 * kFpb);
    loop({8, 40}); // the second beat of the bar
    rig.runUntil(21 * kFpb);
    loop({});
    rig.runUntil(21.5 * kFpb);
    CHECK(now().loop.spec.on() && now().loopLeaves && std::fabs(now().loopBeats - 2.5f) < 0.1f);
    loop({8, 40}); // kept
    rig.runUntil(26.5 * kFpb);
    CHECK(! now().loopLeaves && now().loopBeats < 0 && loops(22, 1) && loops(24, 1) && loops(26, 1));
    loop({});
    rig.runUntil(31.5 * kFpb);
    CHECK(loops(27, 1) && loops(28, 0) && loops(29, 1) && loops(30, 2) && loops(31, 3));
    CHECK(! now().loop.spec.on() && ! now().loopLeaves);
    loop({32, 0}); // the next round's first bar
    rig.runUntil(31.7 * kFpb);
    CHECK(now().loop.waits);
    loop({});
    rig.runUntil(31.9 * kFpb);
    CHECK(! now().loop.spec.on() && ! now().loopLeaves);
}

// The loop goes on once every take under it stopped: MAIN is still heard, so letting go waits for its bar, and CUE
// leaves the room on it whatever starts in PHONES.
void loopOutlivesItsTakes()
{
    using K = engine::TakeCommand::Kind;
    for (const bool cue : {false, true})
    {
        Rig rig;
        rig.clicks = true;
        rig.inputEnd = static_cast<std::int64_t>(9 * kFpb);
        const auto capacity = rig.engine.takeCapacity();
        std::vector<float> buffer(2 * static_cast<std::size_t>(capacity));
        const auto heard = [&rig](int beat)
        { return loudest(rig.mainL, (beat - 0.1) * kFpb, (beat + 0.1) * kFpb) > 0.05f; };
        const auto loop = [&rig](engine::LoopSpec to)
        {
            engine::TakeCommand c;
            c.kind = K::Loop;
            c.loop = to;
            CHECK(rig.engine.send(c));
        };
        rig.runUntil(kFpb / 2);
        send(rig, K::Arm, 0, &buffer, capacity);
        rig.runUntil(10 * kFpb);
        CHECK(! rig.engine.takes().sounds);
        send(rig, K::Main, 0); // on MAIN from beat 12
        rig.runUntil(18.5 * kFpb);
        loop({8, 40});
        send(rig, K::Main, 0); // off it from beat 20
        rig.runUntil(25 * kFpb);
        CHECK(rig.engine.takes().sounds && rig.engine.beat().playing && heard(22) && heard(24));
        if (cue)
        {
            send(rig, K::Cue, 0);
            rig.runUntil(29 * kFpb);
            CHECK(rig.engine.takes().cue == engine::CueState::On);
            send(rig, K::Stop, 0); // in PHONES alone
            rig.runUntil(35 * kFpb);
            CHECK(rig.engine.takes().sounds && rig.engine.beat().playing && heard(33) && heard(34));
            continue;
        }
        loop({});
        rig.runUntil(25.5 * kFpb);
        CHECK(rig.engine.takes().loop.spec.on() && rig.engine.takes().loopLeaves);
        rig.runUntil(31.5 * kFpb);
        CHECK(heard(27) && ! heard(29) && ! rig.engine.takes().sounds && ! rig.engine.beat().playing);
    }
}

// With no take left under it, PLAY pauses the loop and STOP waits for the bar, undone by PLAY and at once the second
// time
void loopAloneOnTheKeys()
{
    using K = engine::TakeCommand::Kind;
    Rig rig;
    rig.clicks = true;
    rig.inputEnd = static_cast<std::int64_t>(9 * kFpb);
    const auto capacity = rig.engine.takeCapacity();
    std::vector<float> buffer(2 * static_cast<std::size_t>(capacity));
    const auto heard = [&rig](int beat)
    { return loudest(rig.mainL, (beat - 0.1) * kFpb, (beat + 0.1) * kFpb) > 0.05f; };
    const auto loop = [&rig](engine::LoopSpec to)
    {
        engine::TakeCommand c;
        c.kind = K::Loop;
        c.loop = to;
        CHECK(rig.engine.send(c));
    };
    rig.runUntil(kFpb / 2);
    send(rig, K::Arm, 0, &buffer, capacity);
    rig.runUntil(10 * kFpb);
    send(rig, K::Main, 0); // on MAIN from beat 12
    rig.runUntil(18.5 * kFpb);
    loop({8, 40});
    send(rig, K::Main, 0); // off it from beat 20
    rig.runUntil(21.5 * kFpb);
    CHECK(rig.engine.takes().sounds && heard(21));
    send(rig, K::Play, 0);
    rig.runUntil(24.5 * kFpb);
    CHECK(! rig.engine.takes().sounds && ! heard(23) && ! heard(24));
    send(rig, K::Play, 0);
    rig.runUntil(25.5 * kFpb);
    CHECK(rig.engine.takes().sounds && heard(25));
    send(rig, K::Stop, 0);
    rig.runUntil(26.5 * kFpb);
    CHECK(rig.engine.takes().stopping && heard(26));
    send(rig, K::Play, 0); // undone
    rig.runUntil(29.5 * kFpb);
    CHECK(! rig.engine.takes().stopping && rig.engine.takes().loop.spec.on() && heard(29));
    send(rig, K::Stop, 0);
    rig.runUntil(33.5 * kFpb);
    CHECK(! rig.engine.takes().sounds && ! rig.engine.takes().loop.spec.on());
    CHECK(heard(30) && heard(31) && ! heard(33));

    send(rig, K::Main, 0); // from beat 36
    rig.runUntil(38.5 * kFpb);
    loop({8, 8});
    send(rig, K::Main, 0); // off it from beat 40
    rig.runUntil(41.5 * kFpb);
    CHECK(heard(41));
    send(rig, K::Stop, 0);
    send(rig, K::Stop, 0);
    rig.runUntil(43.5 * kFpb);
    CHECK(! rig.engine.takes().sounds && ! heard(42) && ! heard(43));
}

// A take cut from MAIN while it loops: as long as the loop and from its first beat, with the unit's latencies. One of
// less than a beat leaves the length and the grid to the knobs.
void loopIntoTake()
{
    using K = engine::TakeCommand::Kind;
    Rig rig(64, 192);
    rig.clicks = true;
    rig.inputEnd = static_cast<std::int64_t>(9 * kFpb);
    const auto capacity = rig.engine.takeCapacity();
    std::array<std::vector<float>, 5> buffers;
    for (auto& b : buffers)
        b.resize(2 * static_cast<std::size_t>(capacity));
    const auto command = [&rig](K kind, auto&& set)
    {
        engine::TakeCommand c;
        c.kind = kind;
        set(c);
        CHECK(rig.engine.send(c));
    };
    const auto arm = [&](int slot) { send(rig, K::Arm, slot, &buffers[static_cast<std::size_t>(slot)], capacity); };
    const auto take = [&rig](std::size_t slot) { return rig.engine.takes().takes[slot]; };
    rig.runUntil(kFpb / 2);
    arm(0);
    rig.runUntil(10 * kFpb);
    send(rig, K::Main, 0); // on MAIN from beat 12
    command(K::Source, [](auto& c) { c.source = engine::kSourceMain; });
    rig.runUntil(16.5 * kFpb);
    command(K::Loop, [](auto& c) { c.loop = {16, 8}; }); // beats 13 and 14
    rig.runUntil(31.5 * kFpb);
    CHECK(rig.engine.takes().loop.spec.on() && ! rig.engine.takes().loop.waits);
    arm(1); // from beat 33, the second of a bar
    rig.runUntil(35.5 * kFpb);
    CHECK(take(1).state == engine::TakeState::Playing && take(1).beats == 2);
    const auto level = [&](int beat)
    {
        const auto& b = buffers[1];
        float m = 0;
        for (auto i = static_cast<std::size_t>(beat * kFpb); i < static_cast<std::size_t>((beat + 0.1) * kFpb); ++i)
            m = std::max({m, std::fabs(b[2 * i]), std::fabs(b[2 * i + 1])});
        return m;
    };
    CHECK(std::fabs(level(0) - kClicks[1]) < 0.02f && std::fabs(level(1) - kClicks[2]) < 0.02f);
    command(K::Loop, [](auto& c) { c.loop = {4, 8}; }); // half a beat
    arm(2);
    rig.runUntil(41.5 * kFpb);
    CHECK(take(2).state == engine::TakeState::Playing && take(2).beats == 4);
}

// CUE: MAIN goes on with the sequence it played, and what is done meanwhile is heard in PHONES alone. Off, MAIN has it
// from the bar. It waits for the sequence to have played whole, and either wait is undone by asking again.
void cue()
{
    using K = engine::TakeCommand::Kind;
    using Cue = engine::CueState;
    Rig rig;
    rig.clicks = true;
    rig.inputEnd = static_cast<std::int64_t>(9 * kFpb);
    const auto capacity = rig.engine.takeCapacity();
    std::vector<float> buffer(2 * static_cast<std::size_t>(capacity));
    const auto level = [&](const std::vector<float>& v, int beat)
    { return loudest(v, (beat - 0.1) * kFpb, (beat + 0.1) * kFpb); };
    const auto plays = [&](const std::vector<float>& v, int from, int to, float gain = 1.0f)
    {
        bool all = true;
        for (int beat = from; beat <= to; ++beat)
            all = all && std::fabs(level(v, beat) - gain * kClicks[static_cast<std::size_t>(beat % 4)]) < 0.01f;
        return all;
    };
    const auto state = [&rig] { return rig.engine.takes().cue; };
    rig.runUntil(kFpb / 2);
    send(rig, K::Arm, 0, &buffer, capacity);
    rig.runUntil(10 * kFpb);
    send(rig, K::Main, 0); // on MAIN from beat 12
    rig.runUntil(13.5 * kFpb);
    send(rig, K::Cue, 0); // its bar has not played whole
    rig.runUntil(14 * kFpb);
    CHECK(state() == Cue::Waits && rig.engine.takes().cueBeats > 1.5f && rig.engine.takes().cueBeats < 2.6f);
    send(rig, K::Cue, 0); // undone
    rig.runUntil(18.5 * kFpb);
    CHECK(state() == Cue::Off && rig.engine.takes().cueBeats < 0);
    send(rig, K::Cue, 0); // whole now: at once
    rig.runUntil(18.6 * kFpb);
    CHECK(state() == Cue::On);

    // Quieter, and STOP: in PHONES alone. MAIN goes on
    engine::TakeCommand quiet;
    quiet.kind = K::Controls;
    quiet.controls.level10 = -60;
    CHECK(rig.engine.send(quiet));
    rig.runUntil(26.5 * kFpb);
    CHECK(plays(rig.mainL, 14, 26));
    CHECK(plays(rig.phonesL, 14, 18) && plays(rig.phonesL, 20, 26, engine::levelGain(-60)));
    send(rig, K::Stop, 0);
    rig.runUntil(34.5 * kFpb);
    CHECK(plays(rig.mainL, 27, 34) && level(rig.phonesL, 30) == 0.0f && level(rig.phonesL, 33) == 0.0f);
    send(rig, K::Play, 0); // from beat 36
    rig.runUntil(41.5 * kFpb);

    // Off, undone before the bar, then for good: on beat 48
    send(rig, K::Cue, 0);
    rig.runUntil(42 * kFpb);
    CHECK(state() == Cue::Leaves && rig.engine.takes().cueBeats > 1 && rig.engine.takes().cueBeats < 2.6f);
    send(rig, K::Cue, 0);
    rig.runUntil(45.5 * kFpb);
    CHECK(state() == Cue::On);
    send(rig, K::Cue, 0); // about to end again, and the pads go back to what MAIN plays: it stays on
    engine::TakeCommand back;
    back.kind = K::SwitchGo;
    back.keepCue = true;
    CHECK(rig.engine.send(back));
    rig.runUntil(45.6 * kFpb);
    CHECK(state() == Cue::On);
    send(rig, K::Cue, 0);
    rig.runUntil(54.5 * kFpb);
    CHECK(state() == Cue::Off);
    CHECK(plays(rig.mainL, 35, 47) && plays(rig.mainL, 49, 54, engine::levelGain(-60)));
    CHECK(plays(rig.phonesL, 37, 47, engine::levelGain(-60)) && plays(rig.phonesL, 49, 54, engine::levelGain(-60)));

    // With nothing on MAIN for a bar it turns on at once, and MAIN stays silent
    send(rig, K::Stop, 0);
    rig.runUntil(61 * kFpb);
    send(rig, K::Cue, 0);
    rig.runUntil(61.5 * kFpb);
    CHECK(state() == Cue::On);
    send(rig, K::Main, 0);
    rig.runUntil(70.5 * kFpb);
    CHECK(loudest(rig.mainL, 57 * kFpb, 70 * kFpb) == 0.0f && plays(rig.phonesL, 65, 70, engine::levelGain(-60)));
}

// STOP in the cue silences PHONES, and once it is silent another one ends the cue: MAIN stops on the bar
void stopEndsCue()
{
    using K = engine::TakeCommand::Kind;
    using Cue = engine::CueState;
    Rig rig;
    rig.clicks = true;
    rig.inputEnd = static_cast<std::int64_t>(9 * kFpb);
    const auto capacity = rig.engine.takeCapacity();
    std::vector<float> buffer(2 * static_cast<std::size_t>(capacity));
    const auto state = [&rig] { return rig.engine.takes().cue; };
    const auto heard = [](const std::vector<float>& v, int beat)
    { return loudest(v, (beat - 0.1) * kFpb, (beat + 0.1) * kFpb) > 0.01f; };
    rig.runUntil(kFpb / 2);
    send(rig, K::Arm, 0, &buffer, capacity);
    rig.runUntil(10 * kFpb);
    send(rig, K::Main, 0); // on MAIN from beat 12
    rig.runUntil(17.5 * kFpb);
    send(rig, K::Cue, 0);
    rig.runUntil(18.5 * kFpb);
    send(rig, K::Stop, 0); // PHONES stops on beat 20
    rig.runUntil(19 * kFpb);
    send(rig, K::Stop, 0); // at once
    rig.runUntil(22.5 * kFpb);
    CHECK(state() == Cue::On && heard(rig.mainL, 22) && ! heard(rig.phonesL, 21));
    send(rig, K::Main, 0); // a launch that waits is all that this one calls off
    rig.runUntil(23 * kFpb);
    send(rig, K::Stop, 0);
    rig.runUntil(25.5 * kFpb);
    CHECK(state() == Cue::On && ! heard(rig.phonesL, 25));
    engine::TakeCommand keep;
    keep.kind = K::Stop;
    keep.keepCue = true;
    CHECK(rig.engine.send(keep));
    rig.runUntil(26 * kFpb);
    CHECK(state() == Cue::On);
    send(rig, K::Stop, 0); // MAIN goes on up to beat 28
    rig.runUntil(26.5 * kFpb);
    CHECK(state() == Cue::Leaves);
    rig.runUntil(34.5 * kFpb);
    CHECK(state() == Cue::Off && heard(rig.mainL, 27) && ! heard(rig.mainL, 29) && ! heard(rig.mainL, 33));
    send(rig, K::Play, 0); // what the first STOP stopped, on MAIN again
    rig.runUntil(38.5 * kFpb);
    CHECK(heard(rig.mainL, 37));
}

// CUE QUANTIZE off: what is asked for in the cue is heard in PHONES at once, and from the bar on it is to the sample
// what it is when it waits. MAIN goes on, and the end of the cue still waits.
void cueAtOnce()
{
    using K = engine::TakeCommand::Kind;
    using Cue = engine::CueState;
    const auto run = [](bool quantize, int launchBeats)
    {
        auto rig = std::make_unique<Rig>();
        rig->clicks = true;
        rig->inputEnd = static_cast<std::int64_t>(9 * kFpb);
        const auto capacity = rig->engine.takeCapacity();
        std::vector<float> buffer(2 * static_cast<std::size_t>(capacity));
        const auto command = [&rig](K kind, auto&& set)
        {
            engine::TakeCommand c;
            c.kind = kind;
            set(c);
            CHECK(rig->engine.send(c));
        };
        const auto heard = [&rig](double beat)
        { return loudest(rig->phonesL, (beat - 0.1) * kFpb, (beat + 0.1) * kFpb) > 0.01f; };
        rig->runUntil(kFpb / 2);
        command(K::Settings,
                [&](auto& c)
                {
                    c.cueQuantize = quantize;
                    c.launchBeats = launchBeats;
                });
        send(*rig, K::Arm, 0, &buffer, capacity);
        rig->runUntil(10 * kFpb);
        send(*rig, K::Main, 0); // MAIN waits for its boundary, 12 or 16, whatever the setting
        rig->runUntil(10.5 * kFpb);
        CHECK(rig->engine.takes().takes[0].startWait);
        rig->runUntil(21.5 * kFpb);
        send(*rig, K::Cue, 0);
        rig->runUntil(22.5 * kFpb);
        CHECK(rig->engine.takes().cue == Cue::On);
        send(*rig, K::Stop, 0); // by beat 24 or 32
        rig->runUntil(34.4 * kFpb);
        CHECK(heard(23) == quantize && ! heard(33));
        send(*rig, K::Main, 0); // its top on beat 36 or 48
        rig->runUntil(35.5 * kFpb);
        CHECK(heard(35) != quantize && rig->engine.takes().takes[0].startWait == quantize);
        rig->runUntil(50.4 * kFpb);
        command(K::SwitchGo, // a snapshot's loop: its round starts on beat 52 or 64
                [](auto& c)
                {
                    c.setLoop = true;
                    c.loop = {16, 16};
                });
        rig->runUntil(65.4 * kFpb);
        send(*rig, K::Cue, 0);
        rig->runUntil(65.5 * kFpb);
        CHECK(rig->engine.takes().cue == Cue::Leaves);
        rig->runUntil(84 * kFpb);
        CHECK(rig->engine.takes().cue == Cue::Off);
        return rig;
    };
    for (const int launchBeats : {4, 16})
    {
        const auto waits = run(true, launchBeats), now = run(false, launchBeats);
        const auto same = [](const std::vector<float>& a, const std::vector<float>& b, double from, double to)
        {
            float off = 0;
            for (auto i = static_cast<std::size_t>(from * kFpb); i < static_cast<std::size_t>(to * kFpb); ++i)
                off = std::max(off, std::fabs(a[i] - b[i]));
            return off < 1e-4f;
        };
        CHECK(same(waits->mainL, now->mainL, 0, 83));
        CHECK(same(waits->phonesL, now->phonesL, launchBeats == 4 ? 36.1 : 48.1, 83));
    }
}

// The beat the MIDI sync follows: MAIN's place as it is heard, the round trip and all, and again from the top at a
// new start
void beatOfMain()
{
    constexpr int kInput = 100, kRoundTrip = 356;
    Rig rig(kInput, kRoundTrip);
    CHECK(rig.engine.beat().nsPerBeat == 0 && ! rig.engine.beat().playing);
    rig.runUntil(6.3 * kFpb);
    const auto& p = rig.engine.beat();
    CHECK(! p.playing && std::fabs(p.nsPerBeat - 0.5e9) < 1e3);
    // The next frame is heard once it has gone through the output, and the deck is there by then
    CHECK(std::llabs(p.atNs - rig.ns(static_cast<double>(rig.at) + kRoundTrip - kInput)) < 50'000);
    const double deck = static_cast<double>(p.atNs - rig.ns(0)) * 1e-9 * kRate / kFpb;
    const double off = std::fmod(p.beat - deck + 32, 1.0);
    CHECK(std::min(off, 1 - off) < 0.001);
    std::vector<float> buffer(2 * static_cast<std::size_t>(rig.engine.takeCapacity()));
    send(rig, engine::TakeCommand::Kind::Arm, 0, &buffer, rig.engine.takeCapacity());
    rig.runUntil(14 * kFpb); // recorded from beat 8 to 12
    send(rig, engine::TakeCommand::Kind::Main, 0);
    while (! rig.engine.beat().playing && static_cast<double>(rig.at) < 20 * kFpb)
        rig.period();
    // MAIN is known to play before it is heard, and its round starts there, on beat 16
    const auto& q = rig.engine.beat();
    CHECK(q.playing);
    const double top = static_cast<double>(q.atNs) - q.beat * q.nsPerBeat;
    CHECK(std::fabs(top - static_cast<double>(rig.ns(16 * kFpb))) < 100'000);
    CHECK(top > static_cast<double>(rig.ns(static_cast<double>(rig.at))));
}
} // namespace

int main()
{
    guardCatchesAllocation();
    monitorInPhones();
    editsApplied();
    takeOnMain();
    buildAndDrop();
    everyTakeAtOnce();
    cancelledAgain();
    armedFromThePress();
    clicksLandOnTheBeat();
    resampledOnTheBeat();
    sourceInPhones();
    pastInPhones();
    effectOnMain();
    loopOnMain();
    loopLetsGo();
    loopOutlivesItsTakes();
    loopAloneOnTheKeys();
    loopIntoTake();
    cue();
    stopEndsCue();
    cueAtOnce();
    beatOfMain();
    if (failures != 0)
        return 1;
    std::printf("engine_test: ok\n");
    return 0;
}
