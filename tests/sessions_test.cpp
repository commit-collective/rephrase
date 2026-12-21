// Sessions saved on the stick and loaded back (app/Sessions.h), through the file thread
#include "app/Sessions.h"
#include "base/Log.h"
#include "base/os/Fpu.h"

#include <cstdio>
#include <filesystem>
#include <vector>

// The unit's FPU switch (base/os/posix/Fpu.cpp is ARM's): nothing to switch for a file thread on the host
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
const std::string kFolder = "build/host-tests/sessions";

// Frames until nothing is on its way
void settle(app::Sessions& s, app::FileWriter& w)
{
    for (int i = 0; i < 100; ++i)
    {
        s.frame(0, [] { return false; });
        (void)w.flush();
    }
}

app::PadTake take(app::AudioPool& pool, float value, std::uint32_t frames)
{
    std::vector<float> audio(2 * static_cast<std::size_t>(frames), value);
    audio[1] = -value; // the right channel apart
    app::PadTake p;
    p.asset = pool.add(audio.data(), frames);
    p.cutBeats = 4;
    p.cutFramesPerBeat = frames / 4.0;
    p.controls.level10 = 7;
    p.countBeats = 8;
    p.name = "TAKE " + std::to_string(static_cast<int>(value * 10));
    return p;
}

// Two pads saved, listed as session 0001 then 0002, and back as they were: the audio, the knobs and the name
void roundTrip()
{
    std::filesystem::remove_all(kFolder);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    app::Sessions s(kFolder, w, pool, kRate);
    s.refresh();
    settle(s, w);
    CHECK(s.listed() && s.numbers().empty());

    app::Session pads{};
    CHECK(! s.save(pads) && s.takeNote() == "NO TAKES TO SAVE");
    pads[2] = take(pool, 0.5f, 1000);
    pads[9] = take(pool, 0.25f, 400);
    CHECK(s.save(pads));
    pool.release(pads[2].asset, 0); // an undo meanwhile: the save holds its own
    pool.collect({});
    settle(s, w);
    CHECK(s.takeNote() == "SAVED SESSION 0001");
    CHECK(std::filesystem::exists(kFolder + "/0001/take03.wav") &&
          std::filesystem::exists(kFolder + "/0001/take10.wav"));
    CHECK(s.save(pads));
    settle(s, w);
    CHECK(s.numbers() == std::vector<int>({2, 1}));

    app::Sessions again(kFolder, w, pool, kRate); // another start
    again.refresh();
    settle(again, w);
    CHECK(again.numbers() == std::vector<int>({2, 1}));
    CHECK(again.load(1));
    again.frame(0, [] { return false; });
    (void)w.flush();
    again.frame(0, [] { return false; }); // session.txt read, the takes not yet
    CHECK(again.loaded() == nullptr && again.busy());
    settle(again, w);
    const auto* l = again.loaded();
    CHECK(l != nullptr && again.busy());
    if (l == nullptr)
        return;
    const auto& p = (*l)[9];
    CHECK(! p.empty() && pool.length(p.asset) == 400 && pool.frames(p.asset)[0] == 0.25f &&
          pool.frames(p.asset)[1] == -0.25f);
    CHECK(p.cutBeats == 4 && p.cutFramesPerBeat == 100 && p.controls.level10 == 7 && p.countBeats == 8 &&
          p.name == "TAKE 2" && p.id == 0);
    CHECK((*l)[2].name == "TAKE 5" && pool.length((*l)[2].asset) == 1000);
    CHECK((*l)[0].empty() && (*l)[15].empty());
    again.dropLoaded(0);
    CHECK(! again.busy());
}

// A session that is not there, or from a later format, is not loaded and says why
void refused()
{
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    app::Sessions s(kFolder, w, pool, kRate);
    CHECK(s.load(7));
    settle(s, w);
    CHECK(s.loaded() == nullptr && ! s.busy() && s.takeNote() == "SESSION 0007 COULD NOT BE READ");
    std::filesystem::create_directories(kFolder + "/0008");
    if (std::FILE* f = std::fopen((kFolder + "/0008/session.txt").c_str(), "wb"))
    {
        std::fputs("format=99\npad.1.file=take01.wav\n", f);
        std::fclose(f);
    }
    CHECK(s.load(8));
    settle(s, w);
    CHECK(s.loaded() == nullptr && s.takeNote() == "SESSION 0008 IS FROM A NEWER REPHRASE");
    app::Sessions none({}, w, pool, kRate);
    CHECK(! none.save({}) && none.takeNote() == "NO STICK TO SAVE TO");
    std::filesystem::remove_all(kFolder);
}
} // namespace

int main()
{
    base::Log::instance().setStderr(false);
    roundTrip();
    refused();
    if (failures == 0)
        std::printf("sessions_test: ok\n");
    return failures == 0 ? 0 : 1;
}
