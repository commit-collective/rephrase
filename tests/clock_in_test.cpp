// The beats of a MIDI clock that comes in (app/ClockIn.h)
#include "app/ClockIn.h"

#include <cmath>
#include <cstdio>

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
    } while (false)

using app::ClockIn;
constexpr std::uint8_t kStart = 0xFA, kContinue = 0xFB, kStop = 0xFC;

bool near(double a, double b, double by)
{
    return std::fabs(a - b) < by;
}

// A device: its pulses at a tempo, each off by up to `unevenMs`
struct Device
{
    ClockIn& in;
    double ms = 0; // the next pulse
    double bpm = 120;
    double unevenMs = 0;
    int port = 0;
    unsigned seed = 1;

    void say(std::uint8_t status) { in.message(std::array{status}, port, ms - 1); }
    double pulses(int n) // when the last one came
    {
        for (int i = 0; i < n; ++i)
        {
            seed = seed * 1103515245u + 12345u;
            const double off = (static_cast<double>(seed >> 16 & 0x7FFF) / 0x7FFF * 2 - 1) * unevenMs;
            in.message(std::array<std::uint8_t, 1>{0xF8}, port, ms + off);
            ms += 60000.0 / bpm / ClockIn::kPulses;
        }
        return ms - 60000.0 / bpm / ClockIn::kPulses;
    }
};

void start() // the first pulse after Start is beat 1
{
    ClockIn in;
    Device d{in, 1000};
    CHECK(! in.beat(1000));
    d.say(kStart);
    d.pulses(12);
    CHECK(! in.beat(d.ms));
    d.pulses(1);
    auto b = in.beat(d.ms);
    CHECK(b && near(b->beatMs, 1000, 0.01) && b->barBeat == 1 && b->trackBeat == 1 && b->bpm == 120);
    d.pulses(24 * 5);
    b = in.beat(d.ms);
    CHECK(b && near(b->beatMs, 3500, 0.01) && b->barBeat == 2 && b->trackBeat == 6);
}

void uneven() // pulses up to 2 ms off give a steady tempo and beat
{
    ClockIn in;
    Device d{in, 0, 174, 2};
    d.say(kStart);
    d.pulses(24 * 8);
    for (int beat = 8; beat < 200; ++beat)
    {
        d.pulses(24);
        const auto b = in.beat(d.ms);
        CHECK(b && b->bpm == 174 && near(b->beatMs, beat * 60000.0 / 174, 1) && b->trackBeat == beat + 1u);
    }
}

void turnedALittle() // half a BPM more: the beats stay within 3 ms
{
    ClockIn in;
    Device d{in, 0, 120, 0.5};
    d.pulses(24 * 16);
    d.bpm = 120.5;
    const double from = d.ms;
    for (int beat = 1; beat <= 24; ++beat)
    {
        d.pulses(24);
        CHECK(near(in.beat(d.ms)->beatMs, from + (beat - 1) * 60000.0 / 120.5, 3));
    }
    CHECK(near(in.beat(d.ms)->bpm, 120.5, 0.05));
}

void heldUp() // a few pulses come late together, at any place in the beat: the tempo stays
{
    for (int first = 0; first < 24; ++first)
    {
        ClockIn in;
        const double pulse = 60000.0 / 130 / 24;
        in.message(std::array<std::uint8_t, 1>{0xFA}, 0, 0);
        for (int k = 0; k < 24 * 12; ++k)
        {
            const int held = k - 24 * 8 - first;
            const double late = held >= 0 && held < 4 ? (4 - held) * pulse : 0;
            in.message(std::array<std::uint8_t, 1>{0xF8}, 0, k * pulse + late);
            if (k >= 24 * 8)
                CHECK(near(in.beat(k * pulse + late)->bpm, 130, 1));
        }
    }
}

void between() // a tempo between two whole ones
{
    ClockIn in;
    Device d{in, 0, 127.4};
    d.pulses(24 * 8);
    CHECK(near(in.beat(d.ms)->bpm, 127.4, 0.03));
}

void turned() // another tempo is there within two beats
{
    ClockIn in;
    Device d{in, 0, 120, 0.5};
    d.pulses(24 * 8);
    d.bpm = 140;
    const double from = d.ms;
    d.pulses(24 * 2 + 1);
    const auto b = in.beat(d.ms);
    CHECK(b && near(b->bpm, 140, 0.5) && near(b->beatMs, from + 2 * 60000.0 / 140, 1.5));
}

void startAgain() // Start between two pulses: beat 1 is at the next one, at the tempo known
{
    ClockIn in;
    Device d{in, 0, 120};
    d.pulses(24 * 6 + 7);
    d.ms += 9;
    d.say(kStart);
    const double at = d.pulses(1);
    const auto b = in.beat(at);
    CHECK(b && near(b->beatMs, at, 0.01) && b->trackBeat == 1 && b->bpm == 120);
    d.pulses(24 * 4);
    CHECK(near(in.beat(d.ms)->beatMs, at + 2000, 0.01) && in.beat(d.ms)->barBeat == 1);
}

void goesOn() // Continue goes on where Stop was, or from the song position
{
    ClockIn in;
    Device d{in, 0, 120};
    d.say(kStart);
    d.pulses(24 * 6);
    d.say(kStop);
    d.pulses(24 * 3); // most devices keep the clock running
    CHECK(in.beat(d.ms)->trackBeat == 9);
    d.say(kContinue);
    d.pulses(1);
    CHECK(in.beat(d.ms)->trackBeat == 7);
    d.say(kStop);
    in.message(std::array<std::uint8_t, 3>{0xF2, 40, 0}, 0, d.ms - 1); // ten beats in
    d.say(kContinue);
    d.pulses(1);
    CHECK(in.beat(d.ms)->trackBeat == 11 && in.beat(d.ms)->barBeat == 3);
}

void ends() // half a second without a pulse
{
    ClockIn in;
    Device d{in, 0, 120};
    const double last = d.pulses(24 * 4);
    CHECK(in.beat(last + 499) && ! in.beat(last + 501));
    d.ms = last + 5000;
    d.pulses(5);
    CHECK(! in.beat(d.ms));
}

void onePort() // a second device's clock changes nothing until the first one's ends
{
    ClockIn in;
    Device d{in, 0, 120}, other{in, 3, 90};
    other.port = 1;
    for (int i = 0; i < 24 * 6; ++i)
    {
        d.pulses(1);
        if (other.ms < d.ms)
            other.pulses(1);
    }
    CHECK(in.beat(d.ms)->bpm == 120);
    other.ms = d.ms + 1000;
    other.pulses(24 * 2);
    CHECK(in.beat(other.ms)->bpm == 90);
}

void others() // the messages that are no clock, and a tempo out of reach
{
    ClockIn in;
    in.message({}, 0, 0);
    in.message(std::array<std::uint8_t, 3>{0x90, 60, 100}, 0, 0);
    in.message(std::array<std::uint8_t, 1>{0xFE}, 0, 0);
    CHECK(! in.beat(1));
    Device d{in, 1000, 20};
    d.pulses(24 * 4);
    CHECK(! in.beat(d.ms));
}
} // namespace

int main()
{
    start();
    uneven();
    turnedALittle();
    heldUp();
    between();
    turned();
    startAgain();
    goesOn();
    ends();
    onePort();
    others();
    if (failures == 0)
        std::printf("clock in: all passed\n");
    return failures == 0 ? 0 : 1;
}
