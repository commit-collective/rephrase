// Host tests of DIRECT (scripts/host-tests.sh): which stretches of a track a take is cut from (app/DirectCut.h), and
// the worker that reads them (app/TrackReader.h), on a track written to a file here.
#undef NDEBUG
#include "app/DirectCut.h"
#include "app/TrackReader.h"
#include "base/os/Fpu.h"

#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <thread>
#include <vector>

// Its real one needs CMSIS, for the unit's processor: a floating-point mode this test does not need
void base::os::setDenormalsFlushToZero(bool) noexcept {}

namespace
{
constexpr int kRate = 44100;
constexpr double kLongest = 32 * 60000.0 / 70;

// 64 beats at 120 BPM from 100 ms on
std::vector<prolink::GridBeat> grid()
{
    std::vector<prolink::GridBeat> g;
    for (std::uint32_t i = 0; i < 64; ++i)
        g.push_back({100 + 500 * i, 12000, static_cast<std::uint8_t>(i % 4 + 1)});
    return g;
}

// The deck was on beat `beat` at 1000 ms, at its own tempo
engine::Grid deck(std::uint32_t beat)
{
    engine::Grid g;
    g.valid = true;
    g.anchor = {1000, static_cast<int>((beat - 1) % 4) + 1, beat};
    g.framesPerBeat = 480; // a little fast: the take is the track's own time all the same
    return g;
}

bool near(double a, double b)
{
    return std::fabs(a - b) < 1e-6;
}

void cuts()
{
    const auto g = grid();
    // Armed on beat 6: the next bar is beat 9
    auto cut = app::directCut(deck(6), 1010, 4, 8, false, g, kLongest);
    assert(cut && cut->beats == 8 && cut->stretches.size() == 1);
    assert(near(cut->stretches[0].fromMs, 100 + 8 * 500) && near(cut->lengthMs(), 4000));
    assert(cut->startOf(1, kRate) == 4 * kRate);
    // The beats that ended on beat 5
    cut = app::directCut(deck(6), 1010, 4, 4, true, g, kLongest);
    assert(cut && near(cut->stretches[0].fromMs, 100) && near(cut->stretches[0].toMs, 2100));
    // Those it played, one after the other: twice round a loop of two. None when one of them is not known
    const std::uint32_t round[] = {5, 6, 5, 6};
    cut = app::cutOf(round, g, kLongest);
    assert(cut && cut->beats == 4 && cut->stretches.size() == 2 && near(cut->lengthMs(), 2000));
    assert(near(cut->stretches[1].fromMs, 100 + 4 * 500) && near(cut->stretches[1].toMs, 100 + 6 * 500));
    const std::uint32_t unknown[] = {5, 0, 7, 8};
    assert(! app::cutOf(unknown, g, kLongest));
    // A length of its own on a deck that loops 4 beats from beat 5: it starts on the bar and has the loop's rounds
    cut = app::directCut(deck(6), 1010, 4, 8, false, g, kLongest, 4, 5);
    assert(cut && cut->beats == 8 && cut->stretches.size() == 2 && near(cut->stretches[0].fromMs, 100 + 4 * 500));
    // More beats than the track had before that
    assert(! app::directCut(deck(6), 1010, 4, 8, true, g, kLongest));
    // Past the analysed beats it goes on at the last tempo
    cut = app::directCut(deck(61), 1000, 4, 8, false, g, kLongest);
    assert(cut && near(cut->lengthMs(), 4000));
    // A place in the track that is not known, no beats, no analysis, too long
    auto lost = deck(6);
    lost.anchor.trackBeat = 0;
    assert(! app::directCut(lost, 1010, 4, 8, false, g, kLongest));
    lost.valid = false;
    assert(! app::directCut(lost, 1010, 4, 8, false, g, kLongest));
    assert(! app::directCut(deck(6), 1010, 4, 8, false, {}, kLongest));
    assert(! app::directCut(deck(6), 1010, 4, 32, false, g, 15000));

    // A loop of 4 beats from beat 9: a take of 4 is the loop, whatever beat it is on
    auto looped = deck(10);
    looped.loopBeats = 4;
    looped.loopFirst = 9;
    cut = app::directCut(looped, 1010, 4, 4, false, g, kLongest);
    assert(cut && cut->stretches.size() == 1 && near(cut->stretches[0].fromMs, 4100));
    cut = app::directCut(looped, 1010, 4, 4, true, g, kLongest);
    assert(cut && cut->stretches.size() == 1 && near(cut->stretches[0].fromMs, 4100));
    // A loop of one beat: a take of 4 goes round it four times
    looped = deck(9);
    looped.loopBeats = 1;
    looped.loopFirst = 9;
    cut = app::directCut(looped, 1010, 1, 4, false, g, kLongest);
    assert(cut && cut->stretches.size() == 4 && near(cut->lengthMs(), 2000));
    for (const auto& s : cut->stretches)
        assert(near(s.fromMs, 4100) && near(s.toMs, 4600));
}

// Each part's end runs on into the next one's start
// A stretch the seam would not fit in
void damaged()
{
    auto bad = grid();
    for (std::size_t i = 0; i < bad.size(); ++i)
        bad[i].timeMs = static_cast<std::uint32_t>(i / 4);
    assert(! app::directCut(deck(6), 1010, 4, 8, false, bad, kLongest));
}

void joins()
{
    app::DirectCut cut;
    cut.beats = 2;
    cut.stretches = {{0, 10}, {0, 10}};
    const std::size_t half = cut.startOf(1, kRate), seam = static_cast<std::size_t>(engine::kSeamFrames);
    std::vector<float> audio(2 * cut.startOf(2, kRate), 0.0f), tails(4 * seam);
    std::fill_n(tails.begin(), 2 * seam, 0.25f);
    std::fill(tails.begin() + static_cast<std::ptrdiff_t>(2 * seam), tails.end(), 0.5f);
    app::joinStretches(cut, kRate, audio, tails);
    assert(audio[0] == 0.5f && audio[2 * half] == 0.25f);
    assert(audio[2 * seam] == 0 && audio[2 * (half + seam)] == 0);
}

// A slow ramp up and down: every place in it is its own
float at(std::int64_t frame)
{
    return static_cast<float>(frame) / (40.0f * kRate);
}

void writeWav(const std::string& path)
{
    const std::uint32_t frames = 34 * kRate;
    std::vector<char> f;
    const auto text = [&](const char* s) { f.insert(f.end(), s, s + 4); };
    const auto number = [&](std::uint32_t v, int bytes)
    {
        for (int i = 0; i < bytes; ++i)
            f.push_back(static_cast<char>(v >> (8 * i) & 0xFF));
    };
    text("RIFF"), number(36 + 4 * frames, 4), text("WAVE"), text("fmt "), number(16, 4), number(1, 2), number(2, 2);
    number(kRate, 4), number(4 * kRate, 4), number(4, 2), number(16, 2), text("data"), number(4 * frames, 4);
    for (std::uint32_t i = 0; i < frames; ++i)
        for (int c = 0; c < 2; ++c)
            number(static_cast<std::uint16_t>(std::lround(at(i) * 32767)), 2);
    std::ofstream(path, std::ios::binary).write(f.data(), static_cast<std::streamsize>(f.size()));
}

app::TrackReader::Result result(app::TrackReader& reader)
{
    app::TrackReader::Result r;
    for (int i = 0; i < 1000; ++i)
    {
        if (reader.popResult(r))
            return r;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(! "a result comes");
    return r;
}

void reads(const std::string& folder)
{
    using State = app::TrackReader::State;
    const std::string path = folder + "/direct_cut_test.wav";
    writeWav(path);
    auto wave = std::make_shared<prolink::TrackWave>();
    wave->grid = grid();
    wave->file = path;
    wave->local = true;
    app::TrackReader::Track track;
    track.key = {{169, 254, 1, 2}, 3, 7};
    track.wave = wave;
    app::TrackReader reader(base::threads::unitThreadMap());
    assert(reader.state(track) == State::Unknown);
    // The input's and those of the other decks, one of which does not open
    app::TrackReader::Track second = track, lost = track;
    second.key.id = 8;
    lost.key.id = 9;
    auto nowhere = std::make_shared<prolink::TrackWave>(*wave);
    nowhere->file = folder + "/nothing.wav";
    lost.wave = nowhere;
    reader.prepare({track, lost, second});
    for (int i = 0; i < 1000 && reader.state(second) == State::Unknown; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    assert(reader.state(track) == State::Ready && reader.state(second) == State::Ready);
    assert(reader.state(lost) == State::Failed);
    // A track that was on no deck gives way to the next ones, and those on a deck stay open
    std::vector<app::TrackReader::Track> decks{track};
    for (std::uint32_t id = 20; id < 24; ++id)
    {
        decks.push_back(track);
        decks.back().key.id = id;
    }
    reader.prepare(decks);
    for (int i = 0; i < 1000 && reader.state(decks.back()) == State::Unknown; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    for (const auto& d : decks)
        assert(reader.state(d) == State::Ready);
    assert(reader.state(second) == State::Unknown);

    const auto cut = app::directCut(deck(6), 1010, 4, 8, false, wave->grid, kLongest);
    reader.read({11, track, *cut, kRate});
    const auto whole = result(reader);
    assert(whole.ticket == 11 && whole.error.empty() && whole.audio.size() == 2 * 4 * kRate);
    const std::int64_t from = 41 * kRate / 10;
    for (std::size_t i = engine::kSeamFrames; i < 4 * kRate; i += 997)
        assert(std::fabs(whole.audio[2 * i] - 0.5f * at(from + static_cast<std::int64_t>(i))) < 1e-3f);
    assert(std::fabs(whole.audio[0] - 0.5f * at(from + 4 * kRate)) < 1e-3f); // what followed the end

    // A part of it for PHONES, at the same place
    engine::TrackSound sound;
    sound.prepare();
    app::TrackReader::Feed feed{track, 5, 4100, 5100, &sound};
    reader.feed(feed);
    for (int i = 0; i < 1000 && (sound.range().id != 5 || sound.range().to < 51 * kRate / 10); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    assert(sound.range().id == 5 && sound.range().from == from && sound.range().to >= 51 * kRate / 10);
    sound.place({5, 0, 4100, 1, 0, 0});
    std::vector<float> l(2000), r(2000);
    sound.process(l.data(), r.data(), 2000, 0, 1e9 / kRate);
    for (std::size_t i = 200; i < 2000; i += 97)
        assert(std::fabs(l[i] - 0.5f * at(from + static_cast<std::int64_t>(i))) < 2e-3f);
    reader.feed({});
    reader.prepare({});
    assert(std::remove(path.c_str()) == 0);

    // Another drive in its slot, whose track has the same key and is not there
    auto gone = std::make_shared<prolink::TrackWave>(*wave);
    gone->file = folder + "/nothing.wav";
    track.wave = gone;
    reader.read({12, track, *cut, kRate});
    const auto none = result(reader);
    assert(none.ticket == 12 && none.audio.empty() && ! none.error.empty());
    assert(reader.state(track) == State::Failed);
}
} // namespace

int main(int, char** argv)
{
    const std::string self = argv[0];
    cuts();
    damaged();
    joins();
    reads(self.substr(0, self.find_last_of('/')));
    std::puts("direct cut: ok");
    return 0;
}
