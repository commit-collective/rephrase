// A benchmark of the takes' sound work (scripts/bench.sh): the cases of the unit's stress run, timed period by period.
// Sixteen takes of eight beats cut from a deck at 88 BPM, played under a master at 127 BPM, so every take is read about
// 1.44 times as fast. Periods of 64 frames at 44.1 kHz, as on the DJS-1000.
//
// It prints each case's mean, p99 and longest period, and the p99 as a share of the period's 1451 us. The host's times
// compare one build with another, not with the unit. `--case NAME` runs one case and prints a hash of every sample of
// MAIN and PHONES instead, to compare the output of two builds. `--periods N` sets how many.
#include "engine/BeatGrid.h"
#include "engine/CaptureRing.h"
#include "engine/Takes.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

namespace
{
constexpr double kRate = 44100;
constexpr double kDeckFpb = kRate * 60 / 88;    // the input deck, at 88 BPM
constexpr double kMasterFpb = kRate * 60 / 127; // the master, at 127 BPM
constexpr int kPeriod = 64;
constexpr double kBudgetUs = kPeriod * 1e6 / kRate;
constexpr int kSlots = 16;
constexpr int kMovingPeriods = 4608; // about 6.7 s: every knob of the moving case there and back, and its last launches
constexpr std::uint32_t kTakeFrames = 44100 * 8;

// What one case sets on each take
struct Case
{
    const char* name;
    const char* what;
    int heard;     // the takes on MAIN, from slot 0. The rest are in no output
    int pitched;   // of those heard, the ones with PITCH turned, from slot 0
    int filter;    // FILTER on the heard takes
    bool synced;   // the master at the input deck's tempo, so the takes play at their own speed
    bool moving;   // a take's controls or outputs change every few periods
    int split = 0; // of those heard, the ones with a stem off, from slot 0
};

constexpr Case kCases[] = {
    {"quiet", "16 recorded, none heard", 0, 0, 0, false, false},
    {"four", "16 recorded, 4 heard", 4, 0, 0, false, false},
    {"synced", "16 heard, the master in sync", 16, 0, 0, true, false},
    {"all", "16 heard", 16, 0, 0, false, false},
    {"filtered", "16 heard, filtered", 16, 0, 8, false, false},
    {"pitched", "16 heard, 13 pitched", 16, 13, 0, false, false},
    {"stress", "16 heard, 13 pitched, filtered", 16, 13, 8, false, false},
    {"moving", "8 heard, the knobs turning", 8, 0, 0, true, true},
    {"stems4", "4 heard, a stem off each", 4, 0, 0, false, false, 4},
    {"stems16", "16 heard, a stem off each", 16, 0, 0, false, false, 16},
    {"worst", "16 heard, 13 pitched, stems off", 16, 13, 8, false, false, 16},
};

// A deck's music made here, the same on every run: a kick on each beat over a tone and a little noise, with another
// tone on each side
struct Deck
{
    std::uint32_t noise = 1;
    void sample(std::uint64_t f, float& l, float& r)
    {
        const double t = static_cast<double>(f) / kRate;
        const double inBeat = std::fmod(static_cast<double>(f), kDeckFpb) / kRate;
        const double kick = std::exp(-inBeat * 30) * std::sin(2 * M_PI * 55 * inBeat);
        noise = noise * 1664525u + 1013904223u;
        const double hiss = (static_cast<double>(noise >> 8) / 16777216.0 - 0.5) * 0.05;
        const double both = 0.5 * kick + 0.2 * std::sin(2 * M_PI * 220 * t) + hiss;
        l = static_cast<float>(both + 0.1 * std::sin(2 * M_PI * 331 * t));
        r = static_cast<float>(both + 0.1 * std::sin(2 * M_PI * 497 * t));
    }
};

engine::Grid grid(std::uint64_t end, double fpb, int deck)
{
    const double beat = std::floor(static_cast<double>(end) / fpb);
    engine::Grid g;
    g.valid = true;
    g.deck = deck;
    g.framesPerBeat = fpb;
    g.anchor.frame = beat * fpb;
    g.anchor.barBeat = static_cast<int>(static_cast<long>(beat) % 4) + 1;
    g.anchor.trackBeat = static_cast<std::uint32_t>(beat) + 1;
    g.packetNs = static_cast<std::int64_t>(g.anchor.frame * 1e9 / kRate) + 1;
    g.track = 1;
    return g;
}

struct Bench
{
    std::vector<float> storage = std::vector<float>(2 * 44100 * 40);
    std::vector<std::vector<float>> takes, stems;
    engine::CaptureRing ring;
    double masterFpb = kMasterFpb;
    engine::TakeBank bank;
    Deck deck;
    engine::TakeControls knobs[kSlots]{};
    std::uint64_t at = 0;
    std::vector<float> l = std::vector<float>(kPeriod), r = std::vector<float>(kPeriod);
    std::vector<float> ml = std::vector<float>(kPeriod), mr = std::vector<float>(kPeriod);
    std::vector<float> pl = std::vector<float>(kPeriod), pr = std::vector<float>(kPeriod);

    Bench()
    {
        ring.attach(storage.data(), 44100 * 40);
        engine::TakeSettings s;
        s.lengthBeats = 8;
        s.learnLength = false;
        bank.setSettings(s);
        takes.assign(kSlots, std::vector<float>(2 * kTakeFrames));
    }
    void period()
    {
        for (std::size_t i = 0; i < kPeriod; ++i)
            deck.sample(at + i, l[i], r[i]);
        for (auto* out : {&ml, &mr, &pl, &pr})
            std::fill(out->begin(), out->end(), 0.0f);
        ring.write(l.data(), r.data(), kPeriod);
        const auto end = at + kPeriod;
        bank.setGrid(grid(end, kDeckFpb, 3));
        bank.setMasterGrid(grid(end, masterFpb, 1));
        bank.startPeriod();
        bank.process(ring, at, kPeriod, ml.data(), mr.data(), pl.data(), pr.data());
        at = end;
    }
    void run(int periods)
    {
        for (int i = 0; i < periods; ++i)
            period();
        for (engine::TakeEvent e; bank.popEvent(e);)
        {
        }
    }
    // The moving case: every 40 periods one take turns a knob or goes in or out of an output, in turn
    void move(int period)
    {
        if (period % 40 != 0)
            return;
        const int n = period / 40, s = n % 8;
        auto& k = knobs[s];
        switch (n / 8 % 6)
        {
        case 0:
            k.cents = k.cents == 0 ? 700 - 200 * s : 0;
            break;
        case 1:
            k.filter = k.filter == 0 ? (s % 2 == 0 ? 9 : -9) : 0;
            break;
        case 2:
            k.position = k.position == 0 ? 1000 + 333 * s : 0;
            break;
        case 3:
            k.level10 = k.level10 == 0 ? -60 : 0;
            break;
        case 4:
            bank.togglePhones(s);
            return;
        default:
            bank.toggleMain(s);
            return;
        }
        bank.setControls(s, k);
    }
    // The take's stems: a quarter of it each, in a buffer of its own
    void split(int s)
    {
        const auto length = static_cast<std::size_t>(bank.length(s));
        const auto& take = takes[static_cast<std::size_t>(s)];
        auto& out = stems.emplace_back(engine::kStemChannels * length);
        for (std::size_t i = 0; i < out.size(); ++i)
            out[i] = 0.25f * take[2 * (i / engine::kStemChannels) + i % 2];
        const auto id = bank.info(s).id;
        bank.rebind(s, id, takes[static_cast<std::size_t>(s)].data(), out.data());
    }
    // Sixteen takes cut from the deck's last bars, each set as the case says and launched on the master's next bar
    bool setUp(const Case& c)
    {
        masterFpb = c.synced ? kDeckFpb : kMasterFpb;
        run(static_cast<int>(12 * kDeckFpb / kPeriod));
        for (int s = 0; s < kSlots; ++s)
            if (! bank.retro(s, takes[static_cast<std::size_t>(s)].data(), kTakeFrames, ring))
                return false;
        run(static_cast<int>(2 * kRate / kPeriod)); // the copies, a share each period
        for (int s = 0; s < kSlots; ++s)
        {
            if (bank.info(s).state != engine::TakeState::Playing)
                return false;
            const bool heard = s < c.heard;
            engine::TakeControls k;
            if (heard && s < c.pitched)
                k.cents = (s % 2 == 0 ? 1 : -1) * (300 + 100 * s); // up and down, none the same
            if (heard)
                k.filter = c.filter;
            if (s < c.split)
            {
                k.stems = engine::kAllStems & ~engine::stemBit(engine::Stem::Vocals);
                split(s);
            }
            knobs[s] = k;
            bank.setControls(s, k);
            bank.togglePhones(s); // a retro take starts in the headphones: out of them
            if (heard)
                bank.toggleMain(s);
        }
        run(static_cast<int>(4 * masterFpb / kPeriod) + 2); // the next bar, and the smoothing settled
        for (int s = 0; s < c.heard; ++s)
            if (! bank.info(s).onMain)
                return false;
        return true;
    }
};

double percentile(std::vector<double> v, double p)
{
    std::sort(v.begin(), v.end());
    return v[std::min(v.size() - 1, static_cast<std::size_t>(p * static_cast<double>(v.size())))];
}

int runCase(const Case& c, int periods, bool timed)
{
    auto b = std::make_unique<Bench>();
    if (! b->setUp(c))
    {
        std::printf("%-9s set-up failed\n", c.name);
        return 1;
    }
    std::vector<double> us;
    us.reserve(static_cast<std::size_t>(periods));
    std::uint64_t hash = 14695981039346656037u; // FNV-1a, a word at a time, over every sample of MAIN and PHONES
    for (int i = 0; i < periods; ++i)
    {
        if (c.moving)
            b->move(i);
        const auto from = std::chrono::steady_clock::now();
        b->period();
        const auto to = std::chrono::steady_clock::now();
        us.push_back(std::chrono::duration<double, std::micro>(to - from).count());
        if (! timed)
            for (const auto* out : {&b->ml, &b->mr, &b->pl, &b->pr})
                for (const float v : *out)
                {
                    std::uint32_t bits;
                    std::memcpy(&bits, &v, sizeof bits);
                    hash = (hash ^ bits) * 1099511628211u;
                }
    }
    // Every knob and output of the moving case there and back, the last launches on MAIN done
    if (c.moving && periods >= kMovingPeriods)
        for (int s = 0; s < c.heard; ++s)
            if (const auto info = b->bank.info(s); ! info.onMain || info.startWait || info.stopWait || info.inPhones)
            {
                std::printf("%-9s take %d not back where it started\n", c.name, s + 1);
                return 1;
            }
    if (! timed)
    {
        std::printf("%-9s %d periods, out %016llx\n", c.name, periods, static_cast<unsigned long long>(hash));
        return 0;
    }
    double mean = 0;
    for (const double u : us)
        mean += u;
    mean /= static_cast<double>(us.size());
    const double p99 = percentile(us, 0.99);
    const double most = *std::max_element(us.begin(), us.end());
    std::printf("%-9s %-32s mean %6.1f us  p99 %6.1f us  max %7.1f us  p99 %5.1f%% of the period\n", c.name, c.what,
                mean, p99, most, 100 * p99 / kBudgetUs);
    return 0;
}
} // namespace

int main(int argc, char** argv)
{
    const char* only = nullptr;
    int periods = kMovingPeriods;
    for (int i = 1; i + 1 < argc; i += 2)
    {
        if (std::strcmp(argv[i], "--case") == 0)
            only = argv[i + 1];
        else if (std::strcmp(argv[i], "--periods") == 0)
            periods = std::atoi(argv[i + 1]);
    }
    int failed = 0;
    for (const auto& c : kCases)
        if (only == nullptr || std::strcmp(only, c.name) == 0)
            failed += runCase(c, periods, only == nullptr);
    return failed == 0 ? 0 : 1;
}
