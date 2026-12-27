// The arrangement's WAV file (app/MixFile.h): where it is cut, its sizes, and what stays when it is given up
#include "app/MixFile.h"
#include "app/SessionFile.h"
#include "base/os/Fpu.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>

void base::os::setDenormalsFlushToZero(bool) noexcept {}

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

constexpr std::uint32_t kRate = 44100;
constexpr double kFramesPerBeat = 22050; // 120 BPM

// The engine's blocks: each sample says which beat it is on
struct Source
{
    std::uint64_t frame = 0;
    double startBeat = 0;
    engine::MixBlock next()
    {
        engine::MixBlock b;
        b.first = frame;
        b.frames = engine::MixBlock::kFrames;
        b.perFrame = 1.0 / kFramesPerBeat;
        // As the engine gives it: right within a bar only
        b.beat = std::fmod(startBeat + static_cast<double>(frame) * b.perFrame, 4.0);
        for (int i = 0; i < b.frames; ++i)
        {
            const auto beat = static_cast<int>(
                startBeat + static_cast<double>(frame + static_cast<std::uint64_t>(i)) * b.perFrame + 1e-6);
            b.samples[static_cast<std::size_t>(2 * i)] = static_cast<float>(beat) / 100.0f;
            b.samples[static_cast<std::size_t>(2 * i + 1)] = -2.0f; // too loud
        }
        frame += static_cast<std::uint64_t>(b.frames);
        return b;
    }
    double now() const { return startBeat + static_cast<double>(frame) / kFramesPerBeat; }
};

std::optional<app::MixFile::Outcome> outcome(app::MixFile& mix)
{
    for (int i = 0; i < 500; ++i)
    {
        if (auto r = mix.update())
            return r;
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }
    return std::nullopt;
}

std::string bytesOf(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

int sampleAt(const std::string& wav, std::size_t frame, int side)
{
    std::uint32_t v = 0;
    std::memcpy(&v, wav.data() + 44 + 6 * frame + 3 * static_cast<std::size_t>(side), 3);
    return static_cast<int>(v << 8) >> 8;
}

void whole(const std::string& folder, app::FileWriter& files)
{
    std::filesystem::create_directories(folder);
    std::ofstream(folder + "/0007.wav") << "x";
    app::MixFile mix(folder, files, kRate);
    Source from{1000, 5.3};
    mix.start(8, 8); // two bars from the next one, the UI late by up to a beat
    CHECK(mix.share() == 0);
    for (int i = 0; mix.running() && i < 100000; ++i)
    {
        const auto b = from.next();
        mix.add(b, from.now() + (i % 3) * 0.4);
        CHECK(! mix.update());
    }
    const auto r = outcome(mix);
    CHECK(r && r->name == "0008.wav" && r->error.empty());
    CHECK(mix.share() < 0);
    const auto wav = bytesOf(folder + "/0008.wav");
    const std::size_t frames = 8 * 22050;
    CHECK(wav.size() == 44 + 6 * frames);
    CHECK(wav.compare(0, 44, app::mixHeader(static_cast<std::uint32_t>(frames), kRate)) == 0);
    if (wav.size() == 44 + 6 * frames)
    {
        const auto left = [&](std::size_t frame) { return std::lround(sampleAt(wav, frame, 0) / 8388607.0 * 100); };
        CHECK(left(1) == 8 && left(22048) == 8 && left(22052) == 9 && left(frames - 2) == 15);
        CHECK(sampleAt(wav, 5, 1) == -8388607);
    }
    CHECK(! std::filesystem::exists(folder + "/0008.wav.new"));
}

void givenUp(const std::string& folder, app::FileWriter& files)
{
    app::MixFile mix(folder, files, kRate);
    Source from{0, 0};
    // Cancelled half way: nothing stays
    mix.start(0, 64);
    for (int i = 0; i < 3000; ++i)
    {
        mix.add(from.next(), from.now());
        (void)mix.update();
    }
    CHECK(mix.cancel());
    CHECK(mix.share() < 0);
    // A block is lost
    mix.start(from.now(), 64);
    mix.add(from.next(), from.now());
    mix.add(from.next(), from.now());
    (void)from.next();
    mix.add(from.next(), from.now());
    CHECK(! mix.running());
    const auto lost = outcome(mix);
    CHECK(lost && ! lost->error.empty());
    (void)files.flush();
    CHECK(std::filesystem::is_empty(folder));
    // Gone with the app, half way
    {
        app::MixFile left(folder, files, kRate);
        left.start(from.now(), 64);
        for (int i = 0; i < 3000; ++i)
        {
            left.add(from.next(), from.now());
            (void)left.update();
        }
    }
    (void)files.flush();
    CHECK(std::filesystem::is_empty(folder));
    // A folder that cannot be made
    app::MixFile nowhere("/proc/nothing", files, kRate);
    nowhere.start(from.now(), 4);
    for (int i = 0; nowhere.running() && i < 2000; ++i)
        nowhere.add(from.next(), from.now());
    const auto failed = outcome(nowhere);
    CHECK(failed && ! failed->error.empty());
}
} // namespace

int main()
{
    char base[] = "/tmp/mix_file_test_XXXXXX";
    if (mkdtemp(base) == nullptr)
        return 1;
    {
        app::FileWriter files(base::threads::ThreadMap{});
        whole(std::string(base) + "/a", files);
        std::filesystem::create_directories(std::string(base) + "/b");
        givenUp(std::string(base) + "/b", files);
    }
    std::filesystem::remove_all(base);
    std::puts(failures == 0 ? "mix file: ok" : "mix file: FAILED");
    return failures == 0 ? 0 : 1;
}
