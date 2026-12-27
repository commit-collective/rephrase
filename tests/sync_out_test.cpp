// What a device gets to keep time with MAIN (midi/SyncOut.h): the clock, start and stop, and the beats of the round.
#include "midi/SyncOut.h"

#include <algorithm>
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

constexpr std::int64_t kBeat = 480'000'000, kPulse = kBeat / 24; // 125 BPM
constexpr std::int64_t kPeriod = 1'451'247;                      // the engine says where MAIN is this often
constexpr std::int64_t kAhead = 14'000'000;                      // and this long before it is heard
constexpr std::int64_t kLook = 5'000'000;                        // the sender looks at least this often

struct Sent
{
    std::int64_t ns;
    std::uint8_t byte;
};

// MAIN and a device: time runs, the sender wakes when it asked to
struct Rig
{
    midi::SyncOut sync;
    std::int64_t now = 1'000'000'000, origin = now; // where the round started
    std::int64_t playFrom = INT64_MAX, playTo = INT64_MAX;
    std::int64_t landAt = INT64_MAX; // a snapshot starts the round again there
    std::int64_t pull = 0;           // the engine's clock corrects itself, back and forth
    bool beats = true, stalled = false;
    base::BeatPoint point;
    std::vector<Sent> sent;

    void publish(std::int64_t at)
    {
        const std::int64_t heard = at / kPeriod * kPeriod + kAhead;
        const std::int64_t from = heard >= landAt ? landAt : origin;
        point.atNs = heard + (at / kPeriod % 2 == 0 ? pull : -pull);
        point.beat = static_cast<double>((heard - from) % (16 * kBeat)) / kBeat;
        point.nsPerBeat = kBeat;
        point.playing = heard >= playFrom && heard < playTo;
    }
    void run(std::int64_t until)
    {
        while (now < until)
        {
            if (! stalled)
                publish(now);
            const auto out = sync.step(point, now, beats);
            for (const auto b : out.message())
                sent.push_back({now, b});
            now += out.nextNs > 0 ? std::min(out.nextNs, kLook) : 50'000'000;
        }
    }
    int count(std::uint8_t byte) const
    {
        int n = 0;
        for (const auto& s : sent)
            n += s.byte == byte ? 1 : 0;
        return n;
    }
    // The notes, each with its time
    std::vector<Sent> notes() const
    {
        std::vector<Sent> out;
        for (std::size_t i = 0; i + 1 < sent.size(); ++i)
            if (sent[i].byte == 0x9F)
                out.push_back({sent[i].ns, sent[i + 1].byte});
        return out;
    }
};

bool on(std::int64_t at, std::int64_t beat)
{
    return at >= beat - 200'000 && at < beat + 200'000;
}

void clockAndStart()
{
    Rig rig;
    const auto t0 = rig.origin;
    rig.playFrom = t0 + 4 * kBeat;
    rig.origin = rig.playFrom - 16 * kBeat; // MAIN's round starts with it
    rig.run(t0 + 4 * kBeat - kPulse / 2);
    CHECK(rig.count(0xF8) >= 94 && rig.count(0xF8) <= 96); // the clock runs, and nothing else
    CHECK(rig.sent.size() == static_cast<std::size_t>(rig.count(0xF8)));
    rig.sent.clear();
    rig.run(rig.playFrom + 32 * kBeat + kPulse / 2);
    // The first beat heard: start, its pulse, the round's length and its note, in this order
    const std::vector<std::uint8_t> first{0xFA, 0xF8, 0xBF, 103, 16, 0x9F, 0, 100};
    CHECK(rig.sent.size() > first.size());
    for (std::size_t i = 0; i < first.size() && i < rig.sent.size(); ++i)
        CHECK(rig.sent[i].byte == first[i] && on(rig.sent[i].ns, rig.playFrom));
    CHECK(rig.count(0xF8) == 32 * 24 + 1 && rig.count(0xFA) == 1 && rig.count(0xFC) == 0);
    const auto notes = rig.notes();
    CHECK(notes.size() == 33);
    for (std::size_t i = 0; i < notes.size(); ++i)
        CHECK(notes[i].byte == i % 16 && on(notes[i].ns, rig.playFrom + static_cast<std::int64_t>(i) * kBeat));
    CHECK(rig.count(0xBF) == 3 && rig.count(0x8F) == 32); // each note ends
}

// A corrected clock sends no pulse and no beat twice
void clockPulled()
{
    Rig rig;
    rig.pull = 300'000;
    rig.playFrom = rig.origin;
    rig.run(rig.origin + 40 * kBeat + kPulse / 2);
    CHECK(rig.count(0xF8) >= 40 * 24 - 1 && rig.count(0xF8) <= 40 * 24 + 1);
    CHECK(rig.notes().size() >= 40 && rig.notes().size() <= 41);
}

// A snapshot starts the round again on its bar: note 0 there, and the pulses go on evenly
void roundAgain()
{
    Rig rig;
    rig.playFrom = rig.origin + 4 * kBeat;
    rig.landAt = rig.origin + 8 * kBeat;
    rig.run(rig.landAt + 2 * kBeat + kPulse / 2);
    const auto notes = rig.notes();
    CHECK(notes.size() == 7);
    if (notes.size() == 7)
    {
        CHECK(notes[0].byte == 4 && notes[3].byte == 7);
        CHECK(notes[4].byte == 0 && on(notes[4].ns, rig.landAt) && notes[6].byte == 2);
    }
    CHECK(rig.count(0xF8) >= 10 * 24 - 1 && rig.count(0xF8) <= 10 * 24 + 1 && rig.count(0xFA) == 1);
}

void stopAndAgain()
{
    Rig rig;
    rig.playFrom = rig.origin + 4 * kBeat;
    rig.playTo = rig.origin + 6 * kBeat + kBeat / 4; // paused
    rig.run(rig.origin + 8 * kBeat + kBeat / 3);
    CHECK(rig.count(0xFA) == 1 && rig.count(0xFC) == 1 && rig.notes().size() == 3);
    CHECK(rig.count(0x8F) == 3); // no note is left on
    CHECK(rig.count(0xF8) >= 8 * 24 + 7);
    // Again in the middle of a beat: it starts on the next one, with that beat's note
    rig.sent.clear();
    rig.playFrom = rig.now;
    rig.playTo = INT64_MAX;
    rig.run(rig.origin + 10 * kBeat + kPulse / 2);
    CHECK(rig.count(0xFA) == 1 && rig.notes().size() == 2 && rig.notes()[0].byte == 9);
    // Without the beats, the clock alone
    rig.sent.clear();
    rig.beats = false;
    rig.run(rig.origin + 14 * kBeat);
    CHECK(rig.notes().empty() && rig.count(0xBF) == 0 && rig.count(0xF8) >= 94);
    // The audio stops: so does the device
    rig.sent.clear();
    rig.stalled = true;
    rig.run(rig.origin + 20 * kBeat);
    CHECK(rig.count(0xFC) == 1 && rig.count(0xF8) < 30);
}
} // namespace

int main()
{
    clockAndStart();
    clockPulled();
    roundAgain();
    stopAndAgain();
    midi::SyncOut idle; // no tempo yet
    CHECK(idle.step({}, 1, true).size == 0 && idle.stop().size == 0);
    if (failures != 0)
        return 1;
    std::printf("sync_out_test: ok\n");
    return 0;
}
