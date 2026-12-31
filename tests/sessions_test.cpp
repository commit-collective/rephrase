// Sessions saved on the stick and loaded back (app/Sessions.h), through the file thread
#include "app/Sessions.h"
#include "app/StemAudio.h"
#include "base/Log.h"
#include "base/os/Fpu.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <string>
#include <utility>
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
    CHECK(! s.save(pads) && s.takeNote() == "NO TAKES TO SAVE" && s.takeSaved() == 0);
    pads[2] = take(pool, 0.5f, 1000);
    pads[9] = take(pool, 0.25f, 400);
    CHECK(s.save(pads));
    pool.release(pads[2].asset, 0); // an undo meanwhile: the save holds its own
    pool.collect({});
    settle(s, w);
    CHECK(s.takeNote() == "SAVED SESSION 0001");
    CHECK(s.takeSaved() == 1 && s.takeSaved() == 0 && s.hasNumber(1));
    CHECK(std::filesystem::exists(kFolder + "/0001/take03.wav") &&
          std::filesystem::exists(kFolder + "/0001/take10.wav"));
    CHECK(s.save(pads));
    settle(s, w);
    CHECK(s.numbers() == std::vector<int>({2, 1}));
    CHECK(s.save(pads, {}, 1));
    settle(s, w);
    CHECK(s.used() == std::vector<int>({1, 2}) && s.numbers() == s.used()); // saved over: the last used all the same
    CHECK(s.nextNumber() == 3);

    app::Sessions again(kFolder, w, pool, kRate); // another start
    again.refresh();
    settle(again, w);
    CHECK(again.numbers() == std::vector<int>({2, 1}));
    again.setUsed({7, 2}); // 7 is gone from the stick
    CHECK(again.numbers() == std::vector<int>({2, 1}) && again.nextNumber() == 3);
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
    const auto& p = l->pads[9];
    CHECK(! p.empty() && pool.length(p.asset) == 400 && pool.frames(p.asset)[0] == 0.25f &&
          pool.frames(p.asset)[1] == -0.25f);
    CHECK(p.cutBeats == 4 && p.cutFramesPerBeat == 100 && p.controls.level10 == 7 && p.countBeats == 8 &&
          p.name == "TAKE 2" && p.id == 0);
    CHECK(l->pads[2].name == "TAKE 5" && pool.length(l->pads[2].asset) == 1000);
    CHECK(l->pads[0].empty() && l->pads[15].empty());
    CHECK(std::all_of(l->snapshots.begin(), l->snapshots.end(), [](const auto& snap) { return snap == nullptr; }));
    again.dropLoaded(0);
    CHECK(! again.busy());
}

// Snapshots saved with the pads: a take only a snapshot holds gets a file of its own, one the pads have is not
// written twice, and each comes back once, shared
void snapshots()
{
    std::filesystem::remove_all(kFolder);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    app::Sessions s(kFolder, w, pool, kRate);
    s.refresh();
    settle(s, w);
    app::Session pads{};
    pads[2] = take(pool, 0.5f, 1000);
    app::Snapshot held;
    held.pads[2] = pads[2];
    held.pads[4] = take(pool, 0.75f, 600);
    held.main = 0x14;
    app::Snapshots snaps{};
    snaps[1] = std::make_shared<const app::Snapshot>(held);
    CHECK(! s.save({}) && s.takeNote() == "NO TAKES TO SAVE");
    CHECK(s.save({}, snaps)); // a snapshot alone is worth saving
    settle(s, w);
    CHECK(s.takeNote() == "SAVED SESSION 0001");
    CHECK(s.save(pads, snaps));
    settle(s, w);
    CHECK(s.takeNote() == "SAVED SESSION 0002");
    CHECK(std::filesystem::exists(kFolder + "/0002/take03.wav") &&
          std::filesystem::exists(kFolder + "/0002/snap02-take05.wav") &&
          ! std::filesystem::exists(kFolder + "/0002/snap02-take03.wav"));

    CHECK(s.load(2));
    settle(s, w);
    const auto* l = s.loaded();
    CHECK(l != nullptr);
    if (l == nullptr)
        return;
    const auto& snap = l->snapshots[1];
    CHECK(snap != nullptr && l->snapshots[0] == nullptr);
    if (snap == nullptr)
        return;
    CHECK(snap->main == 0x14 && snap->pads[2].asset == l->pads[2].asset && snap->pads[2].name == "TAKE 5");
    CHECK(pool.length(snap->pads[4].asset) == 600 && pool.frames(snap->pads[4].asset)[0] == 0.75f);
    const auto shared = l->pads[2].asset, own = snap->pads[4].asset;
    s.dropLoaded(0);
    pool.collect({});
    CHECK(pool.frames(shared) == nullptr && pool.frames(own) == nullptr); // every reference let go

    // A snapshot of empty pads alone, a scene that stops them all, loads back
    app::Snapshots silent{};
    silent[3] = std::make_shared<const app::Snapshot>();
    CHECK(s.save({}, silent));
    settle(s, w);
    CHECK(s.takeNote() == "SAVED SESSION 0003" && s.load(3));
    settle(s, w);
    l = s.loaded();
    CHECK(l != nullptr && l->snapshots[3] != nullptr && l->snapshots[3]->main == 0);
    s.dropLoaded(0);
    std::filesystem::remove_all(kFolder);
}

// An arrangement saved with the pads: a take only it holds gets a file of its own, and its changes come back
void arrangement()
{
    std::filesystem::remove_all(kFolder);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    app::Sessions s(kFolder, w, pool, kRate);
    s.refresh();
    settle(s, w);
    app::Session pads{};
    pads[2] = take(pool, 0.5f, 1000);
    app::Arrangement a;
    a.takes = {pads[2], take(pool, 0.75f, 600)};
    a.beats = 8;
    a.events = {{0, 2, 0, true, {}, 0, true}, {4, 5, 1, true, {}, 0, true}};
    a.events[1].controls.stems = 0b0101; // of a take without stems
    CHECK(s.save(pads, {}, 0, &a));
    settle(s, w);
    CHECK(std::filesystem::exists(kFolder + "/0001/arr002.wav") &&
          ! std::filesystem::exists(kFolder + "/0001/arr001.wav"));
    CHECK(s.save(pads, {}, 1, &a)); // over itself: the files stay
    settle(s, w);
    CHECK(std::filesystem::exists(kFolder + "/0001/arr002.wav") &&
          ! std::filesystem::exists(kFolder + "/0001/v2-arr002.wav") && s.load(1));
    settle(s, w);
    const auto* l = s.loaded();
    CHECK(l != nullptr);
    if (l == nullptr)
        return;
    const auto& b = l->arrangement;
    CHECK(b.beats == 8 && b.events.size() == 2 && b.takes.size() == 2 && b.takes[0].asset == l->pads[2].asset);
    const auto own = b.takes[1].asset;
    CHECK(pool.length(own) == 600 && b.events[1].take == 1 && b.events[1].beat == 4);
    CHECK(b.events[1].controls.stems == engine::kAllStems);
    s.dropLoaded(0);
    pool.collect({});
    CHECK(pool.frames(own) == nullptr);
    std::filesystem::remove_all(kFolder);
}

// A split take keeps its stems and which of them are on. One stem that cannot be read leaves the take whole.
void stems()
{
    namespace fs = std::filesystem;
    fs::remove_all(kFolder);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    app::Sessions s(kFolder, w, pool, kRate);
    s.refresh();
    settle(s, w);
    app::Session pads{};
    pads[0] = take(pool, 0.5f, 1000);
    pads[1] = take(pool, 0.25f, 400);
    auto split = app::makeStems(1000);
    for (int stem = 0; stem < engine::kStems; ++stem)
    {
        const std::vector<float> samples(2000, 0.1f * static_cast<float>(stem + 1));
        CHECK(app::putStem(split.get(), stem, std::as_bytes(std::span(samples)), 1000));
    }
    CHECK(pool.attachStems(pads[0].asset, std::move(split)));
    pads[0].controls.stems = 0b0101;
    pads[2] = pads[0]; // the same take on another pad, written once
    CHECK(s.save(pads));
    settle(s, w);
    CHECK(fs::exists(kFolder + "/0001/take01-vocals.wav") && ! fs::exists(kFolder + "/0001/take03-vocals.wav") &&
          ! fs::exists(kFolder + "/0001/take02-vocals.wav"));

    CHECK(s.load(1));
    settle(s, w);
    CHECK(s.loaded() != nullptr && s.loadedAll());
    if (s.loaded() == nullptr)
        return;
    const auto& back = s.loaded()->pads;
    const float* read = pool.stems(back[0].asset);
    CHECK(read != nullptr && read != pool.stems(pads[0].asset) && back[0].asset == back[2].asset);
    CHECK(read != nullptr && read[0] == 0.1f && read[7999] == 0.4f && back[0].controls.stems == 0b0101);
    CHECK(pool.stems(back[1].asset) == nullptr && back[1].controls.stems == engine::kAllStems);
    s.dropLoaded(0);

    CHECK(s.save(pads, {}, 1)); // over it: the stems of before go too
    settle(s, w);
    CHECK(fs::exists(kFolder + "/0001/v2-take01-bass.wav") && ! fs::exists(kFolder + "/0001/take01-bass.wav"));
    fs::remove(kFolder + "/0001/v2-take01-bass.wav");
    CHECK(s.load(1));
    settle(s, w);
    CHECK(s.loaded() != nullptr && ! s.loadedAll() && ! s.loaded()->pads[0].empty() &&
          pool.stems(s.loaded()->pads[0].asset) == nullptr);
    CHECK(s.loaded() != nullptr && s.loaded()->pads[0].controls.stems == engine::kAllStems); // for a later split
    s.dropLoaded(0);

    std::vector<float> broken(2000, 0.1f); // a stem that is not audio is as good as none
    broken[1500] = std::numeric_limits<float>::quiet_NaN();
    std::ofstream(kFolder + "/0001/v2-take01-bass.wav", std::ios::binary) << app::wavBytes(broken.data(), 1000, kRate);
    CHECK(s.load(1));
    settle(s, w);
    CHECK(s.loaded() != nullptr && ! s.loadedAll() && pool.stems(s.loaded()->pads[0].asset) == nullptr);
    s.dropLoaded(0);
    fs::remove_all(kFolder);
}

// A session saved over: its number stays, the takes of before are gone, and it is the old one until session.txt is
// written
void savedOver()
{
    std::filesystem::remove_all(kFolder);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    app::Sessions s(kFolder, w, pool, kRate);
    s.refresh();
    settle(s, w);
    const std::string folder = kFolder + "/0001/";
    const auto there = [&](const char* name) { return std::filesystem::exists(folder + name); };
    app::Session first{}, second{};
    first[0] = take(pool, 0.5f, 1000);
    first[1] = take(pool, 0.25f, 400);
    second[0] = take(pool, 0.75f, 600);
    CHECK(s.current() == 0 && ! s.save(first, {}, 1) && s.takeNote() == "SESSION 0001 IS NOT THERE");
    CHECK(s.save(first));
    settle(s, w);
    CHECK(s.current() == 1 && s.takeNote() == "SAVED SESSION 0001");

    // Stopped half way, as when the stick is pulled: the old session loads as it was
    {
        app::Sessions cut(kFolder, w, pool, kRate);
        cut.refresh();
        settle(cut, w);
        CHECK(cut.current() == 0 && cut.save(second, {}, 1));
        for (int i = 0; i < 2 && ! there("v2-take01.wav"); ++i)
        {
            (void)w.flush();
            cut.frame(0, [] { return false; });
            (void)w.flush();
        }
        CHECK(there("v2-take01.wav") && there("take01.wav"));
    }
    app::Sessions again(kFolder, w, pool, kRate);
    again.refresh();
    settle(again, w);
    CHECK(again.load(1));
    settle(again, w);
    CHECK(again.loaded() != nullptr && pool.length(again.loaded()->pads[0].asset) == 1000);
    CHECK(again.current() == 0);
    again.tookLoaded();
    again.dropLoaded(0);
    CHECK(again.current() == 1);

    // The next save over it takes names of its own and clears what both left
    CHECK(again.save(second, {}, 1));
    settle(again, w);
    CHECK(again.takeNote() == "SAVED SESSION 0001" && again.numbers() == std::vector<int>({1}));
    CHECK(there("v3-take01.wav") && ! there("v2-take01.wav") && ! there("take01.wav") && ! there("take02.wav"));
    CHECK(again.load(1));
    settle(again, w);
    CHECK(again.loaded() != nullptr && pool.length(again.loaded()->pads[0].asset) == 600 &&
          again.loaded()->pads[1].empty());
    again.dropLoaded(0);
    CHECK(again.save(first, {}, 1));
    settle(again, w);
    CHECK(there("take01.wav") && there("take02.wav") && ! there("v3-take01.wav"));

    // A take that cannot be written, its name taken by a folder here: the new files go and the old session stays
    second[1] = second[0];
    second[1].asset = pool.add(std::vector<float>(200, 0.1f).data(), 100);
    CHECK(again.save(second, {}, 1));
    for (int i = 0; i < 3 && ! there("v2-take01.wav"); ++i)
    {
        again.frame(0, [] { return false; });
        (void)w.flush();
    }
    CHECK(there("v2-take01.wav"));
    std::filesystem::create_directory(folder + "v2-take02.wav.new");
    settle(again, w);
    CHECK(! again.busy() && again.takeNote() == "SESSION 0001 NOT SAVED");
    CHECK(there("take01.wav") && there("take02.wav") && ! there("v2-take01.wav"));

    CHECK(again.remove(1));
    CHECK(again.numbers().empty()); // off the list at once
    settle(again, w);
    CHECK(again.current() == 0 && again.numbers().empty());
    std::filesystem::remove_all(kFolder);
}

// A save over the session the takes came from writes only those that changed, after a save and after a load. The files
// that stay are not touched, and one that is gone, or a take split since, is written.
void writesWhatChanged()
{
    namespace fs = std::filesystem;
    fs::remove_all(kFolder);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    app::Sessions s(kFolder, w, pool, kRate);
    s.refresh();
    settle(s, w);
    const std::string folder = kFolder + "/0001/";
    const auto there = [&](const std::string& name) { return fs::exists(folder + name); };
    const auto files = [&]
    { return std::distance(fs::directory_iterator(folder), fs::directory_iterator()) - 1; }; // but session.txt
    const auto age = [&](const std::string& name) // a file written again is not this old
    { fs::last_write_time(folder + name, fs::file_time_type::clock::now() - std::chrono::hours(24)); };
    const auto old = [&](const std::string& name)
    {
        return there(name) &&
               fs::last_write_time(folder + name) < fs::file_time_type::clock::now() - std::chrono::hours(12);
    };
    const auto split = [&pool](app::AudioPool::Handle h)
    {
        CHECK(pool.attachStems(
            h, std::make_unique<float[]>(static_cast<std::size_t>(engine::kStemChannels) * pool.length(h))));
    };
    const auto lengthOf = [&](int pad)
    {
        const auto* l = s.loaded();
        return l == nullptr ? 0 : pool.length(l->pads[static_cast<std::size_t>(pad)].asset);
    };

    app::Session pads{};
    pads[0] = take(pool, 0.5f, 1000);
    pads[1] = take(pool, 0.25f, 400);
    pads[2] = take(pool, 0.125f, 300);
    split(pads[2].asset);
    CHECK(s.save(pads));
    settle(s, w);
    CHECK(files() == 3 + engine::kStems);
    age("take01.wav");
    age("take03.wav");
    age("take03-bass.wav");

    // One replaced, one moved to another pad and one with its knobs turned
    pads[1] = take(pool, 0.75f, 600);
    pads[4] = std::exchange(pads[0], {});
    pads[2].controls.level10 = 3;
    CHECK(s.save(pads, {}, 1));
    settle(s, w);
    CHECK(s.takeNote() == "SAVED SESSION 0001");
    CHECK(old("take01.wav") && old("take03.wav") && old("take03-bass.wav"));
    CHECK(there("v2-take02.wav") && ! there("take02.wav") && files() == 3 + engine::kStems);

    // Loaded back, then saved over with nothing changed, and with a snapshot of its own take
    CHECK(s.load(1));
    settle(s, w);
    CHECK(s.loadedAll() && lengthOf(4) == 1000 && lengthOf(1) == 600 && lengthOf(2) == 300);
    CHECK(s.loaded() != nullptr && s.loaded()->pads[2].controls.level10 == 3 &&
          pool.stems(s.loaded()->pads[2].asset) != nullptr);
    pads = s.loaded()->pads;
    for (const auto& p : pads)
        if (! p.empty())
            pool.retain(p.asset);
    s.tookLoaded();
    s.dropLoaded(0);
    age("v2-take02.wav");
    CHECK(s.save(pads, {}, 1));
    settle(s, w);
    CHECK(old("take01.wav") && old("v2-take02.wav") && old("take03.wav") && files() == 3 + engine::kStems);
    app::Snapshot snap;
    snap.pads[0] = take(pool, 0.3f, 200);
    snap.pads[1] = pads[1];
    CHECK(s.save(pads, {std::make_shared<const app::Snapshot>(snap)}, 1));
    settle(s, w);
    CHECK(old("take01.wav") && old("v2-take02.wav") && files() == 4 + engine::kStems);

    // Split since: written again with its stems. A file that went from the stick is too
    split(pads[4].asset);
    fs::remove(folder + "take03-drums.wav");
    CHECK(s.save(pads, {}, 1));
    settle(s, w);
    CHECK(! there("take01.wav") && ! there("take03.wav") && old("v2-take02.wav") && files() == 3 + 2 * engine::kStems);
    CHECK(s.load(1));
    settle(s, w);
    CHECK(s.loadedAll() && lengthOf(4) == 1000 && lengthOf(1) == 600 && lengthOf(2) == 300);
    s.dropLoaded(0);

    // As a new session, every take is written. The first one then has nothing of the current one's files
    CHECK(s.save(pads));
    settle(s, w);
    CHECK(s.takeNote() == "SAVED SESSION 0002" && fs::exists(kFolder + "/0002/take02.wav") && old("v2-take02.wav"));
    CHECK(s.save(pads, {}, 1));
    settle(s, w);
    CHECK(! there("v2-take02.wav") && files() == 3 + 2 * engine::kStems);

    // A take that cannot be written: the files that would have stayed do
    const auto before = files();
    CHECK(s.load(1));
    settle(s, w);
    pads = s.loaded() != nullptr ? s.loaded()->pads : pads;
    for (const auto& p : pads)
        if (! p.empty())
            pool.retain(p.asset);
    s.tookLoaded();
    s.dropLoaded(0);
    pads[6] = take(pool, 0.6f, 100);
    pads[7] = take(pool, 0.7f, 100);
    CHECK(s.save(pads, {}, 1));
    for (int i = 0; i < 3 && ! there("v2-take07.wav"); ++i)
    {
        s.frame(0, [] { return false; });
        (void)w.flush();
    }
    CHECK(there("v2-take07.wav"));
    fs::create_directory(folder + "v2-take08.wav.new");
    settle(s, w);
    CHECK(s.takeNote() == "SESSION 0001 NOT SAVED");
    fs::remove(folder + "v2-take08.wav.new");
    CHECK(files() == before && s.load(1));
    settle(s, w);
    CHECK(s.loadedAll() && lengthOf(4) == 1000 && lengthOf(1) == 600 && lengthOf(2) == 300 && lengthOf(6) == 0);
    s.dropLoaded(0);
    fs::remove_all(kFolder);
}

// A file cut short on the stick, a take's or a stem's: its take is written again, and the others are not
void writesWhatWasCutShort()
{
    namespace fs = std::filesystem;
    fs::remove_all(kFolder);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    app::Sessions s(kFolder, w, pool, kRate);
    s.refresh();
    settle(s, w);
    const std::string folder = kFolder + "/0001/";
    app::Session pads{};
    pads[0] = take(pool, 0.5f, 1000);
    pads[1] = take(pool, 0.25f, 400);
    pads[2] = take(pool, 0.125f, 300);
    CHECK(pool.attachStems(pads[2].asset, std::make_unique<float[]>(std::size_t{engine::kStemChannels} * 300)));
    CHECK(s.save(pads));
    settle(s, w);
    fs::resize_file(folder + "take02.wav", 100);
    fs::resize_file(folder + "take03-bass.wav", 100);
    CHECK(s.save(pads, {}, 1));
    settle(s, w);
    CHECK(s.takeNote() == "SAVED SESSION 0001");
    CHECK(fs::exists(folder + "take01.wav") && ! fs::exists(folder + "take02.wav") &&
          ! fs::exists(folder + "take03.wav") && ! fs::exists(folder + "take03-bass.wav"));
    CHECK(s.load(1));
    settle(s, w);
    const auto* l = s.loaded();
    CHECK(s.loadedAll() && l != nullptr && pool.length(l->pads[1].asset) == 400 &&
          pool.stems(l->pads[2].asset) != nullptr);
    s.dropLoaded(0);
    fs::remove_all(kFolder);
}

// A save over a session keeps what it cannot account for: a take a damaged session.txt left out, and a folder whose
// files could not be listed or that holds no session
void neverLosesTakes()
{
    namespace fs = std::filesystem;
    fs::remove_all(kFolder);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    app::Sessions s(kFolder, w, pool, kRate);
    s.refresh();
    settle(s, w);
    app::Session pads{};
    pads[0] = take(pool, 0.5f, 1000);
    pads[1] = take(pool, 0.25f, 400);
    CHECK(s.save(pads));
    settle(s, w);
    CHECK(s.current() == 1);

    const std::string text = kFolder + "/0001/session.txt", aside = kFolder + "/aside.txt";
    fs::rename(text, aside);
    CHECK(s.save(pads, {}, 1));
    settle(s, w);
    CHECK(! s.busy() && s.takeNote() == "SESSION 0001 NOT SAVED");
    CHECK(fs::exists(kFolder + "/0001/take01.wav") && ! fs::exists(text));

    std::ifstream in(aside);
    std::ofstream out(text);
    for (std::string line; std::getline(in, line);)
        if (line.rfind("pad.2.beats", 0) != 0)
            out << line << "\n";
    out.close();
    CHECK(s.load(1));
    settle(s, w);
    CHECK(s.loaded() != nullptr && ! s.loadedAll() && ! s.loaded()->pads[0].empty() && s.loaded()->pads[1].empty());
    s.tookLoaded();
    s.dropLoaded(0);
    CHECK(s.current() == 0);
    fs::remove_all(kFolder);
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
    // A beat its audio does not have: counted from the audio again
    std::filesystem::remove_all(kFolder);
    app::Session pads{};
    pads[0] = take(pool, 0.5f, 1000);
    s.refresh();
    settle(s, w);
    CHECK(s.save(pads));
    settle(s, w);
    if (std::FILE* f = std::fopen((kFolder + "/0001/session.txt").c_str(), "ab"))
    {
        std::fputs("pad.1.frames_per_beat=0.000001\n", f);
        std::fclose(f);
    }
    CHECK(s.load(1));
    settle(s, w);
    CHECK(s.loaded() != nullptr && s.loaded()->pads[0].cutFramesPerBeat == 250);
    s.dropLoaded(0);
    app::Sessions none({}, w, pool, kRate);
    CHECK(! none.save({}) && none.takeNote() == "NO STICK TO SAVE TO");
    std::filesystem::remove_all(kFolder);
}
} // namespace

// A session's name stays through a save over it, a fresh start reads it from the stick, and a new session has none
namespace
{
void names()
{
    std::filesystem::remove_all(kFolder);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    app::Session pads{};
    pads[2] = take(pool, 0.5f, 1000);
    pads[2].source.title = "Faded";
    pads[4] = take(pool, 0.25f, 400);
    {
        app::Sessions s(kFolder, w, pool, kRate);
        s.refresh();
        settle(s, w);
        CHECK(s.save(pads));
        settle(s, w);
        (void)s.takeNote();
        const auto* info = s.info(1);
        CHECK(info != nullptr && info->name.empty() && info->takes == 2 && info->titles.size() == 2);
        CHECK(! s.writing());
        CHECK(s.rename(1, "Friday warmup") && s.busy() && s.writing());
        CHECK(! s.save(pads) && s.takeNote() == "WAIT FOR THE LAST ONE");
        settle(s, w);
        CHECK(s.takeNote() == "RENAMED SESSION 0001" && ! s.writing());
        CHECK(info != nullptr && s.info(1)->name == "Friday warmup" && s.info(1)->takes == 2);
        pads[9] = pads[2];
        CHECK(s.save(pads, {}, 1));
        settle(s, w);
        CHECK(s.takeNote() == "SAVED SESSION 0001");
        CHECK(s.info(1)->name == "Friday warmup" && s.info(1)->takes == 3);
        CHECK(s.save(pads));
        settle(s, w);
        (void)s.takeNote();
        CHECK(s.info(2) != nullptr && s.info(2)->name.empty());
        CHECK(! s.rename(3, "x") && s.takeNote() == "SESSION 0003 IS NOT THERE");
    }
    app::Sessions s(kFolder, w, pool, kRate);
    CHECK(s.info(1) == nullptr);
    s.refresh();
    settle(s, w);
    CHECK(s.info(1) != nullptr && s.info(1)->name == "Friday warmup" && s.info(1)->takes == 3);
    CHECK(s.info(2) != nullptr && s.info(2)->titles == (std::vector<std::string>{"Faded", "TAKE 2"}));
    // Loaded, then saved over: its name stays
    CHECK(s.load(1));
    settle(s, w);
    s.tookLoaded();
    s.dropLoaded(0);
    CHECK(s.save(pads, {}, s.current()));
    settle(s, w);
    (void)s.takeNote();
    CHECK(app::describeSession(
              []
              {
                  std::ifstream in(kFolder + "/0001/session.txt");
                  return std::string(std::istreambuf_iterator<char>(in), {});
              }())
              .name == "Friday warmup");
    CHECK(s.remove(1));
    settle(s, w);
    CHECK(s.info(1) == nullptr && s.numbers().size() == 1);
    // A session that lost its text takes no name, and its list row stays
    std::filesystem::remove(kFolder + "/0002/session.txt");
    (void)s.takeNote();
    CHECK(s.rename(2, "Lost"));
    settle(s, w);
    CHECK(s.takeNote() == "SESSION 0002 NOT RENAMED" && s.info(2)->name.empty());
}

void writeText(const std::string& number, const std::string& text)
{
    std::filesystem::create_directories(kFolder + "/" + number);
    std::ofstream(kFolder + "/" + number + "/session.txt", std::ios::binary) << text;
}

// What the sessions hold is read newest first, the one asked for before the others. One that does not read is tried
// again with the list, and a newer format is not renamed.
void infos()
{
    std::filesystem::remove_all(kFolder);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    for (const auto* n : {"0001", "0002", "0003"})
        writeText(n, "format=1\nname=Set\n");
    std::filesystem::create_directories(kFolder + "/0004"); // without its text
    app::Sessions s(kFolder, w, pool, kRate);
    s.infoFirst(1);
    s.refresh();
    for (int i = 0; i < 100 && s.info(1) == nullptr; ++i)
    {
        (void)w.flush();
        s.frame(0, [] { return false; });
    }
    CHECK(s.info(1) != nullptr && s.info(2) == nullptr && s.info(3) == nullptr);
    settle(s, w);
    CHECK(s.info(2) != nullptr && s.info(3) != nullptr && s.info(4) == nullptr && s.infoFailed(4));
    writeText("0004", "format=99\nname=Later\n");
    settle(s, w);
    CHECK(s.info(4) == nullptr);
    s.refresh();
    settle(s, w);
    CHECK(s.info(4) != nullptr && ! s.infoFailed(4));
    (void)s.takeNote();
    CHECK(s.rename(4, "Mine"));
    settle(s, w);
    CHECK(s.takeNote() == "SESSION 0004 NOT RENAMED");
    CHECK(s.rename(3, "Mine"));
    settle(s, w);
    CHECK(s.takeNote() == "RENAMED SESSION 0003" && s.info(3)->name == "Mine");
}
} // namespace

int main()
{
    base::Log::instance().setStderr(false);
    roundTrip();
    snapshots();
    arrangement();
    stems();
    savedOver();
    writesWhatChanged();
    writesWhatWasCutShort();
    neverLosesTakes();
    refused();
    names();
    infos();
    if (failures == 0)
        std::printf("sessions_test: ok\n");
    return failures == 0 ? 0 : 1;
}
